#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "device/usb_storage.h"

void usb_storage_device_start(UsbStorage *storage, const char *serial, bool high_speed);
void usb_storage_device_task(void);
bool usb_storage_device_host_seen(void);
bool usb_storage_device_mounted(void);
bool usb_storage_device_suspended(void);
bool usb_storage_device_high_speed(void);
uint32_t usb_storage_device_host_resets(void);
void usb_storage_device_use_full_speed(void);
void usb_storage_device_stop(void);
