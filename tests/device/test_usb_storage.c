#include <string.h>

#include "check.h"
#include "device/usb_storage.h"

enum {
    DISK_SECTORS = 64,
    SECTOR = USB_STORAGE_SECTOR_SIZE
};

typedef struct FakeDisk {
    uint8_t bytes[DISK_SECTORS * SECTOR];
    bool fail;
    uint32_t reads;
    uint32_t writes;
} FakeDisk;

static bool disk_read(void *context, uint32_t lba, uint32_t count, void *buffer)
{
    FakeDisk *disk = context;
    disk->reads++;
    if (disk->fail) {
        return false;
    }
    memcpy(buffer, disk->bytes + lba * SECTOR, count * SECTOR);
    return true;
}

static bool disk_write(void *context, uint32_t lba, uint32_t count, const void *buffer)
{
    FakeDisk *disk = context;
    disk->writes++;
    if (disk->fail) {
        return false;
    }
    memcpy(disk->bytes + lba * SECTOR, buffer, count * SECTOR);
    return true;
}

static FakeDisk card;
static uint8_t buffer[4 * SECTOR];

static UsbStorage make(uint32_t sectors)
{
    memset(&card, 0, sizeof card);
    UsbStorage storage;
    usb_storage_init(&storage, (UsbStorageDrive){disk_read, disk_write, &card, sectors});
    return storage;
}

static void reads_and_writes_reach_the_disk_and_are_counted(void)
{
    UsbStorage storage = make(DISK_SECTORS);
    CHECK_EQUAL(DISK_SECTORS, usb_storage_sector_count(&storage));
    memset(buffer, 0x5A, sizeof buffer);
    CHECK(usb_storage_write(&storage, 8, 0, buffer, 2 * SECTOR) == 2 * SECTOR);
    CHECK(card.bytes[8 * SECTOR] == 0x5A);
    memset(buffer, 0, sizeof buffer);
    CHECK(usb_storage_read(&storage, 8, 0, buffer, 2 * SECTOR) == 2 * SECTOR);
    CHECK(buffer[SECTOR + 7] == 0x5A);
    CHECK_EQUAL(2, usb_storage_stats(&storage).sectors_written);
    CHECK_EQUAL(2, usb_storage_stats(&storage).sectors_read);
}

static void partial_sectors_and_out_of_range_requests_fail(void)
{
    UsbStorage storage = make(DISK_SECTORS);
    CHECK(usb_storage_read(&storage, 0, 0, buffer, SECTOR - 1) == -1);
    CHECK(usb_storage_read(&storage, 0, 16, buffer, SECTOR) == -1);
    CHECK(usb_storage_read(&storage, DISK_SECTORS - 1, 0, buffer, 2 * SECTOR) == -1);
    CHECK(usb_storage_write(&storage, DISK_SECTORS, 0, buffer, SECTOR) == -1);
    CHECK(card.reads == 0 && card.writes == 0);
    CHECK_EQUAL(3, usb_storage_stats(&storage).read_failures);
    CHECK_EQUAL(1, usb_storage_stats(&storage).write_failures);
}

static void disk_errors_are_counted(void)
{
    UsbStorage storage = make(DISK_SECTORS);
    card.fail = true;
    CHECK(usb_storage_read(&storage, 0, 0, buffer, SECTOR) == -1);
    CHECK(usb_storage_write(&storage, 0, 0, buffer, SECTOR) == -1);
    CHECK_EQUAL(1, usb_storage_stats(&storage).read_failures);
    CHECK_EQUAL(1, usb_storage_stats(&storage).write_failures);
}

static void a_card_that_does_not_answer_is_never_ready_and_never_touched(void)
{
    UsbStorage storage = make(0);
    CHECK(!usb_storage_ready(&storage));
    CHECK_EQUAL(0, usb_storage_sector_count(&storage));
    CHECK(usb_storage_read(&storage, 0, 0, buffer, SECTOR) == -1);
    CHECK_EQUAL(0, card.reads);
    CHECK_EQUAL(0, usb_storage_stats(&storage).read_failures);
}

static void only_a_stop_with_eject_ejects(void)
{
    UsbStorage storage = make(DISK_SECTORS);
    usb_storage_start_stop(&storage, false, false);
    usb_storage_start_stop(&storage, true, true);
    CHECK(usb_storage_ready(&storage));
    usb_storage_start_stop(&storage, false, true);
    CHECK(storage.ejected);
    CHECK(!usb_storage_ready(&storage));
    CHECK_EQUAL(0, usb_storage_sector_count(&storage));
}

static void writes_after_an_eject_are_refused_and_counted(void)
{
    UsbStorage storage = make(DISK_SECTORS);
    usb_storage_start_stop(&storage, false, true);
    CHECK(usb_storage_write(&storage, 0, 0, buffer, SECTOR) == -1);
    CHECK_EQUAL(0, card.writes);
    CHECK_EQUAL(1, usb_storage_stats(&storage).writes_after_eject);
    CHECK_EQUAL(0, usb_storage_stats(&storage).write_failures);
}

static void commands_are_counted(void)
{
    UsbStorage storage = make(DISK_SECTORS);
    usb_storage_count_command(&storage);
    usb_storage_count_command(&storage);
    CHECK_EQUAL(2, usb_storage_stats(&storage).commands);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(reads_and_writes_reach_the_disk_and_are_counted),
        TEST_CASE(partial_sectors_and_out_of_range_requests_fail),
        TEST_CASE(disk_errors_are_counted),
        TEST_CASE(a_card_that_does_not_answer_is_never_ready_and_never_touched),
        TEST_CASE(only_a_stop_with_eject_ejects),
        TEST_CASE(writes_after_an_eject_are_refused_and_counted),
        TEST_CASE(commands_are_counted),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
