#pragma once

#include <stdint.h>

typedef struct LoudnessSpan {
    const uint32_t *words;
    uint32_t frames;
    uint32_t from;
    uint32_t count;
} LoudnessSpan;

uint8_t loudness_of(LoudnessSpan span);
