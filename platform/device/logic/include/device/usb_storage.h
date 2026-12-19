#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    USB_STORAGE_MAX_LUNS = 2,
    USB_STORAGE_SECTOR_SIZE = 512,
    USB_STORAGE_PRODUCT_LENGTH = 16
};

typedef struct UsbStorageLun {
    bool (*read)(void *context, uint32_t lba, uint32_t count, void *buffer);
    bool (*write)(void *context, uint32_t lba, uint32_t count, const void *buffer);
    void *context;
    uint32_t sector_count;
    bool present;
    char product[USB_STORAGE_PRODUCT_LENGTH + 1];
} UsbStorageLun;

typedef struct UsbStorageStats {
    uint32_t commands;
    uint32_t sectors_read;
    uint32_t sectors_written;
    uint32_t lun_sectors_written[USB_STORAGE_MAX_LUNS];
    uint32_t read_failures;
    uint32_t write_failures;
    uint32_t lun_failures[USB_STORAGE_MAX_LUNS];
    uint32_t writes_after_eject;
} UsbStorageStats;

typedef struct UsbStorage {
    UsbStorageLun luns[USB_STORAGE_MAX_LUNS];
    uint8_t lun_count;
    uint8_t present_at_start;
    uint8_t ejected;
    UsbStorageStats stats;
} UsbStorage;

void usb_storage_init(UsbStorage *storage, const UsbStorageLun *luns, uint8_t count);
uint8_t usb_storage_lun_count(const UsbStorage *storage);
const char *usb_storage_product(const UsbStorage *storage, uint8_t lun);
void usb_storage_count_command(UsbStorage *storage);
bool usb_storage_ready(const UsbStorage *storage, uint8_t lun);
uint32_t usb_storage_sector_count(const UsbStorage *storage, uint8_t lun);
int32_t usb_storage_read(UsbStorage *storage, uint8_t lun, uint32_t lba, uint32_t offset,
                         void *buffer, uint32_t size);
int32_t usb_storage_write(UsbStorage *storage, uint8_t lun, uint32_t lba, uint32_t offset,
                          const void *buffer, uint32_t size);
void usb_storage_start_stop(UsbStorage *storage, uint8_t lun, bool start, bool load_eject);
bool usb_storage_finished(const UsbStorage *storage);
uint8_t usb_storage_left_mounted(const UsbStorage *storage);
UsbStorageStats usb_storage_stats(const UsbStorage *storage);
