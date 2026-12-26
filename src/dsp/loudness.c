#include "dsp/loudness.h"

enum {
    POINT_BITS = 8,
    FRACTION_BITS = 7,
    QUIETEST = 2394,
    LOUDEST = 3499,
    FULL = 255
};

static int32_t binary_logarithm(uint32_t value)
{
    int32_t whole = 31 - __builtin_clz(value);
    uint32_t top = value << (31 - whole);
    return whole * (1 << FRACTION_BITS) + (int32_t)(top >> (31 - FRACTION_BITS)) -
           (1 << FRACTION_BITS);
}

uint8_t loudness_of(LoudnessSpan span)
{
    uint32_t step = span.count >> POINT_BITS;
    uint32_t at = span.from % span.frames;
    uint32_t mean = 0;
    for (uint32_t point = 0; step > 0 && point < 1u << POINT_BITS; point++) {
        const uint32_t *words = span.words + 2 * at;
        int32_t mixed = ((int32_t)words[0] >> 17) + ((int32_t)words[1] >> 17);
        mean += (uint32_t)(mixed * mixed) >> POINT_BITS;
        at += step;
        at -= at >= span.frames ? span.frames : 0;
    }
    if (mean == 0) {
        return 0;
    }
    int32_t level = (binary_logarithm(mean) - QUIETEST) * FULL / (LOUDEST - QUIETEST);
    return (uint8_t)(level < 0 ? 0 : level > FULL ? FULL : level);
}
