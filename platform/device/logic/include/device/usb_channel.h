#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    USB_CHANNEL_VERSION = 1,
    USB_CHANNEL_MAGIC = 0x43505052,
    USB_CHANNEL_TEXT_BYTES = 32
};

typedef enum UsbChannelCommand {
    USB_CHANNEL_HELLO = 1,
    USB_CHANNEL_CLOCK = 2,
    USB_CHANNEL_RESCAN = 3,
    USB_CHANNEL_MODE = 4,
    USB_CHANNEL_SETTING = 5,
    USB_CHANNEL_UPDATE = 6
} UsbChannelCommand;

typedef enum UsbChannelStatus {
    USB_CHANNEL_OK = 0,
    USB_CHANNEL_UNKNOWN = 1,
    USB_CHANNEL_REFUSED = 2,
    USB_CHANNEL_BUSY = 3
} UsbChannelStatus;

typedef enum UsbChannelMode {
    USB_CHANNEL_MODE_CONNECTED = 0,
    USB_CHANNEL_MODE_STORAGE = 1,
    USB_CHANNEL_MODE_DAC = 2,
    USB_CHANNEL_MODE_COUNT = 3
} UsbChannelMode;

typedef enum UsbChannelAsk {
    USB_CHANNEL_ASK_NOTHING,
    USB_CHANNEL_ASK_RESCAN,
    USB_CHANNEL_ASK_CONNECTED,
    USB_CHANNEL_ASK_STORAGE,
    USB_CHANNEL_ASK_DAC,
    USB_CHANNEL_ASK_UPDATE
} UsbChannelAsk;

typedef struct UsbChannelMessage {
    uint32_t magic;
    uint16_t id;
    uint16_t code;
    uint32_t a;
    uint32_t b;
    char text[USB_CHANNEL_TEXT_BYTES];
} UsbChannelMessage;

_Static_assert(sizeof(UsbChannelMessage) == 48, "a message is 48 bytes on both sides");

typedef struct UsbChannelHost {
    const char *version;
    UsbChannelMode mode;
    bool app_free;
    bool (*card_ready)(void);
    bool (*set_clock)(uint32_t unix_time, int32_t offset_minutes, bool save);
    bool (*change)(uint32_t setting, uint32_t value, const char *text);
} UsbChannelHost;

typedef struct UsbChannel {
    UsbChannelHost host;
    UsbChannelMessage reply;
    UsbChannelAsk ask;
    bool reply_sent;
} UsbChannel;

void usb_channel_start(UsbChannel *channel, UsbChannelHost host);
void usb_channel_handle(UsbChannel *channel, const UsbChannelMessage *request);
void usb_channel_reply_sent(UsbChannel *channel);
UsbChannelAsk usb_channel_take_ask(UsbChannel *channel);
