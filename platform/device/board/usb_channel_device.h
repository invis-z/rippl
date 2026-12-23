#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "device/usb_channel.h"

enum {
    USB_CHANNEL_SUBCLASS = 0x52,
    USB_CHANNEL_INTERFACE_LENGTH = 9
};

#define USB_CHANNEL_INTERFACE(number, endpoints)                                                   \
    9, TUSB_DESC_INTERFACE, number, 0, endpoints, TUSB_CLASS_VENDOR_SPECIFIC,                      \
        USB_CHANNEL_SUBCLASS, USB_CHANNEL_VERSION, 0

void usb_channel_device_start(UsbChannelMode mode, uint8_t interface);
void usb_channel_device_start_with_files(uint32_t blocks);
void usb_channel_device_move(void);
bool usb_channel_device_moving(void);
UsbChannelAsk usb_channel_device_ask(void);
