#pragma once

#include <stdbool.h>
#include <stdint.h>

enum {
    USB_CHANNEL_VERSION = 1,
    USB_CHANNEL_MAGIC = 0x43505052,
    USB_CHANNEL_TEXT_BYTES = 32,
    USB_CHANNEL_LONG_TEXT_BYTES = 128,
    USB_CHANNEL_BLOCK_BYTES = 512,
    USB_CHANNEL_BLOCKS_AT_ONCE = 4
};

typedef enum UsbChannelCommand {
    USB_CHANNEL_HELLO = 1,
    USB_CHANNEL_CLOCK = 2,
    USB_CHANNEL_RESCAN = 3,
    USB_CHANNEL_MODE = 4,
    USB_CHANNEL_SETTING = 5,
    USB_CHANNEL_UPDATE = 6,
    USB_CHANNEL_READ = 7,
    USB_CHANNEL_WRITE = 8,
    USB_CHANNEL_TRIM = 9,
    USB_CHANNEL_RELOAD = 10,
    USB_CHANNEL_TEXT = 11,
    USB_CHANNEL_PLAY = 12,
    USB_CHANNEL_EQUALIZER = 13,
    USB_CHANNEL_AUDIO = 14
} UsbChannelCommand;

typedef enum UsbChannelStatus {
    USB_CHANNEL_OK = 0,
    USB_CHANNEL_UNKNOWN = 1,
    USB_CHANNEL_REFUSED = 2,
    USB_CHANNEL_BUSY = 3,
    USB_CHANNEL_FAILED = 4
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

typedef struct UsbChannelFiles {
    uint32_t blocks;
    bool (*read)(void *context, uint32_t block, uint32_t count, void *buffer);
    bool (*write)(void *context, uint32_t block, uint32_t count, const void *buffer);
    bool (*trim)(uint32_t block, uint32_t count);
    void (*reload)(void);
} UsbChannelFiles;

typedef struct UsbChannelLoadTest {
    bool (*play)(const char *path);
    bool (*equalize)(uint32_t trial, const char *name);
    void (*read)(char *reading);
} UsbChannelLoadTest;

typedef struct UsbChannelHost {
    const char *version;
    UsbChannelMode mode;
    bool app_free;
    bool (*card_ready)(void);
    bool (*set_clock)(uint32_t unix_time, int32_t offset_minutes, bool save);
    bool (*change)(uint32_t setting, uint32_t value, const char *text);
    UsbChannelFiles files;
    UsbChannelLoadTest load_test;
} UsbChannelHost;

typedef struct UsbChannel {
    UsbChannelHost host;
    UsbChannelMessage reply;
    UsbChannelAsk ask;
    bool reply_sent;
    uint32_t block;
    uint32_t reading;
    uint32_t writing;
    char text[USB_CHANNEL_LONG_TEXT_BYTES + 1];
} UsbChannel;

void usb_channel_start(UsbChannel *channel, UsbChannelHost host);
void usb_channel_handle(UsbChannel *channel, const UsbChannelMessage *request);
void usb_channel_reply_sent(UsbChannel *channel);
UsbChannelAsk usb_channel_take_ask(UsbChannel *channel);
bool usb_channel_moving(const UsbChannel *channel);
bool usb_channel_read(UsbChannel *channel, void *block);
void usb_channel_write(UsbChannel *channel, const void *blocks, uint32_t bytes);
