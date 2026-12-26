#include "check.h"
#include "device/audio_math.h"

static void the_i2c_divider_matches_the_boot_clock_value(void)
{
    CHECK_EQUAL(0x000E000Eu, i2c_clock_divider(24000000, 100));
}

static void the_i2c_divider_follows_pclk(void)
{
    CHECK_EQUAL(0x001D001Du, i2c_clock_divider(48000000, 100));
    CHECK_EQUAL(0x001F001Eu, i2c_clock_divider(50000000, 100));
}

static void the_i2s_divider_rounds(void)
{
    CHECK_EQUAL(3, i2s_divider_rounded(11288960, 44100));
    CHECK_EQUAL(3, i2s_divider_rounded(12288000, 48000));
    CHECK_EQUAL(0, i2s_divider_rounded(11288960, 176400));
}

static void the_i2s_clock_register_holds_the_divider(void)
{
    CHECK_EQUAL(0x00023F3Fu, i2s_clock_register(2));
    CHECK_EQUAL(0x00033F3Fu, i2s_clock_register(3));
}

static void tracks_in_one_folder_share_it(void)
{
    CHECK(audio_same_folder("/Music/Album/01.flac", "/Music/Album/02.flac"));
    CHECK(audio_same_folder("/Music/Album/01.flac", "/Music/Album/01.flac"));
    CHECK(audio_same_folder("/a.flac", "/b.mp3"));
}

static void tracks_in_other_folders_do_not(void)
{
    CHECK(!audio_same_folder("/Music/A/01.flac", "/Music/AB/01.flac"));
    CHECK(!audio_same_folder("/Music/A/01.flac", "/Music/A/Disc 2/01.flac"));
    CHECK(!audio_same_folder("/Music/A/Disc 2/01.flac", "/Music/A/01.flac"));
    CHECK(!audio_same_folder("/Music/A/01.flac", "/Music/B/01.flac"));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(the_i2c_divider_matches_the_boot_clock_value),
        TEST_CASE(the_i2c_divider_follows_pclk),
        TEST_CASE(the_i2s_divider_rounds),
        TEST_CASE(the_i2s_clock_register_holds_the_divider),
        TEST_CASE(tracks_in_one_folder_share_it),
        TEST_CASE(tracks_in_other_folders_do_not),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
