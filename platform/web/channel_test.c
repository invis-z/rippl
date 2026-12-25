#include "channel_test.h"

#include <emscripten/emscripten.h>
#include <stdio.h>
#include <string.h>

#include "hal/storage.h"
#include "internal_files.h"

enum {
    BLOCKS = 0x8000
};

static uint8_t volume[BLOCKS * USB_CHANNEL_BLOCK_BYTES];
static uint8_t moved[64 * 1024];
static UsbChannel channel;
static UsbChannelMessage message;
static int32_t clock_set[2];
static int reloads;
static char listing[4096];

static char played[USB_CHANNEL_LONG_TEXT_BYTES + 1];
static char equalized[USB_CHANNEL_LONG_TEXT_BYTES + 1];
static uint32_t trial;
static uint32_t audio[USB_CHANNEL_TEXT_BYTES / 4];

static bool play(const char *path)
{
    strcpy(played, path);
    return strstr(path, "missing") == NULL;
}

static bool equalize(uint32_t how, const char *name)
{
    trial = how;
    strcpy(equalized, name);
    return true;
}

static void read_audio(char *reading)
{
    memcpy(reading, audio, sizeof audio);
}

static bool in_volume(uint32_t block, uint32_t count)
{
    return block < BLOCKS && count <= BLOCKS - block;
}

static bool read_blocks(void *context, uint32_t block, uint32_t count, void *buffer)
{
    (void)context;
    memcpy(buffer, volume + block * USB_CHANNEL_BLOCK_BYTES, count * USB_CHANNEL_BLOCK_BYTES);
    return in_volume(block, count);
}

static bool write_blocks(void *context, uint32_t block, uint32_t count, const void *buffer)
{
    (void)context;
    memcpy(volume + block * USB_CHANNEL_BLOCK_BYTES, buffer, count * USB_CHANNEL_BLOCK_BYTES);
    return in_volume(block, count);
}

static bool trim(uint32_t block, uint32_t count)
{
    memset(volume + block * USB_CHANNEL_BLOCK_BYTES, 0, count * USB_CHANNEL_BLOCK_BYTES);
    return true;
}

static void reload(void)
{
    reloads++;
}

static bool card_ready(void)
{
    return true;
}

static bool set_clock(uint32_t unix_time, int32_t offset_minutes, bool save)
{
    (void)save;
    clock_set[0] = (int32_t)unix_time;
    clock_set[1] = offset_minutes;
    return true;
}

static bool change(uint32_t setting, uint32_t value, const char *text)
{
    (void)setting;
    (void)value;
    (void)text;
    return true;
}

bool hal_internal_read(uint32_t offset, void *buffer, uint32_t length)
{
    if (offset > sizeof volume || length > sizeof volume - offset) {
        return false;
    }
    memcpy(buffer, volume + offset, length);
    return true;
}

EMSCRIPTEN_KEEPALIVE void channel_start(int mode, int filled)
{
    memset(volume, filled, sizeof volume);
    reloads = 0;
    usb_channel_start(&channel,
                      (UsbChannelHost){.version = "1.2.3",
                                       .mode = (UsbChannelMode)mode,
                                       .app_free = mode == USB_CHANNEL_MODE_CONNECTED,
                                       .card_ready = card_ready,
                                       .set_clock = set_clock,
                                       .change = change,
                                       .files = {BLOCKS, read_blocks, write_blocks, trim, reload},
                                       .load_test = {play, equalize, read_audio}});
}

EMSCRIPTEN_KEEPALIVE UsbChannelMessage *channel_message(void)
{
    return &message;
}

EMSCRIPTEN_KEEPALIVE void channel_handle(void)
{
    usb_channel_handle(&channel, &message);
}

EMSCRIPTEN_KEEPALIVE UsbChannelMessage *channel_reply(void)
{
    return &channel.reply;
}

EMSCRIPTEN_KEEPALIVE uint8_t *channel_moved(void)
{
    return moved;
}

EMSCRIPTEN_KEEPALIVE void channel_out(uint32_t bytes)
{
    usb_channel_write(&channel, moved, bytes);
}

EMSCRIPTEN_KEEPALIVE uint32_t channel_in(uint32_t bytes)
{
    uint32_t done = 0;
    while (done < bytes && channel.reading > 0 && usb_channel_read(&channel, moved + done)) {
        done += USB_CHANNEL_BLOCK_BYTES;
    }
    return done;
}

EMSCRIPTEN_KEEPALIVE int32_t *channel_clock(void)
{
    return clock_set;
}

EMSCRIPTEN_KEEPALIVE uint32_t *channel_audio(void)
{
    return audio;
}

EMSCRIPTEN_KEEPALIVE const char *channel_played(void)
{
    return played;
}

EMSCRIPTEN_KEEPALIVE const char *channel_equalized(void)
{
    return equalized;
}

EMSCRIPTEN_KEEPALIVE uint32_t channel_trial(void)
{
    return trial;
}

EMSCRIPTEN_KEEPALIVE int channel_reloads(void)
{
    return reloads;
}

EMSCRIPTEN_KEEPALIVE uint8_t *channel_volume(void)
{
    return volume;
}

EMSCRIPTEN_KEEPALIVE const char *channel_files(void)
{
    InternalFile file = {0};
    size_t used = 0;
    listing[0] = '\0';
    while (internal_files_next(&file)) {
        used += (size_t)snprintf(listing + used, sizeof listing - used, "%s %u\n", file.name,
                                 (unsigned)file.size);
    }
    return listing;
}
