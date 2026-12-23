#include "hal/clock.h"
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
    ENDPOINT_OUT = 0x01,
    ENDPOINT_IN = 0x81,
    ENDPOINT_COUNT = 2,
    ENDPOINT_LENGTH = 7,
    FULL_SPEED_PACKET = 64,
    HIGH_SPEED_PACKET = 512,
    MOVE_MS = 5,
    CONFIGURATION_LENGTH =
        TUD_CONFIG_DESC_LEN + USB_CHANNEL_INTERFACE_LENGTH + ENDPOINT_COUNT * ENDPOINT_LENGTH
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

#define BULK_ENDPOINT(address, packet)                                                             \
    ENDPOINT_LENGTH, TUSB_DESC_ENDPOINT, address, TUSB_XFER_BULK, U16_TO_U8S_LE(packet), 0

#define CONFIGURATION(packet)                                                                      \
    {TUD_CONFIG_DESCRIPTOR(1, INTERFACE_COUNT, 0, CONFIGURATION_LENGTH, 0, MAX_POWER_MA),          \
     USB_CHANNEL_INTERFACE(INTERFACE_CHANNEL, ENDPOINT_COUNT),                                     \
     BULK_ENDPOINT(ENDPOINT_OUT, packet), BULK_ENDPOINT(ENDPOINT_IN, packet)}

static const uint8_t FULL_SPEED[] = CONFIGURATION(FULL_SPEED_PACKET);
static const uint8_t HIGH_SPEED[] = CONFIGURATION(HIGH_SPEED_PACKET);

_Static_assert(sizeof FULL_SPEED == CONFIGURATION_LENGTH, "the length matches its parts");

static const UsbDescriptors AT_HIGH_SPEED = {(const uint8_t *)&DEVICE, (const uint8_t *)&QUALIFIER,
                                             HIGH_SPEED, FULL_SPEED};
static const UsbDescriptors AT_FULL_SPEED = {(const uint8_t *)&DEVICE, (const uint8_t *)&QUALIFIER,
                                             FULL_SPEED, HIGH_SPEED};

static const UsbDescriptors *choose(void)
{
    return usb_stack_high_speed() ? &AT_HIGH_SPEED : &AT_FULL_SPEED;
}

static void start(const UsbShared *shared)
{
    usb_power_up();
    usb_channel_device_start_with_files(shared->internal.layout.volume_sectors);
    usb_stack_start(choose, shared->internal.serial, !shared->high_speed_failed);
}

static UsbChannelAsk service(void)
{
    uint32_t started = hal_clock_milliseconds();
    do {
        tud_task();
        usb_channel_device_move();
    } while (usb_channel_device_moving() && hal_clock_milliseconds() - started < MOVE_MS);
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
