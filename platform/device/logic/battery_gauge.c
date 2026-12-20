#include "device/battery_gauge.h"

#include <stddef.h>

enum {
    FULL_SCALE_MILLIVOLTS = 5000,
    ADC_STEPS = 1024,
    CHARGING_OFFSET_MILLIVOLTS = 50
};

typedef struct CurvePoint {
    uint16_t millivolts;
    uint8_t percent;
} CurvePoint;

static const CurvePoint CURVE[] = {
    {3450, 0},  {3550, 5},  {3650, 10}, {3710, 20}, {3750, 30}, {3780, 40},
    {3810, 50}, {3860, 60}, {3920, 70}, {3980, 80}, {4060, 90}, {4160, 100},
};

uint32_t battery_millivolts(uint16_t raw)
{
    return (uint32_t)raw * FULL_SCALE_MILLIVOLTS / ADC_STEPS;
}

bool battery_boot_cutoff(uint32_t millivolts, bool usb_power)
{
    return !usb_power && millivolts < BATTERY_BOOT_CUTOFF_MILLIVOLTS;
}

uint8_t battery_percent_for(uint32_t millivolts)
{
    size_t points = sizeof CURVE / sizeof CURVE[0];
    if (millivolts <= CURVE[0].millivolts) {
        return CURVE[0].percent;
    }
    for (size_t index = 1; index < points; index++) {
        CurvePoint low = CURVE[index - 1];
        CurvePoint high = CURVE[index];
        if (millivolts <= high.millivolts) {
            uint32_t within = (millivolts - low.millivolts) *
                              (uint32_t)(high.percent - low.percent) /
                              (uint32_t)(high.millivolts - low.millivolts);
            return (uint8_t)(low.percent + within);
        }
    }
    return CURVE[points - 1].percent;
}

void battery_gauge_init(BatteryGauge *gauge)
{
    *gauge = (BatteryGauge){.count = 0, .next = 0};
}

void battery_gauge_add(BatteryGauge *gauge, uint16_t raw)
{
    gauge->millivolts[gauge->next] = battery_millivolts(raw);
    gauge->next = (gauge->next + 1) % BATTERY_GAUGE_READINGS;
    if (gauge->count < BATTERY_GAUGE_READINGS) {
        gauge->count++;
    }
}

void battery_gauge_restart(BatteryGauge *gauge)
{
    if (gauge->count == 0) {
        return;
    }
    uint32_t latest = (gauge->next + BATTERY_GAUGE_READINGS - 1) % BATTERY_GAUGE_READINGS;
    gauge->millivolts[0] = gauge->millivolts[latest];
    gauge->count = 1;
    gauge->next = 1;
}

bool battery_gauge_known(const BatteryGauge *gauge)
{
    return gauge->count > 0;
}

uint32_t battery_gauge_millivolts(const BatteryGauge *gauge)
{
    if (gauge->count == 0) {
        return 0;
    }
    uint32_t total = 0;
    for (uint32_t index = 0; index < gauge->count; index++) {
        total += gauge->millivolts[index];
    }
    return total / gauge->count;
}

uint32_t battery_gauge_recent_millivolts(const BatteryGauge *gauge)
{
    uint32_t count =
        gauge->count < BATTERY_RECENT_READINGS ? gauge->count : BATTERY_RECENT_READINGS;
    if (count == 0) {
        return 0;
    }
    uint32_t total = 0;
    for (uint32_t back = 1; back <= count; back++) {
        total += gauge->millivolts[(gauge->next + BATTERY_GAUGE_READINGS - back) %
                                   BATTERY_GAUGE_READINGS];
    }
    return total / count;
}

uint8_t battery_gauge_percent(const BatteryGauge *gauge, bool charging)
{
    uint32_t millivolts = battery_gauge_millivolts(gauge);
    if (!charging) {
        return battery_percent_for(millivolts);
    }
    millivolts =
        millivolts > CHARGING_OFFSET_MILLIVOLTS ? millivolts - CHARGING_OFFSET_MILLIVOLTS : 0;
    uint8_t percent = battery_percent_for(millivolts);
    return percent < BATTERY_CHARGING_MAX_PERCENT ? percent : BATTERY_CHARGING_MAX_PERCENT;
}

void battery_display_init(BatteryDisplay *display)
{
    *display = (BatteryDisplay){.shown_known = false};
}

static bool waited(const BatteryDisplay *display, uint32_t now_ms, uint32_t wait_ms)
{
    return now_ms - display->since_ms >= wait_ms;
}

uint8_t battery_display_update(BatteryDisplay *display, uint8_t percent, bool usb_power,
                               uint32_t now_ms)
{
    if (!display->shown_known) {
        *display = (BatteryDisplay){.shown_known = true, .shown = percent, .usb_power = usb_power};
        return percent;
    }
    if (usb_power != display->usb_power) {
        display->usb_power = usb_power;
        display->holding = true;
        display->moving = false;
        display->since_ms = now_ms;
    }
    if (display->holding) {
        if (!waited(display, now_ms, BATTERY_DISPLAY_HOLD_MS)) {
            return display->shown;
        }
        display->holding = false;
    }
    bool rising = percent > display->shown;
    uint8_t difference = rising ? percent - display->shown : display->shown - percent;
    if (rising != usb_power && difference > 0) {
        if (difference >= BATTERY_DISPLAY_REVERSE_STEP) {
            display->shown = percent;
        }
        display->moving = false;
        return display->shown;
    }
    if (difference == 0) {
        display->moving = false;
        return display->shown;
    }
    if (!display->moving || display->moving_up != rising) {
        display->moving = true;
        display->moving_up = rising;
        display->since_ms = now_ms;
    } else if (waited(display, now_ms, BATTERY_DISPLAY_STEP_MS)) {
        display->shown = rising ? (uint8_t)(display->shown + 1) : (uint8_t)(display->shown - 1);
        display->since_ms = now_ms;
    }
    return display->shown;
}
