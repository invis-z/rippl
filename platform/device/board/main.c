#include <stdbool.h>

#include "app/app.h"
#include "board.h"
#include "core/i18n.h"
#include "core/string_builder.h"
#include "device/battery_gauge.h"
#include "device/sleep_meter.h"
#include "emmc.h"
#include "hal/clock.h"
#include "hal/power.h"
#include "hal/system.h"
#include "overlay.h"
#include "storage_reset.h"
#include "usb.h"
#include "usb_session.h"

enum {
    START_CLOCK_MHZ = 96,
    HOST_WAIT_MS = 2500,
    ASK_TIMEOUT_MS = 5000,
    EMPTY_NOTICE_MS = 2000,
    BACKUP_NOTICE_MS = 10000,
    NUMBER_CAPACITY = 4,
    BACKUP_TEXT_CAPACITY = 256,
    DARK_PASS_MS = 4,
    USB_CHOICE_STORAGE = 0,
    USB_CHOICE_DAC = 1,
    USB_CHOICE_UPDATE = 2,
    USB_CHOICE_COUNT = 3,
    USB_CHOICE_BACK = 3
};

typedef enum UsbState {
    USB_STATE_UNPLUGGED,
    USB_STATE_LISTENING,
    USB_STATE_ASKING,
    USB_STATE_CONNECTED,
    USB_STATE_CHARGER
} UsbState;

static const StringId USB_CHOICES[USB_CHOICE_COUNT] = {STR_SETTINGS_STORAGE, STR_SETTINGS_DAC,
                                                       STR_USB_UPDATE_FIRMWARE};

static UsbState usb_state;
static uint32_t listen_started_ms;
static HalUsbMode usb_mode;
static bool usb_prompt;
static const ChannelOverlayEntry *channel;
static bool usb_settled;
static bool card_offered;
static SleepMeter sleep_meter;
static uint8_t dark_sleep_percent;
static bool resume_storage;

void hal_system_set_usb_mode(HalUsbMode mode)
{
    usb_mode = mode;
}

void hal_system_set_usb_prompt(bool ask)
{
    usb_prompt = ask;
}

static int saved_choice(void)
{
    switch (usb_mode) {
    case HAL_USB_MODE_DAC:
        return USB_CHOICE_DAC;
    default:
        return USB_CHOICE_STORAGE;
    }
}

bool board_usb_listening(void)
{
    return channel != NULL;
}

static void raise_clock_for_usb(void)
{
    if (hal_system_clock_mhz() < START_CLOCK_MHZ) {
        hal_system_set_clock_mhz(START_CLOCK_MHZ);
    }
}

static bool start_channel(void)
{
    raise_clock_for_usb();
    const UsbShared *shared = usb_session_shared();
    channel = board_channel_overlay_load();
    if (channel == NULL) {
        return false;
    }
    channel->start(shared);
    return true;
}

static void stop_channel(void)
{
    if (channel != NULL) {
        channel->stop();
        channel = NULL;
        hal_system_drop_code();
    }
}

void board_usb_make_room(void)
{
    if (channel != NULL) {
        stop_channel();
        usb_settled = usb_settled || usb_state == USB_STATE_CONNECTED;
        usb_state = USB_STATE_UNPLUGGED;
    }
}

static const UsbOverlayEntry *load_usb_code(void)
{
    app_release_audio();
    board_audio_shut_down();
    const UsbOverlayEntry *entry = board_usb_overlay_load();
    if (entry != NULL && entry->magic == USB_OVERLAY_MAGIC) {
        return entry;
    }
    hal_system_drop_code();
    app_show_notice("USB", i18n_text(STR_USB_NO_MODULE));
    board_wait_for_key(0);
    return NULL;
}

static void run_storage_session(const UsbOverlayEntry *usb)
{
    UsbStorageOutcome outcome = usb->storage(usb_session_shared());
    hal_system_drop_code();
    if (outcome.card_changed) {
        storage_reset();
        app_start();
        app_request_rescan_if_music_changed();
    }
    resume_storage = outcome.cable_back;
}

static UsbChannelAsk run_dac_session(const UsbOverlayEntry *usb)
{
    UsbChannelAsk ask = usb->dac(usb_session_shared());
    hal_system_drop_code();
    return ask;
}

static UsbChannelAsk run_session(UsbChannelAsk mode)
{
    board_stall_pause(true);
    raise_clock_for_usb();
    const UsbOverlayEntry *usb = load_usb_code();
    UsbChannelAsk ask = USB_CHANNEL_ASK_NOTHING;
    if (usb != NULL && mode == USB_CHANNEL_ASK_DAC) {
        ask = run_dac_session(usb);
    } else if (usb != NULL) {
        run_storage_session(usb);
    }
    app_wake();
    board_stall_pause(false);
    return ask;
}

static void restart_to_update(void)
{
    app_release_audio();
    board_audio_shut_down();
    board_backlight_off();
    board_bluetooth_off();
    board_start_record_power_off();
    board_restart_to_recovery();
}

static void switch_to(UsbChannelAsk ask)
{
    stop_channel();
    while (ask == USB_CHANNEL_ASK_STORAGE || ask == USB_CHANNEL_ASK_DAC) {
        ask = run_session(ask);
    }
    if (ask == USB_CHANNEL_ASK_UPDATE) {
        restart_to_update();
    }
    usb_settled = true;
    usb_state = USB_STATE_UNPLUGGED;
}

static UsbChannelAsk ask_of(int choice)
{
    static const UsbChannelAsk ASKS[USB_CHOICE_COUNT + 1] = {
        USB_CHANNEL_ASK_STORAGE, USB_CHANNEL_ASK_DAC, USB_CHANNEL_ASK_UPDATE,
        USB_CHANNEL_ASK_CONNECTED};
    return ASKS[choice];
}

static void start_asking(void)
{
    card_offered = board_card_present();
    int first = card_offered ? USB_CHOICE_STORAGE : USB_CHOICE_DAC;
    int current = saved_choice() >= first ? saved_choice() - first : 0;
    app_choice_show(i18n_text(STR_USB_PROMPT_TITLE), USB_CHOICES + first, USB_CHOICE_COUNT - first,
                    current, USB_CHOICE_BACK - first);
    usb_state = USB_STATE_ASKING;
}

static void meet_computer(void)
{
    if (usb_settled) {
        usb_state = USB_STATE_CONNECTED;
    } else if (usb_prompt) {
        start_asking();
    } else if (board_card_present()) {
        switch_to(ask_of(saved_choice()));
    } else {
        usb_state = USB_STATE_CONNECTED;
    }
}

static void keep_listening(void)
{
    (void)channel->service();
    if (channel->host_seen()) {
        meet_computer();
    } else if (hal_clock_milliseconds() - listen_started_ms >= HOST_WAIT_MS) {
        stop_channel();
        usb_state = USB_STATE_CHARGER;
    }
}

static void start_listening(void)
{
    if (resume_storage) {
        resume_storage = false;
        switch_to(USB_CHANNEL_ASK_STORAGE);
        return;
    }
    usb_state = start_channel() ? USB_STATE_LISTENING : USB_STATE_CHARGER;
    listen_started_ms = hal_clock_milliseconds();
}

static void carry_out(UsbChannelAsk ask)
{
    if (ask == USB_CHANNEL_ASK_NOTHING) {
        return;
    }
    if (usb_state == USB_STATE_ASKING) {
        app_choice_close();
        app_wake();
        usb_state = USB_STATE_CONNECTED;
    }
    if (ask == USB_CHANNEL_ASK_RESCAN) {
        app_request_rescan();
    } else if (ask != USB_CHANNEL_ASK_CONNECTED) {
        switch_to(ask);
    }
}

static UsbChannelAsk answer(void)
{
    int choice = app_choice_step();
    bool timed_out =
        card_offered && hal_clock_milliseconds() - app_choice_active_ms() >= ASK_TIMEOUT_MS;
    if (choice >= 0) {
        return ask_of(card_offered ? choice : choice + USB_CHOICE_DAC);
    }
    return timed_out ? ask_of(saved_choice()) : USB_CHANNEL_ASK_NOTHING;
}

static void unplug(void)
{
    if (usb_state == USB_STATE_ASKING) {
        app_choice_close();
    }
    stop_channel();
    resume_storage = false;
    usb_settled = false;
    usb_state = USB_STATE_UNPLUGGED;
}

static void check_usb(void)
{
    if (!usb_vbus_present()) {
        unplug();
    } else if (usb_state == USB_STATE_UNPLUGGED) {
        start_listening();
    } else if (usb_state == USB_STATE_LISTENING) {
        keep_listening();
    } else if (usb_state == USB_STATE_CONNECTED) {
        carry_out(channel->service());
    } else if (usb_state == USB_STATE_ASKING) {
        UsbChannelAsk asked = channel->service();
        carry_out(asked != USB_CHANNEL_ASK_NOTHING ? asked : answer());
    }
}

static void switch_off_when_empty(uint32_t boot_millivolts)
{
    if (!battery_boot_cutoff(boot_millivolts, usb_vbus_present())) {
        return;
    }
    app_show_notice("Battery low", "Charge the player to turn it on");
    board_delay_ms(EMPTY_NOTICE_MS);
    hal_power_off();
}

static void doze(void)
{
    uint32_t before_us = hal_clock_microseconds();
    __asm__ volatile("wfi" ::: "memory");
    sleep_meter_slept(&sleep_meter, hal_clock_microseconds() - before_us);
}

static bool dark_pass_over(uint32_t pass_started_ms)
{
    return hal_clock_milliseconds() - pass_started_ms >= DARK_PASS_MS || board_input_pending() ||
           usb_state == USB_STATE_LISTENING;
}

static void sleep_while_idle(uint32_t pass_started_ms)
{
    sleep_meter_advance(&sleep_meter, hal_clock_microseconds());
    if (!board_display_lit()) {
        dark_sleep_percent = sleep_meter_percent(&sleep_meter);
        do {
            doze();
        } while (!dark_pass_over(pass_started_ms));
    } else if (app_idle()) {
        doze();
    }
}

uint8_t board_sleep_percent(void)
{
    return sleep_meter_percent(&sleep_meter);
}

uint8_t board_dark_sleep_percent(void)
{
    return dark_sleep_percent;
}

static void tell_when_started_from_backup(void)
{
    BootHandoff handoff = board_boot_handoff();
    if (!handoff.fell_back) {
        return;
    }
    char number[NUMBER_CAPACITY];
    StringBuilder digits = string_builder_make(number, sizeof number);
    string_builder_append_unsigned(&digits, (uint32_t)handoff.slot_a_fault);
    char text[BACKUP_TEXT_CAPACITY];
    StringBuilder builder = string_builder_make(text, sizeof text);
    const char *arguments[] = {number};
    i18n_format(&builder, STR_BOOT_BACKUP_MESSAGE, arguments, 1);
    app_show_notice(i18n_text(STR_BOOT_BACKUP_TITLE), text);
    board_wait_for_key(BACKUP_NOTICE_MS);
    app_wake();
}

void board_main(void)
{
    board_start_record_boot();
    board_stack_paint();
    board_power_hold();
    board_bluetooth_off();
    board_clock_record_boot();
    board_clock_start();
    sleep_meter_init(&sleep_meter, hal_clock_microseconds());
    board_stall_pause(true);
    hal_system_set_clock_mhz(START_CLOCK_MHZ);
    board_watchdog_start();
    EmmcInfo storage;
    if (!emmc_start(&storage)) {
        board_restart_to_recovery();
    }
    uint32_t boot_millivolts = battery_millivolts(board_battery_boot_reading());
    board_input_start();
    board_display_start();
    board_glyphs_start();
    switch_off_when_empty(boot_millivolts);
    app_start();
    tell_when_started_from_backup();
    app_show_splash();
    board_stall_pause(false);
    for (;;) {
        uint32_t pass_started_ms = hal_clock_milliseconds();
        board_stall_beat();
        if (usb_state != USB_STATE_ASKING) {
            app_step();
        }
        board_display_service();
        check_usb();
        sleep_while_idle(pass_started_ms);
    }
}
