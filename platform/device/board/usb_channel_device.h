#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "device/usb_channel.h"

enum {
    USB_CHANNEL_SUBCLASS = 0x52,
    USB_CHANNEL_INTERFACE_LENGTH = 9
};

#define USB_CHANNEL_INTERFACE(number)                                                              \
    9, TUSB_DESC_INTERFACE, number, 0, 0, TUSB_CLASS_VENDOR_SPECIFIC, USB_CHANNEL_SUBCLASS,        \
        USB_CHANNEL_VERSION, 0

void usb_channel_device_start(UsbChannelMode mode, uint8_t interface, bool only_interface);
UsbChannelAsk usb_channel_device_ask(void);
