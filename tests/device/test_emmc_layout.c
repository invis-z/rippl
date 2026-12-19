#include <string.h>

#include "check.h"
#include "core/bytes.h"
#include "device/emmc_layout.h"
#include "device/ieee_crc.h"

enum {
    TOTAL_SECTORS = 0x00E90000,
    SLOT_A = 0x2000,
    SLOT_B = 0x13000,
    SLOT_SECTORS = 0x11000,
    VOLUME = 0x24000,
    SECTOR = 512
};

typedef struct Record {
    uint8_t bytes[SECTOR];
} Record;

static void seal(Record *record)
{
    bytes_put32(record->bytes + SECTOR - 4, ieee_crc32(record->bytes, SECTOR - 4));
}

static void put_region(Record *record, uint32_t index, uint32_t type, uint32_t start,
                       uint32_t sectors)
{
    uint8_t *entry = record->bytes + 20 + index * 16;
    bytes_put32(entry, type);
    bytes_put32(entry + 8, start);
    bytes_put32(entry + 12, sectors);
}

static Record make_record(uint32_t sequence)
{
    Record record;
    memset(&record, 0, sizeof record);
    memcpy(record.bytes, "RBIN", 4);
    bytes_put16(record.bytes + 4, 1);
    bytes_put16(record.bytes + 6, 1);
    bytes_put32(record.bytes + 8, sequence);
    bytes_put32(record.bytes + 12, TOTAL_SECTORS);
    record.bytes[17] = 3;
    put_region(&record, 0, 1, SLOT_A, SLOT_SECTORS);
    put_region(&record, 1, 2, SLOT_B, SLOT_SECTORS);
    put_region(&record, 2, 3, VOLUME, TOTAL_SECTORS - VOLUME);
    seal(&record);
    return record;
}

static bool layout_of(const Record *a, const Record *b, bool slot_b, EmmcLayout *layout)
{
    return emmc_layout_from_records(layout, a != NULL ? a->bytes : NULL,
                                    b != NULL ? b->bytes : NULL, TOTAL_SECTORS, slot_b);
}

static void slot_a_booted_reads_its_parts_from_slot_a(void)
{
    Record record = make_record(1);
    EmmcLayout layout;
    CHECK(layout_of(&record, &record, false, &layout));
    CHECK_EQUAL(SLOT_A, layout.booted_slot);
    CHECK_EQUAL(SLOT_B, layout.other_slot);
    CHECK_EQUAL(SLOT_SECTORS, layout.slot_sectors);
    CHECK_EQUAL(VOLUME, layout.volume_start);
    CHECK_EQUAL(TOTAL_SECTORS - VOLUME, layout.volume_sectors);
}

static void slot_b_booted_reads_its_parts_from_slot_b(void)
{
    Record record = make_record(1);
    EmmcLayout layout;
    CHECK(layout_of(&record, &record, true, &layout));
    CHECK_EQUAL(SLOT_B, layout.booted_slot);
    CHECK_EQUAL(SLOT_A, layout.other_slot);
}

static void the_newer_valid_copy_wins(void)
{
    Record older = make_record(0xFFFFFFFFu);
    Record newer = make_record(0);
    put_region(&newer, 2, 3, VOLUME + 0x400, TOTAL_SECTORS - VOLUME - 0x400);
    seal(&newer);
    EmmcLayout layout;
    CHECK(layout_of(&older, &newer, false, &layout));
    CHECK_EQUAL(VOLUME + 0x400, layout.volume_start);
    CHECK(layout_of(&newer, &older, false, &layout));
    CHECK_EQUAL(VOLUME + 0x400, layout.volume_start);
}

static void one_bad_or_missing_copy_leaves_the_other(void)
{
    Record good = make_record(1);
    Record bad = make_record(2);
    bad.bytes[30] ^= 1;
    EmmcLayout layout;
    CHECK(layout_of(&bad, &good, false, &layout));
    CHECK(layout_of(&good, &bad, false, &layout));
    CHECK(layout_of(NULL, &good, false, &layout));
    CHECK(layout_of(&good, NULL, false, &layout));
    CHECK(!layout_of(&bad, NULL, false, &layout));
    CHECK(!layout_of(NULL, NULL, false, &layout));
}

static void a_record_for_another_size_model_or_version_is_refused(void)
{
    EmmcLayout layout;
    Record record = make_record(1);
    CHECK(!emmc_layout_from_records(&layout, record.bytes, NULL, TOTAL_SECTORS - 1, false));
    record.bytes[6] = 2;
    seal(&record);
    CHECK(!layout_of(&record, NULL, false, &layout));
    record = make_record(1);
    record.bytes[4] = 2;
    seal(&record);
    CHECK(!layout_of(&record, NULL, false, &layout));
}

static void bad_regions_are_refused(void)
{
    EmmcLayout layout;
    Record record = make_record(1);
    put_region(&record, 2, 3, SLOT_B + 0x400, 0x400);
    seal(&record);
    CHECK(!layout_of(&record, NULL, false, &layout));
    record = make_record(1);
    put_region(&record, 0, 1, 0x1000, SLOT_SECTORS);
    seal(&record);
    CHECK(!layout_of(&record, NULL, false, &layout));
    record = make_record(1);
    put_region(&record, 2, 3, VOLUME + 1, 0x400);
    seal(&record);
    CHECK(!layout_of(&record, NULL, false, &layout));
    record = make_record(1);
    put_region(&record, 2, 2, VOLUME, 0x400);
    seal(&record);
    CHECK(!layout_of(&record, NULL, false, &layout));
    record = make_record(1);
    put_region(&record, 2, 3, VOLUME, TOTAL_SECTORS);
    seal(&record);
    CHECK(!layout_of(&record, NULL, false, &layout));
}

static void a_record_without_a_volume_gives_no_layout(void)
{
    Record record = make_record(1);
    record.bytes[17] = 2;
    seal(&record);
    EmmcLayout layout;
    CHECK(!layout_of(&record, NULL, false, &layout));
}

static void writes_go_only_inside_the_volume(void)
{
    Record record = make_record(1);
    EmmcLayout layout;
    CHECK(layout_of(&record, NULL, false, &layout));
    CHECK(emmc_layout_allows_write(&layout, VOLUME, 1));
    CHECK(emmc_layout_allows_write(&layout, TOTAL_SECTORS - 8, 8));
    CHECK(!emmc_layout_allows_write(&layout, TOTAL_SECTORS - 8, 9));
    CHECK(!emmc_layout_allows_write(&layout, VOLUME - 1, 2));
    CHECK(!emmc_layout_allows_write(&layout, VOLUME, 0));
    CHECK(!emmc_layout_allows_write(&layout, SLOT_A, 1));
    CHECK(!emmc_layout_allows_write(&layout, SLOT_B, 1));
    CHECK(!emmc_layout_allows_write(&layout, 0x40, 1));
    CHECK(!emmc_layout_allows_write(&layout, 0, 1));
    CHECK(!emmc_layout_allows_write(&layout, VOLUME, 0xFFFFFFFFu));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(slot_a_booted_reads_its_parts_from_slot_a),
        TEST_CASE(slot_b_booted_reads_its_parts_from_slot_b),
        TEST_CASE(the_newer_valid_copy_wins),
        TEST_CASE(one_bad_or_missing_copy_leaves_the_other),
        TEST_CASE(a_record_for_another_size_model_or_version_is_refused),
        TEST_CASE(bad_regions_are_refused),
        TEST_CASE(a_record_without_a_volume_gives_no_layout),
        TEST_CASE(writes_go_only_inside_the_volume),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
