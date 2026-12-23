#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    USB_STORAGE_SECTOR_SIZE = 512
};

typedef struct UsbStorageDrive {
    bool (*read)(void *context, uint32_t lba, uint32_t count, void *buffer);
    bool (*write)(void *context, uint32_t lba, uint32_t count, const void *buffer);
    void *context;
    uint32_t sector_count;
} UsbStorageDrive;

typedef struct UsbStorageStats {
    uint32_t commands;
    uint32_t sectors_read;
    uint32_t sectors_written;
    uint32_t read_failures;
    uint32_t write_failures;
    uint32_t writes_after_eject;
} UsbStorageStats;

typedef struct UsbStorage {
    UsbStorageDrive drive;
    bool ejected;
    UsbStorageStats stats;
} UsbStorage;

void usb_storage_init(UsbStorage *storage, UsbStorageDrive drive);
void usb_storage_count_command(UsbStorage *storage);
bool usb_storage_ready(const UsbStorage *storage);
uint32_t usb_storage_sector_count(const UsbStorage *storage);
int32_t usb_storage_read(UsbStorage *storage, uint32_t lba, uint32_t offset, void *buffer,
                         uint32_t size);
int32_t usb_storage_write(UsbStorage *storage, uint32_t lba, uint32_t offset, const void *buffer,
                          uint32_t size);
void usb_storage_start_stop(UsbStorage *storage, bool start, bool load_eject);
UsbStorageStats usb_storage_stats(const UsbStorage *storage);
