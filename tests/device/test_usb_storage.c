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

static FakeDisk internal;
static FakeDisk card;
static uint8_t buffer[4 * SECTOR];

static UsbStorage make(bool card_present)
{
    memset(&internal, 0, sizeof internal);
    memset(&card, 0, sizeof card);
    UsbStorageLun luns[2] = {
        {disk_read, disk_write, &internal, DISK_SECTORS, true, "Internal storage"},
        {disk_read, disk_write, &card, DISK_SECTORS, card_present, "SD card"},
    };
    UsbStorage storage;
    usb_storage_init(&storage, luns, 2);
    return storage;
}

static void both_disks_are_listed_with_their_names(void)
{
    UsbStorage storage = make(true);
    CHECK(usb_storage_lun_count(&storage) == 2);
    CHECK(strcmp(usb_storage_product(&storage, 0), "Internal storage") == 0);
    CHECK(strcmp(usb_storage_product(&storage, 1), "SD card") == 0);
    CHECK(strcmp(usb_storage_product(&storage, 2), "") == 0);
    CHECK(usb_storage_sector_count(&storage, 0) == DISK_SECTORS);
}

static void reads_and_writes_reach_the_disk_and_are_counted(void)
{
    UsbStorage storage = make(true);
    memset(buffer, 0x5A, sizeof buffer);
    CHECK(usb_storage_write(&storage, 1, 8, 0, buffer, 2 * SECTOR) == 2 * SECTOR);
    CHECK(card.bytes[8 * SECTOR] == 0x5A);
    CHECK(internal.writes == 0);
    memset(buffer, 0, sizeof buffer);
    CHECK(usb_storage_read(&storage, 1, 8, 0, buffer, 2 * SECTOR) == 2 * SECTOR);
    CHECK(buffer[SECTOR + 7] == 0x5A);
    UsbStorageStats stats = usb_storage_stats(&storage);
    CHECK(stats.sectors_written == 2);
    CHECK(stats.lun_sectors_written[1] == 2);
    CHECK(stats.lun_sectors_written[0] == 0);
    CHECK(stats.sectors_read == 2);
}

static void partial_sectors_and_out_of_range_requests_fail(void)
{
    UsbStorage storage = make(true);
    CHECK(usb_storage_read(&storage, 0, 0, 0, buffer, SECTOR - 1) == -1);
    CHECK(usb_storage_read(&storage, 0, 0, 16, buffer, SECTOR) == -1);
    CHECK(usb_storage_read(&storage, 0, DISK_SECTORS - 1, 0, buffer, 2 * SECTOR) == -1);
    CHECK(usb_storage_write(&storage, 0, DISK_SECTORS, 0, buffer, SECTOR) == -1);
    CHECK(internal.reads == 0 && internal.writes == 0);
    CHECK(usb_storage_stats(&storage).read_failures == 3);
    CHECK(usb_storage_stats(&storage).write_failures == 1);
}

static void disk_errors_are_counted_per_disk(void)
{
    UsbStorage storage = make(true);
    card.fail = true;
    CHECK(usb_storage_read(&storage, 1, 0, 0, buffer, SECTOR) == -1);
    CHECK(usb_storage_write(&storage, 1, 0, 0, buffer, SECTOR) == -1);
    UsbStorageStats stats = usb_storage_stats(&storage);
    CHECK(stats.lun_failures[1] == 2);
    CHECK(stats.lun_failures[0] == 0);
}

static void a_missing_card_is_never_ready_and_never_touched(void)
{
    UsbStorage storage = make(false);
    CHECK(usb_storage_ready(&storage, 0));
    CHECK(!usb_storage_ready(&storage, 1));
    CHECK(usb_storage_sector_count(&storage, 1) == 0);
    CHECK(usb_storage_read(&storage, 1, 0, 0, buffer, SECTOR) == -1);
    CHECK(card.reads == 0);
    CHECK(usb_storage_stats(&storage).read_failures == 0);
}

static void ejecting_every_present_disk_finishes_the_session(void)
{
    UsbStorage storage = make(true);
    CHECK(!usb_storage_finished(&storage));
    CHECK(usb_storage_left_mounted(&storage) == 3);
    usb_storage_start_stop(&storage, 0, false, true);
    CHECK(!usb_storage_ready(&storage, 0));
    CHECK(!usb_storage_finished(&storage));
    CHECK(usb_storage_left_mounted(&storage) == 2);
    usb_storage_start_stop(&storage, 1, false, true);
    CHECK(usb_storage_finished(&storage));
    CHECK(usb_storage_left_mounted(&storage) == 0);
}

static void without_a_card_ejecting_internal_storage_is_enough(void)
{
    UsbStorage storage = make(false);
    usb_storage_start_stop(&storage, 0, false, true);
    CHECK(usb_storage_finished(&storage));
}

static void stop_without_eject_or_a_start_does_not_eject(void)
{
    UsbStorage storage = make(true);
    usb_storage_start_stop(&storage, 0, false, false);
    usb_storage_start_stop(&storage, 0, true, true);
    usb_storage_start_stop(&storage, 5, false, true);
    CHECK(usb_storage_ready(&storage, 0));
    CHECK(usb_storage_left_mounted(&storage) == 3);
}

static void writes_after_an_eject_are_refused_and_counted(void)
{
    UsbStorage storage = make(true);
    usb_storage_start_stop(&storage, 1, false, true);
    CHECK(usb_storage_write(&storage, 1, 0, 0, buffer, SECTOR) == -1);
    CHECK(card.writes == 0);
    UsbStorageStats stats = usb_storage_stats(&storage);
    CHECK(stats.writes_after_eject == 1);
    CHECK(stats.write_failures == 0);
}

static void commands_are_counted(void)
{
    UsbStorage storage = make(true);
    usb_storage_count_command(&storage);
    usb_storage_count_command(&storage);
    CHECK(usb_storage_stats(&storage).commands == 2);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(both_disks_are_listed_with_their_names),
        TEST_CASE(reads_and_writes_reach_the_disk_and_are_counted),
        TEST_CASE(partial_sectors_and_out_of_range_requests_fail),
        TEST_CASE(disk_errors_are_counted_per_disk),
        TEST_CASE(a_missing_card_is_never_ready_and_never_touched),
        TEST_CASE(ejecting_every_present_disk_finishes_the_session),
        TEST_CASE(without_a_card_ejecting_internal_storage_is_enough),
        TEST_CASE(stop_without_eject_or_a_start_does_not_eject),
        TEST_CASE(writes_after_an_eject_are_refused_and_counted),
        TEST_CASE(commands_are_counted),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
