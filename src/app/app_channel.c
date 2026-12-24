#include <stddef.h>

#include "app/app.h"
#include "app_state.h"
#include "core/string_builder.h"
#include "hal/clock.h"
#include "theme_store.h"

bool app_set_clock(uint32_t unix_time, int32_t offset_minutes, bool save)
{
    bool set = clock_store_sync(&app.clock, &app.settings.settings, unix_time, offset_minutes,
                                hal_clock_milliseconds());
    if (save) {
        app_save_settings();
        app.frame_stable = false;
    }
    return set;
}

static bool change_theme(Settings *settings, uint32_t value, const char *name)
{
    if (name[0] != '\0') {
        if (!theme_store_wear(name)) {
            theme_store_choose_builtin(settings->options[OPTION_THEME]);
            return false;
        }
    } else if (value < THEME_COUNT) {
        settings->options[OPTION_THEME] = (uint8_t)value;
        theme_store_choose_builtin((int)value);
    } else {
        return false;
    }
    StringBuilder worn = string_builder_make(settings->theme_name, sizeof settings->theme_name);
    string_builder_append(&worn, name);
    return true;
}

static bool change(Settings *settings, uint32_t setting, uint32_t value, const char *text)
{
    switch (setting) {
    case APP_SETTING_THEME:
        return change_theme(settings, value, text);
    case APP_SETTING_LANGUAGE:
        if (value >= LANGUAGE_COUNT) {
            return false;
        }
        settings->language = (Language)value;
        return true;
    case APP_SETTING_ORIENTATION:
        if (value >= ORIENTATION_COUNT) {
            return false;
        }
        settings->orientation = (Orientation)value;
        return true;
    case APP_SETTING_BRIGHTNESS:
        if (value < SETTINGS_BRIGHTNESS_MIN || value > SETTINGS_BRIGHTNESS_MAX) {
            return false;
        }
        settings->brightness = (uint8_t)value;
        return true;
    default:
        return false;
    }
}

void app_reload_internal_files(void)
{
    const Settings *settings = &app.settings.settings;
    theme_store_start(settings->options[OPTION_THEME], settings->theme_name, settings->language);
    app.frame_stable = false;
}

bool app_change_setting(uint32_t setting, uint32_t value, const char *text)
{
    if (!change(&app.settings.settings, setting, value, text)) {
        return false;
    }
    settings_store_apply_hardware(&app.settings.settings);
    app_save_settings();
    app.frame_stable = false;
    return true;
}
