#pragma once

#include <stdint.h>

int preview_theme(const uint8_t *bytes, uint32_t size);
int preview_change(const uint8_t *bytes, uint32_t size);
void preview_battery(int percent, int charging);
int preview_start(int orientation, int accent, int volume, int shuffle, int repeat);
void preview_step(uint32_t elapsed_ms);
void preview_swap_volume(int swapped);
void preview_key(int key, int pressed);
void preview_seek(uint32_t position);
void preview_skip(int direction);
void preview_silence(void);
void preview_toggle(void);
void preview_modes(int shuffle, int repeat);
void preview_volume(int volume);
int preview_place(void);
const char *preview_song(void);
const char *preview_album(void);
int preview_width(void);
int preview_height(void);
const uint32_t *preview_pixels(void);
int preview_status(int32_t *out);
int preview_spacing(int32_t *out);
int preview_layout(int32_t *out);
int preview_trace_count(void);
int preview_trace_fields(void);
const int32_t *preview_trace_draws(void);
const int32_t *preview_trace_registers(void);
const char *preview_title(void);
int preview_depth(void);
