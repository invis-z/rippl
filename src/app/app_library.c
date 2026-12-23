#include "app/app.h"

#include "app_state.h"
#include "library/store_layout.h"

enum {
    RESCAN_CANCEL_WINDOW_MS = 3000
};

typedef struct RescanCancelState {
    bool covers;
    bool has_progress;
    bool armed;
    bool confirmed;
    uint32_t armed_ms;
    uint32_t shown_ms;
    uint32_t progress_a;
    uint32_t progress_b;
} RescanCancelState;

static RescanCancelState rescan_cancel;

static void number_text(char *text, size_t capacity, uint32_t value);

static const char DEBUG_FILE_PATH[] = "/" VOLUME_INTERNAL_NAME "/debug";

void app_check_debug_file(void)
{
    HalFile file;
    bool found = hal_file_open(&file, DEBUG_FILE_PATH);
    if (found) {
        hal_file_close(&file);
    }
    app.screens.diagnostics_gate.debug_file = found;
}

void app_report_card_files(CardFilesReport files, uint32_t now_ms)
{
    if (files.card_full) {
        toast_show(&app.toast, i18n_text(STR_BOOT_CARD_FULL), now_ms);
    }
    if (files.created && !segment_store_found(&app.library.segments)) {
        app.rescan_requested = true;
        app.clock_question = true;
    } else if (music_check_firmware_is_new(&app.library.segments)) {
        app.music_check_requested = true;
    } else if (!files.card_full && segment_store_found(&app.library.segments)) {
        uint32_t flags = segment_store_value(&app.library.segments, LIBRARY_VALUE_FLAGS);
        if ((flags & LIBRARY_FLAG_SCAN_INCOMPLETE) != 0) {
            toast_show(&app.toast, i18n_text(STR_RESCAN_BOOT_SCAN_INCOMPLETE), now_ms);
        } else if ((flags & LIBRARY_FLAG_COVERS_INCOMPLETE) != 0) {
            toast_show(&app.toast, i18n_text(STR_RESCAN_BOOT_COVERS_INCOMPLETE), now_ms);
        }
    }
}

static void show_fit_progress(void *context, uint32_t preset, uint32_t presets, uint32_t step,
                              uint32_t steps)
{
    (void)context;
    char text[PROGRESS_TEXT_CAPACITY];
    char done[NUMBER_CAPACITY];
    char total[NUMBER_CAPACITY];
    number_text(done, sizeof done, preset);
    number_text(total, sizeof total, presets);
    const char *arguments[] = {done, total};
    StringBuilder builder = string_builder_make(text, sizeof text);
    i18n_format(&builder, STR_SETTINGS_EQ_PREPARING, arguments, 2);
    app_show_progress(i18n_text(STR_SETTINGS_EQUALIZER), text, step, steps);
}

static EqualizerFitsReport fit_equalizer_presets(const char *only, bool all)
{
    EqualizerFitsReport report = {0, 0, 0};
    const EqualizerFitsEntry *entry = hal_system_load_fit_code();
    if (entry == NULL || entry->magic != EQUALIZER_FITS_MAGIC) {
        hal_system_drop_code();
        return report;
    }
    EqualizerFitsRequest request = {.only = only, .all = all, .log = rippl_log_debug_enabled()};
    report = entry->refresh((EqualizerFitsProgress){show_fit_progress, NULL}, request);
    hal_system_drop_code();
    if (report.fitted + report.failed > 0) {
        app_show_notice(i18n_text(STR_SETTINGS_EQUALIZER), i18n_text(STR_RESCAN_CHECKING));
        app_wake();
    }
    return report;
}

void app_prepare_equalizer_fits(void)
{
    fit_equalizer_presets(NULL, false);
}

bool app_refit_equalizer_preset(const char *name)
{
    if (player_status(&app.player).state == PLAYER_PLAYING) {
        player_toggle_pause(&app.player);
    }
    player_release_output(&app.player);
    EqualizerFitsReport report = fit_equalizer_presets(name, name == NULL);
    equalizer_store_apply(&app.equalizer);
    app_wake();
    return report.fitted > 0;
}

void app_show_card_setup(void)
{
    app_show_notice("Rippl", i18n_text(STR_BOOT_CARD_SETUP));
}

static void number_text(char *text, size_t capacity, uint32_t value)
{
    StringBuilder builder = string_builder_make(text, capacity);
    string_builder_append_unsigned(&builder, value);
}

static void draw_rescan_progress(uint32_t now_ms)
{
    rescan_cancel.shown_ms = now_ms;
    if (!rescan_cancel.has_progress) {
        StringId title = rescan_cancel.covers ? STR_RESCAN_COVERS_TITLE : STR_RESCAN_TITLE;
        app_show_notice(i18n_text(title), i18n_text(STR_RESCAN_STARTING));
        return;
    }
    static char text[PROGRESS_TEXT_CAPACITY];
    if (rescan_cancel.covers) {
        char finished[NUMBER_CAPACITY];
        char albums[NUMBER_CAPACITY];
        number_text(finished, sizeof finished, rescan_cancel.progress_a);
        number_text(albums, sizeof albums, rescan_cancel.progress_b);
        const char *arguments[] = {finished, albums};
        StringBuilder builder = string_builder_make(text, sizeof text);
        i18n_format(&builder, STR_RESCAN_ALBUMS_PROGRESS, arguments, 2);
        app_show_notice(i18n_text(STR_RESCAN_COVERS_TITLE), text);
        return;
    }
    char count[NUMBER_CAPACITY];
    number_text(count, sizeof count, rescan_cancel.progress_a);
    const char *arguments[] = {count};
    StringBuilder builder = string_builder_make(text, sizeof text);
    i18n_format(&builder, STR_RESCAN_TRACKS_SO_FAR, arguments, 1);
    app_show_notice(i18n_text(STR_RESCAN_TITLE), text);
}

static bool poll_rescan_cancel(void)
{
    if (rescan_cancel.confirmed) {
        return true;
    }
    uint32_t now_ms = hal_clock_milliseconds();
    bool expired = rescan_cancel.armed &&
                   deadline_reached(now_ms, rescan_cancel.armed_ms + RESCAN_CANCEL_WINDOW_MS);
    if (expired) {
        rescan_cancel.armed = false;
    }
    HalKeyTransition transition;
    while (hal_input_next_transition(&transition)) {
        if (!transition.pressed || transition.key != KEY_BACK) {
            continue;
        }
        StringId title = rescan_cancel.covers ? STR_RESCAN_COVERS_TITLE : STR_RESCAN_TITLE;
        if (rescan_cancel.armed &&
            !deadline_reached(now_ms, rescan_cancel.armed_ms + RESCAN_CANCEL_WINDOW_MS)) {
            rescan_cancel.confirmed = true;
            app_show_notice(i18n_text(title), i18n_text(STR_RESCAN_CANCELLING));
            return true;
        }
        rescan_cancel.armed = true;
        rescan_cancel.armed_ms = now_ms;
        StringId warning = rescan_cancel.covers ? STR_RESCAN_CANCEL_COVERS : STR_RESCAN_CANCEL_SCAN;
        app_show_notice(i18n_text(title), i18n_text(warning));
    }
    if (expired && !rescan_cancel.armed) {
        draw_rescan_progress(now_ms);
    }
    return false;
}

static void show_rescan_progress(uint32_t files, uint32_t tracks)
{
    rescan_cancel.has_progress = true;
    rescan_cancel.progress_a = tracks;
    if (poll_rescan_cancel() || rescan_cancel.armed) {
        return;
    }
    uint32_t now_ms = hal_clock_milliseconds();
    if (files > 1 && !deadline_reached(now_ms, rescan_cancel.shown_ms + RESCAN_PROGRESS_MS)) {
        return;
    }
    draw_rescan_progress(now_ms);
}

static void show_cover_progress(uint32_t done, uint32_t total)
{
    if (!rescan_cancel.covers) {
        rescan_cancel.covers = true;
        rescan_cancel.armed = false;
        rescan_cancel.has_progress = false;
        rescan_cancel.shown_ms = 0;
    }
    rescan_cancel.has_progress = true;
    rescan_cancel.progress_a = done;
    rescan_cancel.progress_b = total;
    if (poll_rescan_cancel() || rescan_cancel.armed) {
        return;
    }
    uint32_t now_ms = hal_clock_milliseconds();
    if (done > 0 && done < total &&
        !deadline_reached(now_ms, rescan_cancel.shown_ms + RESCAN_PROGRESS_MS)) {
        return;
    }
    draw_rescan_progress(now_ms);
}

void app_explain_refusals(uint32_t now_ms)
{
    static char text[MESSAGE_TEXT_CAPACITY];
    uint32_t count = app.player.refusal_count;
    bool fresh = count > app.shown_refusals;
    app.shown_refusals = count;
    if (fresh) {
        player_refusal_text(app.player.refusal, text, sizeof text);
        toast_show(&app.toast, text, now_ms);
    }
}

void app_run_rescan(void)
{
    hal_input_drop_presses();
    rescan_cancel = (RescanCancelState){0};
    app_show_notice(i18n_text(STR_RESCAN_TITLE), i18n_text(STR_RESCAN_STARTING));
    RescanProgress progress = {show_rescan_progress, show_cover_progress, poll_rescan_cancel};
    RescanOutcome outcome =
        library_rescan_run(&app.library, &app.settings.settings.folder_roles, progress);
    static char message[MESSAGE_TEXT_CAPACITY];
    const char *text = library_rescan_message(outcome, message, sizeof message);
    if (outcome.result == SCAN_OK) {
        app_prepare_equalizer_fits();
        app_start();
    } else if (outcome.result == SCAN_CANCELLED) {
        app_start();
    }
    app_wake();
    toast_show(&app.toast, text, hal_clock_milliseconds());
}

void app_request_rescan(void)
{
    app.rescan_requested = true;
}

void app_request_rescan_if_music_changed(void)
{
    rippl_log_forget();
    equalizer_screen_refresh(&app.screens.equalizer);
    app.music_check_requested = true;
}
