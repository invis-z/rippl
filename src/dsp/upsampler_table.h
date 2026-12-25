#pragma once

#include <stdint.h>

enum {
    UPSAMPLER_TAPS = 64,
    UPSAMPLER_COEFFICIENT_BITS = 30,
    UPSAMPLER_FILTER_COUNT = 2
};

typedef struct UpsamplerPhases {
    int32_t plain[UPSAMPLER_TAPS];
    int32_t folded[UPSAMPLER_TAPS];
    int32_t nudge;
} UpsamplerPhases;

typedef struct UpsamplerFilter {
    uint32_t factor;
    const UpsamplerPhases *phases;
} UpsamplerFilter;

extern const UpsamplerFilter UPSAMPLER_FILTERS[UPSAMPLER_FILTER_COUNT];
