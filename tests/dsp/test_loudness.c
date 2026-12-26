#include <math.h>
#include <string.h>

#include "check.h"
#include "dsp/loudness.h"

enum {
    FRAMES = 14000,
    TENTH = 4410
};

static uint32_t ring[2 * FRAMES];

static void play_tone(double level)
{
    for (uint32_t frame = 0; frame < FRAMES; frame++) {
        double sample = level * sqrt(2.0) * sin((double)frame * 0.0713);
        ring[2 * frame] = (uint32_t)(int32_t)(sample * 2147483000.0);
        ring[2 * frame + 1] = ring[2 * frame];
    }
}

static uint8_t heard(uint32_t from, uint32_t count)
{
    return loudness_of((LoudnessSpan){ring, FRAMES, from, count});
}

static uint8_t at_decibels(double decibels)
{
    play_tone(pow(10.0, decibels / 20.0));
    return heard(0, TENTH);
}

static void louder_sound_gives_a_higher_level_in_even_steps(void)
{
    CHECK_EQUAL(0, at_decibels(-90.0));
    CHECK_EQUAL(0, at_decibels(-36.0));
    CHECK_EQUAL(255, at_decibels(-6.0));
    int previous = at_decibels(-32.0);
    for (int decibels = -28; decibels <= -10; decibels += 4) {
        int level = at_decibels(decibels);
        CHECK(level - previous > 30 && level - previous < 48);
        previous = level;
    }
}

static void silence_and_too_few_frames_give_nothing(void)
{
    memset(ring, 0, sizeof ring);
    CHECK_EQUAL(0, heard(0, TENTH));
    play_tone(0.3);
    CHECK_EQUAL(0, heard(0, 0));
    CHECK_EQUAL(0, heard(0, 255));
}

static void a_span_goes_round_the_end_of_the_ring(void)
{
    play_tone(0.1);
    int inside = heard(1000, TENTH);
    int around = heard(UINT32_MAX / FRAMES * FRAMES - 2000, TENTH);
    CHECK(inside - around < 4 && around - inside < 4);
}

static void a_full_scale_square_wave_does_not_overflow(void)
{
    for (uint32_t frame = 0; frame < FRAMES; frame++) {
        ring[2 * frame] = ring[2 * frame + 1] = 0x80000000u;
    }
    CHECK_EQUAL(255, heard(0, TENTH));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(louder_sound_gives_a_higher_level_in_even_steps),
        TEST_CASE(silence_and_too_few_frames_give_nothing),
        TEST_CASE(a_span_goes_round_the_end_of_the_ring),
        TEST_CASE(a_full_scale_square_wave_does_not_overflow),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
