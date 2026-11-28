#include "clock_store.h"

#include "hal/system.h"
#include "hal/time.h"

_Static_assert((int)TIME_ZONE_OPTION_COUNT == (int)WALL_CLOCK_ZONE_COUNT,
               "the time zone setting counts every zone step and unset");

enum {
    BUILD_SLACK_DAYS = 1
};

static void read_chip(ClockStore *store, uint32_t now_ms)
{
    HalTime time;
    store->chip_answered = hal_time_read(&time);
    store->chip_valid =
        store->chip_answered && time.valid && time.year >= WALL_CLOCK_FIRST_YEAR &&
        time.year <= WALL_CLOCK_LAST_YEAR &&
        wall_clock_days_from_civil(time.year, time.month, time.day) + BUILD_SLACK_DAYS >=
            hal_system_build_day();
    if (store->chip_valid) {
        WallCivil civil = {time.year, time.month, time.day, time.hour, time.minute, time.second};
        wall_clock_set(&store->clock, wall_clock_seconds_of(&civil), now_ms);
    } else if (store->clock.known) {
        wall_clock_set(&store->clock, wall_clock_local(&store->clock, now_ms), now_ms);
    }
    store->next_read_ms = now_ms + CLOCK_READ_INTERVAL_MS;
}

void clock_store_start(ClockStore *store, const Settings *settings, uint32_t now_ms)
{
    if (!store->started) {
        store->started = true;
        store->clock.known = false;
    }
    store->clock.zone = settings->options[OPTION_TIME_ZONE];
    read_chip(store, now_ms);
}

void clock_store_step(ClockStore *store, uint32_t now_ms)
{
    if ((int32_t)(now_ms - store->next_read_ms) >= 0) {
        read_chip(store, now_ms);
    }
}

void clock_store_wake(ClockStore *store, uint32_t now_ms)
{
    store->next_read_ms = now_ms;
}

static bool write_chip(ClockStore *store, uint32_t local_seconds)
{
    WallCivil civil;
    wall_clock_civil_of(local_seconds, &civil);
    HalTime time = {.present = true,
                    .valid = true,
                    .year = civil.year,
                    .month = civil.month,
                    .day = civil.day,
                    .hour = civil.hour,
                    .minute = civil.minute,
                    .second = civil.second,
                    .weekday = wall_clock_weekday(local_seconds)};
    bool written = hal_time_write(&time);
    store->chip_answered = written;
    store->chip_valid = written;
    return written;
}

static bool adopt(ClockStore *store, Settings *settings, uint32_t local_seconds, uint8_t zone,
                  uint32_t now_ms)
{
    settings->options[OPTION_TIME_ZONE] = zone;
    store->clock.zone = zone;
    wall_clock_set(&store->clock, local_seconds, now_ms);
    store->next_read_ms = now_ms + CLOCK_READ_INTERVAL_MS;
    return write_chip(store, local_seconds);
}

bool clock_store_set(ClockStore *store, Settings *settings, const WallCivil *civil, uint8_t zone,
                     uint32_t now_ms)
{
    return adopt(store, settings, wall_clock_seconds_of(civil), zone, now_ms);
}

bool clock_store_now(const ClockStore *store, uint32_t now_ms, WallCivil *civil)
{
    if (!store->clock.known) {
        return false;
    }
    wall_clock_civil_of(wall_clock_local(&store->clock, now_ms), civil);
    return true;
}
