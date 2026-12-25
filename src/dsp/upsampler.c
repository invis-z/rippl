#include "dsp/upsampler.h"

#include <stddef.h>

#include "upsampler_table.h"

_Static_assert((int)UPSAMPLER_TAPS == (int)UPSAMPLER_HISTORY,
               "the history holds one filter's taps");

enum {
    HALF = UPSAMPLER_HISTORY / 2,
    UNROLLED = 4
};

typedef struct RateFactor {
    uint32_t rate;
    uint32_t factor;
} RateFactor;

static const RateFactor RATE_FACTORS[] = {{8000, 4},  {11025, 4}, {12000, 4},
                                          {16000, 2}, {22050, 2}, {24000, 2}};

uint32_t upsampler_factor(uint32_t sample_rate)
{
    for (size_t index = 0; index < sizeof RATE_FACTORS / sizeof RATE_FACTORS[0]; index++) {
        if (RATE_FACTORS[index].rate == sample_rate) {
            return RATE_FACTORS[index].factor;
        }
    }
    return 1;
}

static const UpsamplerPhases *phases_for(uint32_t factor)
{
    for (size_t index = 0; index < UPSAMPLER_FILTER_COUNT; index++) {
        if (UPSAMPLER_FILTERS[index].factor == factor) {
            return UPSAMPLER_FILTERS[index].phases;
        }
    }
    return NULL;
}

void upsampler_start(Upsampler *upsampler, uint32_t sample_rate, uint32_t bits)
{
    uint32_t factor = upsampler_factor(sample_rate);
    upsampler->phases = phases_for(factor);
    upsampler->factor = upsampler->phases != NULL ? factor : 1;
    upsampler->position = 0;
    upsampler->warmup = UPSAMPLER_DELAY;
    upsampler->doubled = bits > 0 && bits < 32 ? 1 : 0;
    upsampler->odd = 0;
    upsampler->limit = bits > 0 && bits < 32 ? (int32_t)((1u << (bits - 1)) - 1u) : INT32_MAX;
    for (uint32_t channel = 0; channel < UPSAMPLER_CHANNELS; channel++) {
        for (uint32_t index = 0; index < 2 * UPSAMPLER_HISTORY; index++) {
            upsampler->history[channel][index] = 0;
        }
    }
}

bool upsampler_active(const Upsampler *upsampler)
{
    return upsampler->factor > 1;
}

void upsampler_put(Upsampler *upsampler, uint32_t channel, int32_t sample)
{
    int32_t stored = (int32_t)((uint32_t)sample << upsampler->doubled);
    int32_t *history = &upsampler->history[channel][upsampler->position];
    history[0] = stored;
    history[UPSAMPLER_HISTORY] = stored;
    if ((stored & 1) != 0) {
        upsampler->odd = UPSAMPLER_HISTORY;
    }
}

typedef struct PhaseSums {
    int64_t early;
    int64_t late;
} PhaseSums;

static inline __attribute__((always_inline)) PhaseSums add_plain(PhaseSums sums,
                                                                 const int32_t *pair, int32_t near,
                                                                 int32_t far)
{
    sums.early += (int64_t)near * pair[0];
    sums.late += (int64_t)far * pair[0];
    sums.early += (int64_t)far * pair[1];
    sums.late += (int64_t)near * pair[1];
    return sums;
}

static inline __attribute__((always_inline)) PhaseSums add_folded(PhaseSums sums,
                                                                  const int32_t *pair, int32_t near,
                                                                  int32_t far)
{
    int32_t middle = (near >> 1) + (far >> 1);
    sums.early += (int64_t)middle * pair[0];
    sums.late += (int64_t)(middle - far) * pair[1];
    return sums;
}

static __attribute__((noinline)) PhaseSums run_plain(const int32_t *pairs, const int32_t *newer)
{
    PhaseSums sums = {0, 0};
    const int32_t *older = newer + UPSAMPLER_HISTORY;
    const int32_t *end = pairs + UPSAMPLER_TAPS;
    do {
        sums = add_plain(sums, pairs, newer[0], older[-1]);
        sums = add_plain(sums, pairs + 2, newer[1], older[-2]);
        sums = add_plain(sums, pairs + 4, newer[2], older[-3]);
        sums = add_plain(sums, pairs + 6, newer[3], older[-4]);
        pairs += 2 * UNROLLED;
        newer += UNROLLED;
        older -= UNROLLED;
    } while (pairs != end);
    return sums;
}

static __attribute__((noinline)) PhaseSums run_folded(const int32_t *pairs, const int32_t *newer)
{
    PhaseSums sums = {0, 0};
    const int32_t *older = newer + UPSAMPLER_HISTORY;
    const int32_t *end = pairs + UPSAMPLER_TAPS;
    do {
        sums = add_folded(sums, pairs, newer[0], older[-1]);
        sums = add_folded(sums, pairs + 2, newer[1], older[-2]);
        sums = add_folded(sums, pairs + 4, newer[2], older[-3]);
        sums = add_folded(sums, pairs + 6, newer[3], older[-4]);
        pairs += 2 * UNROLLED;
        newer += UNROLLED;
        older -= UNROLLED;
    } while (pairs != end);
    return (PhaseSums){sums.early + sums.late, sums.early - sums.late};
}

static int32_t clamped(int64_t value, int32_t limit)
{
    return value > limit ? limit : value < -(int64_t)limit - 1 ? -limit - 1 : (int32_t)value;
}

static void render_channel(const Upsampler *upsampler, uint32_t channel, int32_t *out)
{
    const int32_t *newest = &upsampler->history[channel][upsampler->position];
    uint32_t shift = UPSAMPLER_COEFFICIENT_BITS + upsampler->doubled;
    int64_t rounding = INT64_C(1) << (shift - 1);
    for (uint32_t phase = 0; phase < upsampler->factor / 2; phase++) {
        const UpsamplerPhases *phases = &upsampler->phases[phase];
        PhaseSums sums = upsampler->odd > 0 ? run_plain(phases->plain, newest)
                                            : run_folded(phases->folded, newest);
        sums.late += (int64_t)phases->nudge * newest[HALF];
        sums.late -= (int64_t)phases->nudge * newest[HALF - 1];
        out[phase] = clamped((sums.early + rounding) >> shift, upsampler->limit);
        out[upsampler->factor - 1 - phase] =
            clamped((sums.late + rounding) >> shift, upsampler->limit);
    }
}

uint32_t upsampler_render(const Upsampler *upsampler, int32_t *left, int32_t *right)
{
    if (upsampler->warmup > 0) {
        return 0;
    }
    render_channel(upsampler, 0, left);
    if (right != NULL) {
        render_channel(upsampler, 1, right);
    }
    return upsampler->factor;
}

void upsampler_advance(Upsampler *upsampler)
{
    if (upsampler->warmup > 0) {
        upsampler->warmup--;
    }
    if (upsampler->odd > 0) {
        upsampler->odd--;
    }
    upsampler->position =
        upsampler->position == 0 ? UPSAMPLER_HISTORY - 1 : upsampler->position - 1;
}
