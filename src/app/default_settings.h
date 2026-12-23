#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "settings/settings.h"

typedef struct DefaultLook {
    uint8_t language;
    uint8_t orientation;
    uint8_t brightness;
    uint8_t theme;
    char theme_name[SETTINGS_THEME_NAME_CAPACITY];
} DefaultLook;

void default_settings_wear(const DefaultLook *look, Settings *settings);
DefaultLook default_settings_load(void);
bool default_settings_save(const DefaultLook *look);
