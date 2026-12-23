#include "clock_store.h"

#include <stddef.h>

#include "hal/system.h"
#include "hal/time.h"

_Static_assert((int)TIME_ZONE_OPTION_COUNT == (int)WALL_CLOCK_ZONE_COUNT,
               "the time zone setting counts every zone step and unset");

enum {
    SECONDS_PER_MINUTE = 60,
    BUILD_SLACK_DAYS = 1
};

static const DaylightRule *active_rule(const ClockStore *store)
{
    if (store->daylight == DAYLIGHT_CHOICE_OFF || store->daylight >= DAYLIGHT_CHOICE_COUNT) {
        return NULL;
    }
    return daylight_region_rule((DaylightRegion)(store->daylight - DAYLIGHT_CHOICE_EUROPE));
}

static int32_t shift_of(const ClockStore *store, uint32_t standard_seconds)
{
    return daylight_shift_seconds(active_rule(store), standard_seconds,
                                  wall_clock_zone_minutes(store->clock.zone));
}

static uint32_t shown_of(const ClockStore *store, uint32_t standard_seconds)
{
    return standard_seconds + (uint32_t)shift_of(store, standard_seconds);
}

static uint32_t standard_of(const ClockStore *store, uint32_t shown_seconds)
{
    const DaylightRule *rule = active_rule(store);
    if (rule == NULL) {
        return shown_seconds;
    }
    uint32_t summer = shown_seconds - (uint32_t)(rule->save_minutes * SECONDS_PER_MINUTE);
    return shift_of(store, summer) != 0 ? summer : shown_seconds;
}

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
    store->daylight = settings->options[OPTION_DAYLIGHT];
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

static void use_daylight(ClockStore *store, Settings *settings, uint8_t choice)
{
    settings->options[OPTION_DAYLIGHT] = choice;
    store->daylight = choice;
}

bool clock_store_set(ClockStore *store, Settings *settings, const WallCivil *civil, uint8_t zone,
                     uint32_t now_ms)
{
    store->clock.zone = zone;
    return adopt(store, settings, standard_of(store, wall_clock_seconds_of(civil)), zone, now_ms);
}

bool clock_store_sync(ClockStore *store, Settings *settings, uint32_t unix_time,
                      int32_t offset_minutes, uint32_t now_ms)
{
    store->clock.zone = wall_clock_zone_of(offset_minutes);
    uint32_t shown = unix_time + (uint32_t)(offset_minutes * SECONDS_PER_MINUTE);
    uint32_t standard = standard_of(store, shown);
    int32_t minutes = (int32_t)(standard - unix_time) / SECONDS_PER_MINUTE;
    return adopt(store, settings, standard, wall_clock_zone_of(minutes), now_ms);
}

bool clock_store_set_daylight(ClockStore *store, Settings *settings, uint8_t choice,
                              uint32_t now_ms)
{
    if (choice >= DAYLIGHT_CHOICE_COUNT) {
        return false;
    }
    if (!store->clock.known) {
        use_daylight(store, settings, choice);
        return true;
    }
    uint32_t standard = wall_clock_local(&store->clock, now_ms);
    uint32_t shown = shown_of(store, standard);
    use_daylight(store, settings, choice);
    uint32_t moved = standard_of(store, shown);
    if (moved == standard) {
        return true;
    }
    uint8_t zone = store->clock.zone;
    if (zone != WALL_CLOCK_ZONE_UNSET) {
        int32_t minutes = (int32_t)(moved - standard) / SECONDS_PER_MINUTE;
        zone = wall_clock_zone_of(wall_clock_zone_minutes(zone) + minutes);
    }
    return adopt(store, settings, moved, zone, now_ms);
}

bool clock_store_now(const ClockStore *store, uint32_t now_ms, WallCivil *civil)
{
    if (!store->clock.known) {
        return false;
    }
    wall_clock_civil_of(shown_of(store, wall_clock_local(&store->clock, now_ms)), civil);
    return true;
}
