#include "dsp/equalizer.h"

#include <stddef.h>

enum {
    COEFFICIENT_BITS = 14,
    FINE_G_BITS = 20,
    FINE_C_BITS = 18,
    M1_BITS = 13,
    PREAMP_BITS = 30,
    HEADROOM_BITS = 4,
    SAMPLE_MAX = 8388607,
    SAMPLE_MIN = -8388608,
    STEREO = 2,
    FINE_FORM = 6,
    MIX_BITS = 8,
    MIX_ONE = 1 << MIX_BITS,
    WORD_BITS = 32
};

static const int32_t UNITY = INT32_C(1) << PREAMP_BITS;

typedef enum GainForm {
    GAIN_PART,
    GAIN_ONE_AND_PART,
    GAIN_WHOLE_AND_PART
} GainForm;

typedef enum DampingForm {
    DAMPING_FROM_ONE_FINE,
    DAMPING_FROM_ONE,
    DAMPING_PART
} DampingForm;

typedef struct Form {
    GainForm gain;
    DampingForm damping;
    bool shelf;
} Form;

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

static int32_t rounded(int32_t coefficient, int bits)
{
    return (coefficient + (1 << (bits - 1))) >> bits;
}

static int32_t by_part(int32_t part, int32_t value)
{
    return (int32_t)(((int64_t)part * value) >> WORD_BITS);
}

static int32_t scaled(int32_t coefficient, int bits, int32_t value)
{
    uint64_t product = (uint64_t)((int64_t)coefficient * value);
    return (int32_t)(((uint32_t)(product >> WORD_BITS) << (WORD_BITS - bits)) +
                     ((uint32_t)product >> bits));
}

static uint64_t joined(int32_t value, uint32_t carry)
{
    return (uint64_t)(uint32_t)value << WORD_BITS | carry;
}

static int32_t value_of(uint64_t sum)
{
    return (int32_t)(uint32_t)(sum >> WORD_BITS);
}

static inline __attribute__((always_inline)) uint64_t add_scaled(int32_t sum, uint32_t carry,
                                                                 int32_t whole, int32_t part,
                                                                 int32_t value, GainForm form)
{
    uint32_t start = (uint32_t)sum;
    if (form == GAIN_WHOLE_AND_PART) {
        start += (uint32_t)whole * (uint32_t)value;
    } else if (form == GAIN_ONE_AND_PART) {
        start += (uint32_t)value;
    }
    return joined((int32_t)start, carry) + (uint64_t)((int64_t)part * value);
}

typedef struct Run {
    int32_t *samples;
    uint32_t count;
    uint32_t stride;
} Run;

typedef struct Coefficients {
    int32_t gain_whole;
    int32_t gain_part;
    int32_t damping;
    int32_t band_mix;
    int32_t low_mix;
} Coefficients;

typedef struct State {
    int32_t band;
    int32_t low;
    uint32_t band_carry;
    uint32_t low_carry;
} State;

static inline __attribute__((always_inline)) State filter_sample(State state, Coefficients by,
                                                                 int32_t *sample, Form form)
{
    uint64_t sum = add_scaled(state.band, state.band_carry, by.gain_whole, by.gain_part,
                              minus(*sample, state.low), form.gain);
    state.band_carry = (uint32_t)sum;
    int32_t band = value_of(sum);
    int32_t part = by_part(by.damping, band);
    band = form.damping == DAMPING_PART       ? part
           : form.damping == DAMPING_FROM_ONE ? plus(band, part)
                                              : minus(band, part);
    sum = add_scaled(state.low, state.low_carry, by.gain_whole, by.gain_part, band, form.gain);
    state.low_carry = (uint32_t)sum;
    int32_t low = value_of(sum);
    state.band = doubled_minus(band, state.band);
    state.low = doubled_minus(low, state.low);
    int32_t y = scaled(by.band_mix, M1_BITS, band);
    y = form.shelf ? plus(y, scaled(by.low_mix, COEFFICIENT_BITS, low)) : y;
    *sample = plus(y, *sample);
    return state;
}

static inline __attribute__((always_inline)) void filter_run(const EqualizerStage *stage,
                                                             int32_t *history, Run run, Form form)
{
    const bool fine = form.damping == DAMPING_FROM_ONE_FINE;
    const int gain_shift = WORD_BITS - (fine ? FINE_G_BITS : COEFFICIENT_BITS);
    const int damping_shift = WORD_BITS - (fine ? FINE_C_BITS : COEFFICIENT_BITS);
    const Coefficients by = {
        .gain_whole = rounded(stage->g, COEFFICIENT_BITS),
        .gain_part = (int32_t)((uint32_t)stage->g << gain_shift),
        .damping = (int32_t)((uint32_t)stage->a1 << damping_shift),
        .band_mix = stage->m1,
        .low_mix = stage->m2,
    };
    State state = {history[0], history[1], (uint32_t)history[2] << gain_shift,
                   (uint32_t)history[3] << gain_shift};
    int32_t *sample = run.samples;
    const int32_t *end = sample + run.count * run.stride;
    while (sample != end) {
        state = filter_sample(state, by, sample, form);
        sample += run.stride;
    }
    history[0] = state.band;
    history[1] = state.low;
    history[2] = (int32_t)(state.band_carry >> gain_shift);
    history[3] = (int32_t)(state.low_carry >> gain_shift);
}

typedef void (*Filter)(const EqualizerStage *stage, int32_t *history, int32_t *samples,
                       uint32_t count);

#define FILTER(name, stride, gain, damping, shelf)                                                 \
    static __attribute__((noinline)) void name(const EqualizerStage *stage, int32_t *history,      \
                                               int32_t *samples, uint32_t count)                   \
    {                                                                                              \
        filter_run(stage, history, (Run){samples, count, stride}, (Form){gain, damping, shelf});   \
    }

#define FILTERS(name, stride, shelf)                                                               \
    FILTER(name##_fine, stride, GAIN_PART, DAMPING_FROM_ONE_FINE, shelf)                           \
    FILTER(name##_low, stride, GAIN_PART, DAMPING_FROM_ONE, shelf)                                 \
    FILTER(name##_low_damped, stride, GAIN_PART, DAMPING_PART, shelf)                              \
    FILTER(name##_middle, stride, GAIN_ONE_AND_PART, DAMPING_FROM_ONE, shelf)                      \
    FILTER(name##_middle_damped, stride, GAIN_ONE_AND_PART, DAMPING_PART, shelf)                   \
    FILTER(name##_high, stride, GAIN_WHOLE_AND_PART, DAMPING_FROM_ONE, shelf)                      \
    FILTER(name##_high_damped, stride, GAIN_WHOLE_AND_PART, DAMPING_PART, shelf)                   \
    static const Filter name[] = {name##_low,           name##_low_damped, name##_middle,          \
                                  name##_middle_damped, name##_high,       name##_high_damped,     \
                                  name##_fine};

FILTERS(row_peaks, 1, false)
FILTERS(row_shelves, 1, true)
FILTERS(frame_peaks, STEREO, false)
FILTERS(frame_shelves, STEREO, true)

static int form_of(const EqualizerStage *stage)
{
    if (stage->fine) {
        return FINE_FORM;
    }
    int32_t whole = rounded(stage->g, COEFFICIENT_BITS);
    int gain = whole == 0 ? 0 : whole == 1 ? 1 : 2;
    return 2 * gain + (stage->a1 < 1 << (COEFFICIENT_BITS - 1) ? 1 : 0);
}

static void filter_channel(const EqualizerStage *stage, int32_t *history, Run run)
{
    bool shelf = stage->m2 != 0;
    const Filter *filters =
        run.stride == 1 ? (shelf ? row_shelves : row_peaks) : (shelf ? frame_shelves : frame_peaks);
    filters[form_of(stage)](stage, history, run.samples, run.count);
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
        const EqualizerStage *stage = &chain->stages[index];
        filter_channel(stage, histories[stage->band], run);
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
