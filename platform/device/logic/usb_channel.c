#include "device/usb_channel.h"

#include <stddef.h>
#include <string.h>

enum {
    MODE_SHIFT = 16
};

void usb_channel_start(UsbChannel *channel, UsbChannelHost host)
{
    *channel = (UsbChannel){.host = host};
}

static UsbChannelStatus set_clock(const UsbChannel *channel, const UsbChannelMessage *request)
{
    const UsbChannelHost *host = &channel->host;
    return host->set_clock(request->a, (int32_t)request->b, host->app_free) ? USB_CHANNEL_OK
                                                                            : USB_CHANNEL_REFUSED;
}

static UsbChannelStatus change(const UsbChannel *channel, const UsbChannelMessage *request)
{
    char text[USB_CHANNEL_TEXT_BYTES] = {0};
    memcpy(text, request->text, sizeof text - 1);
    if (!channel->host.app_free) {
        return USB_CHANNEL_BUSY;
    }
    return channel->host.change(request->a, request->b, text) ? USB_CHANNEL_OK
                                                              : USB_CHANNEL_REFUSED;
}

static UsbChannelStatus rescan(UsbChannel *channel)
{
    if (!channel->host.app_free) {
        return USB_CHANNEL_BUSY;
    }
    channel->ask = USB_CHANNEL_ASK_RESCAN;
    return USB_CHANNEL_OK;
}

static bool holds_the_card(const UsbChannel *channel)
{
    return channel->host.mode == USB_CHANNEL_MODE_STORAGE;
}

static UsbChannelStatus restart_to_update(UsbChannel *channel)
{
    if (holds_the_card(channel)) {
        return USB_CHANNEL_BUSY;
    }
    channel->ask = USB_CHANNEL_ASK_UPDATE;
    return USB_CHANNEL_OK;
}

static UsbChannelStatus switch_mode(UsbChannel *channel, uint32_t mode)
{
    static const UsbChannelAsk ASKS[USB_CHANNEL_MODE_COUNT] = {
        USB_CHANNEL_ASK_CONNECTED, USB_CHANNEL_ASK_STORAGE, USB_CHANNEL_ASK_DAC};
    if (mode >= USB_CHANNEL_MODE_COUNT ||
        (mode == USB_CHANNEL_MODE_STORAGE && !channel->host.card_ready())) {
        return USB_CHANNEL_REFUSED;
    }
    if (holds_the_card(channel) && mode != USB_CHANNEL_MODE_STORAGE) {
        return USB_CHANNEL_BUSY;
    }
    channel->ask = mode != channel->host.mode || mode == USB_CHANNEL_MODE_CONNECTED
                       ? ASKS[mode]
                       : USB_CHANNEL_ASK_NOTHING;
    return USB_CHANNEL_OK;
}

static UsbChannelStatus move_blocks(UsbChannel *channel, const UsbChannelMessage *request)
{
    const UsbChannelFiles *files = &channel->host.files;
    uint32_t block = request->a;
    uint32_t count = request->b;
    if (!channel->host.app_free) {
        return USB_CHANNEL_BUSY;
    }
    if (count == 0 || block >= files->blocks || count > files->blocks - block) {
        return USB_CHANNEL_REFUSED;
    }
    if (request->code == USB_CHANNEL_TRIM) {
        return files->trim(block, count) ? USB_CHANNEL_OK : USB_CHANNEL_FAILED;
    }
    if (count % USB_CHANNEL_BLOCKS_AT_ONCE != 0) {
        return USB_CHANNEL_REFUSED;
    }
    channel->block = block;
    channel->reading = request->code == USB_CHANNEL_READ ? count : 0;
    channel->writing = request->code == USB_CHANNEL_WRITE ? count : 0;
    return USB_CHANNEL_OK;
}

static UsbChannelStatus reload(const UsbChannel *channel)
{
    if (!channel->host.app_free) {
        return USB_CHANNEL_BUSY;
    }
    channel->host.files.reload();
    return USB_CHANNEL_OK;
}

static UsbChannelStatus keep_text(UsbChannel *channel, const UsbChannelMessage *request)
{
    uint32_t at = request->a;
    if (at % USB_CHANNEL_TEXT_BYTES != 0 || at >= USB_CHANNEL_LONG_TEXT_BYTES) {
        return USB_CHANNEL_REFUSED;
    }
    memcpy(channel->text + at, request->text, USB_CHANNEL_TEXT_BYTES);
    channel->text[at + USB_CHANNEL_TEXT_BYTES] = '\0';
    return USB_CHANNEL_OK;
}

static UsbChannelStatus test_load(UsbChannel *channel, const UsbChannelMessage *request)
{
    const UsbChannelLoadTest *test = &channel->host.load_test;
    if (!channel->host.app_free) {
        return USB_CHANNEL_BUSY;
    }
    if (request->code == USB_CHANNEL_AUDIO) {
        test->read(channel->reply.text);
        return USB_CHANNEL_OK;
    }
    bool done = request->code == USB_CHANNEL_PLAY ? test->play(channel->text)
                                                  : test->equalize(request->a, channel->text);
    return done ? USB_CHANNEL_OK : USB_CHANNEL_REFUSED;
}

static UsbChannelStatus carry_out(UsbChannel *channel, const UsbChannelMessage *request)
{
    switch (request->code) {
    case USB_CHANNEL_HELLO:
        channel->reply.a = USB_CHANNEL_VERSION | (uint32_t)channel->host.mode << MODE_SHIFT;
        channel->reply.b = channel->host.files.blocks;
        strlcpy(channel->reply.text, channel->host.version, sizeof channel->reply.text);
        return USB_CHANNEL_OK;
    case USB_CHANNEL_CLOCK:
        return set_clock(channel, request);
    case USB_CHANNEL_RESCAN:
        return rescan(channel);
    case USB_CHANNEL_MODE:
        return switch_mode(channel, request->a);
    case USB_CHANNEL_SETTING:
        return change(channel, request);
    case USB_CHANNEL_UPDATE:
        return restart_to_update(channel);
    case USB_CHANNEL_READ:
    case USB_CHANNEL_WRITE:
    case USB_CHANNEL_TRIM:
        return move_blocks(channel, request);
    case USB_CHANNEL_RELOAD:
        return reload(channel);
    case USB_CHANNEL_TEXT:
        return keep_text(channel, request);
    case USB_CHANNEL_PLAY:
    case USB_CHANNEL_EQUALIZER:
    case USB_CHANNEL_AUDIO:
        return test_load(channel, request);
    default:
        return USB_CHANNEL_UNKNOWN;
    }
}

void usb_channel_handle(UsbChannel *channel, const UsbChannelMessage *request)
{
    channel->ask = USB_CHANNEL_ASK_NOTHING;
    channel->reply_sent = false;
    channel->reading = 0;
    channel->writing = 0;
    channel->reply = (UsbChannelMessage){.magic = USB_CHANNEL_MAGIC, .id = request->id};
    channel->reply.code =
        (uint16_t)(request->magic == USB_CHANNEL_MAGIC ? carry_out(channel, request)
                                                       : USB_CHANNEL_UNKNOWN);
}

void usb_channel_reply_sent(UsbChannel *channel)
{
    channel->reply_sent = true;
}

UsbChannelAsk usb_channel_take_ask(UsbChannel *channel)
{
    UsbChannelAsk ask = channel->reply_sent ? channel->ask : USB_CHANNEL_ASK_NOTHING;
    if (ask != USB_CHANNEL_ASK_NOTHING) {
        channel->ask = USB_CHANNEL_ASK_NOTHING;
    }
    return ask;
}

bool usb_channel_moving(const UsbChannel *channel)
{
    return channel->reading > 0 || channel->writing > 0;
}

bool usb_channel_read(UsbChannel *channel, void *block)
{
    if (!channel->host.files.read(NULL, channel->block, 1, block)) {
        channel->reply.code = USB_CHANNEL_FAILED;
        channel->reading = 0;
        return false;
    }
    channel->block++;
    channel->reading--;
    return true;
}

void usb_channel_write(UsbChannel *channel, const void *blocks, uint32_t bytes)
{
    uint32_t count = bytes / USB_CHANNEL_BLOCK_BYTES;
    if (channel->writing == 0 || bytes == 0) {
        return;
    }
    if (count > channel->writing || bytes % USB_CHANNEL_BLOCK_BYTES != 0 ||
        !channel->host.files.write(NULL, channel->block, count, blocks)) {
        channel->reply.code = USB_CHANNEL_FAILED;
        channel->writing = 0;
        return;
    }
    channel->block += count;
    channel->writing -= count;
}
