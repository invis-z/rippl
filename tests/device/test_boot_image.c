#include <string.h>

#include "check.h"
#include "core/bytes.h"
#include "device/boot_image.h"
#include "device/ieee_crc.h"

enum {
    SECTOR = 512,
    BODY_CRC = 0x1234ABCDu
};

static void seal(uint8_t *header)
{
    bytes_put32(header + SECTOR - 4, ieee_crc32(header, SECTOR - 4));
}

static void make_header(uint8_t *header, const char *tag)
{
    memset(header, 0, SECTOR);
    memcpy(header, "RBFW", 4);
    bytes_put16(header + 4, 1);
    bytes_put16(header + 6, 1);
    memcpy(header + 12, tag, strlen(tag));
    bytes_put32(header + 44, BODY_CRC);
    seal(header);
}

static void a_slot_a_handoff_is_decoded(void)
{
    BootHandoff handoff = boot_handoff_decode(0x52480000u, BODY_CRC);
    CHECK(handoff.from_boot_loader);
    CHECK(!handoff.slot_b);
    CHECK(!handoff.fell_back);
    CHECK_EQUAL(BOOT_SLOT_FAULT_NONE, handoff.slot_a_fault);
    CHECK_EQUAL(BODY_CRC, handoff.image_crc);
}

static void a_fallback_to_slot_b_carries_slot_a_fault(void)
{
    BootHandoff handoff = boot_handoff_decode(0x52480403u, BODY_CRC);
    CHECK(handoff.from_boot_loader);
    CHECK(handoff.slot_b);
    CHECK(handoff.fell_back);
    CHECK_EQUAL(BOOT_SLOT_FAULT_CRC, handoff.slot_a_fault);
    CHECK(boot_handoff_decode(0x52480103u, 0).from_boot_loader);
    CHECK(boot_handoff_decode(0x52480203u, 0).from_boot_loader);
    CHECK(boot_handoff_decode(0x52480303u, 0).from_boot_loader);
}

static void anything_else_is_not_a_handoff(void)
{
    CHECK(!boot_handoff_decode(0, 0).from_boot_loader);
    CHECK(!boot_handoff_decode(0x52470000u, 0).from_boot_loader);
    CHECK(!boot_handoff_decode(0x52480001u, 0).from_boot_loader);
    CHECK(!boot_handoff_decode(0x52480002u, 0).from_boot_loader);
    CHECK(!boot_handoff_decode(0x52480003u, 0).from_boot_loader);
    CHECK(!boot_handoff_decode(0x52480400u, 0).from_boot_loader);
    CHECK(!boot_handoff_decode(0x52480503u, 0).from_boot_loader);
    CHECK(!boot_handoff_decode(0x52480010u, 0).from_boot_loader);
}

static void the_running_image_matches_the_handoff_crc(void)
{
    uint8_t header[SECTOR];
    make_header(header, "d837bed");
    BootHandoff handoff = boot_handoff_decode(0x52480000u, BODY_CRC);
    CHECK(boot_image_is_running(header, handoff));
    CHECK(!boot_image_is_running(header, boot_handoff_decode(0x52480000u, BODY_CRC + 1)));
    CHECK(!boot_image_is_running(header, boot_handoff_decode(0, BODY_CRC)));
}

static void a_damaged_or_foreign_header_is_refused(void)
{
    uint8_t header[SECTOR];
    BootHandoff handoff = boot_handoff_decode(0x52480000u, BODY_CRC);
    make_header(header, "x");
    header[100] ^= 1;
    CHECK(!boot_image_is_running(header, handoff));
    make_header(header, "x");
    header[6] = 2;
    seal(header);
    CHECK(!boot_image_is_running(header, handoff));
    make_header(header, "x");
    memset(header + 12, 'a', 16);
    seal(header);
    CHECK(!boot_image_header_valid(header));
}

static void the_tag_is_read_up_to_the_first_unprintable_byte(void)
{
    uint8_t header[SECTOR];
    char tag[BOOT_IMAGE_TAG_BYTES];
    make_header(header, "d837bed+");
    boot_image_tag(header, tag);
    CHECK(strcmp(tag, "d837bed+") == 0);
    header[14] = 0x07;
    boot_image_tag(header, tag);
    CHECK(strcmp(tag, "d8") == 0);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_slot_a_handoff_is_decoded),
        TEST_CASE(a_fallback_to_slot_b_carries_slot_a_fault),
        TEST_CASE(anything_else_is_not_a_handoff),
        TEST_CASE(the_running_image_matches_the_handoff_crc),
        TEST_CASE(a_damaged_or_foreign_header_is_refused),
        TEST_CASE(the_tag_is_read_up_to_the_first_unprintable_byte),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
