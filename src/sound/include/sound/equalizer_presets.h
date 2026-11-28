#pragma once

typedef enum EqualizerPreset {
    EQUALIZER_PRESET_OFF,
    EQUALIZER_PRESET_FILE
} EqualizerPreset;

enum {
    EQUALIZER_PRESET_COUNT = EQUALIZER_PRESET_FILE + 1,
    EQUALIZER_PRESET_NAME_CAPACITY = 64
};

typedef struct EqualizerChoice {
    EqualizerPreset preset;
    char preset_name[EQUALIZER_PRESET_NAME_CAPACITY];
} EqualizerChoice;
