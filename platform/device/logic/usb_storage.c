#include "device/usb_storage.h"

void usb_storage_init(UsbStorage *storage, UsbStorageDrive drive)
{
    *storage = (UsbStorage){.drive = drive};
}

void usb_storage_count_command(UsbStorage *storage)
{
    storage->stats.commands++;
}

bool usb_storage_ready(const UsbStorage *storage)
{
    return storage->drive.sector_count > 0 && !storage->ejected;
}

uint32_t usb_storage_sector_count(const UsbStorage *storage)
{
    return usb_storage_ready(storage) ? storage->drive.sector_count : 0;
}

static uint32_t whole_sectors(uint32_t offset, uint32_t size)
{
    if (offset != 0 || size == 0 || size % USB_STORAGE_SECTOR_SIZE != 0) {
        return 0;
    }
    return size / USB_STORAGE_SECTOR_SIZE;
}

static bool in_range(const UsbStorageDrive *drive, uint32_t lba, uint32_t count)
{
    return count > 0 && lba < drive->sector_count && count <= drive->sector_count - lba;
}

int32_t usb_storage_read(UsbStorage *storage, uint32_t lba, uint32_t offset, void *buffer,
                         uint32_t size)
{
    const UsbStorageDrive *drive = &storage->drive;
    uint32_t count = whole_sectors(offset, size);
    if (!usb_storage_ready(storage)) {
        return -1;
    }
    if (!in_range(drive, lba, count) || !drive->read(drive->context, lba, count, buffer)) {
        storage->stats.read_failures++;
        return -1;
    }
    storage->stats.sectors_read += count;
    return (int32_t)size;
}

int32_t usb_storage_write(UsbStorage *storage, uint32_t lba, uint32_t offset, const void *buffer,
                          uint32_t size)
{
    const UsbStorageDrive *drive = &storage->drive;
    uint32_t count = whole_sectors(offset, size);
    if (!usb_storage_ready(storage)) {
        storage->stats.writes_after_eject += storage->ejected;
        return -1;
    }
    if (!in_range(drive, lba, count) || !drive->write(drive->context, lba, count, buffer)) {
        storage->stats.write_failures++;
        return -1;
    }
    storage->stats.sectors_written += count;
    return (int32_t)size;
}

void usb_storage_start_stop(UsbStorage *storage, bool start, bool load_eject)
{
    storage->ejected = storage->ejected || (load_eject && !start);
}

UsbStorageStats usb_storage_stats(const UsbStorage *storage)
{
    return storage->stats;
}
