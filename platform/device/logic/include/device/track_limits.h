#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "device/audio_engine.h"

enum {
    ALAC_USUAL_ORDER = 8
};

typedef struct TrackKind {
    AudioCodec codec;
    uint8_t bits;
    bool long_prediction;
} TrackKind;

uint32_t track_highest_rate(TrackKind kind);
uint32_t track_highest_equalized_rate(TrackKind kind);
