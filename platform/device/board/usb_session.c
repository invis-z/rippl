#include "usb_session.h"

#include <stddef.h>

#include "app/app.h"
#include "board.h"
#include "core/i18n.h"
#include "core/string_builder.h"
#include "device/block_device.h"
#include "device/usb_fallback.h"
#include "device/vbus_debounce.h"
#include "emmc.h"
#include "hal/clock.h"
#include "hal/display.h"
#include "hal/input.h"
#include "hal/system.h"
#include "sd.h"
#include "usb.h"
#include "usb_report.h"
#include "usb_stack.h"
#include "usb_storage_device.h"

enum {
    HOST_TIMEOUT_MS = 5000,
    LAST_REPLY_TIMEOUT_MS = 200,
    COUNTER_REFRESH_MS = 1000,
    COUNTER_TEXT_CAPACITY = 48,
    MESSAGE_CAPACITY = 192,
    STATUS_REFRESH_MS = 5000,
    SERIAL_DIGITS = 8,
    INTERNAL_LUN = 0,
    CARD_LUN = 1,
    LUN_COUNT = 2,
    WORKING_COMMANDS = 2,
    SCREEN_DARK_MS = 30000,
    SUSPEND_QUIET_MS = 200,
    UNPLUG_NOTICE_MS = 10000
};

static UsbShared *shared;
static bool card_present;
static UsbStorage storage;
static char serial_number[SERIAL_DIGITS + 1];
static bool full_speed;
static const char *connected_message = "";
static UsbFallback fallback;
static VbusDebounce vbus;
static SdHealth card_at_start;
static bool screen_dark;
static bool host_suspended;
static uint32_t shown_ms;
static char shown_title[COUNTER_TEXT_CAPACITY];
static char shown_message[MESSAGE_CAPACITY];
static uint32_t screen_used_ms;

static void serial_text(uint32_t serial, char *text)
{
    static const char DIGITS[] = "0123456789ABCDEF";
    for (int index = 0; index < SERIAL_DIGITS; index++) {
        text[index] = DIGITS[(serial >> (28 - 4 * index)) & 0xFu];
    }
    text[SERIAL_DIGITS] = '\0';
}

static void prepare_port(void)
{
    serial_text(shared->internal.serial, serial_number);
    full_speed = !shared->link.high_speed_allowed;
}

static void prepare_luns(void)
{
    BlockDevice card;
    card_at_start = sd_health();
    bool card_ready = sd_prepare(&card);
    UsbStorageLun luns[LUN_COUNT] = {
        {emmc_volume_read, emmc_volume_write, NULL, shared->internal.layout.volume_sectors,
         shared->report.internal_ready, "Internal storage"},
        {sd_read, sd_write, NULL, sd_sector_count(), card_ready, "SD card"},
    };
    card_present = card_ready;
    usb_storage_init(&storage, luns, LUN_COUNT);
}

static void finish_last_reply(void)
{
    uint32_t start = hal_clock_milliseconds();
    while (hal_clock_milliseconds() - start < LAST_REPLY_TIMEOUT_MS) {
        usb_storage_device_task();
    }
}

static void append_count(StringBuilder *builder, char label, uint32_t value)
{
    string_builder_append_char(builder, label);
    string_builder_append_unsigned(builder, value);
    string_builder_append_char(builder, ' ');
}

static void light_screen(void)
{
    screen_used_ms = hal_clock_milliseconds();
    if (screen_dark) {
        screen_dark = false;
        hal_display_set_power(true);
    }
}

static void dim_when_idle(void)
{
    HalKeyTransition transition;
    bool pressed = false;
    while (hal_input_next_transition(&transition)) {
        pressed = pressed || transition.pressed;
    }
    if (pressed) {
        light_screen();
    } else if (!screen_dark && hal_clock_milliseconds() - screen_used_ms >= SCREEN_DARK_MS) {
        screen_dark = true;
        hal_display_set_power(false);
    }
}

static void show(const char *title, const char *message)
{
    StringBuilder top = string_builder_make(shown_title, sizeof shown_title);
    string_builder_append(&top, title);
    StringBuilder line = string_builder_make(shown_message, sizeof shown_message);
    string_builder_append(&line, message);
    shown_ms = hal_clock_milliseconds();
    app_show_usb_notice(shown_title, shown_message);
}

static void refresh_status(void)
{
    if (!screen_dark && hal_clock_milliseconds() - shown_ms >= STATUS_REFRESH_MS) {
        shown_ms = hal_clock_milliseconds();
        app_show_usb_notice(shown_title, shown_message);
    }
}

static void show_storage(const char *message)
{
    char title[COUNTER_TEXT_CAPACITY];
    StringBuilder top = string_builder_make(title, sizeof title);
    string_builder_append(&top, "USB ");
    string_builder_append(&top, i18n_text(STR_SETTINGS_STORAGE));
    show(title, message);
}

static void show_counters(UsbStorageStats stats)
{
    light_screen();
    char title[COUNTER_TEXT_CAPACITY];
    char message[COUNTER_TEXT_CAPACITY];
    StringBuilder top = string_builder_make(title, sizeof title);
    string_builder_append(&top, "USB ");
    append_count(&top, 'R', stats.sectors_read);
    append_count(&top, 'W', stats.sectors_written);
    append_count(&top, 'E', stats.read_failures + stats.write_failures);
    StringBuilder line = string_builder_make(message, sizeof message);
    string_builder_append(&line, connected_message);
    show(title, message);
}

static bool stats_changed(UsbStorageStats now, UsbStorageStats shown)
{
    return now.write_failures != shown.write_failures || now.read_failures != shown.read_failures;
}

static bool session_works(void)
{
    return usb_storage_device_mounted() && usb_storage_stats(&storage).commands >= WORKING_COMMANDS;
}

static void fall_back_to_full_speed(void)
{
    shared->high_speed_failed = true;
    full_speed = true;
    usb_stack_use_full_speed();
}

static UsbSessionEnd serve(void)
{
    UsbStorageStats shown = usb_storage_stats(&storage);
    uint32_t refreshed = hal_clock_milliseconds();
    host_suspended = false;
    bool suspending = false;
    uint32_t suspended_since = 0;
    light_screen();
    for (;;) {
        bool vbus_now = usb_vbus_present();
        uint32_t now = hal_clock_milliseconds();
        if (!vbus_debounce_present(&vbus, vbus_now, now)) {
            break;
        }
        if (vbus_now && usb_storage_device_suspended()) {
            if (!suspending) {
                suspending = true;
                suspended_since = now;
            } else if (now - suspended_since >= SUSPEND_QUIET_MS) {
                host_suspended = true;
            }
        } else if (vbus_now) {
            suspending = false;
            host_suspended = false;
        }
        if (now - refreshed >= COUNTER_REFRESH_MS &&
            stats_changed(usb_storage_stats(&storage), shown)) {
            shown = usb_storage_stats(&storage);
            show_counters(shown);
            refreshed = hal_clock_milliseconds();
        }
        usb_storage_device_task();
        board_display_service();
        dim_when_idle();
        refresh_status();
        if (usb_fallback_due(&fallback, session_works(), hal_clock_milliseconds())) {
            fall_back_to_full_speed();
        }
        if (usb_storage_finished(&storage)) {
            finish_last_reply();
            return USB_SESSION_EJECTED;
        }
    }
    return USB_SESSION_UNPLUGGED;
}

static HalUsbEnd hal_end(UsbSessionEnd end)
{
    if (end == USB_SESSION_EJECTED) {
        return HAL_USB_END_EJECTED;
    }
    return end == USB_SESSION_UNPLUGGED ? HAL_USB_END_UNPLUGGED : HAL_USB_END_NO_HOST;
}

static void remember_session(UsbSessionEnd end)
{
    UsbStorageStats stats = usb_storage_stats(&storage);
    SdHealth card = sd_health();
    bool card_failed = card.failures != card_at_start.failures;
    shared->last_session =
        (HalUsbLast){.end = hal_end(end),
                     .left_mounted = usb_storage_left_mounted(&storage),
                     .internal_written = stats.lun_sectors_written[INTERNAL_LUN],
                     .card_written = stats.lun_sectors_written[CARD_LUN],
                     .writes_after_eject = stats.writes_after_eject,
                     .internal_errors = stats.lun_failures[INTERNAL_LUN],
                     .card_errors = stats.lun_failures[CARD_LUN],
                     .card_retries = card.retry.retries - card_at_start.retry.retries,
                     .card_starts = card.starts - card_at_start.starts,
                     .card_step = card_failed ? (uint8_t)card.failure.step : 0,
                     .card_interrupts = card_failed ? card.failure.interrupts : 0,
                     .host_resets = usb_storage_device_host_resets(),
                     .vbus_dips = vbus.dips,
                     .fell_back = fallback.fired,
                     .full_speed = full_speed};
}

static bool wait_for_host(void)
{
    uint32_t start = hal_clock_milliseconds();
    while (hal_clock_milliseconds() - start < HOST_TIMEOUT_MS && usb_vbus_present()) {
        usb_storage_device_task();
        if (usb_storage_device_host_seen()) {
            return true;
        }
    }
    return false;
}

static UsbSessionEnd run(void)
{
    show_storage(i18n_text(STR_USB_STARTING));
    vbus_debounce_start(&vbus);
    fallback = (UsbFallback){.watching = false};
    prepare_port();
    prepare_luns();
    usb_silence_audio();
    usb_storage_device_start(&storage, serial_number, !full_speed);
    UsbSessionEnd end = USB_SESSION_NO_HOST;
    if (wait_for_host()) {
        usb_fallback_start(&fallback, !full_speed, hal_clock_milliseconds());
        connected_message =
            i18n_text(card_present ? STR_USB_CONNECTED_EJECT_BOTH : STR_USB_CONNECTED_EJECT_ONE);
        show_storage(connected_message);
        end = serve();
        light_screen();
    }
    usb_storage_device_stop();
    usb_session_stop_listening();
    remember_session(end);
    return end;
}

static bool card_changed(void)
{
    UsbStorageStats stats = usb_storage_stats(&storage);
    return stats.lun_sectors_written[CARD_LUN] > 0 || stats.lun_sectors_written[INTERNAL_LUN] > 0 ||
           sd_health().starts != card_at_start.starts;
}

UsbStorageOutcome usb_storage_session(UsbShared *state)
{
    shared = state;
    UsbSessionEnd end = run();
    bool cable_back = end == USB_SESSION_UNPLUGGED && usb_vbus_present();
    bool written =
        shared->last_session.card_written > 0 || shared->last_session.internal_written > 0;
    if (end == USB_SESSION_UNPLUGGED && !cable_back && shared->last_session.left_mounted != 0 &&
        written && !host_suspended) {
        app_show_notice(i18n_text(STR_USB_UNPLUGGED_TITLE), i18n_text(STR_USB_UNPLUGGED_MESSAGE));
        board_wait_for_key(UNPLUG_NOTICE_MS);
    }
    return (UsbStorageOutcome){.cable_back = cable_back, .card_changed = card_changed()};
}
