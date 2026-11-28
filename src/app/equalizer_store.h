#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "settings_store.h"
#include "sound/equalizer_presets.h"
#include "sound/equalizer_text.h"

extern const char EQUALIZER_FOLDER_PATH[];

typedef struct EqualizerStore {
    EqualizerChoice choice;
    SettingsStore *settings;
} EqualizerStore;

void equalizer_store_load(EqualizerStore *store, SettingsStore *settings);
bool equalizer_store_save(EqualizerStore *store);
bool equalizer_store_apply(EqualizerStore *store);
bool equalizer_store_select_file(EqualizerStore *store, const char *name,
                                 EqualizerTextError *error);
bool equalizer_store_file_curve(const char *name, EqualizerCurve *curve, EqualizerTextError *error);
