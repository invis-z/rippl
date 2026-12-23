#include "usb_session.h"

#include <stddef.h>

#include "app/app.h"
#include "board.h"
#include "core/i18n.h"
#include "dac_screen.h"
#include "device/usb_audio_sink.h"
#include "device/usb_feedback.h"
#include "hal/audio.h"
#include "hal/clock.h"
#include "hal/display.h"
#include "irq.h"
#include "settings/settings.h"
#include "usb.h"
#include "usb_channel_device.h"
#include "usb_dac_device.h"
#include "usb_dwc2.h"

enum {
    HOST_TIMEOUT_MS = 5000,
    STREAM_IDLE_MS = 100,
    STREAM_QUIET_MS = 10,
    STATS_REFRESH_MS = 1000,
    STATE_REFRESH_MS = 5000,
    REPORT_QUEUE_CAPACITY = 8,
    HIGH_SPEED_LATE_US = 500,
    FULL_SPEED_LATE_US = 4000,
    STREAM_PAUSE_US = 50000
};

static const char TITLE[] = "USB DAC";

static UsbShared *shared;
static UsbAudioSink sink;
static uint32_t open_rate;
static volatile uint32_t last_packet_ms;
static volatile bool receiving;
static volatile bool finished;
static UsbFeedback feedback;
static uint32_t feedback_ms;
static uint32_t late_us;
static uint32_t packet_last_us;
static uint32_t packet_gap_us;
static uint16_t packet_frame;
static uint32_t late_packets;
static uint32_t stream_consumed;
static uint32_t stream_last_position;
static bool playing;
static uint32_t shown_ms;
static uint32_t screen_timeout_ms;
static uint32_t screen_used_ms;
static bool screen_dark;
static bool stats_shown;
static uint32_t output_starts;
static uint32_t output_stops;
static uint32_t format_changes;
static uint32_t loss_last;
static uint32_t loss_longest;
static uint32_t loss_gap_us;
static uint8_t reports[REPORT_QUEUE_CAPACITY];
static uint8_t report_start;
static uint8_t report_count;

static uint32_t consumed_frames(void)
{
    uint32_t position = board_audio_stream_position();
    if (position == BOARD_AUDIO_STREAM_STOPPED) {
        stream_consumed = 0;
        stream_last_position = 0;
        return 0;
    }
    stream_consumed += (position + sink.ring_frames - stream_last_position) % sink.ring_frames;
    stream_last_position = position;
    return stream_consumed;
}

static void restart_position(void)
{
    uint32_t primask = irq_save();
    stream_consumed = 0;
    stream_last_position = 0;
    irq_restore(primask);
}

static void note_loss(void)
{
    uint32_t run = ((uint32_t)packet_frame - sink.last_frame) & USB_AUDIO_SINK_FRAME_MASK;
    if (!sink.frame_known || !sink.playing || run <= 1) {
        return;
    }
    loss_last = run - 1;
    loss_gap_us = packet_gap_us;
    if (loss_last > loss_longest) {
        loss_longest = loss_last;
    }
}

static void time_packet(void)
{
    uint32_t now = hal_clock_microseconds();
    uint32_t gap = now - packet_last_us;
    if (packet_last_us != 0 && gap >= late_us && gap < STREAM_PAUSE_US) {
        late_packets++;
    }
    packet_gap_us = gap;
    packet_last_us = now;
}

static void receive_stream(const uint8_t *bytes, uint32_t length)
{
    time_packet();
    packet_frame = usb_dwc2_frame();
    if (receiving) {
        note_loss();
        last_packet_ms = hal_clock_milliseconds();
        finished = false;
        usb_audio_sink_count_frame(&sink, packet_frame);
        usb_audio_sink_write(&sink, bytes, length, consumed_frames());
    }
}

static void serve_usb(void)
{
    usb_dac_device_task();
}

static void fill_stats(AppDacStats *stats)
{
    UsbDwc2Counters counters = usb_dwc2_counters();
    *stats = (AppDacStats){
        .missed = sink.stats.missed,
        .dropped = sink.stats.dropped,
        .repeated = sink.stats.repeated,
        .restarts = sink.stats.realigned,
        .starts = output_starts,
        .stops = output_stops,
        .formats = format_changes,
        .retries = counters.feedback_retries,
        .control = usb_dac_device_requests(),
        .wrong_slot = counters.wrong_slots,
        .late = late_packets,
        .loss_last = loss_last,
        .loss_longest = loss_longest,
        .loss_gap_us = loss_gap_us,
    };
}

static void show_state(void)
{
    shown_ms = hal_clock_milliseconds();
    if (screen_dark) {
        return;
    }
    AppDacStats stats;
    AppDacView view = {.title = TITLE,
                       .rate = usb_dac_device_rate(),
                       .bits = usb_dac_device_bits(),
                       .volume = shared->dac_volume};
    if (usb_dac_device_sample_bytes() == 0) {
        view.message = i18n_text(STR_USB_CHOOSE_OUTPUT);
    } else if (open_rate == 0) {
        view.message = i18n_text(STR_USB_OUTPUT_FAILED);
    }
    if (stats_shown) {
        fill_stats(&stats);
        view.stats = &stats;
    }
    app_show_dac(&view, dac_screen_draw);
}

static void refresh_state(void)
{
    uint32_t every = stats_shown ? STATS_REFRESH_MS : STATE_REFRESH_MS;
    if (hal_clock_milliseconds() - shown_ms >= every) {
        show_state();
    }
}

static void apply_attenuation(void)
{
    uint8_t player = board_audio_stream_attenuation();
    uint8_t host = usb_dac_device_attenuation();
    uint32_t total = player + (uint32_t)host;
    bool muted = player == USB_AUDIO_SINK_MUTED || host == USB_DAC_MUTED;
    usb_audio_sink_set_attenuation(
        &sink, muted || total >= USB_AUDIO_SINK_MUTED ? USB_AUDIO_SINK_MUTED : (uint8_t)total);
}

static void start_feedback(void)
{
    usb_feedback_start(&feedback, usb_dac_device_rate(), sink.target);
}

static void stop_output(void)
{
    output_stops++;
    bool was_receiving = receiving;
    receiving = false;
    if (playing) {
        board_audio_stream_pause();
        playing = false;
    }
    restart_position();
    usb_audio_sink_start(&sink, usb_dac_device_rate(), usb_dac_device_sample_bytes());
    start_feedback();
    receiving = was_receiving;
}

static void follow_format(void)
{
    format_changes++;
    receiving = false;
    stop_output();
    uint32_t rate = usb_dac_device_rate();
    if (usb_dac_device_sample_bytes() != 0 && rate != open_rate) {
        open_rate = board_audio_stream_open(rate, serve_usb) ? rate : 0;
    }
    apply_attenuation();
    receiving = open_rate != 0 && usb_dac_device_sample_bytes() != 0;
    show_state();
}

static void follow_host(void)
{
    uint8_t changes = usb_dac_device_take_changes();
    if ((changes & USB_DAC_CHANGED_VOLUME) != 0) {
        apply_attenuation();
    }
    if ((changes & USB_DAC_CHANGED_FORMAT) != 0) {
        follow_format();
    }
}

static int32_t quiet_ms(void)
{
    return (int32_t)(hal_clock_milliseconds() - last_packet_ms);
}

static void finish_when_quiet(void)
{
    uint32_t primask = irq_save();
    if (quiet_ms() > STREAM_QUIET_MS) {
        usb_audio_sink_finish(&sink, consumed_frames());
        finished = true;
    }
    irq_restore(primask);
}

static void keep_output(void)
{
    if (playing && quiet_ms() > STREAM_IDLE_MS) {
        stop_output();
    } else if (playing && !finished) {
        finish_when_quiet();
    } else if (!playing && receiving && usb_audio_sink_primed(&sink)) {
        output_starts++;
        playing = board_audio_stream_play();
        usb_audio_sink_set_playing(&sink, playing);
    }
}

static void track_output(void)
{
    uint32_t primask = irq_save();
    (void)consumed_frames();
    irq_restore(primask);
}

static void send_feedback(void)
{
    uint32_t now = hal_clock_milliseconds();
    if (!usb_dac_device_uac2() || usb_dac_device_sample_bytes() == 0 || now == feedback_ms) {
        return;
    }
    feedback_ms = now;
    uint32_t primask = irq_save();
    int32_t fill = playing ? (int32_t)(sink.written - stream_consumed) : (int32_t)sink.target;
    irq_restore(primask);
    usb_dac_device_set_feedback(usb_feedback_value(&feedback, fill));
}

static void step_volume(int step)
{
    int level = shared->dac_volume + step;
    if (level < 0 || level > HAL_AUDIO_VOLUME_MAX) {
        return;
    }
    shared->dac_volume = (uint8_t)level;
    hal_audio_set_volume(shared->dac_volume);
    apply_attenuation();
    show_state();
}

static void queue_report(uint8_t report)
{
    if (report_count + 2 > REPORT_QUEUE_CAPACITY) {
        return;
    }
    reports[(report_start + report_count++) % REPORT_QUEUE_CAPACITY] = report;
    reports[(report_start + report_count++) % REPORT_QUEUE_CAPACITY] = 0;
}

static void send_reports(void)
{
    if (report_count > 0 && usb_dac_device_send_key(reports[report_start])) {
        report_start = (uint8_t)((report_start + 1) % REPORT_QUEUE_CAPACITY);
        report_count--;
    }
}

static void light_screen(bool lit)
{
    screen_used_ms = hal_clock_milliseconds();
    if (screen_dark != lit) {
        return;
    }
    screen_dark = !lit;
    hal_display_set_power(lit);
    if (lit) {
        show_state();
    }
}

static void dim_when_idle(void)
{
    if (!screen_dark && screen_timeout_ms != 0 &&
        hal_clock_milliseconds() - screen_used_ms >= screen_timeout_ms) {
        light_screen(false);
    }
}

static bool user_left(void)
{
    for (;;) {
        AppDacKey key = app_dac_next_key();
        if (key == APP_DAC_KEY_SCREEN) {
            light_screen(screen_dark);
            continue;
        }
        if (key != APP_DAC_KEY_NONE) {
            light_screen(true);
        }
        switch (key) {
        case APP_DAC_KEY_NONE:
        case APP_DAC_KEY_SCREEN:
            return false;
        case APP_DAC_KEY_VOLUME_UP:
            step_volume(1);
            break;
        case APP_DAC_KEY_VOLUME_DOWN:
            step_volume(-1);
            break;
        case APP_DAC_KEY_PLAY_PAUSE:
            queue_report(USB_DAC_PLAY_PAUSE);
            break;
        case APP_DAC_KEY_NEXT:
            queue_report(USB_DAC_NEXT);
            break;
        case APP_DAC_KEY_PREVIOUS:
            queue_report(USB_DAC_PREVIOUS);
            break;
        case APP_DAC_KEY_STATS:
            stats_shown = !stats_shown;
            show_state();
            break;
        case APP_DAC_KEY_LEAVE:
            return true;
        }
    }
}

static UsbChannelAsk serve(void)
{
    UsbChannelAsk ask = USB_CHANNEL_ASK_NOTHING;
    screen_timeout_ms = app_dac_keys_start();
    screen_dark = false;
    screen_used_ms = hal_clock_milliseconds();
    while (usb_vbus_present() && ask == USB_CHANNEL_ASK_NOTHING && !user_left()) {
        dim_when_idle();
        serve_usb();
        hal_audio_service();
        board_display_service();
        follow_host();
        track_output();
        keep_output();
        send_feedback();
        send_reports();
        refresh_state();
        ask = usb_channel_device_ask();
    }
    light_screen(true);
    app_dac_keys_stop();
    return ask;
}

static void start_session(void)
{
    uint32_t frames = 0;
    uint32_t *ring = board_audio_stream_ring(&frames);
    usb_audio_sink_init(&sink, ring, frames);
    open_rate = 0;
    receiving = false;
    playing = false;
    report_count = 0;
    stats_shown = false;
    output_starts = 0;
    output_stops = 0;
    format_changes = 0;
    loss_last = 0;
    loss_longest = 0;
    loss_gap_us = 0;
    late_packets = 0;
    packet_last_us = 0;
    late_us = FULL_SPEED_LATE_US;
    start_feedback();
    if (!shared->dac_volume_known) {
        shared->dac_volume = (uint8_t)SETTINGS_DEFAULT_DAC_VOLUME;
    }
    hal_audio_set_volume(shared->dac_volume);
}

static bool wait_for_host(void)
{
    uint32_t start = hal_clock_milliseconds();
    while (hal_clock_milliseconds() - start < HOST_TIMEOUT_MS && usb_vbus_present()) {
        usb_dac_device_task();
        if (usb_dac_device_host_seen()) {
            late_us = usb_dac_device_uac2() ? HIGH_SPEED_LATE_US : FULL_SPEED_LATE_US;
            return true;
        }
    }
    return false;
}

UsbChannelAsk usb_dac_session(UsbShared *state)
{
    UsbChannelAsk ask = USB_CHANNEL_ASK_NOTHING;
    shared = state;
    app_show_notice(TITLE, i18n_text(STR_USB_STARTING));
    uint8_t level = board_audio_volume_level();
    start_session();
    uint8_t starting_volume = shared->dac_volume;
    usb_power_up();
    usb_dac_device_start(shared->always_uac1, shared->internal.serial, receive_stream);
    if (wait_for_host()) {
        show_state();
        ask = serve();
    }
    receiving = false;
    stop_output();
    board_audio_stream_close();
    hal_audio_set_volume(level);
    usb_dac_device_stop();
    usb_power_down();
    if (shared->dac_volume != starting_volume) {
        app_remember_dac_volume(shared->dac_volume);
    }
    return ask;
}
