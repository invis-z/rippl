#include <string.h>

#include "check.h"
#include "clock_store.h"
#include "fake_hal.h"

enum {
    START_MS = 1000,
    TEN_MINUTES_MS = 10 * 60 * 1000,
    UNIX_2026_11_05_NOON = 1793880000,
    PLUS_ONE_HOUR = 60,
    SECONDS_PER_HOUR = 3600
};

static ClockStore store;
static Settings settings;

static HalTime chip_at(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute,
                       uint8_t second)
{
    return (HalTime){.present = true,
                     .valid = true,
                     .year = year,
                     .month = month,
                     .day = day,
                     .hour = hour,
                     .minute = minute,
                     .second = second};
}

static void start(void)
{
    fake_hal_reset();
    settings = settings_defaults();
    store = (ClockStore){0};
}

static WallCivil now_at(uint32_t now_ms)
{
    WallCivil civil = {0};
    CHECK(clock_store_now(&store, now_ms, &civil));
    return civil;
}

static void a_valid_chip_sets_the_clock_at_start(void)
{
    start();
    fake_hal_set_time(chip_at(2026, 11, 5, 12, 0, 30));
    clock_store_start(&store, &settings, START_MS);
    CHECK(store.chip_answered);
    CHECK(store.chip_valid);
    CHECK(store.clock.known);
    WallCivil civil = now_at(START_MS + 90 * 1000);
    CHECK_EQUAL(2026, civil.year);
    CHECK_EQUAL(11, civil.month);
    CHECK_EQUAL(5, civil.day);
    CHECK_EQUAL(12, civil.hour);
    CHECK_EQUAL(2, civil.minute);
    CHECK_EQUAL(0, civil.second);
}

static void a_chip_that_lost_power_leaves_the_clock_unknown(void)
{
    start();
    HalTime chip = chip_at(2025, 5, 7, 4, 37, 22);
    chip.valid = false;
    chip.low_voltage = true;
    fake_hal_set_time(chip);
    clock_store_start(&store, &settings, START_MS);
    WallCivil civil;
    CHECK(store.chip_answered);
    CHECK(!store.chip_valid);
    CHECK(!clock_store_now(&store, START_MS, &civil));
}

static uint32_t day_of(uint32_t year, uint32_t month, uint32_t day)
{
    return wall_clock_days_from_civil(year, month, day);
}

static void a_chip_dated_before_the_firmware_build_is_not_trusted(void)
{
    start();
    fake_hal_set_build_day(day_of(2026, 11, 1));
    fake_hal_set_time(chip_at(2026, 1, 14, 9, 0, 0));
    clock_store_start(&store, &settings, START_MS);
    WallCivil civil;
    CHECK(store.chip_answered);
    CHECK(!store.chip_valid);
    CHECK(!clock_store_now(&store, START_MS, &civil));
}

static void a_chip_from_the_day_before_the_build_on_is_used(void)
{
    start();
    fake_hal_set_build_day(day_of(2026, 11, 1));
    fake_hal_set_time(chip_at(2026, 10, 31, 23, 0, 0));
    clock_store_start(&store, &settings, START_MS);
    CHECK(store.chip_valid);
    CHECK_EQUAL(31, now_at(START_MS).day);
    fake_hal_set_time(chip_at(2026, 10, 30, 23, 59, 0));
    store = (ClockStore){0};
    clock_store_start(&store, &settings, START_MS);
    CHECK(!store.chip_valid);
}

static void setting_the_time_by_hand_wins_over_an_early_chip(void)
{
    start();
    fake_hal_set_build_day(day_of(2026, 11, 1));
    fake_hal_set_time(chip_at(2026, 1, 14, 9, 0, 0));
    clock_store_start(&store, &settings, START_MS);
    WallCivil wanted = {2026, 11, 6, 20, 15, 0};
    CHECK(clock_store_set(&store, &settings, &wanted, WALL_CLOCK_ZONE_UTC, START_MS));
    clock_store_step(&store, START_MS + TEN_MINUTES_MS);
    CHECK(store.chip_valid);
    WallCivil civil = now_at(START_MS + TEN_MINUTES_MS);
    CHECK_EQUAL(11, civil.month);
    CHECK_EQUAL(6, civil.day);
    CHECK_EQUAL(20, civil.hour);
}

static void a_silent_chip_leaves_the_clock_unknown(void)
{
    start();
    clock_store_start(&store, &settings, START_MS);
    WallCivil civil;
    CHECK(!store.chip_answered);
    CHECK(!clock_store_now(&store, START_MS, &civil));
    CHECK_EQUAL(1, fake_hal_time_read_count());
}

static void the_chip_is_read_again_every_ten_minutes(void)
{
    start();
    fake_hal_set_time(chip_at(2026, 11, 5, 12, 0, 0));
    clock_store_start(&store, &settings, START_MS);
    CHECK_EQUAL(1, fake_hal_time_read_count());
    clock_store_step(&store, START_MS + TEN_MINUTES_MS - 1);
    CHECK_EQUAL(1, fake_hal_time_read_count());
    fake_hal_set_time(chip_at(2026, 11, 5, 12, 11, 0));
    clock_store_step(&store, START_MS + TEN_MINUTES_MS);
    CHECK_EQUAL(2, fake_hal_time_read_count());
    CHECK_EQUAL(11, now_at(START_MS + TEN_MINUTES_MS).minute);
    clock_store_wake(&store, START_MS + TEN_MINUTES_MS);
    clock_store_step(&store, START_MS + TEN_MINUTES_MS + 1);
    CHECK_EQUAL(3, fake_hal_time_read_count());
}

static void a_software_clock_keeps_running_when_the_chip_stops_answering(void)
{
    start();
    fake_hal_set_time(chip_at(2026, 11, 5, 12, 0, 0));
    clock_store_start(&store, &settings, START_MS);
    fake_hal_set_time((HalTime){.present = false});
    clock_store_step(&store, START_MS + TEN_MINUTES_MS);
    CHECK(!store.chip_answered);
    CHECK_EQUAL(10, now_at(START_MS + TEN_MINUTES_MS).minute);
    clock_store_step(&store, START_MS + 2 * TEN_MINUTES_MS);
    CHECK_EQUAL(20, now_at(START_MS + 2 * TEN_MINUTES_MS).minute);
}

static void setting_the_time_by_hand_writes_the_chip_and_keeps_the_zone(void)
{
    start();
    fake_hal_set_time((HalTime){.present = true, .low_voltage = true});
    clock_store_start(&store, &settings, START_MS);
    WallCivil wanted = {2026, 2, 28, 23, 59, 0};
    CHECK(clock_store_set(&store, &settings, &wanted, wall_clock_zone_of(330), START_MS));
    CHECK_EQUAL(1, fake_hal_time_write_count());
    CHECK_EQUAL(28, fake_hal_time().day);
    CHECK_EQUAL(6, fake_hal_time().weekday);
    WallCivil civil = now_at(START_MS + 61 * 1000);
    CHECK_EQUAL(3, civil.month);
    CHECK_EQUAL(1, civil.day);
    CHECK_EQUAL(0, civil.hour);
    CHECK_EQUAL(wall_clock_zone_of(330), settings.options[OPTION_TIME_ZONE]);
    uint32_t unix_time = 0;
    CHECK(wall_clock_unix(&store.clock, START_MS, &unix_time));
    CHECK_EQUAL(wall_clock_seconds_of(&wanted) - 330 * 60, unix_time);
}

static void setting_the_time_without_a_chip_still_runs_the_clock(void)
{
    start();
    clock_store_start(&store, &settings, START_MS);
    WallCivil wanted = {2026, 11, 5, 9, 30, 0};
    CHECK(!clock_store_set(&store, &settings, &wanted, WALL_CLOCK_ZONE_UTC, START_MS));
    CHECK_EQUAL(1, fake_hal_time_write_count());
    CHECK(!store.chip_answered);
    CHECK_EQUAL(31, now_at(START_MS + 60 * 1000).minute);
}

static void the_zone_setting_is_taken_from_the_settings_at_start(void)
{
    start();
    settings.options[OPTION_TIME_ZONE] = wall_clock_zone_of(PLUS_ONE_HOUR);
    fake_hal_set_time(chip_at(2026, 11, 5, 13, 0, 0));
    clock_store_start(&store, &settings, START_MS);
    uint32_t unix_time = 0;
    CHECK(wall_clock_unix(&store.clock, START_MS, &unix_time));
    CHECK_EQUAL(UNIX_2026_11_05_NOON, unix_time);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_valid_chip_sets_the_clock_at_start),
        TEST_CASE(a_chip_that_lost_power_leaves_the_clock_unknown),
        TEST_CASE(a_silent_chip_leaves_the_clock_unknown),
        TEST_CASE(a_chip_dated_before_the_firmware_build_is_not_trusted),
        TEST_CASE(a_chip_from_the_day_before_the_build_on_is_used),
        TEST_CASE(setting_the_time_by_hand_wins_over_an_early_chip),
        TEST_CASE(the_chip_is_read_again_every_ten_minutes),
        TEST_CASE(a_software_clock_keeps_running_when_the_chip_stops_answering),
        TEST_CASE(setting_the_time_by_hand_writes_the_chip_and_keeps_the_zone),
        TEST_CASE(setting_the_time_without_a_chip_still_runs_the_clock),
        TEST_CASE(the_zone_setting_is_taken_from_the_settings_at_start),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
