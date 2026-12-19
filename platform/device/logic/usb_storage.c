#include "device/usb_storage.h"

#include <stddef.h>

void usb_storage_init(UsbStorage *storage, const UsbStorageLun *luns, uint8_t count)
{
    *storage =
        (UsbStorage){.lun_count = count < USB_STORAGE_MAX_LUNS ? count : USB_STORAGE_MAX_LUNS};
    for (uint8_t index = 0; index < storage->lun_count; index++) {
        storage->luns[index] = luns[index];
        if (luns[index].present) {
            storage->present_at_start = (uint8_t)(storage->present_at_start | (1u << index));
        }
    }
}

uint8_t usb_storage_lun_count(const UsbStorage *storage)
{
    return storage->lun_count;
}

static const UsbStorageLun *lun_at(const UsbStorage *storage, uint8_t lun)
{
    return lun < storage->lun_count ? &storage->luns[lun] : NULL;
}

static bool ejected(const UsbStorage *storage, uint8_t lun)
{
    return (storage->ejected & (1u << lun)) != 0;
}

const char *usb_storage_product(const UsbStorage *storage, uint8_t lun)
{
    const UsbStorageLun *entry = lun_at(storage, lun);
    return entry != NULL ? entry->product : "";
}

void usb_storage_count_command(UsbStorage *storage)
{
    storage->stats.commands++;
}

bool usb_storage_ready(const UsbStorage *storage, uint8_t lun)
{
    const UsbStorageLun *entry = lun_at(storage, lun);
    return entry != NULL && entry->present && !ejected(storage, lun);
}

uint32_t usb_storage_sector_count(const UsbStorage *storage, uint8_t lun)
{
    return usb_storage_ready(storage, lun) ? storage->luns[lun].sector_count : 0;
}

static uint32_t whole_sectors(uint32_t offset, uint32_t size)
{
    if (offset != 0 || size == 0 || size % USB_STORAGE_SECTOR_SIZE != 0) {
        return 0;
    }
    return size / USB_STORAGE_SECTOR_SIZE;
}

static bool in_range(const UsbStorageLun *entry, uint32_t lba, uint32_t count)
{
    return lba < entry->sector_count && count <= entry->sector_count - lba;
}

static void count_failure(UsbStorage *storage, uint8_t lun, bool writing)
{
    if (writing) {
        storage->stats.write_failures++;
    } else {
        storage->stats.read_failures++;
    }
    if (lun < USB_STORAGE_MAX_LUNS) {
        storage->stats.lun_failures[lun]++;
    }
}

int32_t usb_storage_read(UsbStorage *storage, uint8_t lun, uint32_t lba, uint32_t offset,
                         void *buffer, uint32_t size)
{
    uint32_t count = whole_sectors(offset, size);
    if (!usb_storage_ready(storage, lun)) {
        return -1;
    }
    const UsbStorageLun *entry = &storage->luns[lun];
    if (count == 0 || !in_range(entry, lba, count) ||
        !entry->read(entry->context, lba, count, buffer)) {
        count_failure(storage, lun, false);
        return -1;
    }
    storage->stats.sectors_read += count;
    return (int32_t)size;
}

int32_t usb_storage_write(UsbStorage *storage, uint8_t lun, uint32_t lba, uint32_t offset,
                          const void *buffer, uint32_t size)
{
    uint32_t count = whole_sectors(offset, size);
    if (!usb_storage_ready(storage, lun)) {
        if (lun < storage->lun_count && ejected(storage, lun)) {
            storage->stats.writes_after_eject++;
        }
        return -1;
    }
    const UsbStorageLun *entry = &storage->luns[lun];
    if (count == 0 || !in_range(entry, lba, count) ||
        !entry->write(entry->context, lba, count, buffer)) {
        count_failure(storage, lun, true);
        return -1;
    }
    storage->stats.sectors_written += count;
    storage->stats.lun_sectors_written[lun] += count;
    return (int32_t)size;
}

void usb_storage_start_stop(UsbStorage *storage, uint8_t lun, bool start, bool load_eject)
{
    if (lun < storage->lun_count && load_eject && !start) {
        storage->ejected = (uint8_t)(storage->ejected | (1u << lun));
    }
}

bool usb_storage_finished(const UsbStorage *storage)
{
    return storage->present_at_start != 0 &&
           (storage->ejected & storage->present_at_start) == storage->present_at_start;
}

uint8_t usb_storage_left_mounted(const UsbStorage *storage)
{
    return (uint8_t)(storage->present_at_start & ~storage->ejected);
}

UsbStorageStats usb_storage_stats(const UsbStorage *storage)
{
    return storage->stats;
}
