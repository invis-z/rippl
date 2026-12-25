#include <string.h>

#include "app/app.h"
#include "app_state.h"

enum {
    FOLDER_CAPACITY = 128
};

static uint32_t asked_token;

static bool show_player(void)
{
    asked_token = app.player.current_token;
    app_wake();
    app_show_now_playing(hal_clock_milliseconds());
    return true;
}

bool app_play_file(const char *path)
{
    const char *name = strrchr(path, '/');
    if (name == NULL) {
        if (player_status(&app.player).state == PLAYER_PLAYING) {
            player_toggle_pause(&app.player);
        }
        return true;
    }
    char folder[FOLDER_CAPACITY];
    size_t length = (size_t)(name - path);
    if (length >= sizeof folder) {
        return false;
    }
    memcpy(folder, path, length);
    folder[length] = '\0';
    return player_play_folder(&app.player, folder, name + 1) &&
           strcmp(app.player.folder_file, name + 1) == 0 && show_player();
}

bool app_try_equalizer(AppEqualizerTrial trial, const char *name)
{
    if (trial == APP_EQUALIZER_AS_SET) {
        hal_audio_set_wide_equalizer(app.settings.settings.options[OPTION_WIDE_EQUALIZER] != 0);
        return equalizer_store_apply(&app.equalizer);
    }
    EqualizerStore tried = {.choice = {.preset = EQUALIZER_PRESET_OFF}};
    if (trial == APP_EQUALIZER_OFF) {
        return equalizer_store_apply(&tried);
    }
    hal_audio_set_wide_equalizer(true);
    return equalizer_store_select_file(&tried, name, NULL);
}

void app_read_audio(AppAudioReading *reading)
{
    HalAudioStatus status = hal_audio_status();
    HalAudioStats stats = hal_audio_stats();
    *reading = (AppAudioReading){
        .rate = status.format.sample_rate,
        .bits = status.format.bits_per_sample,
        .codec = (uint8_t)status.format.codec,
        .playing = status.state == HAL_AUDIO_PLAYING ? 1 : 0,
        .failed = status.failed || app.player.current_token != asked_token ? 1 : 0,
        .core1_load = stats.core1_load,
        .underruns = stats.underruns,
        .output_underruns = stats.output_underruns,
        .buffered_ms = stats.buffered_ms,
        .position_ms = status.position_ms,
        .clock_mhz = hal_system_clock_mhz(),
    };
}
