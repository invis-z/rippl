#pragma once

#include <stdint.h>

#include "device/usb_channel.h"

void channel_start(int mode, int filled);
UsbChannelMessage *channel_message(void);
void channel_handle(void);
UsbChannelMessage *channel_reply(void);
uint8_t *channel_moved(void);
void channel_out(uint32_t bytes);
uint32_t channel_in(uint32_t bytes);
int32_t *channel_clock(void);
uint32_t *channel_audio(void);
const char *channel_played(void);
const char *channel_equalized(void);
uint32_t channel_trial(void);
int channel_reloads(void);
uint8_t *channel_volume(void);
const char *channel_files(void);
