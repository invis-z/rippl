#include "overlay.h"
#include "tusb.h"
#include "usb_channel_device.h"
#include "usb_session.h"
#include "usb_stack.h"

enum {
    USB_VENDOR = 0x1209,
    USB_PRODUCT = 0x0004,
    USB_RELEASE = 0x0100,
    USB_VERSION = 0x0210,
    INTERFACE_CHANNEL = 0,
    INTERFACE_COUNT = 1,
    MAX_POWER_MA = 100,
    CONFIGURATION_LENGTH = TUD_CONFIG_DESC_LEN + USB_CHANNEL_INTERFACE_LENGTH
};

static const tusb_desc_device_t DEVICE = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = USB_VERSION,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = USB_VENDOR,
    .idProduct = USB_PRODUCT,
    .bcdDevice = USB_RELEASE,
    .iManufacturer = 1,
    .iProduct = 2,
    .iSerialNumber = 3,
    .bNumConfigurations = 1,
};

static const tusb_desc_device_qualifier_t QUALIFIER = {
    .bLength = sizeof(tusb_desc_device_qualifier_t),
    .bDescriptorType = TUSB_DESC_DEVICE_QUALIFIER,
    .bcdUSB = USB_VERSION,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .bNumConfigurations = 1,
};

static const uint8_t CONFIGURATION[] = {
    TUD_CONFIG_DESCRIPTOR(1, INTERFACE_COUNT, 0, CONFIGURATION_LENGTH, 0, MAX_POWER_MA),
    USB_CHANNEL_INTERFACE(INTERFACE_CHANNEL),
};

static const UsbDescriptors DESCRIPTORS = {(const uint8_t *)&DEVICE, (const uint8_t *)&QUALIFIER,
                                           CONFIGURATION, CONFIGURATION};

static const UsbDescriptors *choose(void)
{
    return &DESCRIPTORS;
}

static void start(const UsbShared *shared)
{
    usb_power_up();
    usb_channel_device_start(USB_CHANNEL_MODE_CONNECTED, INTERFACE_CHANNEL, true);
    usb_stack_start(choose, shared->internal.serial, !shared->high_speed_failed);
}

static UsbChannelAsk service(void)
{
    tud_task();
    return usb_channel_device_ask();
}

static bool host_seen(void)
{
    return tud_connected();
}

static void stop(void)
{
    usb_stack_stop();
    usb_power_down();
}

const ChannelOverlayEntry CHANNEL_OVERLAY_ENTRY = {CHANNEL_OVERLAY_MAGIC, start, service, host_seen,
                                                   stop};
