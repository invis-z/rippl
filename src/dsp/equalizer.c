#include "dsp/equalizer.h"

#include <stddef.h>

enum {
    COEFFICIENT_BITS = 14,
    FINE_G_BITS = 20,
    FINE_C_BITS = 18,
    M1_BITS = 13,
    HALF = 1 << (COEFFICIENT_BITS - 1),
    PREAMP_BITS = 30,
    HEADROOM_BITS = 4,
    SAMPLE_MAX = 8388607,
    SAMPLE_MIN = -8388608,
    STEREO = 2,
    MIX_BITS = 8,
    MIX_ONE = 1 << MIX_BITS,
    WORD_BITS = 32
};

static const int32_t UNITY = INT32_C(1) << PREAMP_BITS;

typedef enum Form {
    FORM_FINE,
    FORM_NEAR,
    FORM_FULL
} Form;

typedef struct Factor {
    int32_t whole;
    int32_t part;
} Factor;

static int32_t plus(int32_t first, int32_t second)
{
    return (int32_t)((uint32_t)first + (uint32_t)second);
}

static int32_t minus(int32_t first, int32_t second)
{
    return (int32_t)((uint32_t)first - (uint32_t)second);
}

static int32_t doubled_minus(int32_t value, int32_t previous)
{
    return (int32_t)(2U * (uint32_t)value - (uint32_t)previous);
}

static int32_t times(int32_t first, int32_t second)
{
    return (int32_t)((uint32_t)first * (uint32_t)second);
}

static Factor factor_of(int32_t coefficient, int bits)
{
    int32_t whole = (coefficient + (1 << (bits - 1))) >> bits;
    uint32_t part = (uint32_t)coefficient - ((uint32_t)whole << bits);
    return (Factor){whole, (int32_t)(part << (WORD_BITS - bits))};
}

static int32_t by_part(int32_t part, int32_t value)
{
    return (int32_t)(((int64_t)part * value) >> WORD_BITS);
}

static int32_t scaled(Factor factor, int32_t value)
{
    return plus(times(factor.whole, value), by_part(factor.part, value));
}

static uint64_t joined(int32_t value, uint32_t carry)
{
    return (uint64_t)(uint32_t)value << WORD_BITS | carry;
}

static int32_t value_of(uint64_t sum)
{
    return (int32_t)(uint32_t)(sum >> WORD_BITS);
}

static inline __attribute__((always_inline)) uint64_t add_scaled(uint64_t sum, Factor factor,
                                                                 int32_t value, Form form)
{
    sum += (uint64_t)((int64_t)factor.part * value);
    return form == FORM_FULL ? sum + joined(times(factor.whole, value), 0) : sum;
}

typedef struct Run {
    int32_t *samples;
    uint32_t count;
    uint32_t stride;
} Run;

static inline __attribute__((always_inline)) void filter_run(EqualizerStage stage, int32_t *history,
                                                             Run run, bool shelf, Form form)
{
    const int g_bits = form == FORM_FINE ? FINE_G_BITS : COEFFICIENT_BITS;
    const int carry_shift = WORD_BITS - g_bits;
    const Factor g = factor_of(stage.g, g_bits);
    const Factor a1 = factor_of(stage.a1, form == FORM_FINE ? FINE_C_BITS : COEFFICIENT_BITS);
    const Factor m1 = factor_of(stage.m1, M1_BITS);
    const Factor m2 = factor_of(stage.m2, COEFFICIENT_BITS);
    uint64_t band = joined(history[0], (uint32_t)history[2] << carry_shift);
    uint64_t low = joined(history[1], (uint32_t)history[3] << carry_shift);
    const int32_t *end = run.samples + run.count * run.stride;
    for (int32_t *sample = run.samples; sample != end; sample += run.stride) {
        int32_t x = *sample;
        int32_t old_band = value_of(band);
        int32_t old_low = value_of(low);
        band = add_scaled(band, g, minus(x, old_low), form);
        int32_t lifted = value_of(band);
        int32_t next_band = form == FORM_FINE   ? minus(lifted, by_part(a1.part, lifted))
                            : form == FORM_NEAR ? plus(lifted, by_part(a1.part, lifted))
                                                : scaled(a1, lifted);
        low = add_scaled(low, g, next_band, form);
        int32_t next_low = value_of(low);
        band = joined(doubled_minus(next_band, old_band), (uint32_t)band);
        low = joined(doubled_minus(next_low, old_low), (uint32_t)low);
        int32_t y = plus(x, scaled(m1, next_band));
        *sample = shelf ? plus(y, scaled(m2, next_low)) : y;
    }
    history[0] = value_of(band);
    history[1] = value_of(low);
    history[2] = (int32_t)((uint32_t)band >> carry_shift);
    history[3] = (int32_t)((uint32_t)low >> carry_shift);
}

static __attribute__((noinline)) void fine_peak(EqualizerStage stage, int32_t *history, Run run)
{
    filter_run(stage, history, run, false, FORM_FINE);
}

static __attribute__((noinline)) void near_peak(EqualizerStage stage, int32_t *history, Run run)
{
    filter_run(stage, history, run, false, FORM_NEAR);
}

static __attribute__((noinline)) void full_peak(EqualizerStage stage, int32_t *history, Run run)
{
    filter_run(stage, history, run, false, FORM_FULL);
}

static __attribute__((noinline)) void fine_shelf(EqualizerStage stage, int32_t *history, Run run)
{
    filter_run(stage, history, run, true, FORM_FINE);
}

static __attribute__((noinline)) void near_shelf(EqualizerStage stage, int32_t *history, Run run)
{
    filter_run(stage, history, run, true, FORM_NEAR);
}

static __attribute__((noinline)) void full_shelf(EqualizerStage stage, int32_t *history, Run run)
{
    filter_run(stage, history, run, true, FORM_FULL);
}

static Form form_of(EqualizerStage stage)
{
    if (stage.fine) {
        return FORM_FINE;
    }
    return stage.g < HALF && stage.a1 >= HALF ? FORM_NEAR : FORM_FULL;
}

static void filter_channel(EqualizerStage stage, int32_t *history, Run run)
{
    typedef void (*Filter)(EqualizerStage stage, int32_t *history, Run run);
    static const Filter PEAKS[] = {fine_peak, near_peak, full_peak};
    static const Filter SHELVES[] = {fine_shelf, near_shelf, full_shelf};
    Form form = form_of(stage);
    (stage.m2 != 0 ? SHELVES[form] : PEAKS[form])(stage, history, run);
}

static void to_internal(Run run, int32_t preamp)
{
    for (uint32_t index = 0; index < run.count * run.stride; index += run.stride) {
        int32_t scaled_sample = run.samples[index] * (1 << HEADROOM_BITS);
        run.samples[index] = preamp == UNITY
                                 ? scaled_sample
                                 : (int32_t)(((int64_t)scaled_sample * preamp) >> PREAMP_BITS);
    }
}

static int32_t limited(int32_t sample)
{
    return sample > SAMPLE_MAX ? SAMPLE_MAX : sample < SAMPLE_MIN ? SAMPLE_MIN : sample;
}

static void to_samples(Run run)
{
    for (uint32_t index = 0; index < run.count * run.stride; index += run.stride) {
        run.samples[index] =
            limited(plus(run.samples[index], 1 << (HEADROOM_BITS - 1)) >> HEADROOM_BITS);
    }
}

static void process_channel(EqualizerChain *chain, int32_t (*histories)[EQUALIZER_HISTORY], Run run)
{
    to_internal(run, chain->preamp);
    for (int index = 0; index < chain->stage_count; index++) {
        const EqualizerStage stage = chain->stages[index];
        filter_channel(stage, histories[stage.band], run);
    }
    to_samples(run);
}

static void process_chain(EqualizerChain *chain, Run left, Run right)
{
    process_channel(chain, chain->left, left);
    if (right.samples != NULL) {
        process_channel(chain, chain->right, right);
    }
}

static void ramp_run(Run run, uint32_t elapsed, bool fading_in)
{
    for (uint32_t index = 0; index < run.count; index++) {
        uint32_t position = elapsed + index + 1;
        uint32_t weight =
            fading_in ? position * MIX_ONE / EQUALIZER_FADE_FRAMES
                      : (EQUALIZER_FADE_FRAMES - position) * MIX_ONE / EQUALIZER_FADE_FRAMES;
        weight = weight > MIX_ONE ? MIX_ONE : weight;
        int64_t value = (int64_t)run.samples[index * run.stride] * weight;
        int64_t rounded =
            value >= 0 ? (value + MIX_ONE / 2) >> MIX_BITS : -((-value + MIX_ONE / 2) >> MIX_BITS);
        run.samples[index * run.stride] = (int32_t)rounded;
    }
}

void equalizer_process_block(Equalizer *equalizer, EqualizerBlock block)
{
    if (!equalizer->has_pending) {
        process_chain(&equalizer->current, (Run){block.left, block.count, block.stride},
                      (Run){block.right, block.count, block.stride});
        return;
    }
    uint32_t done = 0;
    while (done < block.count) {
        uint32_t chunk =
            block.count - done < EQUALIZER_FADE_CHUNK ? block.count - done : EQUALIZER_FADE_CHUNK;
        if (equalizer->has_pending) {
            chunk = chunk < equalizer->fade_remaining ? chunk : equalizer->fade_remaining;
        }
        Run left = {block.left + done * block.stride, chunk, block.stride};
        Run right = {NULL, chunk, block.stride};
        if (block.right != NULL) {
            right.samples = block.right + done * block.stride;
        }
        process_chain(&equalizer->current, left, right);
        uint32_t elapsed = EQUALIZER_FADE_FRAMES - equalizer->fade_remaining;
        bool fading_in = equalizer->fading_out == 0;
        ramp_run(left, elapsed, fading_in);
        if (right.samples != NULL) {
            ramp_run(right, elapsed, fading_in);
        }
        equalizer->fade_remaining =
            chunk >= equalizer->fade_remaining ? 0 : (uint16_t)(equalizer->fade_remaining - chunk);
        if (equalizer->fade_remaining == 0) {
            if (equalizer->fading_out) {
                equalizer_apply_pending(equalizer);
            } else {
                equalizer->has_pending = 0;
            }
        }
        done += chunk;
    }
}

void equalizer_process(Equalizer *equalizer, int32_t *frames, uint32_t count)
{
    equalizer_process_block(equalizer, (EqualizerBlock){frames, frames + 1, count, STEREO});
}
