#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "core/daylight.h"
#include "core/wall_clock.h"
#include "settings/settings.h"

enum {
    CLOCK_READ_INTERVAL_MS = 10 * 60 * 1000
};

typedef struct ClockStore {
    WallClock clock;
    uint8_t daylight;
    bool started;
    bool chip_answered;
    bool chip_valid;
    uint32_t next_read_ms;
} ClockStore;

void clock_store_start(ClockStore *store, const Settings *settings, uint32_t now_ms);
void clock_store_step(ClockStore *store, uint32_t now_ms);
void clock_store_wake(ClockStore *store, uint32_t now_ms);
bool clock_store_set(ClockStore *store, Settings *settings, const WallCivil *civil, uint8_t zone,
                     uint32_t now_ms);
bool clock_store_sync(ClockStore *store, Settings *settings, uint32_t unix_time,
                      int32_t offset_minutes, uint32_t now_ms);
bool clock_store_set_daylight(ClockStore *store, Settings *settings, uint8_t choice,
                              uint32_t now_ms);
bool clock_store_now(const ClockStore *store, uint32_t now_ms, WallCivil *civil);
