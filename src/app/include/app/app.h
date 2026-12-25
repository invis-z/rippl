#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "core/frame_stats.h"
#include "core/strings.h"

void app_start(void);
void app_step(void);
void app_stop(void);
const FrameStats *app_frame_stats(void);
const char *app_screen_title(void);
int app_screen_depth(void);
void app_show_notice(const char *title, const char *message);
void app_show_progress(const char *title, const char *message, uint32_t done, uint32_t total);
void app_show_usb_notice(const char *title, const char *message);
typedef struct AppDacStats {
    uint32_t missed;
    uint32_t dropped;
    uint32_t repeated;
    uint32_t restarts;
    uint32_t starts;
    uint32_t stops;
    uint32_t formats;
    uint32_t retries;
    uint32_t control;
    uint32_t wrong_slot;
    uint32_t late;
    uint32_t loss_last;
    uint32_t loss_longest;
    uint32_t loss_gap_us;
} AppDacStats;

typedef struct AppDacView {
    const char *title;
    const char *message;
    uint32_t rate;
    uint8_t bits;
    uint8_t volume;
    const AppDacStats *stats;
} AppDacView;

struct Canvas;
struct Theme;

typedef void (*AppDacDraw)(struct Canvas *canvas, const struct Theme *theme,
                           const AppDacView *view);

void app_show_dac(const AppDacView *view, AppDacDraw draw);
void app_wake(void);
void app_release_audio(void);
bool app_refit_equalizer_preset(const char *name);
void app_remember_dac_volume(uint8_t level);

typedef enum AppDacKey {
    APP_DAC_KEY_NONE,
    APP_DAC_KEY_VOLUME_UP,
    APP_DAC_KEY_VOLUME_DOWN,
    APP_DAC_KEY_PLAY_PAUSE,
    APP_DAC_KEY_NEXT,
    APP_DAC_KEY_PREVIOUS,
    APP_DAC_KEY_STATS,
    APP_DAC_KEY_LEAVE,
    APP_DAC_KEY_SCREEN
} AppDacKey;

uint32_t app_dac_keys_start(void);
AppDacKey app_dac_next_key(void);
void app_dac_keys_stop(void);
void app_choice_show(const char *title, const StringId *options, int count, int current,
                     int on_back);
int app_choice_step(void);
uint32_t app_choice_active_ms(void);
void app_choice_close(void);
void app_request_rescan(void);

typedef enum AppSetting {
    APP_SETTING_THEME = 1,
    APP_SETTING_LANGUAGE = 2,
    APP_SETTING_ORIENTATION = 3,
    APP_SETTING_BRIGHTNESS = 4
} AppSetting;

bool app_set_clock(uint32_t unix_time, int32_t offset_minutes, bool save);
void app_reload_internal_files(void);
bool app_change_setting(uint32_t setting, uint32_t value, const char *text);

typedef enum AppEqualizerTrial {
    APP_EQUALIZER_AS_SET = 0,
    APP_EQUALIZER_OFF = 1,
    APP_EQUALIZER_PRESET = 2
} AppEqualizerTrial;

typedef struct AppAudioReading {
    uint32_t rate;
    uint8_t bits;
    uint8_t codec;
    uint8_t playing;
    uint8_t failed;
    uint32_t core1_load;
    uint32_t underruns;
    uint32_t output_underruns;
    uint32_t buffered_ms;
    uint32_t position_ms;
    uint32_t clock_mhz;
} AppAudioReading;

bool app_play_file(const char *path);
bool app_try_equalizer(AppEqualizerTrial trial, const char *name);
void app_read_audio(AppAudioReading *reading);
void app_request_rescan_if_music_changed(void);
void app_show_splash(void);
bool app_charging(void);
bool app_idle(void);
