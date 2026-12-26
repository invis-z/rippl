#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "app/app.h"
#include "app/rippl_log.h"
#include "app_internal.h"
#include "app_state.h"
#include "check.h"
#include "clock_store.h"
#include "core/crc32.h"
#include "core/hash.h"
#include "core/i18n.h"
#include "default_settings.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "fixture_library.h"
#include "fonts/fonts.h"
#include "frame_overlay.h"
#include "gfx/text.h"
#include "hal/display.h"
#include "hal/system.h"
#include "library/cover_build.h"
#include "library/covers.h"
#include "library/library_rebuild.h"
#include "library_rescan.h"
#include "library_store.h"
#include "music_check.h"
#include "np_faces/now_playing_face.h"
#include "playback/resume_state.h"
#include "playback/up_next.h"
#include "screens/now_playing_screen.h"
#include "settings/rocker.h"
#include "settings/settings.h"
#include "settings_screens.h"
#include "settings_store.h"
#include "theme_fixture.h"
#include "theme_store.h"
#include "themes/builtin_themes.h"
#include "ui/slide.h"
#include "ui/status_bar.h"
#include "ui/theme_package.h"
#include "ui/toast.h"

enum {
    START_MS = 1000,
    KEY_HOLD_MS = 30,
    FULL_FRAME_PIXELS = HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT,
    HOME_DIAGNOSTICS_INDEX = 2,
    DIAGNOSTICS_PERFORMANCE_INDEX = 5,
    DIAGNOSTICS_FIRMWARE_INDEX = 14,
    DIAGNOSTICS_POWER_GROUP = 4,
    DIAGNOSTICS_SYSTEM_GROUP = 5,
    MUSIC_ARTISTS_INDEX = 1,
    MUSIC_ALBUMS_INDEX = 3,
    MUSIC_FOLDERS_INDEX = 5,
    BJORK_POSITION = 3,
    HOME_SETTINGS_INDEX = 1,
    HOME_NOW_PLAYING_INDEX = 2,
    SETTINGS_REPEAT_INDEX = 1,
    SETTINGS_BLUETOOTH_INDEX = 2,
    SETTINGS_EQUALIZER_INDEX = 3,
    SETTINGS_SLEEP_INDEX = 3,
    SETTINGS_FIRST_GROUP_INDEX = 4,
    SOUND_GAIN_ROW = 0,
    SOUND_BALANCE_ROW = 3,
    SOUND_DRE_ROW = 4,
    DISPLAY_THEME_ROW = 0,
    DISPLAY_ACCENT_ROW = 1,
    DISPLAY_HIGHLIGHT_ROW = 2,
    DISPLAY_LYRICS_ROW = 3,
    DISPLAY_BRIGHTNESS_ROW = 4,
    DISPLAY_TIMEOUT_ROW = 5,
    DISPLAY_ORIENTATION_ROW = 6,
    DISPLAY_STATUS_BAR_ROW = 9,
    DISPLAY_CLOCK_ROW = 10,
    LIBRARY_FOLDERS_ROW = 0,
    LIBRARY_RESCAN_ROW = 1,
    BUTTONS_SWAP_ROW = 1,
    BUTTONS_POWER_ON_ROW = 3,
    SYSTEM_LANGUAGE_ROW = 0,
    SYSTEM_DATE_TIME_ROW = 1,
    SYSTEM_DAYLIGHT_ROW = 2,
    SYSTEM_START_ROW = 3,
    SYSTEM_USB_ROW = 5,
    USB_PROMPT_ROW = 1,
    USB_ALWAYS_UAC1_ROW = 2,
    DAC_VOLUME_WINDOW_MS = 3000,
    MUSIC_COVER_FLOW_INDEX = 0,
    MUSIC_PLAYLISTS_INDEX = 7,
    COVER_CENTER_X = 160,
    COVER_CENTER_Y = 60,
    SETTLE_STEPS = 30,
    RED_COVER = 0xF800,
    BLUE_COVER = 0x001F,
    MUSIC_FAVORITES_INDEX = 8,
    DEFAULT_TIMEOUT_MS = 30000,
    SHORT_TIMEOUT_MS = 10000,
    IDLE_MS = 20000,
    DIAGNOSTICS_KEY_TEST_INDEX = 4,
    DIAGNOSTICS_CPU_CLOCK_INDEX = 1,
    DIAGNOSTICS_POWER_TAPS_INDEX = 3,
    DIAGNOSTICS_ACCEL_INDEX = 2,
    FIFTEEN_MINUTES_MS = 15 * 60 * 1000,
    GOODBYE_MS = 1000,
    SPLASH_FADE_MS = 300,
    SPLASH_MS = 500,
    HALF_BATTERY = 50
};

enum {
    TINTED_THEMES = 8
};

static ThemeColors tinted_colors[TINTED_THEMES];
static unsigned tinted_next;

static ThemePackage builtin_packages[TINTED_THEMES];

typedef struct StyledChoice {
    int theme;
    int accent;
    bool flat;
} StyledChoice;

static const ThemePackage *builtin_package(int theme, unsigned slot)
{
    ThemePackage *package = &builtin_packages[slot % TINTED_THEMES];
    *package = (ThemePackage){.colors = DEFAULT_THEME_DARK_COLORS, .boxes = THEME_STANDARD_BOXES};
    bool known = theme >= 0 && theme < BUILTIN_THEME_COUNT;
    return known && theme_package_decode(BUILTIN_THEMES[theme].bytes, BUILTIN_THEMES[theme].size,
                                         package)
               ? package
               : NULL;
}

static Theme styled_theme(bool portrait, StyledChoice choice)
{
    unsigned slot = tinted_next++;
    Theme theme = default_theme_for(portrait);
    default_theme_dress(&theme, builtin_package(choice.theme, slot),
                        (ThemeChoice){.accent = choice.accent, .flat = choice.flat},
                        &tinted_colors[slot % TINTED_THEMES]);
    return theme;
}

static Theme staged_theme(bool portrait, StyledChoice choice)
{
    unsigned slot = tinted_next++;
    Theme theme = default_theme_for(portrait);
    default_theme_stage(&theme, builtin_package(choice.theme, slot),
                        (ThemeChoice){.accent = choice.accent, .flat = choice.flat},
                        &tinted_colors[slot % TINTED_THEMES]);
    return theme;
}

static bool takes_accent(int theme)
{
    return default_theme_takes_accent(builtin_package(theme, tinted_next++));
}

static bool takes_highlight(int theme)
{
    return default_theme_takes_highlight(builtin_package(theme, tinted_next++));
}

static const char HELLS_BELLS_PATH[] = "/AC DC/Back In Black/1-01 - Hells Bells.flac";
static const char SHOOT_TO_THRILL_PATH[] = "/AC DC/Back In Black/1-02 - Shoot to Thrill.flac";
static const char SHOOTS_PATH[] = "/acloudyskye/This Won't Be The Last Time/01 - Shoots.flac";

static uint32_t now_ms;

static bool with_diagnostics;

static void add_diagnostics_setting(void)
{
    static uint8_t bytes[SETTINGS_FILE_SIZE];
    if (with_diagnostics) {
        Settings settings = settings_defaults();
        settings.options[OPTION_DIAGNOSTICS] = 1;
        settings_encode(&settings, bytes);
        fake_hal_add_file(SETTINGS_STORE_PATH, bytes, sizeof bytes);
    }
}

static void start_app(void)
{
    fake_hal_reset();
    add_diagnostics_setting();
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
}
static void start_app_with_diagnostics(void)
{
    with_diagnostics = true;
    start_app();
    with_diagnostics = false;
}

static void install_library(const uint8_t *bytes, uint32_t size)
{
    static SegmentStore store;
    segment_store_open(&store, library_store_files());
    segment_store_begin(&store);
    segment_store_start(&store, LIBRARY_STREAM_INDEX, SEGMENT_POOL_LIBRARY);
    CHECK_EQUAL(SEGMENT_OK, segment_store_append(&store, LIBRARY_STREAM_INDEX, bytes, size));
    segment_store_set_region(
        &store, LIBRARY_REGION_INDEX,
        (SegmentRegion){.stream = LIBRARY_STREAM_INDEX, .offset = 0, .length = size});
    CHECK_EQUAL(SEGMENT_OK, segment_store_commit(&store));
}

static bool with_preset;

static void start_app_with_library(void)
{
    static FixtureLibrary fixture;
    static SegmentStore store;
    static const char PRESET[] = "Filter 1: ON PK Fc 1000 Hz Gain 2 dB Q 1\n";
    uint32_t size = 0;
    const uint8_t *bytes = fixture_bytes(&size);
    fake_hal_reset();
    add_diagnostics_setting();
    install_library(bytes, size);
    segment_store_open(&store, library_store_files());
    CHECK(fixture_covers_write(&store, fixture_library_open(&fixture)));
    if (with_preset) {
        fake_hal_add_directory_entry("/EQ", "Mid.txt", false, false);
        fake_hal_add_file("/EQ/Mid.txt", (const uint8_t *)PRESET, sizeof PRESET - 1);
    }
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
}

static void start_app_with_preset(void)
{
    with_preset = true;
    start_app_with_library();
    with_preset = false;
}

static void step(void)
{
    fake_hal_set_milliseconds(now_ms);
    app_step();
}

static void tap(Key key)
{
    fake_hal_queue_transition(key, true, now_ms);
    fake_hal_queue_transition(key, false, now_ms + KEY_HOLD_MS);
    now_ms += KEY_HOLD_MS + 10;
    step();
}

static void hold_for(Key key, uint32_t duration_ms)
{
    fake_hal_queue_transition(key, true, now_ms);
    now_ms += duration_ms;
    step();
    fake_hal_queue_transition(key, false, now_ms);
    now_ms += 10;
    step();
}

static void hold(Key key)
{
    hold_for(key, 1000);
}

static void hold_power(void)
{
    hold_for(KEY_POWER, 2000);
}

static void hold_back(void)
{
    hold(KEY_BACK);
}

static void wait_ms(uint32_t duration_ms)
{
    now_ms += duration_ms;
    step();
}

static void restart_app(void)
{
    now_ms += 10;
    fake_hal_set_milliseconds(now_ms);
    app_start();
}

static void move_down(int times)
{
    for (int count = 0; count < times; count++) {
        tap(KEY_VOLUME_UP);
    }
}

static void move_up(int times)
{
    for (int count = 0; count < times; count++) {
        tap(KEY_VOLUME_DOWN);
    }
}

static bool title_is(const char *expected)
{
    return strcmp(expected, app_screen_title()) == 0;
}

static void start_app_with_settings(const Settings *settings);

static void audio_gets_a_turn_after_every_strip(void)
{
    start_app();
    int before = fake_hal_audio_service_count();
    step();
    CHECK(fake_hal_audio_service_count() - before >= HAL_DISPLAY_HEIGHT / 34 + 1);
}

static void an_upright_frame_takes_no_more_strips_than_a_wide_one(void)
{
    int turns[2] = {0};
    for (int upright = 0; upright < 2; upright++) {
        Settings settings = settings_defaults();
        settings.orientation = upright ? ORIENTATION_PORTRAIT : ORIENTATION_LANDSCAPE;
        start_app_with_settings(&settings);
        int before = fake_hal_audio_service_count();
        step();
        turns[upright] = fake_hal_audio_service_count() - before;
    }
    CHECK(turns[1] <= turns[0]);
}

static void bluetooth_gets_a_turn_after_every_strip(void)
{
    start_app();
    int before = fake_hal_bluetooth_service_count();
    step();
    CHECK(fake_hal_bluetooth_service_count() - before >= HAL_DISPLAY_HEIGHT / 34 + 1);
}

static void a_step_writes_one_full_frame_and_presents_it(void)
{
    start_app();
    step();
    CHECK_EQUAL(FULL_FRAME_PIXELS, fake_hal_pixels_written());
    CHECK_EQUAL(1, fake_hal_present_count());
}

static void the_home_menu_is_the_root(void)
{
    start_app();
    step();
    CHECK(title_is("Rippl"));
    CHECK_EQUAL(1, app_screen_depth());
}

static void selecting_music_opens_the_music_menu(void)
{
    start_app();
    tap(KEY_PLAY);
    CHECK(title_is("Music"));
    CHECK_EQUAL(2, app_screen_depth());
}

static void back_returns_to_the_previous_screen(void)
{
    start_app();
    tap(KEY_PLAY);
    tap(KEY_BACK);
    CHECK(title_is("Rippl"));
}

static void a_long_back_returns_home_from_deep_screens(void)
{
    start_app();
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    CHECK_EQUAL(3, app_screen_depth());
    hold_back();
    CHECK_EQUAL(1, app_screen_depth());
}

static void the_frame_overlay_is_off_until_enabled_in_diagnostics(void)
{
    start_app_with_diagnostics();
    Rect area = frame_overlay_area(&DEFAULT_THEME);
    move_down(HOME_DIAGNOSTICS_INDEX);
    tap(KEY_PLAY);
    CHECK(title_is("Diagnostics"));
    move_down(DIAGNOSTICS_SYSTEM_GROUP);
    tap(KEY_PLAY);
    CHECK(title_is("System"));
    move_down(DIAGNOSTICS_PERFORMANCE_INDEX);
    step();
    Color before = fake_hal_pixel(area.x + 3, area.y + 2);
    tap(KEY_PLAY);
    step();
    CHECK(fake_hal_pixel(area.x + 3, area.y + 2) != before);
}

static void diagnostics_are_hidden_until_turned_on(void)
{
    start_app();
    move_down(HOME_DIAGNOSTICS_INDEX);
    tap(KEY_PLAY);
    CHECK(!title_is("Diagnostics"));
}

static void the_setting_shows_diagnostics(void)
{
    start_app_with_diagnostics();
    move_down(HOME_DIAGNOSTICS_INDEX);
    tap(KEY_PLAY);
    CHECK(title_is("Diagnostics"));
    move_down(DIAGNOSTICS_SYSTEM_GROUP);
    tap(KEY_PLAY);
    CHECK(title_is("System"));
}

static void without_a_card_diagnostics_are_shown(void)
{
    fake_hal_reset();
    fake_hal_set_card_missing(true);
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
    move_down(HOME_DIAGNOSTICS_INDEX);
    tap(KEY_PLAY);
    CHECK(title_is("Diagnostics"));
}

static bool toast_is(const char *expected);

static void open_setting(SettingsGroup group, int row);

static void each_setting_saves_its_own_default(void)
{
    start_app();
    open_setting(SETTINGS_DISPLAY, DISPLAY_ORIENTATION_ROW);
    move_down(1);
    tap(KEY_PLAY);
    CHECK_EQUAL(ORIENTATION_LANDSCAPE, default_settings_load().orientation);
    tap(KEY_PLAY);
    move_down(ORIENTATION_COUNT - 1);
    tap(KEY_PLAY);
    CHECK(title_is("Orientation"));
    CHECK(toast_is("Saved as default"));
    DefaultLook look = default_settings_load();
    CHECK_EQUAL(ORIENTATION_PORTRAIT, look.orientation);
    CHECK_EQUAL(settings_defaults().brightness, look.brightness);
    CHECK_EQUAL(LANGUAGE_ENGLISH, look.language);
}

static void the_brightness_slider_saves_the_shown_level_as_the_default(void)
{
    start_app();
    open_setting(SETTINGS_DISPLAY, DISPLAY_BRIGHTNESS_ROW);
    move_down(1);
    tap(KEY_MENU);
    CHECK(title_is("Brightness"));
    CHECK(toast_is("Saved as default"));
    CHECK_EQUAL(settings_defaults().brightness + 1, default_settings_load().brightness);
}

static HalAudioStats sample_audio(void)
{
    return (HalAudioStats){.buffered_ms = 340,
                           .underruns = 2,
                           .output_underruns = 1007,
                           .core1_load = 83,
                           .blocks = 4,
                           .decode_total_us = 92000,
                           .decode_max_us = 38400,
                           .read_total_us = 20000,
                           .read_max_us = 11600,
                           .busy_us = 640000,
                           .elapsed_us = 1000000};
}

static void the_performance_overlay_takes_three_lines_in_landscape(void)
{
    char lines[FRAME_OVERLAY_LINES][FRAME_OVERLAY_TEXT_CAPACITY];
    FrameBreakdown breakdown = {
        .total_us = 190400, .update_us = 12000, .draw_us = 119600, .send_us = 58200};
    uint32_t parts[DRAW_PART_COUNT] = {
        [DRAW_PART_COVERS] = 9400,  [DRAW_PART_REFLECTIONS] = 3100, [DRAW_PART_TEXT] = 2000,
        [DRAW_PART_BACKDROP] = 600, [DRAW_PART_HASH] = 1500,        [DRAW_PART_AUDIO] = 0};
    CHECK_EQUAL(3, frame_overlay_lines(breakdown, parts, sample_audio(), false, lines));
    CHECK(strcmp("F190 u12 d120 s058 h02 a00", lines[0]) == 0);
    CHECK(strcmp("cv09 r03 t02 bg01 bx00 sh00", lines[1]) == 0);
    CHECK(strcmp("b340 x002 O007 L64%/83% dec23/038 rd05/012", lines[2]) == 0);
}

static void the_performance_overlay_takes_five_lines_in_portrait(void)
{
    char lines[FRAME_OVERLAY_LINES][FRAME_OVERLAY_TEXT_CAPACITY];
    uint32_t parts[DRAW_PART_COUNT] = {0};
    HalAudioStats stats = {.core1_load = 100, .elapsed_us = 1000, .busy_us = 1000};
    CHECK_EQUAL(
        5, frame_overlay_lines((FrameBreakdown){.total_us = 5000000}, parts, stats, true, lines));
    CHECK(strcmp("F999 u00 d000 s000 h00", lines[0]) == 0);
    CHECK(strcmp("a00 cv00 r00 t00 bg00", lines[1]) == 0);
    CHECK(strcmp("bx00 sh00", lines[2]) == 0);
    CHECK(strcmp("b000 x000 o000 Lxx%/xx%", lines[3]) == 0);
    CHECK(strcmp("dec00/000 rd00/000", lines[4]) == 0);
}

static void the_performance_overlay_fits_the_screen(void)
{
    enum {
        MONO_ADVANCE = 7
    };
    char lines[FRAME_OVERLAY_LINES][FRAME_OVERLAY_TEXT_CAPACITY];
    uint32_t parts[DRAW_PART_COUNT] = {0};
    for (int portrait = 0; portrait < 2; portrait++) {
        int width = portrait ? HAL_DISPLAY_SHORT_SIDE : HAL_DISPLAY_LONG_SIDE;
        int count =
            frame_overlay_lines((FrameBreakdown){0}, parts, sample_audio(), portrait != 0, lines);
        for (int line = 0; line < count; line++) {
            CHECK((int)strlen(lines[line]) * MONO_ADVANCE + 8 <= width);
        }
    }
}

static void open_music_entry(int index)
{
    tap(KEY_PLAY);
    move_down(index);
    tap(KEY_PLAY);
}

static bool columns_have_ink(int row, int first, int last)
{
    int top = DEFAULT_THEME.metrics.header_height + row * DEFAULT_THEME.metrics.row_height;
    for (int y = top; y < top + DEFAULT_THEME.metrics.row_height; y++) {
        for (int x = first; x < last; x++) {
            if (fake_hal_pixel(x, y) != DEFAULT_THEME.colors->background) {
                return true;
            }
        }
    }
    return false;
}

static bool row_shows_a_chevron(int row)
{
    int right = HAL_DISPLAY_WIDTH - DEFAULT_THEME.metrics.padding;
    int chevron = text_width(DEFAULT_THEME.fonts.title, "\xE2\x80\xBA");
    int gap = DEFAULT_THEME.metrics.detail_gap;
    return columns_have_ink(row, right - chevron, right) &&
           !columns_have_ink(row, right - chevron - gap, right - chevron);
}

static void album_rows_show_a_chevron_and_track_rows_do_not(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_ALBUMS_INDEX);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(row_shows_a_chevron(1));
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(!row_shows_a_chevron(1));
}

static void albums_open_from_the_library(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_ALBUMS_INDEX);
    CHECK(title_is("Albums"));
    tap(KEY_PLAY);
    CHECK(title_is("Back In Black"));
    CHECK_EQUAL(4, app_screen_depth());
}

static void an_artist_leads_to_their_albums(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_ARTISTS_INDEX);
    move_down(BJORK_POSITION);
    tap(KEY_PLAY);
    CHECK(title_is("Björk"));
    tap(KEY_PLAY);
    CHECK(title_is("Homogenic"));
}

static void back_returns_to_the_previous_list(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_ALBUMS_INDEX);
    tap(KEY_PLAY);
    tap(KEY_BACK);
    CHECK(title_is("Albums"));
}

static void folders_can_be_browsed_down_to_an_album(void)
{
    start_app_with_library();
    fake_hal_add_directory_entry("/", "AC DC", true, false);
    fake_hal_add_directory_entry("/AC DC", "Back In Black", true, false);
    open_music_entry(MUSIC_FOLDERS_INDEX);
    CHECK(title_is("Folders"));
    tap(KEY_PLAY);
    CHECK(title_is("AC DC"));
    tap(KEY_PLAY);
    CHECK(title_is("Back In Black"));
    CHECK_EQUAL(3, app_screen_depth());
}

static void without_a_library_the_lists_explain_what_is_missing(void)
{
    start_app();
    open_music_entry(MUSIC_ARTISTS_INDEX);
    CHECK(title_is("No library"));
}

static bool playing_path_is(const char *expected)
{
    return strcmp(expected, fake_hal_audio_playing_path()) == 0;
}

static void play_first_album_track(void)
{
    open_music_entry(MUSIC_ALBUMS_INDEX);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
}

static void selecting_a_track_plays_it_and_shows_now_playing(void)
{
    start_app_with_library();
    play_first_album_track();
    CHECK(title_is("Now Playing"));
    CHECK(playing_path_is(HELLS_BELLS_PATH));
}

static void now_playing_keys_control_the_player(void)
{
    start_app_with_library();
    play_first_album_track();
    uint8_t volume = fake_hal_audio_volume();
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    hold(KEY_VOLUME_UP);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    tap(KEY_PLAY);
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
    hold(KEY_VOLUME_DOWN);
    CHECK(playing_path_is(HELLS_BELLS_PATH));
}

static void lists_still_move_as_soon_as_a_volume_key_goes_down(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_BACK);
    tap(KEY_BACK);
    CHECK(title_is("Albums"));
    fake_hal_queue_transition(KEY_VOLUME_UP, true, now_ms);
    now_ms += 10;
    step();
    tap(KEY_PLAY);
    CHECK(!title_is("Back In Black"));
}

static uint16_t home_art_probe(void)
{
    return fake_hal_pixel(HAL_DISPLAY_WIDTH - 72, 88);
}

static void home_art_shows_a_library_cover_when_idle(void)
{
    start_app_with_library();
    step();
    step();
    CHECK_EQUAL(RED_COVER, home_art_probe());
}

static void home_art_moves_on_and_skips_albums_without_a_cover(void)
{
    start_app_with_library();
    step();
    wait_ms(HOME_ART_CYCLE_MS);
    step();
    CHECK_EQUAL(BLUE_COVER, home_art_probe());
}

static void home_art_keeps_the_playing_album(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    wait_ms(SLIDE_DURATION_MS);
    for (int cycle = 0; cycle < 3; cycle++) {
        wait_ms(HOME_ART_CYCLE_MS);
    }
    step();
    CHECK(title_is("Rippl"));
    CHECK_EQUAL(RED_COVER, home_art_probe());
}

static void the_home_menu_shows_now_playing_last_once_a_track_is_loaded(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    CHECK(title_is("Rippl"));
    move_down(HOME_NOW_PLAYING_INDEX);
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
}

static void the_home_menu_hides_now_playing_with_nothing_loaded(void)
{
    start_app_with_library();
    move_down(HOME_NOW_PLAYING_INDEX);
    tap(KEY_PLAY);
    CHECK(title_is("Music"));
}

static void open_top_setting(int index)
{
    move_down(HOME_SETTINGS_INDEX);
    tap(KEY_PLAY);
    move_down(index);
    tap(KEY_PLAY);
}

static void open_setting(SettingsGroup group, int row)
{
    open_top_setting(SETTINGS_FIRST_GROUP_INDEX + (int)group);
    move_down(row);
    tap(KEY_PLAY);
}

static void settings_choose_shuffle_and_repeat(void)
{
    start_app_with_library();
    open_top_setting(0);
    CHECK(title_is("Shuffle"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Settings"));
    CHECK_EQUAL(SHUFFLE_SONGS, app_player_status().shuffle);
    move_down(SETTINGS_REPEAT_INDEX);
    tap(KEY_PLAY);
    CHECK(title_is("Repeat"));
    move_down(2);
    tap(KEY_PLAY);
    CHECK_EQUAL(REPEAT_ALL, app_player_status().repeat);
}

static bool saved_settings(Settings *settings)
{
    uint32_t size = 0;
    const uint8_t *bytes = fake_hal_file_bytes(SETTINGS_STORE_PATH, &size);
    return bytes != NULL && settings_decode(bytes, size, settings);
}

static void brightness_is_applied_and_saved(void)
{
    start_app_with_library();
    CHECK_EQUAL(settings_defaults().brightness, fake_hal_display_brightness());
    open_setting(SETTINGS_DISPLAY, DISPLAY_BRIGHTNESS_ROW);
    CHECK(title_is("Brightness"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK_EQUAL(settings_defaults().brightness + 1, fake_hal_display_brightness());
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(settings_defaults().brightness + 1, settings.brightness);
}

static void the_balance_is_heard_while_it_moves_and_kept_only_by_play(void)
{
    start_app_with_library();
    int before = fake_hal_audio_balance();
    open_setting(SETTINGS_SOUND, SOUND_BALANCE_ROW);
    CHECK(title_is("Balance"));
    move_down(3);
    CHECK_EQUAL(before + 3, fake_hal_audio_balance());
    tap(KEY_BACK);
    CHECK(title_is("Sound"));
    CHECK_EQUAL(before, fake_hal_audio_balance());
    tap(KEY_PLAY);
    move_down(3);
    tap(KEY_PLAY);
    CHECK(title_is("Sound"));
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(before + 3, settings.balance);
}

static void menu_centres_the_balance_even_while_a_track_is_loaded(void)
{
    start_app_with_library();
    play_first_album_track();
    hold(KEY_BACK);
    CHECK(title_is("Rippl"));
    open_setting(SETTINGS_SOUND, SOUND_BALANCE_ROW);
    move_down(2);
    tap(KEY_MENU);
    CHECK(title_is("Balance"));
    CHECK_EQUAL(SETTINGS_BALANCE_CENTER, fake_hal_audio_balance());
    hold(KEY_MENU);
    CHECK(title_is("Balance"));
}

static void a_usb_session_drops_an_unsaved_balance(void)
{
    start_app_with_library();
    int before = fake_hal_audio_balance();
    open_setting(SETTINGS_SOUND, SOUND_BALANCE_ROW);
    move_down(2);
    app_release_audio();
    CHECK_EQUAL(before, fake_hal_audio_balance());
    CHECK(title_is("Sound"));
    app_release_audio();
    CHECK(title_is("Sound"));
}

static void the_equalizer_opens_from_settings_and_is_applied(void)
{
    start_app_with_preset();
    CHECK_EQUAL(0, fake_hal_equalizer().band_count);
    open_top_setting(SETTINGS_EQUALIZER_INDEX);
    CHECK(title_is("Equaliser"));
    move_down(1);
    CHECK_EQUAL(1, fake_hal_equalizer().band_count);
    tap(KEY_BACK);
    CHECK(title_is("Settings"));
}

static bool toast_is(const char *expected);

static void holding_menu_on_now_playing_opens_the_equalizer_only_with_presets(void)
{
    start_app_with_library();
    play_first_album_track();
    CHECK(title_is("Now Playing"));
    hold(KEY_MENU);
    CHECK(title_is("Now Playing"));
    CHECK(toast_is("No presets in /EQ"));
    start_app_with_preset();
    play_first_album_track();
    hold(KEY_MENU);
    CHECK(title_is("Equaliser"));
}

static void without_presets_settings_has_no_equalizer_row(void)
{
    start_app_with_library();
    open_top_setting(SETTINGS_SLEEP_INDEX);
    CHECK(title_is("Sleep timer"));
}

static void dre_is_applied(void)
{
    start_app_with_library();
    CHECK_EQUAL(HAL_AUDIO_DRE_OFF, fake_hal_audio_dre());
    open_setting(SETTINGS_SOUND, SOUND_DRE_ROW);
    CHECK(title_is("DRE"));
    move_down(2);
    tap(KEY_PLAY);
    CHECK_EQUAL(HAL_AUDIO_DRE_ON_FIX, fake_hal_audio_dre());
}

static void gain_is_applied(void)
{
    start_app_with_library();
    open_setting(SETTINGS_SOUND, SOUND_GAIN_ROW);
    move_down(1);
    tap(KEY_PLAY);
    CHECK_EQUAL(HAL_AUDIO_GAIN_HIGH, fake_hal_audio_gain());
}

static void saved_settings_are_restored_at_start(void)
{
    start_app_with_library();
    open_setting(SETTINGS_DISPLAY, DISPLAY_BRIGHTNESS_ROW);
    move_down(2);
    tap(KEY_PLAY);
    restart_app();
    CHECK_EQUAL(settings_defaults().brightness + 2, fake_hal_display_brightness());
}

static Orientation swapping_portrait(void)
{
    return rocker_swapped_in(ORIENTATION_PORTRAIT) ? ORIENTATION_PORTRAIT
                                                   : ORIENTATION_PORTRAIT_FLIPPED;
}

static void choose_orientation(Orientation orientation)
{
    open_setting(SETTINGS_DISPLAY, DISPLAY_ORIENTATION_ROW);
    CHECK(title_is("Orientation"));
    move_down((int)orientation);
    tap(KEY_PLAY);
    CHECK(title_is("Display"));
}

static void the_orientation_setting_is_saved(void)
{
    start_app_with_library();
    choose_orientation(ORIENTATION_PORTRAIT_FLIPPED);
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(ORIENTATION_PORTRAIT_FLIPPED, settings.orientation);
}

static void a_swapping_portrait_turns_the_rocker_around_in_lists(void)
{
    start_app_with_library();
    choose_orientation(swapping_portrait());
    tap(KEY_VOLUME_UP);
    tap(KEY_PLAY);
    CHECK(title_is("Screen timeout"));
    tap(KEY_BACK);
    tap(KEY_VOLUME_DOWN);
    tap(KEY_VOLUME_DOWN);
    tap(KEY_PLAY);
    CHECK(title_is("Animations"));
}

static void the_other_portrait_and_landscape_keep_the_rocker(void)
{
    start_app_with_library();
    Orientation keeping = swapping_portrait() == ORIENTATION_PORTRAIT ? ORIENTATION_PORTRAIT_FLIPPED
                                                                      : ORIENTATION_PORTRAIT;
    choose_orientation(keeping);
    tap(KEY_VOLUME_UP);
    tap(KEY_PLAY);
    CHECK(title_is("Animations"));
}

static void dac_press(Key key, uint32_t held_ms)
{
    fake_hal_queue_transition(key, true, now_ms);
    now_ms += held_ms;
    fake_hal_set_milliseconds(now_ms);
}

static void dac_release(Key key)
{
    fake_hal_queue_transition(key, false, now_ms);
    now_ms += 10;
    fake_hal_set_milliseconds(now_ms);
}

static AppDacKey dac_tap(Key key)
{
    dac_press(key, KEY_HOLD_MS);
    dac_release(key);
    return app_dac_next_key();
}

static void dac_keys_follow_the_swap_setting(void)
{
    start_app_with_library();
    app_dac_keys_start();
    CHECK_EQUAL(APP_DAC_KEY_VOLUME_UP, dac_tap(KEY_VOLUME_UP));
    CHECK_EQUAL(APP_DAC_KEY_VOLUME_DOWN, dac_tap(KEY_VOLUME_DOWN));
    CHECK_EQUAL(APP_DAC_KEY_NONE, app_dac_next_key());
    app_dac_keys_stop();
    open_setting(SETTINGS_BUTTONS, BUTTONS_SWAP_ROW);
    CHECK(title_is("Swap volume buttons"));
    move_down(1);
    tap(KEY_PLAY);
    app_dac_keys_start();
    CHECK_EQUAL(APP_DAC_KEY_VOLUME_DOWN, dac_tap(KEY_VOLUME_UP));
    CHECK_EQUAL(APP_DAC_KEY_VOLUME_UP, dac_tap(KEY_VOLUME_DOWN));
    app_dac_keys_stop();
}

static void swapped_volume_buttons_leave_lists_and_skips_alone(void)
{
    start_app_with_library();
    open_setting(SETTINGS_BUTTONS, BUTTONS_SWAP_ROW);
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Buttons"));
    tap(KEY_VOLUME_UP);
    tap(KEY_PLAY);
    CHECK(title_is("Menu button"));
    tap(KEY_BACK);
    app_dac_keys_start();
    CHECK_EQUAL(APP_DAC_KEY_VOLUME_DOWN, dac_tap(KEY_VOLUME_UP));
    dac_press(KEY_VOLUME_UP, 1000);
    CHECK_EQUAL(APP_DAC_KEY_VOLUME_DOWN, app_dac_next_key());
    dac_release(KEY_VOLUME_UP);
    now_ms += DAC_VOLUME_WINDOW_MS;
    fake_hal_set_milliseconds(now_ms);
    dac_press(KEY_VOLUME_UP, 1000);
    CHECK_EQUAL(APP_DAC_KEY_NEXT, app_dac_next_key());
    dac_release(KEY_VOLUME_UP);
    app_dac_keys_stop();
}

static void dac_volume_follows_the_top_of_the_rocker_in_flipped_portrait(void)
{
    start_app_with_library();
    choose_orientation(ORIENTATION_PORTRAIT_FLIPPED);
    app_dac_keys_start();
    CHECK_EQUAL(APP_DAC_KEY_VOLUME_UP, dac_tap(KEY_VOLUME_UP));
    CHECK_EQUAL(APP_DAC_KEY_VOLUME_DOWN, dac_tap(KEY_VOLUME_DOWN));
    app_dac_keys_stop();
}

static void dac_volume_follows_the_top_of_the_rocker_in_portrait(void)
{
    start_app_with_library();
    choose_orientation(ORIENTATION_PORTRAIT);
    app_dac_keys_start();
    CHECK_EQUAL(APP_DAC_KEY_VOLUME_DOWN, dac_tap(KEY_VOLUME_UP));
    CHECK_EQUAL(APP_DAC_KEY_VOLUME_UP, dac_tap(KEY_VOLUME_DOWN));
    app_dac_keys_stop();
}

static void dac_power_tap_toggles_the_screen_and_a_hold_does_nothing(void)
{
    start_app_with_library();
    CHECK_EQUAL(settings_screen_timeout_ms(
                    &(Settings){.screen_timeout = settings_defaults().screen_timeout}),
                app_dac_keys_start());
    CHECK_EQUAL(APP_DAC_KEY_SCREEN, dac_tap(KEY_POWER));
    dac_press(KEY_POWER, 2500);
    CHECK_EQUAL(APP_DAC_KEY_NONE, app_dac_next_key());
    dac_release(KEY_POWER);
    CHECK_EQUAL(APP_DAC_KEY_NONE, app_dac_next_key());
    app_dac_keys_stop();
}

static void dac_keys_skip_on_a_held_rocker_and_play_pause_on_play(void)
{
    start_app_with_library();
    app_dac_keys_start();
    dac_press(KEY_VOLUME_UP, 1000);
    CHECK_EQUAL(APP_DAC_KEY_NEXT, app_dac_next_key());
    dac_release(KEY_VOLUME_UP);
    CHECK_EQUAL(APP_DAC_KEY_NONE, app_dac_next_key());
    dac_press(KEY_VOLUME_DOWN, 1000);
    CHECK_EQUAL(APP_DAC_KEY_PREVIOUS, app_dac_next_key());
    dac_release(KEY_VOLUME_DOWN);
    CHECK_EQUAL(APP_DAC_KEY_PLAY_PAUSE, dac_tap(KEY_PLAY));
    CHECK_EQUAL(APP_DAC_KEY_NONE, dac_tap(KEY_MENU));
    app_dac_keys_stop();
}

static uint32_t screen_hash(void);

static void a_usb_notice_adds_the_status_bar_to_a_notice(void)
{
    start_app_with_library();
    fake_hal_set_battery((HalBattery){.known = true, .percent = 50});
    app_show_notice("USB Storage", "Connected.");
    uint32_t plain = screen_hash();
    app_show_usb_notice("USB Storage", "Connected.");
    CHECK(screen_hash() != plain);
}

static void start_app_with_settings(const Settings *settings);

static void holding_menu_opens_the_dac_stats(void)
{
    start_app_with_library();
    app_dac_keys_start();
    CHECK_EQUAL(APP_DAC_KEY_NONE, dac_tap(KEY_MENU));
    dac_press(KEY_MENU, 1000);
    dac_release(KEY_MENU);
    CHECK_EQUAL(APP_DAC_KEY_STATS, app_dac_next_key());
    app_dac_keys_stop();
}

static void holding_menu_opens_the_dac_stats_when_menu_skips(void)
{
    Settings settings = settings_defaults();
    settings.options[OPTION_MENU_KEY] = MENU_KEY_NEXT;
    start_app_with_settings(&settings);
    app_dac_keys_start();
    CHECK_EQUAL(APP_DAC_KEY_NEXT, dac_tap(KEY_MENU));
    dac_press(KEY_MENU, 1000);
    dac_release(KEY_MENU);
    CHECK_EQUAL(APP_DAC_KEY_STATS, app_dac_next_key());
    app_dac_keys_stop();
}

static void dac_keys_keep_changing_the_volume_when_held_right_after_a_tap(void)
{
    start_app_with_library();
    app_dac_keys_start();
    CHECK_EQUAL(APP_DAC_KEY_VOLUME_UP, dac_tap(KEY_VOLUME_UP));
    dac_press(KEY_VOLUME_UP, 1000);
    CHECK_EQUAL(APP_DAC_KEY_VOLUME_UP, app_dac_next_key());
    now_ms += 120;
    fake_hal_set_milliseconds(now_ms);
    CHECK_EQUAL(APP_DAC_KEY_VOLUME_UP, app_dac_next_key());
    dac_release(KEY_VOLUME_UP);
    now_ms += DAC_VOLUME_WINDOW_MS;
    fake_hal_set_milliseconds(now_ms);
    dac_press(KEY_VOLUME_UP, 1000);
    CHECK_EQUAL(APP_DAC_KEY_NEXT, app_dac_next_key());
    dac_release(KEY_VOLUME_UP);
    app_dac_keys_stop();
}

static void dac_keys_leave_on_a_long_back_press_and_then_serve_the_screens_again(void)
{
    start_app_with_library();
    app_dac_keys_start();
    CHECK_EQUAL(APP_DAC_KEY_NONE, dac_tap(KEY_BACK));
    dac_press(KEY_BACK, 1000);
    CHECK_EQUAL(APP_DAC_KEY_LEAVE, app_dac_next_key());
    dac_release(KEY_BACK);
    app_dac_keys_stop();
    open_top_setting(0);
    CHECK(title_is("Shuffle"));
}

static const StringId USB_PROMPT_OPTIONS[] = {STR_SETTINGS_STORAGE, STR_SETTINGS_DAC, STR_OFF};

static void a_usb_choice_is_picked_with_play(void)
{
    start_app_with_library();
    app_choice_show("Computer found", USB_PROMPT_OPTIONS, 3, 1, 2);
    CHECK_EQUAL(-1, app_choice_step());
    int presents = fake_hal_present_count();
    dac_press(KEY_VOLUME_UP, KEY_HOLD_MS);
    dac_release(KEY_VOLUME_UP);
    CHECK_EQUAL(-1, app_choice_step());
    CHECK(fake_hal_present_count() > presents);
    dac_press(KEY_PLAY, KEY_HOLD_MS);
    CHECK_EQUAL(2, app_choice_step());
    dac_release(KEY_PLAY);
    CHECK_EQUAL(2, app_choice_step());
    app_choice_close();
    open_top_setting(0);
    CHECK(title_is("Shuffle"));
}

static void a_key_on_the_usb_choice_restarts_its_countdown(void)
{
    start_app_with_library();
    app_choice_show("Computer found", USB_PROMPT_OPTIONS, 3, 1, 2);
    uint32_t shown = app_choice_active_ms();
    wait_ms(1000);
    CHECK_EQUAL(-1, app_choice_step());
    CHECK_EQUAL(shown, app_choice_active_ms());
    dac_press(KEY_VOLUME_UP, KEY_HOLD_MS);
    dac_release(KEY_VOLUME_UP);
    CHECK_EQUAL(-1, app_choice_step());
    CHECK(app_choice_active_ms() >= shown + 1000);
    app_choice_close();
}

static void back_on_the_usb_choice_picks_the_back_option(void)
{
    start_app_with_library();
    app_choice_show("Computer found", USB_PROMPT_OPTIONS, 3, 1, 2);
    dac_press(KEY_BACK, KEY_HOLD_MS);
    dac_release(KEY_BACK);
    CHECK_EQUAL(2, app_choice_step());
    app_choice_close();
}

static void the_usb_choice_lights_the_screen_and_keeps_the_audio_served(void)
{
    start_app_with_library();
    wait_ms(DEFAULT_TIMEOUT_MS + 1000);
    CHECK(!fake_hal_display_on());
    int before = fake_hal_audio_service_count();
    app_choice_show("Computer found", USB_PROMPT_OPTIONS, 3, 0, 2);
    app_choice_step();
    CHECK(fake_hal_display_on());
    CHECK(fake_hal_audio_service_count() > before);
    app_choice_close();
}

static void a_setting_from_the_computer_is_applied_and_saved(void)
{
    start_app_with_library();
    CHECK(app_change_setting(APP_SETTING_BRIGHTNESS, 3, ""));
    CHECK(app_change_setting(APP_SETTING_LANGUAGE, LANGUAGE_GERMAN, ""));
    CHECK(app_change_setting(APP_SETTING_THEME, THEME_LIGHT, ""));
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(3, settings.brightness);
    CHECK_EQUAL(LANGUAGE_GERMAN, settings.language);
    CHECK_EQUAL(THEME_LIGHT, settings.options[OPTION_THEME]);
}

static void a_load_test_plays_a_file_and_leaves_the_equalizer_as_it_was(void)
{
    static const char FOLDER[] = "/Load";
    start_app_with_preset();
    Settings before;
    CHECK(app_change_setting(APP_SETTING_BRIGHTNESS, 3, ""));
    CHECK(saved_settings(&before));
    fake_hal_add_directory_entry(FOLDER, "a.flac", false, false);
    fake_hal_add_directory_entry(FOLDER, "b.flac", false, false);
    CHECK(app_play_file("/Load/b.flac"));
    CHECK(strcmp(fake_hal_audio_playing_path(), "/Load/b.flac") == 0);
    CHECK(title_is("Now Playing"));
    CHECK(app_try_equalizer(APP_EQUALIZER_PRESET, "Mid.txt"));
    CHECK(hal_audio_wide_equalizer());
    CHECK(!app_try_equalizer(APP_EQUALIZER_PRESET, "gone.txt"));
    AppAudioReading reading;
    app_read_audio(&reading);
    CHECK_EQUAL(1, reading.playing);
    CHECK_EQUAL(0, reading.failed);
    fake_hal_audio_fail_track();
    app_step();
    app_read_audio(&reading);
    CHECK_EQUAL(1, reading.failed);
    CHECK(app_play_file("/Load/b.flac"));
    CHECK(app_play_file(""));
    app_read_audio(&reading);
    CHECK_EQUAL(0, reading.playing);
    CHECK(app_try_equalizer(APP_EQUALIZER_AS_SET, ""));
    CHECK(!hal_audio_wide_equalizer());
    CHECK(app_change_setting(APP_SETTING_BRIGHTNESS, 3, ""));
    Settings after;
    CHECK(saved_settings(&after));
    CHECK_EQUAL(before.eq_preset, after.eq_preset);
    CHECK_EQUAL(before.options[OPTION_WIDE_EQUALIZER], after.options[OPTION_WIDE_EQUALIZER]);
}

static void a_setting_the_player_does_not_have_is_refused(void)
{
    start_app_with_library();
    CHECK(!app_change_setting(APP_SETTING_BRIGHTNESS, SETTINGS_BRIGHTNESS_MAX + 1, ""));
    CHECK(!app_change_setting(APP_SETTING_BRIGHTNESS, 0, ""));
    CHECK(!app_change_setting(APP_SETTING_LANGUAGE, LANGUAGE_COUNT, ""));
    CHECK(!app_change_setting(APP_SETTING_ORIENTATION, ORIENTATION_COUNT, ""));
    CHECK(!app_change_setting(APP_SETTING_THEME, THEME_COUNT, ""));
    CHECK(!app_change_setting(APP_SETTING_THEME, 0, "gone.rippltheme"));
    CHECK(!app_change_setting(99, 1, ""));
    app_step();
}

static void a_usb_setting_toggles_the_prompt_on_usb(void)
{
    start_app_with_library();
    CHECK(fake_hal_usb_prompt());
    open_setting(SETTINGS_SYSTEM, SYSTEM_USB_ROW);
    CHECK(title_is("USB"));
    move_down(USB_PROMPT_ROW);
    tap(KEY_PLAY);
    CHECK(title_is("USB"));
    CHECK(!fake_hal_usb_prompt());
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(USB_PROMPT_OFF, settings.options[OPTION_USB_PROMPT]);
    restart_app();
    CHECK(!fake_hal_usb_prompt());
}

static void always_uac1_is_a_usb_toggle(void)
{
    start_app_with_library();
    CHECK(!fake_hal_usb_always_uac1());
    open_setting(SETTINGS_SYSTEM, SYSTEM_USB_ROW);
    CHECK(title_is("USB"));
    move_down(USB_ALWAYS_UAC1_ROW);
    tap(KEY_PLAY);
    CHECK(title_is("USB"));
    CHECK(fake_hal_usb_always_uac1());
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(1, settings.options[OPTION_ALWAYS_UAC1]);
    restart_app();
    CHECK(fake_hal_usb_always_uac1());
}

static void choosing_daylight_saving_keeps_the_time_shown(void)
{
    start_app_with_library();
    fake_hal_set_time((HalTime){.present = true,
                                .valid = true,
                                .year = 2026,
                                .month = 7,
                                .day = 1,
                                .hour = 14,
                                .minute = 0});
    restart_app();
    open_setting(SETTINGS_SYSTEM, SYSTEM_DAYLIGHT_ROW);
    CHECK(title_is("Daylight saving"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("System"));
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(DAYLIGHT_CHOICE_EUROPE, settings.options[OPTION_DAYLIGHT]);
    CHECK_EQUAL(13, fake_hal_time().hour);
}

static bool drew_the_bottom_of_a_portrait_screen(void)
{
    return fake_hal_pixel(HAL_DISPLAY_SHORT_SIDE / 2, HAL_DISPLAY_LONG_SIDE - 4) ==
           DEFAULT_THEME.colors->background;
}

static void choosing_portrait_turns_the_screen(void)
{
    start_app_with_library();
    CHECK_EQUAL(HAL_DISPLAY_LANDSCAPE, fake_hal_display_rotation());
    choose_orientation(ORIENTATION_PORTRAIT);
    step();
    CHECK_EQUAL(HAL_DISPLAY_PORTRAIT, fake_hal_display_rotation());
    CHECK(drew_the_bottom_of_a_portrait_screen());
}

static void the_flipped_portrait_turns_the_panel_the_other_way(void)
{
    start_app_with_library();
    choose_orientation(ORIENTATION_PORTRAIT_FLIPPED);
    step();
    CHECK_EQUAL(HAL_DISPLAY_PORTRAIT_FLIPPED, fake_hal_display_rotation());
}

static void the_screen_starts_in_the_saved_orientation(void)
{
    start_app_with_library();
    choose_orientation(ORIENTATION_PORTRAIT);
    restart_app();
    step();
    CHECK_EQUAL(HAL_DISPLAY_PORTRAIT, fake_hal_display_rotation());
    CHECK(drew_the_bottom_of_a_portrait_screen());
}

static bool toast_is(const char *expected);

static uint8_t language_pack[I18N_HEADER_BYTES + STRING_COUNT * 2 + 24];

static uint32_t one_text_pack(const char *text)
{
    uint32_t base = I18N_HEADER_BYTES + STRING_COUNT * 2;
    uint32_t payload = base + (uint32_t)strlen(text) + 1;
    uint32_t size = payload + 4;
    memset(language_pack, 0, sizeof language_pack);
    memcpy(language_pack, "RPLN", 4);
    language_pack[4] = I18N_VERSION;
    language_pack[5] = 0;
    language_pack[6] = (uint8_t)STRING_COUNT;
    language_pack[7] = (uint8_t)(STRING_COUNT >> 8);
    language_pack[8] = (uint8_t)size;
    language_pack[9] = (uint8_t)(size >> 8);
    memcpy(language_pack + base, text, strlen(text) + 1);
    uint32_t crc = crc32_ieee(language_pack, payload);
    language_pack[payload] = (uint8_t)crc;
    language_pack[payload + 1] = (uint8_t)(crc >> 8);
    language_pack[payload + 2] = (uint8_t)(crc >> 16);
    language_pack[payload + 3] = (uint8_t)(crc >> 24);
    return size;
}

static Language saved_language(void)
{
    Settings settings;
    CHECK(saved_settings(&settings));
    return settings.language;
}

static void the_chosen_language_is_loaded_when_the_app_starts_again(void)
{
    start_app_with_library();
    open_setting(SETTINGS_SYSTEM, SYSTEM_LANGUAGE_ROW);
    CHECK(title_is("Language"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK(toast_is("Restart to apply"));
    CHECK_EQUAL(LANGUAGE_CHINESE, saved_language());
    fake_hal_set_language_pack(language_pack, one_text_pack("zh"));
    restart_app();
    CHECK_EQUAL(LANGUAGE_CHINESE, fake_hal_language_requested());
    CHECK(strcmp("zh", i18n_text(STR_LANGUAGE_TITLE)) == 0);
    fake_hal_set_language_pack(NULL, 0);
}

static void a_pack_on_the_internal_drive_is_listed_and_loaded(void)
{
    start_app_with_library();
    uint32_t size = one_text_pack("Sprache");
    fake_hal_add_internal_file("languages/de.bin", language_pack, size);
    open_setting(SETTINGS_SYSTEM, SYSTEM_LANGUAGE_ROW);
    move_down(2);
    tap(KEY_PLAY);
    CHECK_EQUAL(LANGUAGE_GERMAN, saved_language());
    restart_app();
    CHECK(strcmp("Sprache", i18n_text(STR_LANGUAGE_TITLE)) == 0);
    i18n_detach();
}

static void only_english_and_chinese_are_listed_without_packs(void)
{
    start_app_with_library();
    open_setting(SETTINGS_SYSTEM, SYSTEM_LANGUAGE_ROW);
    move_down(5);
    tap(KEY_VOLUME_DOWN);
    tap(KEY_PLAY);
    CHECK_EQUAL(LANGUAGE_CHINESE, saved_language());
}

static void a_language_whose_pack_is_gone_starts_in_english(void)
{
    start_app_with_library();
    uint32_t size = one_text_pack("Sprache");
    fake_hal_add_internal_file("languages/de.bin", language_pack, size);
    open_setting(SETTINGS_SYSTEM, SYSTEM_LANGUAGE_ROW);
    move_down(2);
    tap(KEY_PLAY);
    CHECK_EQUAL(LANGUAGE_GERMAN, saved_language());
    fake_hal_drop_internal_files();
    restart_app();
    CHECK_EQUAL(LANGUAGE_ENGLISH, fake_hal_language_requested());
    CHECK(strcmp("Language", i18n_text(STR_LANGUAGE_TITLE)) == 0);
}

static void english_is_requested_before_the_saved_language_is_known(void)
{
    start_app_with_library();
    restart_app();
    CHECK_EQUAL(LANGUAGE_ENGLISH, fake_hal_language_requested());
}

static void choosing_landscape_again_turns_the_screen_back(void)
{
    start_app_with_library();
    Orientation keeping = swapping_portrait() == ORIENTATION_PORTRAIT ? ORIENTATION_PORTRAIT_FLIPPED
                                                                      : ORIENTATION_PORTRAIT;
    choose_orientation(keeping);
    step();
    tap(KEY_PLAY);
    CHECK(title_is("Orientation"));
    move_up((int)keeping);
    tap(KEY_PLAY);
    step();
    CHECK_EQUAL(HAL_DISPLAY_LANDSCAPE, fake_hal_display_rotation());
    CHECK(title_is("Display"));
}

static void the_rocker_stays_turned_around_after_a_restart(void)
{
    start_app_with_library();
    choose_orientation(swapping_portrait());
    restart_app();
    tap(KEY_VOLUME_DOWN);
    tap(KEY_PLAY);
    CHECK(title_is("Settings"));
}

static uint16_t scrollbar_probe(void)
{
    return fake_hal_pixel(HAL_DISPLAY_WIDTH - DEFAULT_THEME.metrics.scrollbar_inset - 1, 40);
}

static void a_new_screen_slides_in_from_the_right(void)
{
    start_app();
    step();
    tap(KEY_PLAY);
    CHECK(title_is("Music"));
    CHECK(scrollbar_probe() != DEFAULT_THEME.colors->scrollbar_thumb);
    wait_ms(SLIDE_DURATION_MS / 2);
    CHECK(scrollbar_probe() != DEFAULT_THEME.colors->scrollbar_thumb);
    wait_ms(SLIDE_DURATION_MS / 2);
    CHECK_EQUAL(DEFAULT_THEME.colors->scrollbar_thumb, scrollbar_probe());
}

static void going_back_slides_the_screen_out_to_the_right(void)
{
    start_app();
    step();
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    tap(KEY_BACK);
    CHECK(title_is("Rippl"));
    CHECK_EQUAL(DEFAULT_THEME.colors->scrollbar_thumb, scrollbar_probe());
    wait_ms(SLIDE_DURATION_MS);
    CHECK(scrollbar_probe() != DEFAULT_THEME.colors->scrollbar_thumb);
}

static void waking_draws_a_frame_before_the_backlight_comes_on(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    int presents = fake_hal_present_count();
    tap(KEY_POWER);
    CHECK(fake_hal_display_on());
    CHECK(fake_hal_presents_at_power_on() > presents);
}

static void the_clock_never_changes_with_the_screen_while_audio_is_up(void)
{
    start_app_with_library();
    play_first_album_track();
    step();
    CHECK_EQUAL(200, hal_system_clock_mhz());
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    CHECK_EQUAL(200, hal_system_clock_mhz());
    tap(KEY_POWER);
    CHECK_EQUAL(200, hal_system_clock_mhz());
}

static void with_the_screen_off_the_cpu_drops_to_96_mhz_once_audio_is_down(void)
{
    start_app_with_library();
    tap(KEY_POWER);
    CHECK_EQUAL(96, hal_system_clock_mhz());
    tap(KEY_POWER);
    CHECK_EQUAL(200, hal_system_clock_mhz());
    play_first_album_track();
    tap(KEY_POWER);
    CHECK_EQUAL(200, hal_system_clock_mhz());
    fake_hal_audio_set_idle(true);
    step();
    CHECK_EQUAL(96, hal_system_clock_mhz());
    fake_hal_audio_set_idle(false);
    tap(KEY_POWER);
    CHECK_EQUAL(96, hal_system_clock_mhz());
}

static void the_audio_may_slow_the_clock_only_while_the_screen_is_off(void)
{
    start_app_with_library();
    CHECK(!fake_hal_slow_clock_allowed());
    play_first_album_track();
    tap(KEY_POWER);
    CHECK(fake_hal_slow_clock_allowed());
    tap(KEY_POWER);
    CHECK(!fake_hal_slow_clock_allowed());
}

static void the_player_turns_itself_off_after_five_idle_minutes_on_battery(void)
{
    start_app_with_library();
    wait_ms(5 * 60000 - 1000);
    CHECK_EQUAL(0, fake_hal_power_off_count());
    wait_ms(1000);
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
}

static void playing_or_usb_power_keeps_the_player_on(void)
{
    start_app_with_library();
    play_first_album_track();
    for (int minute = 0; minute < 12; minute++) {
        wait_ms(60000);
    }
    CHECK_EQUAL(0, fake_hal_power_off_count());
    tap(KEY_PLAY);
    fake_hal_set_battery(
        (HalBattery){.known = true, .percent = 80, .millivolts = 3900, .usb_power = true});
    for (int minute = 0; minute < 12; minute++) {
        wait_ms(60000);
    }
    CHECK_EQUAL(0, fake_hal_power_off_count());
}

static void the_screen_turns_off_after_the_timeout(void)
{
    start_app();
    step();
    CHECK(fake_hal_display_on());
    wait_ms(DEFAULT_TIMEOUT_MS);
    CHECK(!fake_hal_display_on());
    int presents = fake_hal_present_count();
    step();
    CHECK_EQUAL(presents, fake_hal_present_count());
}

static void after_a_timeout_volume_changes_without_waking(void)
{
    start_app_with_library();
    play_first_album_track();
    uint8_t volume = app_player_status().volume;
    wait_ms(DEFAULT_TIMEOUT_MS);
    CHECK(!fake_hal_display_on());
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 1, app_player_status().volume);
    CHECK(!fake_hal_display_on());
}

static void the_timeout_setting_is_used(void)
{
    start_app();
    open_setting(SETTINGS_DISPLAY, DISPLAY_TIMEOUT_ROW);
    CHECK(title_is("Screen timeout"));
    move_up(2);
    tap(KEY_PLAY);
    wait_ms(SHORT_TIMEOUT_MS);
    CHECK(!fake_hal_display_on());
}

static void with_the_screen_off_media_keys_keep_working(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_BACK);
    CHECK(!title_is("Now Playing"));
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    uint8_t volume = app_player_status().volume;
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(volume + 1, app_player_status().volume);
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
    tap(KEY_PLAY);
    CHECK_EQUAL(PLAYER_PLAYING, app_player_status().state);
    hold(KEY_VOLUME_UP);
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    const char *title = app_screen_title();
    tap(KEY_MENU);
    tap(KEY_BACK);
    CHECK(title_is(title));
    CHECK(!fake_hal_display_on());
    tap(KEY_POWER);
    CHECK(fake_hal_display_on());
}

static void holding_power_saves_and_turns_the_player_off(void)
{
    start_app_with_library();
    play_first_album_track();
    int writes = fake_hal_write_count();
    hold_power();
    CHECK(fake_hal_write_count() > writes);
    CHECK_EQUAL(0, fake_hal_power_off_count());
    CHECK(fake_hal_display_on());
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
    CHECK(!fake_hal_display_on());
    tap(KEY_PLAY);
    CHECK_EQUAL(1, fake_hal_power_off_count());
}

static void a_one_second_power_hold_only_turns_the_screen_off(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_for(KEY_POWER, 1000);
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(0, fake_hal_power_off_count());
    CHECK(!fake_hal_display_on());
}

static void a_slightly_long_press_wakes_the_screen_without_switching_off(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    hold_for(KEY_POWER, 1000);
    CHECK_EQUAL(0, fake_hal_power_off_count());
    CHECK(fake_hal_display_on());
}

static void a_volume_hold_under_a_second_changes_the_volume(void)
{
    start_app_with_library();
    play_first_album_track();
    uint8_t volume = fake_hal_audio_volume();
    hold_for(KEY_VOLUME_UP, 800);
    CHECK_EQUAL(volume + 1, fake_hal_audio_volume());
    CHECK(playing_path_is(HELLS_BELLS_PATH));
}

static void keys_are_ignored_while_saying_goodbye(void)
{
    start_app_with_library();
    hold_power();
    const char *title = app_screen_title();
    tap(KEY_PLAY);
    CHECK(title_is(title));
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
}

static void hold_power_with_slow_save(void)
{
    fake_hal_set_milliseconds_per_write(20);
    fake_hal_queue_transition(KEY_POWER, true, now_ms);
    now_ms += 2000;
    step();
    now_ms = fake_hal_milliseconds();
    fake_hal_queue_transition(KEY_POWER, false, now_ms);
    now_ms += 10;
    step();
}

static bool center_has_color(Color color)
{
    for (int y = HAL_DISPLAY_HEIGHT / 3; y < 2 * HAL_DISPLAY_HEIGHT / 3; y++) {
        for (int x = HAL_DISPLAY_WIDTH / 4; x < 3 * HAL_DISPLAY_WIDTH / 4; x++) {
            if (fake_hal_pixel(x, y) == color) {
                return true;
            }
        }
    }
    return false;
}

static void goodbye_still_shows_when_saving_takes_time(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_power_with_slow_save();
    CHECK_EQUAL(0, fake_hal_power_off_count());
    CHECK(fake_hal_display_on());
    CHECK_EQUAL(DEFAULT_THEME.colors->background, fake_hal_pixel(4, 4));
    CHECK(center_has_color(DEFAULT_THEME.colors->text));
    wait_ms(GOODBYE_MS - 11);
    CHECK_EQUAL(0, fake_hal_power_off_count());
    wait_ms(1);
    CHECK_EQUAL(1, fake_hal_power_off_count());
    CHECK(!fake_hal_display_on());

    start_app_with_library();
    play_first_album_track();
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    hold_power_with_slow_save();
    CHECK_EQUAL(0, fake_hal_power_off_count());
    CHECK(fake_hal_display_on());
    CHECK_EQUAL(DEFAULT_THEME.colors->background, fake_hal_pixel(4, 4));
    CHECK(center_has_color(DEFAULT_THEME.colors->text));
    wait_ms(GOODBYE_MS - 11);
    CHECK_EQUAL(0, fake_hal_power_off_count());
    wait_ms(1);
    CHECK_EQUAL(1, fake_hal_power_off_count());
    CHECK(!fake_hal_display_on());
}

static void the_splash_ignores_keys_until_it_ends(void)
{
    start_app();
    app_show_splash();
    step();
    tap(KEY_PLAY);
    CHECK(title_is("Rippl"));
    wait_ms(SPLASH_MS);
    tap(KEY_PLAY);
    CHECK(title_is("Music"));
}

static void the_splash_draws_over_the_home_screen(void)
{
    start_app();
    app_show_splash();
    wait_ms(SPLASH_FADE_MS);
    Rect content = theme_content_area(&DEFAULT_THEME);
    CHECK_EQUAL(DEFAULT_THEME.colors->background, fake_hal_pixel(content.x + 2, content.y + 4));
}

static bool toast_is(const char *expected)
{
    return app_toast_text() != NULL && strcmp(expected, app_toast_text()) == 0;
}

static void start_without_a_card(void)
{
    fake_hal_reset();
    fake_hal_set_card_missing(true);
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
}

static void without_a_card_the_lists_ask_for_one(void)
{
    start_without_a_card();
    open_music_entry(MUSIC_ARTISTS_INDEX);
    CHECK(title_is("No microSD card"));
}

static void without_a_card_a_setting_change_asks_for_one(void)
{
    start_without_a_card();
    open_setting(SETTINGS_DISPLAY, DISPLAY_LYRICS_ROW);
    move_down(1);
    tap(KEY_PLAY);
    CHECK(toast_is("Insert a microSD card to save settings"));
}

static void a_refused_track_says_why_it_was_skipped(void)
{
    start_app_with_library();
    fake_hal_audio_set_refusal(
        (HalAudioRefusal){.problem = HAL_AUDIO_PROBLEM_RATE, .sample_rate = 192000});
    fake_hal_audio_refuse_plays(1);
    fake_hal_set_reserve_result(HAL_RESERVE_CREATED);
    rippl_log_forget();
    play_first_album_track();
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
    CHECK(toast_is("192 kHz isn't supported"));
    uint32_t size = 0;
    const uint8_t *log = fake_hal_file_bytes(RIPPL_LOG_PATH, &size);
    CHECK(log != NULL && size > RIPPL_LOG_BANNER_BYTES);
    CHECK(log != NULL && strstr((const char *)log + RIPPL_LOG_BANNER_BYTES,
                                "can't play this sample rate: /") != NULL);
}

static void music_folders_leaves_an_unticked_folder_out_of_the_rescan(void)
{
    start_app_with_library();
    fake_hal_add_directory_entry("/", "Rock", true, false);
    fake_hal_add_directory_entry("/", "Jazz", true, false);
    fake_hal_watch_dir("/Rock/");
    app_request_rescan();
    step();
    CHECK(toast_is("Library: 0 tracks"));
    CHECK_EQUAL(1, fake_hal_watched_dir_opens());
    open_setting(SETTINGS_LIBRARY, LIBRARY_FOLDERS_ROW);
    CHECK(title_is("Folders"));
    move_down(2);
    tap(KEY_PLAY);
    CHECK(title_is("Rock"));
    move_up(1);
    tap(KEY_PLAY);
    CHECK(title_is("Folders"));
    fake_hal_watch_dir("/Rock/");
    tap(KEY_BACK);
    step();
    CHECK(toast_is("Library: 0 tracks"));
    CHECK_EQUAL(0, fake_hal_watched_dir_opens());
    Settings saved;
    CHECK(saved_settings(&saved));
    CHECK_EQUAL(FOLDER_ROLE_OFF, folder_roles_for_name(&saved.folder_roles, "Rock"));
    SegmentStore store;
    segment_store_open(&store, library_store_files());
    fake_hal_watch_dir("/Rock");
    CHECK(music_check_unchanged(&store, &saved.folder_roles));
    CHECK_EQUAL(0, fake_hal_watched_dir_opens());
}

static void hidden_and_overlong_entries_are_ignored_by_folders_rescan_and_music_check(void)
{
    start_app_with_library();
    fake_hal_add_directory_entry("/", "HiddenDir", true, true);
    fake_hal_add_directory_entry("/", "VisibleDir", true, false);
    char overlong[300];
    memset(overlong, 'a', 260);
    memcpy(overlong + 260, ".mp3", 5);
    fake_hal_add_directory_entry("/VisibleDir", overlong, false, false);
    fake_hal_add_directory_entry("/VisibleDir", "hidden.mp3", false, true);
    for (int index = 0; index < 14; index++) {
        char name[16];
        snprintf(name, sizeof name, "track_%02d.mp3", index);
        fake_hal_add_directory_entry("/VisibleDir", name, false, false);
    }

    fake_hal_watch_dir("/HiddenDir/");
    app_request_rescan();
    step();
    CHECK_EQUAL(0, fake_hal_watched_dir_opens());

    SegmentStore store;
    segment_store_open(&store, library_store_files());
    FolderRoles roles = folder_roles_defaults();
    fake_hal_watch_dir("/HiddenDir");
    CHECK(music_check_unchanged(&store, &roles));
    CHECK_EQUAL(0, fake_hal_watched_dir_opens());

    open_music_entry(MUSIC_FOLDERS_INDEX);
    CHECK(title_is("Folders"));
    tap(KEY_PLAY);
    CHECK(title_is("VisibleDir"));
    move_down(13);
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    CHECK(playing_path_is("/VisibleDir/track_13.mp3"));
}

static void toggling_music_folders_again_and_again_keeps_rescanning(void)
{
    start_app_with_library();
    fake_hal_set_open_file_limit(8);
    fake_hal_add_directory_entry("/", "Rock", true, false);
    fake_hal_add_directory_entry("/", "Jazz", true, false);
    int held = fake_hal_open_files();
    for (int cycle = 0; cycle < 6; cycle++) {
        open_setting(SETTINGS_LIBRARY, LIBRARY_FOLDERS_ROW);
        CHECK(title_is("Folders"));
        move_down(2);
        tap(KEY_PLAY);
        if (cycle % 2 == 0) {
            move_up(1);
        } else {
            move_down(1);
        }
        tap(KEY_PLAY);
        tap(KEY_BACK);
        step();
        CHECK(toast_is("Library: 0 tracks"));
        CHECK_EQUAL(held, fake_hal_open_files());
    }
}

static void a_library_segment_that_cannot_be_made_is_not_called_a_full_card(void)
{
    start_app();
    fake_hal_set_empty_card(true);
    fake_hal_set_reserve_result(HAL_RESERVE_FAILED);
    app_request_rescan();
    step();
    CHECK(toast_is("Couldn't write the library"));
}

static void a_missing_library_file_on_a_full_card_says_there_is_no_room(void)
{
    start_app();
    fake_hal_set_empty_card(true);
    fake_hal_set_reserve_result(HAL_RESERVE_NO_SPACE);
    app_request_rescan();
    step();
    CHECK(toast_is("No room for the library on the card"));
}

static void rescanning_without_a_card_says_so(void)
{
    start_app_with_library();
    open_setting(SETTINGS_LIBRARY, LIBRARY_RESCAN_ROW);
    step();
    CHECK_EQUAL(0, fake_hal_scratch_borrow_count());
    CHECK(toast_is("No music found on the card"));
}

static void a_rescan_of_an_empty_card_writes_an_empty_library(void)
{
    start_app_with_library();
    fake_hal_set_empty_card(true);
    app_request_rescan();
    CHECK_EQUAL(0, fake_hal_scratch_borrow_count());
    step();
    CHECK_EQUAL(1, fake_hal_scratch_borrow_count());
    CHECK_EQUAL(0, fake_hal_scratch_outstanding());
    CHECK(fake_hal_library_writes() > 0);
    CHECK(toast_is("Library: 0 tracks"));
}

static void start_on_a_fresh_card(HalReserveResult result)
{
    fake_hal_reset();
    fake_hal_set_empty_card(true);
    fake_hal_set_reserve_result(result);
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
}

static void a_fresh_card_gets_the_player_files_and_a_first_scan(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    CHECK_EQUAL(RIPPL_LOG_BANNER_BYTES, fake_hal_reserved_size("/.rippl/rippl.log"));
    CHECK_EQUAL(SETTINGS_FILE_SIZE, fake_hal_reserved_size("/.rippl/settings.bin"));
    CHECK_EQUAL(RESUME_FILE_SIZE, fake_hal_reserved_size("/.rippl/resume.bin"));
    CHECK_EQUAL(UP_NEXT_FILE_SIZE, fake_hal_reserved_size("/.rippl/queue.bin"));
    step();
    CHECK_EQUAL(1, fake_hal_scratch_borrow_count());
    CHECK(toast_is("Library: 0 tracks"));
}

static void a_card_that_has_the_files_is_not_rescanned(void)
{
    start_on_a_fresh_card(HAL_RESERVE_EXISTS);
    CHECK_EQUAL(4, fake_hal_reserve_count());
    step();
    CHECK_EQUAL(0, fake_hal_scratch_borrow_count());
}

static void unchanged_music_is_not_rescanned_after_usb(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    CHECK_EQUAL(1, fake_hal_scratch_borrow_count());
    app_request_rescan_if_music_changed();
    step();
    CHECK_EQUAL(1, fake_hal_scratch_borrow_count());
}

static void a_new_firmware_checks_the_music_once_without_rescanning(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    CHECK_EQUAL(1, fake_hal_scratch_borrow_count());
    fake_hal_set_version("newer");
    restart_app();
    int walks_before = fake_hal_dir_open_count();
    int held = fake_hal_open_files();
    step();
    CHECK(fake_hal_dir_open_count() > walks_before);
    CHECK_EQUAL(1, fake_hal_scratch_borrow_count());
    CHECK_EQUAL(held, fake_hal_open_files());
    restart_app();
    int walks_after_restart = fake_hal_dir_open_count();
    step();
    CHECK_EQUAL(walks_after_restart, fake_hal_dir_open_count());
}

static void a_new_firmware_shows_the_splash_then_checks_the_music_on_a_lit_screen(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    fake_hal_set_version("newer");
    restart_app();
    int walks_before = fake_hal_dir_open_count();
    app_show_splash();
    step();
    CHECK_EQUAL(walks_before, fake_hal_dir_open_count());
    CHECK(fake_hal_display_on());
    int presents = fake_hal_present_count();
    wait_ms(SPLASH_MS);
    CHECK(fake_hal_dir_open_count() > walks_before);
    CHECK(fake_hal_presents_at_last_dir_open() > presents);
    CHECK(fake_hal_lit_at_last_dir_open());
}

static void the_music_check_after_usb_says_so_before_walking_the_card(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    int presents = fake_hal_present_count();
    app_request_rescan_if_music_changed();
    step();
    CHECK(fake_hal_presents_at_last_dir_open() > presents);
}

static void change_stored_fingerprint(void)
{
    static SegmentStore store;
    segment_store_open(&store, library_store_files());
    segment_store_begin(&store);
    segment_store_set_value(&store, LIBRARY_VALUE_FINGERPRINT_A,
                            segment_store_value(&store, LIBRARY_VALUE_FINGERPRINT_A) ^ 1u);
    CHECK_EQUAL(SEGMENT_OK, segment_store_commit(&store));
}

static void a_new_firmware_rescans_music_that_changed(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    change_stored_fingerprint();
    fake_hal_set_version("newer");
    restart_app();
    step();
    CHECK_EQUAL(2, fake_hal_scratch_borrow_count());
}

static void a_new_firmware_rebuilds_a_library_it_cannot_read(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    static const uint8_t OLD_VERSION[2] = {2, 0};
    static SegmentStore store;
    segment_store_open(&store, library_store_files());
    char path[SEGMENT_PATH_CAPACITY];
    segment_store_path(SEGMENT_POOL_LIBRARY, store.committed.streams[LIBRARY_STREAM_INDEX].head,
                       path);
    CHECK(hal_file_write_at(path, 4, OLD_VERSION, sizeof OLD_VERSION));
    fake_hal_set_version("newer");
    restart_app();
    step();
    CHECK_EQUAL(2, fake_hal_scratch_borrow_count());
}

static void a_different_stored_fingerprint_is_rescanned_after_usb(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    change_stored_fingerprint();
    app_request_rescan_if_music_changed();
    step();
    CHECK_EQUAL(2, fake_hal_scratch_borrow_count());
}

static void a_card_that_cannot_be_walked_is_rescanned_after_usb(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    fake_hal_set_empty_card(false);
    app_request_rescan_if_music_changed();
    step();
    CHECK(toast_is("No music found on the card"));
}

static void a_full_card_says_it_is_full(void)
{
    start_on_a_fresh_card(HAL_RESERVE_NO_SPACE);
    step();
    CHECK_EQUAL(0, fake_hal_scratch_borrow_count());
    CHECK(toast_is("The card is full"));
}

static void a_rescan_without_scratch_memory_says_so(void)
{
    start_app_with_library();
    fake_hal_set_empty_card(true);
    fake_hal_refuse_scratch(true);
    app_request_rescan();
    step();
    fake_hal_refuse_scratch(false);
    CHECK(toast_is("Couldn't free memory for the scan"));
}

static bool rescan_message_is(ScanResult result, const char *expected)
{
    char text[48];
    RescanOutcome outcome = {.result = result};
    return strcmp(expected, library_rescan_message(outcome, text, sizeof text)) == 0;
}

static void each_way_a_scan_runs_out_has_its_own_message(void)
{
    CHECK(rescan_message_is(SCAN_OUT_OF_MEMORY, "Library too big for the player's memory"));
    CHECK(rescan_message_is(SCAN_TOO_MANY, "Too many tracks for the player"));
    CHECK(rescan_message_is(SCAN_NO_ROOM, "No room for the library on the card"));
    CHECK(rescan_message_is(SCAN_CARD_UNREADABLE, "Couldn't read the card"));
    CHECK(rescan_message_is(SCAN_CANCELLED, "Library scan cancelled"));
    char text[64];
    RescanOutcome partial = {
        .result = SCAN_OK, .cover_result = SCAN_CANCELLED, .covers = {.albums = 5, .covers = 3}};
    CHECK_EQUAL(0, strcmp("Cover scan cancelled (3 saved)",
                          library_rescan_message(partial, text, sizeof text)));
}

static int back_press_injects;

static void inject_one_back_press(void)
{
    if (back_press_injects == 0 && fake_hal_scratch_borrow_count() > 0) {
        back_press_injects++;
        fake_hal_queue_transition(KEY_BACK, true, now_ms);
    }
}

static void inject_two_back_presses(void)
{
    if (back_press_injects < 2 && fake_hal_scratch_borrow_count() > 0) {
        back_press_injects++;
        fake_hal_queue_transition(KEY_BACK, true, now_ms);
    }
}

static void pressing_back_once_does_not_cancel_a_rescan(void)
{
    start_app_with_library();
    fake_hal_set_empty_card(true);
    back_press_injects = 0;
    fake_hal_set_keep_alive_hook(inject_one_back_press);
    app_request_rescan();
    step();
    fake_hal_set_keep_alive_hook(NULL);
    static SegmentStore store;
    segment_store_open(&store, library_store_files());
    CHECK_EQUAL(0u, segment_store_value(&store, LIBRARY_VALUE_FLAGS));
    CHECK(!toast_is("Library scan cancelled"));
}

static void pressing_back_twice_cancels_a_rescan_and_shows_boot_toast_next_start(void)
{
    start_app_with_library();
    fake_hal_set_empty_card(true);
    back_press_injects = 0;
    fake_hal_set_keep_alive_hook(inject_two_back_presses);
    app_request_rescan();
    step();
    fake_hal_set_keep_alive_hook(NULL);
    CHECK(toast_is("Library scan cancelled"));
    static SegmentStore store;
    segment_store_open(&store, library_store_files());
    CHECK_EQUAL((uint32_t)LIBRARY_FLAG_SCAN_INCOMPLETE,
                segment_store_value(&store, LIBRARY_VALUE_FLAGS));

    int borrows_before = fake_hal_scratch_borrow_count();
    restart_app();
    CHECK(toast_is("Library scan incomplete. Rescan in Settings."));
    step();
    CHECK_EQUAL(borrows_before, fake_hal_scratch_borrow_count());

    segment_store_open(&store, library_store_files());
    segment_store_begin(&store);
    segment_store_set_value(&store, LIBRARY_VALUE_FLAGS, LIBRARY_FLAG_COVERS_INCOMPLETE);
    CHECK_EQUAL(SEGMENT_OK, segment_store_commit(&store));
    restart_app();
    CHECK(toast_is("Covers incomplete. Rescan in Settings."));
    step();
    CHECK_EQUAL(borrows_before, fake_hal_scratch_borrow_count());
}

static bool notice_is(const char *expected)
{
    return app_notice_message() != NULL && strcmp(expected, app_notice_message()) == 0;
}

static int timeout_hook_stage;
static bool timeout_saw_warning;
static bool timeout_saw_reverted;

static void scan_cancel_timeout_hook(void)
{
    const char *warning = i18n_text(STR_RESCAN_CANCEL_SCAN);
    if (fake_hal_scratch_borrow_count() == 0) {
        return;
    }
    if (timeout_hook_stage == 0) {
        timeout_hook_stage = 1;
        fake_hal_queue_transition(KEY_BACK, true, now_ms);
        return;
    }
    if (timeout_hook_stage == 1 && notice_is(warning)) {
        timeout_saw_warning = true;
        timeout_hook_stage = 2;
        now_ms += 3000;
        fake_hal_set_milliseconds(now_ms);
        return;
    }
    if (timeout_hook_stage == 2 && app_notice_message() != NULL && !notice_is(warning) &&
        (notice_is(i18n_text(STR_RESCAN_STARTING)) ||
         strstr(app_notice_message(), "tracks so far") != NULL)) {
        timeout_saw_reverted = true;
        timeout_hook_stage = 3;
        fake_hal_queue_transition(KEY_BACK, true, now_ms);
    }
}

static void cover_cancel_timeout_hook(void)
{
    const char *warning = i18n_text(STR_RESCAN_CANCEL_COVERS);
    if (fake_hal_scratch_borrow_count() == 0) {
        return;
    }
    if (timeout_hook_stage == 0 && notice_is("0 of 3 albums")) {
        timeout_hook_stage = 1;
        fake_hal_queue_transition(KEY_BACK, true, now_ms);
        return;
    }
    if (timeout_hook_stage == 1 && notice_is(warning)) {
        timeout_saw_warning = true;
        timeout_hook_stage = 2;
        now_ms += 3000;
        fake_hal_set_milliseconds(now_ms);
        return;
    }
    if (timeout_hook_stage == 2 && app_notice_message() != NULL && !notice_is(warning) &&
        strstr(app_notice_message(), "of 3 albums") != NULL) {
        timeout_saw_reverted = true;
        timeout_hook_stage = 3;
        fake_hal_queue_transition(KEY_BACK, true, now_ms);
    }
}

static void add_tagged_wav(const char *folder, const char *name, uint8_t *buffer)
{
    static const uint8_t TEMPLATE[70] = {
        'R', 'I', 'F', 'F', 62,  0,   0,   0,   'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16, 0,
        0,   0,   1,   0,   2,   0,   68,  172, 0,   0,   16,  177, 2,   0,   4,   0,   16, 0,
        'L', 'I', 'S', 'T', 18,  0,   0,   0,   'I', 'N', 'F', 'O', 'I', 'P', 'R', 'D', 6,  0,
        0,   0,   'A', 'l', 'p', 'h', 'a', 0,   'd', 'a', 't', 'a', 0,   0,   0,   0,
    };
    memcpy(buffer, TEMPLATE, sizeof TEMPLATE);
    memcpy(buffer + 56, folder, 5);
    char dir[64];
    char path[96];
    snprintf(dir, sizeof dir, "/%s/", folder);
    snprintf(path, sizeof path, "/%s/%s", folder, name);
    fake_hal_add_directory_entry("/", folder, true, false);
    fake_hal_add_directory_entry(dir, name, false, false);
    fake_hal_add_file(path, buffer, sizeof TEMPLATE);
}

static void scan_and_cover_cancel_warnings_revert_after_timeout(void)
{
    static uint8_t wav_a[70];
    static uint8_t wav_b[70];
    static uint8_t wav_c[70];

    start_app_with_library();
    add_tagged_wav("Alpha", "one.wav", wav_a);
    add_tagged_wav("Beta1", "two.wav", wav_b);
    add_tagged_wav("Gamma", "three.wav", wav_c);
    timeout_hook_stage = 0;
    timeout_saw_warning = false;
    timeout_saw_reverted = false;
    fake_hal_set_keep_alive_hook(scan_cancel_timeout_hook);
    app_request_rescan();
    step();
    fake_hal_set_keep_alive_hook(NULL);
    CHECK(timeout_saw_warning);
    CHECK(timeout_saw_reverted);
    static SegmentStore store;
    segment_store_open(&store, library_store_files());
    CHECK_EQUAL(0u, segment_store_value(&store, LIBRARY_VALUE_FLAGS));
    CHECK(!toast_is("Library scan cancelled"));

    start_app_with_library();
    add_tagged_wav("Alpha", "one.wav", wav_a);
    add_tagged_wav("Beta1", "two.wav", wav_b);
    add_tagged_wav("Gamma", "three.wav", wav_c);
    timeout_hook_stage = 0;
    timeout_saw_warning = false;
    timeout_saw_reverted = false;
    fake_hal_set_keep_alive_hook(cover_cancel_timeout_hook);
    app_request_rescan();
    step();
    fake_hal_set_keep_alive_hook(NULL);
    CHECK(timeout_saw_warning);
    CHECK(timeout_saw_reverted);
    segment_store_open(&store, library_store_files());
    CHECK_EQUAL(0u, segment_store_value(&store, LIBRARY_VALUE_FLAGS));
}

static void a_rescan_borrows_the_idle_audio_buffer_for_its_listing(void)
{
    start_app_with_library();
    fake_hal_set_empty_card(true);
    app_request_rescan();
    step();
    CHECK_EQUAL(1, fake_hal_listing_borrow_count());
}

static void a_rescan_replaces_the_covers(void)
{
    start_app_with_library();
    static SegmentStore store;
    Covers covers;
    segment_store_open(&store, library_store_files());
    CHECK(covers_open(&covers, &store, FIXTURE_ALBUMS));
    fake_hal_set_empty_card(true);
    app_request_rescan();
    step();
    segment_store_open(&store, library_store_files());
    CHECK(!covers_open(&covers, &store, 0));
    CHECK(toast_is("Library: 0 tracks"));
}

static void a_rescan_keeps_the_stall_watch_fed(void)
{
    start_app_with_library();
    fake_hal_set_empty_card(true);
    app_request_rescan();
    int before = fake_hal_keep_alive_count();
    step();
    CHECK(fake_hal_keep_alive_count() > before);
}

static void the_sleep_timer_turns_the_player_off(void)
{
    start_app_with_library();
    fake_hal_set_battery(
        (HalBattery){.known = true, .percent = 80, .millivolts = 3900, .usb_power = true});
    open_top_setting(SETTINGS_SLEEP_INDEX);
    CHECK(title_is("Sleep timer"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK(app_toast_text() != NULL);
    wait_ms(FIFTEEN_MINUTES_MS - 1000);
    CHECK(!app_charging());
    wait_ms(1000);
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(0, fake_hal_power_off_count());
    CHECK(app_charging());
}

static const HalBattery ON_USB = {
    .known = true, .percent = 64, .millivolts = 3900, .usb_power = true, .charging = true};

static void switching_off_on_usb_power_shows_the_charge_screen(void)
{
    start_app_with_library();
    play_first_album_track();
    fake_hal_set_battery(ON_USB);
    hold_power();
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(0, fake_hal_power_off_count());
    CHECK(app_charging());
    CHECK(fake_hal_display_on());
    CHECK_EQUAL(PLAYER_PAUSED, app_player_status().state);
}

static void the_charge_screen_goes_dark_and_a_key_lights_it(void)
{
    start_app_with_library();
    fake_hal_set_battery(ON_USB);
    hold_power();
    wait_ms(GOODBYE_MS);
    wait_ms(5000);
    CHECK(!fake_hal_display_on());
    tap(KEY_PLAY);
    CHECK(fake_hal_display_on());
    CHECK(app_charging());
}

static void holding_power_on_the_charge_screen_turns_the_player_on(void)
{
    start_app_with_library();
    fake_hal_set_battery(ON_USB);
    hold_power();
    wait_ms(GOODBYE_MS);
    hold_power();
    CHECK(!app_charging());
    CHECK(fake_hal_display_on());
    CHECK_EQUAL(0, fake_hal_power_off_count());
}

static void unplugging_on_the_charge_screen_turns_the_player_off(void)
{
    start_app_with_library();
    fake_hal_set_battery(ON_USB);
    hold_power();
    wait_ms(GOODBYE_MS);
    fake_hal_set_battery((HalBattery){.known = true, .percent = 64, .millivolts = 3900});
    wait_ms(500);
    CHECK_EQUAL(1, fake_hal_power_off_count());
}

static void a_cable_start_opens_the_charge_screen(void)
{
    fake_hal_reset();
    fake_hal_set_battery(ON_USB);
    fake_hal_set_usb_start(true);
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
    CHECK(app_charging());
    wait_ms(100);
    CHECK(fake_hal_display_on());
    CHECK(!fake_hal_bluetooth_powered());
}

static void an_empty_battery_saves_and_turns_the_player_off(void)
{
    start_app_with_library();
    play_first_album_track();
    int writes = fake_hal_write_count();
    fake_hal_set_battery((HalBattery){.known = true, .percent = 0, .millivolts = 3400});
    wait_ms(300);
    wait_ms(1900);
    CHECK_EQUAL(0, fake_hal_power_off_count());
    wait_ms(300);
    CHECK(fake_hal_write_count() > writes);
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
}

static void an_empty_battery_on_usb_power_keeps_playing(void)
{
    start_app_with_library();
    play_first_album_track();
    fake_hal_set_battery(
        (HalBattery){.known = true, .percent = 0, .millivolts = 3400, .usb_power = true});
    wait_ms(5000);
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(0, fake_hal_power_off_count());
}

static void open_albums_and_hold_the_first(void)
{
    open_music_entry(MUSIC_ALBUMS_INDEX);
    hold(KEY_PLAY);
}

static void open_first_album(void)
{
    open_music_entry(MUSIC_ALBUMS_INDEX);
    tap(KEY_PLAY);
}

static void holding_play_on_a_song_offers_up_next(void)
{
    start_app_with_library();
    open_first_album();
    hold(KEY_PLAY);
    CHECK(title_is("Hells Bells"));
    tap(KEY_BACK);
    CHECK(title_is("Back In Black"));
}

static void play_next_from_a_list_queues_the_song(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_BACK);
    move_down(1);
    hold(KEY_PLAY);
    tap(KEY_PLAY);
    CHECK(toast_is("Playing next"));
    CHECK(title_is("Back In Black"));
    CHECK(playing_path_is(HELLS_BELLS_PATH));
}

static void add_to_up_next_from_a_list_queues_the_song(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_BACK);
    move_down(1);
    hold(KEY_PLAY);
    move_down(1);
    tap(KEY_PLAY);
    CHECK(toast_is("Added to Up Next"));
    CHECK(title_is("Back In Black"));
}

static void play_next_with_nothing_playing_starts_the_song(void)
{
    start_app_with_library();
    open_first_album();
    hold(KEY_PLAY);
    tap(KEY_PLAY);
    CHECK(playing_path_is(HELLS_BELLS_PATH));
    CHECK(toast_is("Playing"));
}

static void menu_on_now_playing_opens_up_next(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_MENU);
    CHECK(title_is("Up Next"));
    tap(KEY_MENU);
    CHECK(title_is("Now Playing"));
    tap(KEY_MENU);
    tap(KEY_BACK);
    CHECK(title_is("Now Playing"));
}

static void choosing_a_song_in_up_next_plays_it(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_MENU);
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
}

static void holding_play_on_an_album_adds_it_to_favorites(void)
{
    start_app_with_library();
    open_albums_and_hold_the_first();
    CHECK(title_is("Albums"));
    CHECK(toast_is("Added to Favourites"));
    tap(KEY_BACK);
    move_down(MUSIC_FAVORITES_INDEX - MUSIC_ALBUMS_INDEX);
    tap(KEY_PLAY);
    CHECK(title_is("Favourites"));
    tap(KEY_PLAY);
    CHECK(title_is("Back In Black"));
}

static void holding_play_in_favorites_removes_the_album(void)
{
    start_app_with_library();
    open_albums_and_hold_the_first();
    tap(KEY_BACK);
    move_down(MUSIC_FAVORITES_INDEX - MUSIC_ALBUMS_INDEX);
    tap(KEY_PLAY);
    hold(KEY_PLAY);
    CHECK(toast_is("Removed from Favourites"));
    tap(KEY_PLAY);
    CHECK(title_is("Favourites"));
}

static void favorites_survive_a_restart(void)
{
    start_app_with_library();
    open_albums_and_hold_the_first();
    restart_app();
    open_music_entry(MUSIC_FAVORITES_INDEX);
    tap(KEY_PLAY);
    CHECK(title_is("Back In Black"));
}

static void a_toast_disappears_after_a_while(void)
{
    start_app_with_library();
    open_albums_and_hold_the_first();
    wait_ms(TOAST_DURATION_MS);
    CHECK(app_toast_text() == NULL);
}

static void playlists_open_from_the_music_menu(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_PLAYLISTS_INDEX);
    CHECK(title_is("Playlists"));
    tap(KEY_PLAY);
    CHECK(title_is("Road Trip"));
    tap(KEY_PLAY);
    CHECK(playing_path_is(SHOOTS_PATH));
}

static void start_with(StartScreen start)
{
    start_app_with_library();
    open_setting(SETTINGS_SYSTEM, SYSTEM_START_ROW);
    CHECK(title_is("Start screen"));
    move_down((int)start);
    tap(KEY_PLAY);
    restart_app();
}

static void the_start_screen_setting_opens_albums(void)
{
    start_with(START_ALBUMS);
    CHECK(title_is("Albums"));
    tap(KEY_BACK);
    CHECK(title_is("Music"));
    tap(KEY_BACK);
    CHECK(title_is("Rippl"));
}

static void the_start_screen_setting_opens_now_playing(void)
{
    start_with(START_NOW_PLAYING);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(2, app_screen_depth());
}

static void settle(void)
{
    for (int count = 0; count < SETTLE_STEPS; count++) {
        wait_ms(16);
    }
}

static void cover_flow_opens_from_the_music_menu(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_COVER_FLOW_INDEX);
    CHECK(title_is("Cover Flow"));
    tap(KEY_BACK);
    CHECK(title_is("Music"));
}

static void cover_flow_needs_a_library(void)
{
    start_app();
    open_music_entry(MUSIC_COVER_FLOW_INDEX);
    CHECK(title_is("No library"));
}

static void cover_flow_runs_by_album_artist_and_opens_the_centre_album(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_COVER_FLOW_INDEX);
    tap(KEY_PLAY);
    CHECK(title_is("High Voltage"));
    tap(KEY_BACK);
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Back In Black"));
}

static void cover_flow_shows_the_centre_cover(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_COVER_FLOW_INDEX);
    settle();
    CHECK_EQUAL(BLUE_COVER, fake_hal_pixel(COVER_CENTER_X, COVER_CENTER_Y));
    move_down(1);
    settle();
    CHECK_EQUAL(RED_COVER, fake_hal_pixel(COVER_CENTER_X, COVER_CENTER_Y));
}

static void cover_flow_starts_at_the_playing_album(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    open_music_entry(MUSIC_COVER_FLOW_INDEX);
    tap(KEY_PLAY);
    CHECK(title_is("Back In Black"));
}

static void cover_flow_starts_with_a_random_album(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_COVER_FLOW_INDEX);
    move_up(1);
    settle();
    CHECK(title_is("Cover Flow"));
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    PlayerStatus status = app_player_status();
    CHECK_EQUAL(PLAYER_PLAYING, status.state);
    CHECK_EQUAL(1, status.place.number);
}

static void holding_play_in_cover_flow_toggles_a_favorite(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_COVER_FLOW_INDEX);
    hold(KEY_PLAY);
    CHECK(toast_is("Added to Favourites"));
    CHECK(title_is("Cover Flow"));
}

static void folders_stay_lists_by_default(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_FOLDERS_INDEX);
    CHECK(title_is("Folders"));
}

static bool area_has_color(Rect area, Color color)
{
    for (int y = area.y; y < area.y + area.height; y++) {
        for (int x = area.x; x < area.x + area.width; x++) {
            if (fake_hal_pixel(x, y) == color) {
                return true;
            }
        }
    }
    return false;
}

static void the_header_shows_the_play_state_and_battery(void)
{
    start_app_with_library();
    fake_hal_set_battery((HalBattery){.known = true, .percent = HALF_BATTERY, .charging = false});
    Color icon = DEFAULT_THEME.colors->header_text;
    step();
    CHECK(!area_has_color(status_bar_playback_area(&DEFAULT_THEME), icon));
    CHECK(area_has_color(status_bar_battery_area(&DEFAULT_THEME), icon));
    play_first_album_track();
    CHECK(area_has_color(status_bar_playback_area(&DEFAULT_THEME), icon));
}

static void stopping_the_app_saves_the_session(void)
{
    start_app_with_library();
    play_first_album_track();
    int writes = fake_hal_write_count();
    app_stop();
    Settings settings;
    CHECK_EQUAL(writes + 2, fake_hal_write_count());
    CHECK(saved_settings(&settings));
}

static void each_step_records_its_duration(void)
{
    start_app();
    fake_hal_set_microseconds_per_read(4000);
    step();
    CHECK(frame_stats_worst_us(app_frame_stats()) > 0);
}

static void a_notice_is_drawn_at_once_over_the_current_screen(void)
{
    start_app();
    step();
    int presents = fake_hal_present_count();
    long pixels = fake_hal_pixels_written();
    app_show_notice("USB", "Connected to a computer");
    CHECK_EQUAL(presents + 1, fake_hal_present_count());
    CHECK(fake_hal_pixels_written() > pixels);
    CHECK(title_is("Rippl"));
}

static void a_notice_turns_the_display_on(void)
{
    start_app();
    wait_ms(DEFAULT_TIMEOUT_MS);
    CHECK(!fake_hal_display_on());
    app_show_notice("USB", "Connected to a computer");
    CHECK(fake_hal_display_on());
}

static void waking_keeps_the_screen_on_for_a_full_timeout(void)
{
    start_app();
    step();
    now_ms += DEFAULT_TIMEOUT_MS * 4;
    fake_hal_set_milliseconds(now_ms);
    app_wake();
    wait_ms(DEFAULT_TIMEOUT_MS - 1000);
    CHECK(fake_hal_display_on());
    wait_ms(1000);
    CHECK(!fake_hal_display_on());
}

static void diagnostics_shows_the_firmware_version_from_the_hal(void)
{
    start_app();
    fake_hal_set_version("1e8bebb");
    const char *value = app_diagnostics_value(DIAGNOSTICS_FIRMWARE_INDEX);
    CHECK(value != NULL);
    CHECK(strcmp("1e8bebb", value) == 0);
}

static uint16_t cover_probe(void)
{
    return fake_hal_pixel(DEFAULT_THEME.metrics.padding + 56, 108);
}

static void now_playing_shows_the_album_cover(void)
{
    start_app_with_library();
    play_first_album_track();
    wait_ms(SLIDE_DURATION_MS);
    step();
    CHECK_EQUAL(0xF800, cover_probe());
}

static void now_playing_without_a_cover_keeps_the_text_layout(void)
{
    start_app_with_library();
    open_music_entry(MUSIC_ALBUMS_INDEX);
    move_down(1);
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    step();
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(DEFAULT_THEME.colors->background, cover_probe());
}

static void an_unchanged_frame_sends_no_pixels(void)
{
    start_app();
    step();
    long pixels = fake_hal_pixels_written();
    step();
    CHECK_EQUAL(pixels, fake_hal_pixels_written());
}

static void a_calm_frame_is_not_drawn_again_for_a_while(void)
{
    start_app();
    step();
    step();
    int presents = fake_hal_present_count();
    now_ms += 10;
    step();
    CHECK_EQUAL(presents, fake_hal_present_count());
    CHECK(app_idle());
    now_ms += 200;
    step();
    CHECK_EQUAL(presents + 1, fake_hal_present_count());
    CHECK(!app_idle());
}

static void a_key_draws_the_next_frame_at_once(void)
{
    start_app();
    step();
    step();
    int presents = fake_hal_present_count();
    fake_hal_queue_transition(KEY_VOLUME_UP, true, now_ms);
    now_ms += 10;
    step();
    CHECK_EQUAL(presents + 1, fake_hal_present_count());
}

static void play_opens_a_menu_row_while_the_key_is_still_down(void)
{
    start_app();
    step();
    fake_hal_queue_transition(KEY_PLAY, true, now_ms);
    now_ms += 10;
    step();
    CHECK(title_is("Music"));
    fake_hal_queue_transition(KEY_PLAY, false, now_ms);
    now_ms += 10;
    step();
    CHECK(title_is("Music"));
}

static void moving_the_selection_sends_only_part_of_the_screen(void)
{
    start_app();
    step();
    long pixels = fake_hal_pixels_written();
    tap(KEY_VOLUME_UP);
    wait_ms(SLIDE_DURATION_MS);
    long sent = fake_hal_pixels_written() - pixels;
    CHECK(sent > 0);
    CHECK(sent < FULL_FRAME_PIXELS / 2);
}

static void a_selection_slide_keeps_drawing_before_the_idle_timer(void)
{
    start_app();
    step();
    step();
    fake_hal_queue_transition(KEY_VOLUME_UP, true, now_ms);
    step();
    int presents = fake_hal_present_count();
    now_ms += 20;
    step();
    CHECK(fake_hal_present_count() > presents);
}

static void restarting_the_app_sends_a_whole_frame_again(void)
{
    start_app();
    step();
    restart_app();
    long pixels = fake_hal_pixels_written();
    step();
    CHECK_EQUAL(pixels + FULL_FRAME_PIXELS, fake_hal_pixels_written());
}

static void play_on_the_playing_track_opens_now_playing_without_restarting(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_BACK);
    CHECK(!title_is("Now Playing"));
    int plays = fake_hal_audio_play_count();
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(plays, fake_hal_audio_play_count());
}

static void play_on_another_track_starts_it(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_BACK);
    move_down(1);
    int plays = fake_hal_audio_play_count();
    tap(KEY_PLAY);
    CHECK(title_is("Now Playing"));
    CHECK_EQUAL(plays + 1, fake_hal_audio_play_count());
    CHECK(playing_path_is(SHOOT_TO_THRILL_PATH));
}

static void idling_in_the_menus_stays_put_while_playing(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_BACK);
    for (uint32_t waited = 0; waited < IDLE_MS; waited += 1000) {
        wait_ms(1000);
    }
    CHECK(fake_hal_display_on());
    CHECK(!title_is("Now Playing"));
}

static void the_key_test_stays_open_after_waking(void)
{
    with_diagnostics = true;
    start_app_with_library();
    with_diagnostics = false;
    play_first_album_track();
    hold_back();
    move_down(HOME_DIAGNOSTICS_INDEX);
    tap(KEY_PLAY);
    move_down(DIAGNOSTICS_SYSTEM_GROUP);
    tap(KEY_PLAY);
    move_down(DIAGNOSTICS_KEY_TEST_INDEX);
    tap(KEY_PLAY);
    CHECK(title_is("Key test"));
    tap(KEY_POWER);
    tap(KEY_POWER);
    CHECK(title_is("Key test"));
}

static void waking_the_screen_shows_now_playing_while_playing(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_BACK);
    tap(KEY_POWER);
    CHECK(!fake_hal_display_on());
    tap(KEY_POWER);
    CHECK(fake_hal_display_on());
    CHECK(title_is("Now Playing"));
}

static void waking_while_paused_keeps_the_screen(void)
{
    start_app_with_library();
    play_first_album_track();
    tap(KEY_PLAY);
    tap(KEY_BACK);
    tap(KEY_POWER);
    tap(KEY_POWER);
    CHECK(!title_is("Now Playing"));
}

static void open_diagnostics_row(int group, int index)
{
    move_down(HOME_DIAGNOSTICS_INDEX);
    tap(KEY_PLAY);
    move_down(group);
    tap(KEY_PLAY);
    move_down(index);
}

static void the_cpu_clock_cycles_through_24_96_and_200_mhz(void)
{
    start_app_with_diagnostics();
    open_diagnostics_row(DIAGNOSTICS_SYSTEM_GROUP, DIAGNOSTICS_CPU_CLOCK_INDEX);
    CHECK_EQUAL(200, hal_system_clock_mhz());
    tap(KEY_PLAY);
    CHECK_EQUAL(24, hal_system_clock_mhz());
    tap(KEY_PLAY);
    CHECK_EQUAL(96, hal_system_clock_mhz());
    tap(KEY_PLAY);
    CHECK_EQUAL(200, hal_system_clock_mhz());
}

static void ignored_power_taps_leave_the_screen_on_but_a_hold_still_switches_off(void)
{
    start_app_with_diagnostics();
    open_diagnostics_row(DIAGNOSTICS_POWER_GROUP, DIAGNOSTICS_POWER_TAPS_INDEX);
    tap(KEY_PLAY);
    tap(KEY_POWER);
    CHECK(fake_hal_display_on());
    hold_power();
    wait_ms(GOODBYE_MS);
    CHECK_EQUAL(1, fake_hal_power_off_count());
}
static void the_accelerator_test_runs_once_per_press(void)
{
    start_app_with_diagnostics();
    open_diagnostics_row(DIAGNOSTICS_SYSTEM_GROUP, DIAGNOSTICS_ACCEL_INDEX);
    CHECK_EQUAL(0, fake_hal_core1_accel_count());
    tap(KEY_PLAY);
    CHECK_EQUAL(1, fake_hal_core1_accel_count());
    CHECK(title_is("System"));
}

static void a_clock_that_does_not_lock_stays_where_it_was(void)
{
    start_app_with_diagnostics();
    fake_hal_refuse_clock_switch();
    open_diagnostics_row(DIAGNOSTICS_SYSTEM_GROUP, DIAGNOSTICS_CPU_CLOCK_INDEX);
    tap(KEY_PLAY);
    CHECK_EQUAL(200, hal_system_clock_mhz());
    CHECK(title_is("System"));
}

static void menu_opens_now_playing_from_anywhere_while_playing(void)
{
    start_app_with_library();
    play_first_album_track();
    hold_back();
    CHECK(title_is("Rippl"));
    tap(KEY_MENU);
    CHECK(title_is("Now Playing"));
    int depth = app_screen_depth();
    tap(KEY_MENU);
    CHECK(title_is("Up Next"));
    CHECK_EQUAL(depth + 1, app_screen_depth());
}

static void menu_does_nothing_while_nothing_plays(void)
{
    start_app_with_library();
    tap(KEY_MENU);
    CHECK(title_is("Rippl"));
}

static void the_clock_is_under_display_and_date_time_under_system(void)
{
    start_app_with_library();
    open_setting(SETTINGS_DISPLAY, DISPLAY_CLOCK_ROW);
    CHECK(title_is("Clock"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Display"));
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(CLOCK_ON, settings.options[OPTION_CLOCK]);
    tap(KEY_BACK);
    CHECK(title_is("Settings"));
    move_down(SETTINGS_SYSTEM - SETTINGS_DISPLAY);
    tap(KEY_PLAY);
    CHECK(title_is("System"));
    move_down(SYSTEM_DATE_TIME_ROW);
    tap(KEY_PLAY);
    CHECK(title_is("Date & time"));
    tap(KEY_BACK);
    CHECK(title_is("System"));
    tap(KEY_BACK);
    CHECK(title_is("Settings"));
}

static void back_leaves_a_setting_then_its_group_then_settings(void)
{
    start_app_with_library();
    open_setting(SETTINGS_SOUND, SOUND_GAIN_ROW);
    CHECK(title_is("Gain"));
    tap(KEY_BACK);
    CHECK(title_is("Sound"));
    tap(KEY_BACK);
    CHECK(title_is("Settings"));
    tap(KEY_BACK);
    CHECK(title_is("Rippl"));
}

static void settings_and_its_groups_keep_their_selected_rows(void)
{
    start_app_with_library();
    open_setting(SETTINGS_DISPLAY, DISPLAY_BRIGHTNESS_ROW);
    tap(KEY_BACK);
    tap(KEY_BACK);
    tap(KEY_BACK);
    CHECK(title_is("Rippl"));
    tap(KEY_PLAY);
    CHECK(title_is("Settings"));
    tap(KEY_PLAY);
    CHECK(title_is("Display"));
    tap(KEY_PLAY);
    CHECK(title_is("Brightness"));
}

static void holding_menu_opens_settings_once(void)
{
    start_app_with_library();
    hold(KEY_MENU);
    CHECK(title_is("Settings"));
    move_down(SETTINGS_FIRST_GROUP_INDEX + (int)SETTINGS_BUTTONS);
    tap(KEY_PLAY);
    CHECK(title_is("Buttons"));
    hold(KEY_MENU);
    CHECK(title_is("Buttons"));
    tap(KEY_BACK);
    CHECK(title_is("Settings"));
}

static void the_light_theme_lightens_the_screens_and_keeps_the_accent(void)
{
    start_app_with_library();
    open_setting(SETTINGS_DISPLAY, DISPLAY_THEME_ROW);
    CHECK(title_is("Theme"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Display"));
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(THEME_LIGHT, settings.options[OPTION_THEME]);
    Theme light = styled_theme(false, (StyledChoice){.theme = THEME_LIGHT});
    CHECK(light.colors->background != DEFAULT_THEME.colors->background);
    CHECK_EQUAL(light.colors->background, fake_hal_pixel(2, HAL_DISPLAY_HEIGHT - 1));
    Theme red_light = styled_theme(false, (StyledChoice){.theme = THEME_LIGHT, .accent = 1});
    Theme red_dark = styled_theme(false, (StyledChoice){.theme = THEME_DARK, .accent = 1});
    CHECK_EQUAL(red_dark.colors->selection_background, red_light.colors->selection_background);
    CHECK_EQUAL(red_dark.colors->selection_shine, red_light.colors->selection_shine);
}

typedef struct ThemeSetup {
    StyledChoice choice;
    int status_bar;
} ThemeSetup;

static void start_app_with_settings(const Settings *settings)
{
    static uint8_t bytes[SETTINGS_FILE_SIZE];
    static FixtureLibrary fixture;
    static SegmentStore store;
    settings_encode(settings, bytes);
    uint32_t size = 0;
    const uint8_t *library = fixture_bytes(&size);
    fake_hal_reset();
    install_library(library, size);
    segment_store_open(&store, library_store_files());
    CHECK(fixture_covers_write(&store, fixture_library_open(&fixture)));
    fake_hal_add_file(SETTINGS_STORE_PATH, bytes, sizeof bytes);
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
}

static void start_app_with_theme(ThemeSetup setup)
{
    Settings settings = settings_defaults();
    settings.options[OPTION_THEME] = (uint8_t)setup.choice.theme;
    settings.options[OPTION_ACCENT] = (uint8_t)setup.choice.accent;
    settings.options[OPTION_HIGHLIGHT] = setup.choice.flat ? 1 : 0;
    settings.options[OPTION_STATUS_BAR] = (uint8_t)setup.status_bar;
    start_app_with_settings(&settings);
}

static const ThemeColors LIGHT_BEFORE_THEMES = {
    .background = COLOR_RGB(244, 244, 247),
    .text = COLOR_RGB(18, 18, 22),
    .text_secondary = COLOR_RGB(84, 84, 92),
    .text_tertiary = COLOR_RGB(118, 118, 126),
    .selection_background = COLOR_RGB(34, 96, 208),
    .selection_top = COLOR_RGB(82, 145, 240),
    .selection_shine = COLOR_RGB(120, 170, 248),
    .selection_text = COLOR_RGB(255, 255, 255),
    .header_background = COLOR_RGB(232, 232, 238),
    .header_top = COLOR_RGB(208, 208, 218),
    .header_text = COLOR_RGB(18, 18, 22),
    .divider = COLOR_RGB(200, 200, 208),
    .scrollbar_thumb = COLOR_RGB(150, 150, 160),
    .danger = COLOR_RGB(200, 40, 30),
    .success = COLOR_RGB(24, 140, 56),
    .chevron = COLOR_RGB(132, 132, 140),
};

static bool same_colors(ThemeColors first, ThemeColors second)
{
    return memcmp(&first, &second, sizeof first) == 0;
}

static void the_dark_and_light_themes_keep_every_colour(void)
{
    Theme dark = styled_theme(false, (StyledChoice){.theme = THEME_DARK});
    CHECK(same_colors(*DEFAULT_THEME.colors, *dark.colors));
    CHECK_EQUAL(THEME_SELECTION_GRADIENT, dark.selection);
    Theme light = styled_theme(false, (StyledChoice){.theme = THEME_LIGHT});
    CHECK(same_colors(LIGHT_BEFORE_THEMES, *light.colors));
    CHECK_EQUAL(THEME_SELECTION_GRADIENT, light.selection);
    Theme flat = styled_theme(false, (StyledChoice){.theme = THEME_LIGHT, .flat = true});
    CHECK_EQUAL(LIGHT_BEFORE_THEMES.selection_background, flat.colors->selection_top);
    CHECK_EQUAL(LIGHT_BEFORE_THEMES.selection_shine, flat.colors->selection_shine);
}

static void every_theme_redraws_the_screen_in_its_own_background(void)
{
    for (int theme = 0; theme < THEME_COUNT; theme++) {
        for (int status_bar = 0; status_bar < 2; status_bar++) {
            ThemeSetup setup = {.choice = {.theme = theme}, .status_bar = status_bar};
            start_app_with_theme(setup);
            for (int frame = 0; frame < 3; frame++) {
                step();
            }
            Theme expected = styled_theme(false, setup.choice);
            CHECK_EQUAL(expected.colors->background, fake_hal_pixel(2, HAL_DISPLAY_HEIGHT - 1));
        }
    }
}

static void choosing_a_theme_redraws_the_screen_in_the_new_background(void)
{
    start_app_with_library();
    open_setting(SETTINGS_DISPLAY, DISPLAY_THEME_ROW);
    move_down(THEME_LIGHT);
    tap(KEY_PLAY);
    CHECK(title_is("Display"));
    Theme light = styled_theme(false, (StyledChoice){.theme = THEME_LIGHT});
    CHECK_EQUAL(light.colors->background, fake_hal_pixel(2, HAL_DISPLAY_HEIGHT - 1));
}

static void every_theme_change_redraws_with_a_large_status_bar(void)
{
    for (int theme = THEME_DARK; theme + 1 < THEME_COUNT; theme++) {
        start_app_with_theme(
            (ThemeSetup){.choice = {.theme = theme}, .status_bar = STATUS_BAR_LARGE});
        step();
        open_setting(SETTINGS_DISPLAY, DISPLAY_THEME_ROW);
        move_down(1);
        tap(KEY_PLAY);
        CHECK(title_is("Display"));
        Theme chosen = styled_theme(false, (StyledChoice){.theme = theme + 1});
        CHECK_EQUAL(chosen.colors->background, fake_hal_pixel(2, HAL_DISPLAY_HEIGHT - 1));
    }
}

typedef struct ContrastCheck {
    size_t foreground;
    size_t background;
    double floor;
} ContrastCheck;

#define ROLE(name) offsetof(ThemeColors, name)

static Color role_color(const ThemeColors *colors, size_t offset)
{
    return *(const Color *)((const char *)colors + offset);
}

static double linear_channel(unsigned value)
{
    double unit = (double)value / 255.0;
    return unit <= 0.04045 ? unit / 12.92 : pow((unit + 0.055) / 1.055, 2.4);
}

static double luminance(Color color)
{
    unsigned red = (unsigned)(color >> 11) & 31u;
    unsigned green = (unsigned)(color >> 5) & 63u;
    unsigned blue = (unsigned)color & 31u;
    return 0.2126 * linear_channel(red << 3 | red >> 2) +
           0.7152 * linear_channel(green << 2 | green >> 4) +
           0.0722 * linear_channel(blue << 3 | blue >> 2);
}

static double contrast(Color first, Color second)
{
    double a = luminance(first);
    double b = luminance(second);
    return (fmax(a, b) + 0.05) / (fmin(a, b) + 0.05);
}

static const ContrastCheck ROLE_FLOORS[] = {
    {ROLE(text), ROLE(background), 7.0},
    {ROLE(text_secondary), ROLE(background), 4.5},
    {ROLE(text_tertiary), ROLE(background), 3.0},
    {ROLE(selection_text), ROLE(selection_background), 4.5},
    {ROLE(header_text), ROLE(header_background), 7.0},
    {ROLE(header_text), ROLE(header_top), 4.5},
    {ROLE(danger), ROLE(header_background), 3.0},
    {ROLE(danger), ROLE(header_top), 3.0},
    {ROLE(success), ROLE(header_background), 3.0},
    {ROLE(success), ROLE(header_top), 3.0},
    {ROLE(text_tertiary), ROLE(header_background), 3.0},
    {ROLE(text_tertiary), ROLE(header_top), 3.0},
    {ROLE(selection_shine), ROLE(selection_background), 1.75},
    {ROLE(header_top), ROLE(background), 1.3},
    {ROLE(selection_background), ROLE(background), 3.0},
    {ROLE(selection_background), ROLE(divider), 2.5},
    {ROLE(text), ROLE(divider), 3.0},
    {ROLE(divider), ROLE(background), 1.3},
    {ROLE(scrollbar_thumb), ROLE(background), 3.0},
    {ROLE(chevron), ROLE(background), 3.0},
    {ROLE(success), ROLE(background), 3.0},
};

static bool is_stage_theme(int theme)
{
    return theme != THEME_LIGHT;
}

static void check_selection_and_stage_contrast(int theme, const Theme *styled)
{
    const ThemeColors *colors = styled->colors;
    if (styled->selection == THEME_SELECTION_GRADIENT) {
        CHECK(contrast(colors->selection_text, colors->selection_top) >= 4.5);
    }
    double top_floor = styled->selection == THEME_SELECTION_OUTLINE ? 4.5 : 3.0;
    CHECK(contrast(colors->selection_top, colors->background) >= top_floor);
    if (is_stage_theme(theme)) {
        Color black = COLOR_RGB(0, 0, 0);
        CHECK(contrast(colors->text, black) >= 7.0);
        CHECK(contrast(colors->text_secondary, black) >= 4.5);
        CHECK(contrast(colors->divider, black) >= 1.3);
    }
}

static void every_new_palette_meets_the_contrast_floor_of_each_role(void)
{
    for (int theme = THEME_HIGH_CONTRAST; theme < THEME_COUNT; theme++) {
        Theme styled = styled_theme(false, (StyledChoice){.theme = theme});
        for (size_t check = 0; check < sizeof ROLE_FLOORS / sizeof ROLE_FLOORS[0]; check++) {
            ContrastCheck floor = ROLE_FLOORS[check];
            double ratio = contrast(role_color(styled.colors, floor.foreground),
                                    role_color(styled.colors, floor.background));
            if (ratio < floor.floor) {
                CHECK_EQUAL(1000 * theme + (int)check, (int)(ratio * 100.0));
            }
        }
        check_selection_and_stage_contrast(theme, &styled);
    }
}

static int channel_steps(unsigned from, unsigned to)
{
    return (int)(from > to ? from - to : to - from);
}

static bool keeps_pace(int steps, int fastest)
{
    return steps == 0 || steps == fastest || steps * 2 == fastest;
}

static void check_gradient_steps(Color top, Color bottom)
{
    int red = channel_steps((unsigned)top >> 11, (unsigned)bottom >> 11);
    int green = channel_steps((unsigned)(top >> 5) & 63u, (unsigned)(bottom >> 5) & 63u);
    int blue = channel_steps((unsigned)top & 31u, (unsigned)bottom & 31u);
    int fastest = red > green ? (red > blue ? red : blue) : (green > blue ? green : blue);
    CHECK(keeps_pace(red, fastest));
    CHECK(keeps_pace(green, fastest));
    CHECK(keeps_pace(blue, fastest));
}

static void every_new_palette_gradient_steps_its_channels_together(void)
{
    for (int theme = THEME_HIGH_CONTRAST; theme < THEME_COUNT; theme++) {
        Theme styled = styled_theme(false, (StyledChoice){.theme = theme});
        check_gradient_steps(styled.colors->selection_top, styled.colors->selection_background);
        check_gradient_steps(styled.colors->header_top, styled.colors->header_background);
    }
}

static void an_accent_tints_dark_and_light_and_leaves_signature_themes_alone(void)
{
    for (int theme = 0; theme < THEME_COUNT; theme++) {
        Theme blue = styled_theme(false, (StyledChoice){.theme = theme, .accent = 0});
        Theme red = styled_theme(false, (StyledChoice){.theme = theme, .accent = 1});
        bool tinted = theme == THEME_DARK || theme == THEME_LIGHT;
        CHECK_EQUAL(tinted, takes_accent(theme));
        CHECK_EQUAL(tinted, blue.colors->selection_background != red.colors->selection_background);
    }
}

static void the_flat_highlight_changes_only_gradient_themes(void)
{
    for (int theme = 0; theme < THEME_COUNT; theme++) {
        Theme gradient = styled_theme(false, (StyledChoice){.theme = theme});
        Theme flat = styled_theme(false, (StyledChoice){.theme = theme, .flat = true});
        bool gradient_theme = gradient.selection == THEME_SELECTION_GRADIENT;
        CHECK_EQUAL(gradient_theme, takes_highlight(theme));
        CHECK_EQUAL(gradient_theme ? THEME_SELECTION_FLAT : gradient.selection, flat.selection);
        Color top = takes_accent(theme) ? gradient.colors->selection_background
                                        : gradient.colors->selection_top;
        CHECK_EQUAL(top, flat.colors->selection_top);
        CHECK_EQUAL(gradient.colors->selection_shine, flat.colors->selection_shine);
    }
    CHECK(takes_highlight(THEME_DARK));
    CHECK(takes_highlight(THEME_LIGHT));
    CHECK(!takes_highlight(THEME_HIGH_CONTRAST));
}

static void choose_option(int option)
{
    tap(KEY_PLAY);
    move_down(option);
    tap(KEY_PLAY);
    CHECK(title_is("Display"));
}

static void choosing_a_theme_leaves_the_stored_accent_and_highlight_untouched(void)
{
    start_app_with_library();
    open_top_setting(SETTINGS_FIRST_GROUP_INDEX + (int)SETTINGS_DISPLAY);
    move_down(DISPLAY_ACCENT_ROW);
    choose_option(3);
    move_down(DISPLAY_HIGHLIGHT_ROW - DISPLAY_ACCENT_ROW);
    choose_option(1);
    move_up(DISPLAY_HIGHLIGHT_ROW - DISPLAY_THEME_ROW);
    choose_option(THEME_HIGH_CONTRAST);
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(THEME_HIGH_CONTRAST, settings.options[OPTION_THEME]);
    CHECK_EQUAL(3, settings.options[OPTION_ACCENT]);
    CHECK_EQUAL(1, settings.options[OPTION_HIGHLIGHT]);
}

static void cover_flow_keeps_a_dark_themes_text_and_falls_back_to_dark_for_light_themes(void)
{
    Theme dark = styled_theme(false, (StyledChoice){.theme = THEME_DARK, .accent = 2});
    for (int theme = 0; theme < THEME_COUNT; theme++) {
        StyledChoice choice = {.theme = theme, .accent = 2};
        Theme styled = styled_theme(false, choice);
        Theme stage = staged_theme(false, choice);
        const Theme *expected = is_stage_theme(theme) ? &styled : &dark;
        CHECK_EQUAL(expected->colors->text, stage.colors->text);
        CHECK_EQUAL(expected->colors->text_secondary, stage.colors->text_secondary);
        CHECK_EQUAL(expected->colors->divider, stage.colors->divider);
    }
}

static void an_unknown_theme_falls_back_to_dark(void)
{
    Theme unknown = styled_theme(false, (StyledChoice){.theme = THEME_COUNT + 3});
    Theme dark = styled_theme(false, (StyledChoice){.theme = THEME_DARK});
    CHECK_EQUAL(dark.colors->background, unknown.colors->background);
    CHECK_EQUAL(dark.colors->selection_top, unknown.colors->selection_top);
}

static void a_large_status_bar_grows_the_portrait_status_band(void)
{
    start_app_with_library();
    open_setting(SETTINGS_DISPLAY, DISPLAY_STATUS_BAR_ROW);
    CHECK(title_is("Portrait status bar"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Display"));
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(STATUS_BAR_LARGE, settings.options[OPTION_STATUS_BAR]);
    Theme portrait = default_theme_for(true);
    Theme large = portrait;
    default_theme_enlarge_status(&large);
    CHECK(large.metrics.status_height > portrait.metrics.status_height);
    CHECK(large.metrics.status_icon_size > portrait.metrics.status_icon_size);
    CHECK_EQUAL(large.metrics.header_height - large.metrics.status_height,
                portrait.metrics.header_height - portrait.metrics.status_height);
    Theme landscape = default_theme_for(false);
    Theme unchanged = landscape;
    default_theme_enlarge_status(&unchanged);
    CHECK_EQUAL(landscape.metrics.header_height, unchanged.metrics.header_height);
    CHECK_EQUAL(landscape.metrics.status_icon_size, unchanged.metrics.status_icon_size);
    CHECK(unchanged.fonts.status == NULL);
}

static void power_on_hold_is_asked_for_at_the_next_start(void)
{
    start_app_with_library();
    CHECK(!fake_hal_start_hold_required());
    open_setting(SETTINGS_BUTTONS, BUTTONS_POWER_ON_ROW);
    CHECK(title_is("Power on"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Buttons"));
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(POWER_ON_HOLD, settings.options[OPTION_POWER_ON]);
    restart_app();
    CHECK(fake_hal_start_hold_required());
}

static const uint8_t HELLS_BELLS_LYRICS[] = "[ti:Hells Bells]\n[00:00.50]I'm a rolling thunder\n"
                                            "[00:05.00][00:09.00]Pouring rain\n";

static void synced_lyrics_beside_a_track_follow_its_position(void)
{
    start_app_with_library();
    fake_hal_add_file("/AC DC/Back In Black/1-01 - Hells Bells.lrc", HELLS_BELLS_LYRICS,
                      sizeof HELLS_BELLS_LYRICS - 1);
    play_first_album_track();
    CHECK(title_is("Now Playing"));
    CHECK(app_now_playing_lyric() != NULL);
    CHECK_EQUAL(0, strcmp("", app_now_playing_lyric()));
    fake_hal_audio_set_position(1000);
    wait_ms(20);
    CHECK_EQUAL(0, strcmp("I'm a rolling thunder", app_now_playing_lyric()));
    fake_hal_audio_set_position(9500);
    wait_ms(20);
    CHECK_EQUAL(0, strcmp("Pouring rain", app_now_playing_lyric()));
    hold(KEY_PLAY);
    CHECK(app_now_playing_lyric() == NULL);
}

enum {
    LYRICS_FADE_MS = 200,
    LYRICS_AREA_TOP = 49,
    LYRICS_AREA_BOTTOM = 144,
    LYRICS_AREA_LEFT = 134
};

static int brightest_lyric(void)
{
    int brightest = 0;
    for (int y = LYRICS_AREA_TOP; y < LYRICS_AREA_BOTTOM; y++) {
        for (int x = LYRICS_AREA_LEFT; x < HAL_DISPLAY_WIDTH; x++) {
            int green = fake_hal_pixel(x, y) >> 5 & 0x3F;
            brightest = green > brightest ? green : brightest;
        }
    }
    return brightest;
}

static void lyrics_fade_in_after_the_slide(void)
{
    start_app_with_library();
    fake_hal_add_file("/AC DC/Back In Black/1-01 - Hells Bells.lrc", HELLS_BELLS_LYRICS,
                      sizeof HELLS_BELLS_LYRICS - 1);
    play_first_album_track();
    fake_hal_audio_set_position(1000);
    wait_ms(SLIDE_DURATION_MS);
    wait_ms(20);
    wait_ms(LYRICS_FADE_MS);
    int full = brightest_lyric();
    CHECK(full > 50);
    hold_back();
    tap(KEY_MENU);
    CHECK(title_is("Now Playing"));
    fake_hal_audio_set_position(1000);
    wait_ms(SLIDE_DURATION_MS / 2);
    wait_ms(SLIDE_DURATION_MS / 2);
    int first = brightest_lyric();
    int last = first;
    int steps = 0;
    for (int waited = 0; waited < LYRICS_FADE_MS; waited += 20) {
        wait_ms(20);
        int now = brightest_lyric();
        CHECK(now >= last);
        steps += now > last ? 1 : 0;
        last = now;
    }
    CHECK(first < full / 2);
    CHECK(steps >= 4);
    CHECK_EQUAL(full, last);
}

static void lyrics_in_capitals_are_found_and_the_setting_hides_them(void)
{
    start_app_with_library();
    fake_hal_add_file("/AC DC/Back In Black/1-01 - Hells Bells.LRC", HELLS_BELLS_LYRICS,
                      sizeof HELLS_BELLS_LYRICS - 1);
    play_first_album_track();
    CHECK(app_now_playing_lyric() != NULL);
    hold_back();
    open_setting(SETTINGS_DISPLAY, DISPLAY_LYRICS_ROW);
    CHECK(title_is("Lyrics"));
    move_down(1);
    tap(KEY_PLAY);
    Settings settings;
    CHECK(saved_settings(&settings));
    CHECK_EQUAL(LYRICS_OFF, settings.options[OPTION_LYRICS]);
    hold_back();
    tap(KEY_MENU);
    CHECK(title_is("Now Playing"));
    CHECK(app_now_playing_lyric() == NULL);
}

static void a_track_without_lyrics_shows_none(void)
{
    start_app_with_library();
    play_first_album_track();
    CHECK(title_is("Now Playing"));
    CHECK(app_now_playing_lyric() == NULL);
}

typedef enum ShotState {
    SHOT_PLAYING,
    SHOT_PAUSED,
    SHOT_SCRUBBING,
    SHOT_VOLUME,
    SHOT_BADGE,
    SHOT_LYRICS,
    SHOT_NO_COVER,
    SHOT_STATE_COUNT
} ShotState;

typedef enum ShotLayout {
    SHOT_LANDSCAPE,
    SHOT_PORTRAIT,
    SHOT_PORTRAIT_LARGE,
    SHOT_LAYOUT_COUNT
} ShotLayout;

enum {
    SHOT_POSITION_MS = 61000,
    SHOT_SECOND_ALBUM = 1
};

static Orientation keeping_portrait(void)
{
    return swapping_portrait() == ORIENTATION_PORTRAIT ? ORIENTATION_PORTRAIT_FLIPPED
                                                       : ORIENTATION_PORTRAIT;
}

typedef struct ShotSetup {
    ShotLayout layout;
    ShotState state;
    uint8_t face;
    bool faces_present;
} ShotSetup;

static const char *const FACE_THEMES[NP_FACE_COUNT] = {
    [NP_FACE_MIXTAPE] = "mixtape",
    [NP_FACE_TURNTABLE] = "turntable",
    [NP_FACE_CASSETTE_PLAYER] = "cassette_player",
};

static void remember_theme_file(const char *name)
{
    Settings settings = settings_defaults();
    memset(settings.theme_name, 0, sizeof settings.theme_name);
    snprintf(settings.theme_name, sizeof settings.theme_name, "%s", name);
    static uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    fake_hal_add_file(SETTINGS_STORE_PATH, bytes, sizeof bytes);
}

static const ThemeColors *worn_colors(void)
{
    const ThemePackage *package = theme_store_package();
    return package != NULL ? &package->colors : DEFAULT_THEME.colors;
}

static void put_face_theme(uint8_t face)
{
    char fixture[48];
    char file[48];
    uint32_t size = 0;
    snprintf(fixture, sizeof fixture, "%s.rippltheme", FACE_THEMES[face]);
    snprintf(file, sizeof file, "%s.rippltheme", FACE_THEMES[face]);
    theme_fixture_installed(fixture, file, &size);
}

static void start_app_wearing_face(const Settings *settings, uint8_t face)
{
    static uint8_t bytes[SETTINGS_FILE_SIZE];
    static FixtureLibrary fixture;
    static SegmentStore store;
    Settings copy = *settings;
    uint32_t size = 0;
    const uint8_t *library = fixture_bytes(&size);
    fake_hal_reset();
    install_library(library, size);
    segment_store_open(&store, library_store_files());
    CHECK(fixture_covers_write(&store, fixture_library_open(&fixture)));
    if (face > NP_FACE_STANDARD && face < NP_FACE_COUNT) {
        put_face_theme(face);
        memset(copy.theme_name, 0, sizeof copy.theme_name);
        snprintf(copy.theme_name, sizeof copy.theme_name, "%s", FACE_THEMES[face]);
    }
    settings_encode(&copy, bytes);
    fake_hal_add_file(SETTINGS_STORE_PATH, bytes, sizeof bytes);
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
}

static void start_app_for_shot(ShotSetup setup)
{
    Settings settings = settings_defaults();
    settings.orientation =
        setup.layout == SHOT_LANDSCAPE ? ORIENTATION_LANDSCAPE : keeping_portrait();
    settings.options[OPTION_STATUS_BAR] =
        setup.layout == SHOT_PORTRAIT_LARGE ? STATUS_BAR_LARGE : STATUS_BAR_STANDARD;
    start_app_wearing_face(&settings, setup.face);
}

static void play_for_shot(ShotState state)
{
    if (state == SHOT_LYRICS) {
        fake_hal_add_file("/AC DC/Back In Black/1-01 - Hells Bells.lrc", HELLS_BELLS_LYRICS,
                          sizeof HELLS_BELLS_LYRICS - 1);
    }
    if (state == SHOT_NO_COVER) {
        open_music_entry(MUSIC_ALBUMS_INDEX);
        move_down(SHOT_SECOND_ALBUM);
        tap(KEY_PLAY);
        tap(KEY_PLAY);
    } else {
        play_first_album_track();
    }
    fake_hal_audio_set_position(state == SHOT_LYRICS ? 1000 : SHOT_POSITION_MS);
    wait_ms(SLIDE_DURATION_MS);
    step();
    wait_ms(state == SHOT_LYRICS ? LYRICS_FADE_MS : 0);
}

static void reach_shot_state(ShotState state)
{
    switch (state) {
    case SHOT_PAUSED:
        tap(KEY_PLAY);
        wait_ms(NOW_PLAYING_BADGE_MS);
        break;
    case SHOT_SCRUBBING:
        hold(KEY_PLAY);
        move_down(2);
        break;
    case SHOT_VOLUME:
        tap(KEY_VOLUME_UP);
        break;
    case SHOT_BADGE:
        tap(KEY_PLAY);
        break;
    default:
        break;
    }
}

static uint32_t screen_hash(void)
{
    bool portrait = fake_hal_display_rotation() != HAL_DISPLAY_LANDSCAPE;
    int width = portrait ? HAL_DISPLAY_SHORT_SIDE : HAL_DISPLAY_LONG_SIDE;
    int height = portrait ? HAL_DISPLAY_LONG_SIDE : HAL_DISPLAY_SHORT_SIDE;
    uint32_t hash = HASH_START;
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            uint16_t pixel = fake_hal_pixel(x, y);
            hash = hash_update(hash, &pixel, sizeof pixel);
        }
    }
    return hash;
}

static void reach_shot(ShotSetup setup)
{
    start_app_for_shot(setup);
    play_for_shot(setup.state);
    reach_shot_state(setup.state);
}

static uint32_t shot_hash(ShotSetup setup)
{
    reach_shot(setup);
    return screen_hash();
}

static const uint32_t STANDARD_SHOT_HASHES[SHOT_LAYOUT_COUNT][SHOT_STATE_COUNT] = {
    {0xD85EFC32U, 0xB6900B31U, 0x5C6D94A2U, 0x626E71B1U, 0x02C98651U, 0xB9B220AEU, 0xF2A5A9BCU},
    {0x6AAFCF5FU, 0x4399E6B7U, 0x64CAA383U, 0x0450A9BBU, 0x0E3E4DDFU, 0xD613A892U, 0x1ECD6D48U},
    {0x8F200FC4U, 0x0FD22AA3U, 0xB65AB530U, 0x453AC02CU, 0x426118CBU, 0x7E22F99DU, 0x18AF1BF7U},
};

static void the_standard_now_playing_keeps_its_pixels(void)
{
    for (int layout = 0; layout < SHOT_LAYOUT_COUNT; layout++) {
        for (int state = 0; state < SHOT_STATE_COUNT; state++) {
            ShotSetup setup = {(ShotLayout)layout, (ShotState)state, NP_FACE_STANDARD, true};
            CHECK_EQUAL(STANDARD_SHOT_HASHES[layout][state], shot_hash(setup));
        }
    }
}

static const uint8_t SHOT_FACES[2] = {NP_FACE_MIXTAPE, NP_FACE_TURNTABLE};

static void a_playing_face_changes_pixels_a_tick_later_and_a_paused_one_does_not(void)
{
    ShotSetup playing = {SHOT_LANDSCAPE, SHOT_PLAYING, NP_FACE_MIXTAPE, true};
    reach_shot(playing);
    long pixels = fake_hal_pixels_written();
    fake_hal_audio_set_position(SHOT_POSITION_MS + NP_FACE_TICK_MS);
    wait_ms(NP_FACE_TICK_MS);
    CHECK(fake_hal_pixels_written() > pixels);
}

static void the_turntable_and_cassette_player_redraw_twenty_times_a_second_and_the_mixtape_ten(void)
{
    static const uint8_t FACES[3] = {NP_FACE_TURNTABLE, NP_FACE_CASSETTE_PLAYER, NP_FACE_MIXTAPE};
    static const bool MOVES[3] = {true, true, false};
    for (int face = 0; face < 3; face++) {
        reach_shot((ShotSetup){SHOT_LANDSCAPE, SHOT_NO_COVER, FACES[face], true});
        long pixels = fake_hal_pixels_written();
        fake_hal_audio_set_position(SHOT_POSITION_MS + NP_FACE_SMOOTH_TICK_MS);
        wait_ms(NP_FACE_SMOOTH_TICK_MS);
        CHECK_EQUAL(MOVES[face], fake_hal_pixels_written() > pixels);
    }
}

static void cassette_player_writes_landscape_in_steady_portrait_and_restores_on_slide(void)
{
    static uint16_t landscape[HAL_DISPLAY_SHORT_SIDE][HAL_DISPLAY_LONG_SIDE];
    reach_shot((ShotSetup){SHOT_LANDSCAPE, SHOT_PLAYING, NP_FACE_CASSETTE_PLAYER, true});
    for (int y = 0; y < HAL_DISPLAY_SHORT_SIDE; y++) {
        for (int x = 0; x < HAL_DISPLAY_LONG_SIDE; x++) {
            landscape[y][x] = fake_hal_pixel(x, y);
        }
    }
    static const Orientation ORIENTATIONS[2] = {ORIENTATION_PORTRAIT, ORIENTATION_PORTRAIT_FLIPPED};
    static const HalDisplayRotation ROTATIONS[2] = {HAL_DISPLAY_PORTRAIT,
                                                    HAL_DISPLAY_PORTRAIT_FLIPPED};
    for (int i = 0; i < 2; i++) {
        Settings settings = settings_defaults();
        settings.orientation = ORIENTATIONS[i];
        start_app_wearing_face(&settings, NP_FACE_CASSETTE_PLAYER);
        CHECK_EQUAL(ROTATIONS[i], fake_hal_display_rotation());
        CHECK_EQUAL(ROTATIONS[i], fake_hal_display_write_rotation());
        tap(KEY_PLAY);
        if (rocker_swapped_in(ORIENTATIONS[i])) {
            move_up(MUSIC_ALBUMS_INDEX);
        } else {
            move_down(MUSIC_ALBUMS_INDEX);
        }
        tap(KEY_PLAY);
        tap(KEY_PLAY);
        tap(KEY_PLAY);
        fake_hal_audio_set_position(SHOT_POSITION_MS);
        wait_ms(SLIDE_DURATION_MS);
        step();
        step();
        CHECK_EQUAL(ROTATIONS[i], fake_hal_display_rotation());
        CHECK_EQUAL(HAL_DISPLAY_LANDSCAPE, fake_hal_display_write_rotation());
        for (int y = 0; y < HAL_DISPLAY_SHORT_SIDE; y++) {
            int px = i == 0 ? HAL_DISPLAY_SHORT_SIDE - 1 - y : y;
            for (int x = 0; x < HAL_DISPLAY_LONG_SIDE; x++) {
                int py = i == 0 ? x : HAL_DISPLAY_LONG_SIDE - 1 - x;
                CHECK_EQUAL(landscape[y][x], fake_hal_pixel(px, py));
            }
        }
        fake_hal_set_pool(false);
        fake_hal_audio_set_position(SHOT_POSITION_MS + NP_FACE_SMOOTH_TICK_MS);
        wait_ms(NP_FACE_SMOOTH_TICK_MS);
        step();
        CHECK_EQUAL(ROTATIONS[i], fake_hal_display_write_rotation());
        fake_hal_set_pool(true);
        fake_hal_audio_set_position(SHOT_POSITION_MS + 1000);
        wait_ms(1000);
        step();
        CHECK_EQUAL(HAL_DISPLAY_LANDSCAPE, fake_hal_display_write_rotation());
        tap(KEY_BACK);
        CHECK_EQUAL(ROTATIONS[i], fake_hal_display_write_rotation());
        wait_ms(SLIDE_DURATION_MS);
        step();
        CHECK_EQUAL(ROTATIONS[i], fake_hal_display_write_rotation());
    }
    Settings settings = settings_defaults();
    settings.orientation = ORIENTATION_PORTRAIT;
    start_app_wearing_face(&settings, NP_FACE_MIXTAPE);
    play_for_shot(SHOT_PLAYING);
    CHECK_EQUAL(HAL_DISPLAY_PORTRAIT, fake_hal_display_write_rotation());
}

static const uint8_t TIMED_LYRICS[] = "[00:00.00]first line\n[00:30.00]second line\n";
static const uint8_t UNTIMED_LYRICS[] = "first line\nsecond line\n";

static void lyrics_never_show_on_a_face(void)
{
    static const uint8_t *const FILES[] = {TIMED_LYRICS, UNTIMED_LYRICS};
    static const uint32_t SIZES[] = {sizeof TIMED_LYRICS - 1, sizeof UNTIMED_LYRICS - 1};
    for (int face = 0; face < 2; face++) {
        ShotSetup setup = {SHOT_LANDSCAPE, SHOT_PLAYING, SHOT_FACES[face], true};
        uint32_t plain = shot_hash(setup);
        for (int file = 0; file < 2; file++) {
            start_app_for_shot(setup);
            fake_hal_add_file("/AC DC/Back In Black/1-01 - Hells Bells.lrc", FILES[file],
                              SIZES[file]);
            play_for_shot(SHOT_PLAYING);
            CHECK_EQUAL(plain, screen_hash());
        }
    }
}

static bool header_shows(Color color)
{
    for (int y = 0; y < DEFAULT_THEME.metrics.header_height; y++) {
        for (int x = 0; x < DEFAULT_THEME.metrics.screen_width; x++) {
            if (fake_hal_pixel(x, y) == color) {
                return true;
            }
        }
    }
    return false;
}

static void charge_the_battery(void)
{
    fake_hal_set_battery((HalBattery){
        .known = true, .percent = 60, .charging = true, .usb_power = true, .millivolts = 3900});
}

static bool shows_the_bars(void)
{
    return fake_hal_pixel(2, 0) == worn_colors()->header_top &&
           header_shows(worn_colors()->success);
}

static void a_face_fills_the_screen_without_the_header_and_status_bar_until_home(void)
{
    ShotSetup setup = {SHOT_LANDSCAPE, SHOT_PLAYING, NP_FACE_MIXTAPE, true};
    reach_shot(setup);
    charge_the_battery();
    wait_ms(IDLE_MS);
    CHECK(fake_hal_pixel(2, 0) != DEFAULT_THEME.colors->header_top);
    CHECK(!header_shows(DEFAULT_THEME.colors->success));
    hold_back();
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Rippl"));
    CHECK(shows_the_bars());
}

static void coming_back_to_a_face_takes_the_bars_away_again(void)
{
    ShotSetup setup = {SHOT_LANDSCAPE, SHOT_PLAYING, NP_FACE_MIXTAPE, true};
    reach_shot(setup);
    charge_the_battery();
    hold_back();
    wait_ms(SLIDE_DURATION_MS);
    CHECK(shows_the_bars());
    tap(KEY_MENU);
    wait_ms(SLIDE_DURATION_MS);
    wait_ms(IDLE_MS);
    CHECK(fake_hal_pixel(2, 0) != DEFAULT_THEME.colors->header_top);
    CHECK(!header_shows(DEFAULT_THEME.colors->success));
}

static void every_face_paints_the_top_of_the_screen(void)
{
    for (int face = NP_FACE_MIXTAPE; face < NP_FACE_COUNT; face++) {
        ShotSetup setup = {SHOT_LANDSCAPE, SHOT_PLAYING, (uint8_t)face, true};
        reach_shot(setup);
        charge_the_battery();
        wait_ms(IDLE_MS);
        CHECK(fake_hal_pixel(0, 0) != DEFAULT_THEME.colors->header_top);
        CHECK(!header_shows(DEFAULT_THEME.colors->success));
    }
}

static void a_face_theme_chosen_in_settings_applies_without_a_restart(void)
{
    Settings defaults = settings_defaults();
    start_app_wearing_face(&defaults, NP_FACE_STANDARD);
    put_face_theme(NP_FACE_TURNTABLE);
    play_first_album_track();
    wait_ms(SLIDE_DURATION_MS);
    CHECK_EQUAL(DEFAULT_THEME.colors->header_top, fake_hal_pixel(2, 0));
    hold_back();
    open_setting(SETTINGS_DISPLAY, DISPLAY_THEME_ROW);
    move_down(THEME_COUNT);
    tap(KEY_PLAY);
    CHECK(title_is("Display"));
    CHECK(theme_store_has_scene(THEME_SCENE_NOW_PLAYING));
    CHECK_EQUAL(0, strcmp("turntable", theme_store_package()->name));
    hold_back();
    tap(KEY_MENU);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(fake_hal_pixel(2, 0) != DEFAULT_THEME.colors->header_top);
}

static void capsule_puts_now_playing_first_on_home_and_restores_on_dark(void)
{
    Settings defaults = settings_defaults();
    start_app_wearing_face(&defaults, NP_FACE_STANDARD);
    uint32_t size = 0;
    theme_fixture_installed("capsule.rippltheme", "capsule.rippltheme", &size);
    play_first_album_track();
    wait_ms(SLIDE_DURATION_MS);
    hold_back();
    open_setting(SETTINGS_DISPLAY, DISPLAY_THEME_ROW);
    move_down(THEME_COUNT);
    tap(KEY_PLAY);
    CHECK(title_is("Display"));
    CHECK(theme_store_has_scene(THEME_SCENE_HOME));
    CHECK(theme_store_has_scene(THEME_SCENE_NOW_PLAYING));
    CHECK((theme_store_package()->flags & THEME_FLAG_NOW_PLAYING_FIRST) != 0);
    hold_back();
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Rippl"));
    move_up(2);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Now Playing"));
    tap(KEY_BACK);
    wait_ms(SLIDE_DURATION_MS);
    move_down(1);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Music"));
    hold_back();
    wait_ms(SLIDE_DURATION_MS);
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Settings"));
    tap(KEY_PLAY);
    CHECK(title_is("Display"));
    tap(KEY_PLAY);
    CHECK(title_is("Theme"));
    move_up(THEME_COUNT);
    tap(KEY_PLAY);
    CHECK(title_is("Display"));
    hold_back();
    wait_ms(SLIDE_DURATION_MS);
    move_up(1);
    tap(KEY_PLAY);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Music"));
}

static void capsule_home_menu_slides_between_items(void)
{
    Settings defaults = settings_defaults();
    start_app_wearing_face(&defaults, NP_FACE_STANDARD);
    uint32_t size = 0;
    theme_fixture_installed("capsule.rippltheme", "capsule.rippltheme", &size);
    CHECK(theme_store_wear("capsule"));
    step();
    step();
    uint32_t before = screen_hash();

    tap(KEY_VOLUME_DOWN);
    wait_ms(40);
    uint32_t midway = screen_hash();
    CHECK(!app_idle());
    CHECK(midway != before);

    wait_ms(120);
    uint32_t settled = screen_hash();
    CHECK(settled != before);
    CHECK(settled != midway);
}

static void a_paused_face_frame_followed_by_an_idle_frame_sends_nothing(void)
{
    ShotSetup setup = {SHOT_LANDSCAPE, SHOT_PAUSED, NP_FACE_MIXTAPE, true};
    reach_shot(setup);
    wait_ms(NOW_PLAYING_BADGE_MS);
    step();
    long pixels = fake_hal_pixels_written();
    int presents = fake_hal_present_count();
    wait_ms(IDLE_MS);
    CHECK_EQUAL(presents + 1, fake_hal_present_count());
    CHECK_EQUAL(pixels, fake_hal_pixels_written());
}

static void start_app_with_clock(bool clock_on)
{
    static uint8_t clock_settings[SETTINGS_FILE_SIZE];
    Settings settings = settings_defaults();
    settings.options[OPTION_CLOCK] = clock_on ? CLOCK_ON : CLOCK_OFF;
    settings_encode(&settings, clock_settings);
    fake_hal_reset();
    fake_hal_add_file("/.rippl/settings.bin", clock_settings, sizeof clock_settings);
    fake_hal_set_time((HalTime){.present = true,
                                .valid = true,
                                .year = 2026,
                                .month = 11,
                                .day = 5,
                                .hour = 12,
                                .minute = 34});
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
    step();
}

static void start_app_with_play_modes(bool icons_on, ShuffleMode shuffle)
{
    static uint8_t mode_settings[SETTINGS_FILE_SIZE];
    Settings settings = settings_defaults();
    settings.options[OPTION_PLAY_MODE_ICONS] = icons_on ? PLAY_MODE_ICONS_ON : PLAY_MODE_ICONS_OFF;
    settings.shuffle = shuffle;
    settings.repeat = REPEAT_ONE;
    settings_encode(&settings, mode_settings);
    fake_hal_reset();
    fake_hal_add_file("/.rippl/settings.bin", mode_settings, sizeof mode_settings);
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
    step();
}

static void the_status_bar_shows_shuffle_and_repeat_only_when_the_setting_is_on(void)
{
    Rect shuffle = status_bar_shuffle_area(&DEFAULT_THEME);
    Rect repeat = status_bar_repeat_area(&DEFAULT_THEME);
    start_app_with_play_modes(false, SHUFFLE_SONGS);
    CHECK(!area_has_color(shuffle, DEFAULT_THEME.colors->header_text));
    CHECK(!area_has_color(repeat, DEFAULT_THEME.colors->header_text));
    start_app_with_play_modes(true, SHUFFLE_SONGS);
    CHECK(area_has_color(shuffle, DEFAULT_THEME.colors->header_text));
    CHECK(area_has_color(repeat, DEFAULT_THEME.colors->header_text));
}

static void repeat_takes_the_shuffle_slot_while_shuffle_is_off(void)
{
    Rect shuffle = status_bar_shuffle_area(&DEFAULT_THEME);
    Rect repeat = status_bar_repeat_area(&DEFAULT_THEME);
    start_app_with_play_modes(true, SHUFFLE_OFF);
    CHECK(area_has_color(shuffle, DEFAULT_THEME.colors->header_text));
    CHECK(!area_has_color(repeat, DEFAULT_THEME.colors->header_text));
}

static HalTime chip_on(uint16_t year, uint8_t month, uint8_t day)
{
    return (HalTime){
        .present = true, .valid = true, .year = year, .month = month, .day = day, .hour = 12};
}

static uint32_t day_of(uint32_t year, uint32_t month, uint32_t day)
{
    return wall_clock_days_from_civil(year, month, day);
}

static void a_clock_dated_before_the_firmware_shows_no_time(void)
{
    StatusBarState state = {.clock = "12:34"};
    Rect clock = status_bar_clock_area(&DEFAULT_THEME, state);
    start_app_with_clock(true);
    CHECK(area_has_color(clock, DEFAULT_THEME.colors->header_text));
    fake_hal_set_time(chip_on(2026, 1, 14));
    fake_hal_set_build_day(day_of(2026, 11, 1));
    app_forget_clock();
    restart_app();
    step();
    CHECK(!area_has_color(clock, DEFAULT_THEME.colors->header_text));
}

static void the_landscape_clock_and_battery_show_at_every_minute(void)
{
    char text[8] = "00:00";
    StatusBarState state = {.battery_known = true, .battery_percent = 100, .clock = text};
    int hidden = 0;
    for (int minute = 0; minute < 24 * 60; minute++) {
        int hour = minute / 60;
        text[0] = (char)('0' + hour / 10);
        text[1] = (char)('0' + hour % 10);
        text[3] = (char)('0' + minute % 60 / 10);
        text[4] = (char)('0' + minute % 10);
        Rect clock = status_bar_clock_area(&DEFAULT_THEME, state);
        hidden += rect_is_empty(clock) ? 1 : 0;
        Rect percent = status_bar_percent_area(&DEFAULT_THEME, "100%", false);
        hidden += HAL_DISPLAY_WIDTH - DEFAULT_THEME.metrics.header_inset > percent.x ? 1 : 0;
    }
    CHECK_EQUAL(0, hidden);
}

static void start_with_new_firmware(HalTime chip)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    step();
    fake_hal_set_version("newer");
    fake_hal_set_time(chip);
    fake_hal_set_build_day(day_of(2026, 11, 1));
    app_forget_clock();
    restart_app();
    app_show_splash();
    step();
}

static void a_new_firmware_asks_once_for_the_clock_after_the_start_up_screen(void)
{
    start_with_new_firmware(chip_on(2026, 1, 14));
    CHECK(title_is("Rippl"));
    wait_ms(SPLASH_MS);
    CHECK(title_is("Set the date and time?"));
    move_down(1);
    tap(KEY_PLAY);
    CHECK(title_is("Rippl"));
    restart_app();
    app_show_splash();
    wait_ms(SPLASH_MS);
    wait_ms(SPLASH_MS);
    CHECK(title_is("Rippl"));
}

static void set_now_opens_the_date_and_time_at_the_build_date(void)
{
    start_with_new_firmware(chip_on(2026, 1, 14));
    wait_ms(SPLASH_MS);
    tap(KEY_PLAY);
    CHECK(title_is("Date & time"));
    tap(KEY_PLAY);
    move_down(1);
    move_up(1);
    tap(KEY_BACK);
    tap(KEY_BACK);
    CHECK(title_is("Rippl"));
    CHECK_EQUAL(1, fake_hal_time_write_count());
    CHECK_EQUAL(2026, fake_hal_time().year);
    CHECK_EQUAL(11, fake_hal_time().month);
    CHECK_EQUAL(1, fake_hal_time().day);
}

static void a_new_firmware_does_not_ask_when_the_clock_is_set(void)
{
    start_with_new_firmware(chip_on(2026, 11, 5));
    wait_ms(SPLASH_MS);
    wait_ms(SPLASH_MS);
    CHECK(title_is("Rippl"));
}

static void the_header_shows_the_time_only_while_the_clock_setting_is_on(void)
{
    StatusBarState state = {.clock = "12:34"};
    Rect clock = status_bar_clock_area(&DEFAULT_THEME, state);
    CHECK(clock.width > 0);
    start_app_with_clock(true);
    CHECK(area_has_color(clock, DEFAULT_THEME.colors->header_text));
    start_app_with_clock(false);
    CHECK(!area_has_color(clock, DEFAULT_THEME.colors->header_text));
}

static void prepare_library(void)
{
    static FixtureLibrary fixture;
    static SegmentStore store;
    uint32_t size = 0;
    const uint8_t *library = fixture_bytes(&size);
    fake_hal_reset();
    install_library(library, size);
    segment_store_open(&store, library_store_files());
    CHECK(fixture_covers_write(&store, fixture_library_open(&fixture)));
}

static bool area_shows(Rect area, Color color)
{
    for (int y = area.y; y < area.y + area.height; y++) {
        for (int x = area.x; x < area.x + area.width; x++) {
            if (fake_hal_pixel(x, y) == color) {
                return true;
            }
        }
    }
    return false;
}

static void start_app_wearing(const char *fixture, const char *name)
{
    uint32_t size = 0;
    fake_hal_reset();
    char file[64];
    snprintf(file, sizeof file, "%s.rippltheme", name);
    if (fixture != NULL) {
        theme_fixture_installed(fixture, file, &size);
    }
    remember_theme_file(name);
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
    step();
}

static void a_remembered_theme_file_colours_the_screen_from_the_first_frame(void)
{
    start_app_wearing("ember.rippltheme", "Ember");
    Color background = COLOR_RGB(0x18, 0x12, 0x10);
    CHECK(background != DEFAULT_THEME.colors->background);
    CHECK_EQUAL(background, fake_hal_pixel(2, HAL_DISPLAY_HEIGHT - 1));
}

static void a_theme_file_offers_its_accents_and_the_flat_highlight(void)
{
    Settings settings = settings_defaults();
    settings.options[OPTION_ACCENT] = 1;
    settings.options[OPTION_HIGHLIGHT] = 1;
    strcpy(settings.theme_name, "Mine");
    static uint8_t bytes[SETTINGS_FILE_SIZE];
    settings_encode(&settings, bytes);
    uint32_t size = 0;
    fake_hal_reset();
    fake_hal_add_file(SETTINGS_STORE_PATH, bytes, sizeof bytes);
    theme_fixture_installed("light.rippltheme", "Mine.rippltheme", &size);
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
    step();
    CHECK(theme_store_own());
    int row = DEFAULT_THEME.metrics.header_height + DEFAULT_THEME.metrics.row_height / 2;
    CHECK_EQUAL(COLOR_RGB(192, 38, 46), fake_hal_pixel(2, row));
}

static void without_its_built_in_themes_the_player_still_starts_dark(void)
{
    fake_hal_reset();
    fake_hal_set_builtin_themes(false);
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
    step();
    CHECK(theme_store_package() == NULL);
    CHECK_EQUAL(DEFAULT_THEME.colors->background, fake_hal_pixel(2, HAL_DISPLAY_HEIGHT - 1));
    CHECK(title_is("Rippl"));
}

static void a_theme_file_draws_its_own_selection_box(void)
{
    start_app_wearing("ember.rippltheme", "Ember");
    int row_top = DEFAULT_THEME.metrics.header_height;
    CHECK_EQUAL(COLOR_RGB(0xf8, 0xa0, 0x30), fake_hal_pixel(1, row_top + 4));
    CHECK_EQUAL(COLOR_RGB(0x38, 0x24, 0x18), fake_hal_pixel(4, row_top + 1));
}

static void a_theme_file_spaces_the_rows_it_draws(void)
{
    start_app_wearing("ember.rippltheme", "Ember");
    int row_top = DEFAULT_THEME.metrics.header_height;
    Color fill = COLOR_RGB(0x38, 0x24, 0x18);
    CHECK(DEFAULT_THEME.metrics.row_height < 28);
    CHECK_EQUAL(fill, fake_hal_pixel(4, row_top + 27));
    CHECK(fill != fake_hal_pixel(4, row_top + 28));
}

static void a_theme_file_brings_its_icons_and_a_missing_one_brings_none(void)
{
    start_app_wearing("ember.rippltheme", "Ember");
    const ThemeIcons *icons = theme_store_icons();
    CHECK(icons != NULL);
    CHECK_EQUAL(22, icons->masks[THEME_ICON_BATTERY].width);
    CHECK_EQUAL(7, icons->masks[THEME_ICON_CHEVRON].width);
    CHECK(icons->masks[THEME_ICON_CHEVRON].levels != NULL);
    start_app_wearing("dark.rippltheme", "Dark");
    CHECK(theme_store_icons() != NULL);
    CHECK(theme_store_icons()->masks[THEME_ICON_BATTERY].levels == NULL);
    start_app_wearing(NULL, "Ember");
    CHECK(!theme_store_own());
    CHECK(theme_store_icons()->masks[THEME_ICON_CHEVRON].levels == NULL);
}

enum {
    PAPER_X = 10,
    PAPER_Y = 162
};

static Color paper_pixel(void)
{
    return fake_hal_pixel(PAPER_X, PAPER_Y);
}

static void a_theme_file_paints_its_wallpaper_from_the_first_frame(void)
{
    start_app_wearing("ember.rippltheme", "Ember");
    CHECK_EQUAL(COLOR_RGB(0x22, 0x18, 0x14), paper_pixel());
    CHECK_EQUAL(COLOR_RGB(0x18, 0x12, 0x10), fake_hal_pixel(PAPER_X + 1, PAPER_Y));
    CHECK(theme_store_wallpaper(false)->ready);
}

static void a_wiped_wallpaper_is_never_drawn_and_comes_back_on_the_next_step(void)
{
    start_app_wearing("ember.rippltheme", "Ember");
    fake_hal_wipe_theme_assets();
    app_show_notice("Busy", "Working");
    CHECK_EQUAL(COLOR_RGB(0x18, 0x12, 0x10), paper_pixel());
    CHECK(!theme_store_wallpaper(false)->ready);
    step();
    CHECK(theme_store_wallpaper(false)->ready);
    CHECK_EQUAL(COLOR_RGB(0x22, 0x18, 0x14), paper_pixel());
}

static void a_wallpaper_that_fails_its_check_leaves_the_plain_background(void)
{
    uint32_t size = 0;
    fake_hal_reset();
    uint8_t *bytes = theme_fixture_installed("ember.rippltheme", "Ember.rippltheme", &size);
    uint32_t names = size - 1;
    while (bytes[names] != '{') {
        names--;
    }
    bytes[names - 1] ^= 0x10;
    remember_theme_file("Ember");
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
    step();
    step();
    CHECK_EQUAL(COLOR_RGB(0x18, 0x12, 0x10), paper_pixel());
    CHECK(!theme_store_wallpaper(false)->ready);
    CHECK(theme_store_icons() != NULL);
}

static void a_small_wallpaper_serves_the_upright_screen_too(void)
{
    start_app_wearing("ember.rippltheme", "Ember");
    CHECK(theme_store_wallpaper(true) != NULL);
    start_app_wearing("dark.rippltheme", "Dark");
    CHECK(theme_store_wallpaper(false) == NULL);
    CHECK(theme_store_wallpaper(true) == NULL);
}

static void a_remembered_theme_file_that_is_gone_leaves_the_built_in_theme(void)
{
    start_app_wearing(NULL, "Ember");
    CHECK_EQUAL(DEFAULT_THEME.colors->background, fake_hal_pixel(2, HAL_DISPLAY_HEIGHT - 1));
}

static void the_theme_file_record_is_one_of_the_player_files(void)
{
    start_on_a_fresh_card(HAL_RESERVE_CREATED);
    CHECK_EQUAL(SETTINGS_FILE_SIZE, fake_hal_reserved_size(SETTINGS_STORE_PATH));
}

static void start_wearing_a_scene(void)
{
    uint32_t size = 0;
    prepare_library();
    theme_fixture_installed("mixtape.rippltheme", "Tape.rippltheme", &size);
    remember_theme_file("Tape");
    now_ms = START_MS;
    fake_hal_set_milliseconds(now_ms);
    app_start();
    play_first_album_track();
    wait_ms(SLIDE_DURATION_MS);
    step();
}

static void a_theme_with_a_scene_draws_now_playing_with_it(void)
{
    start_wearing_a_scene();
    CHECK(title_is("Now Playing"));
    CHECK(area_shows((Rect){33, 8, 253, 20}, COLOR_RGB(40, 32, 32)));
    fake_hal_wipe_pool();
    wait_ms(KEY_HOLD_MS);
    CHECK(area_shows((Rect){33, 8, 253, 20}, COLOR_RGB(40, 32, 32)));
    fake_hal_set_pool(false);
    wait_ms(1500);
    CHECK(!area_shows((Rect){33, 8, 253, 20}, COLOR_RGB(40, 32, 32)));
    CHECK_EQUAL(worn_colors()->header_top, fake_hal_pixel(2, 0));
}

static void a_scene_hears_the_last_tenths_of_a_second(void)
{
    start_wearing_a_scene();
    const uint8_t *loudness = app.screens.now_playing.loudness;
    for (uint32_t tenth = 0; tenth < 3; tenth++) {
        fake_hal_audio_set_loudness((uint8_t)(50 + tenth));
        fake_hal_audio_set_position(5000 + 100 * tenth);
        step();
        step();
    }
    CHECK_EQUAL(52, loudness[0]);
    CHECK_EQUAL(51, loudness[1]);
    CHECK_EQUAL(50, loudness[2]);
}

static void a_theme_chosen_while_a_track_plays_shows_its_text_on_now_playing(void)
{
    start_app_with_library();
    play_first_album_track();
    wait_ms(SLIDE_DURATION_MS);
    put_face_theme(NP_FACE_MIXTAPE);
    hold_back();
    open_setting(SETTINGS_DISPLAY, DISPLAY_THEME_ROW);
    move_down(THEME_COUNT);
    tap(KEY_PLAY);
    hold_back();
    tap(KEY_MENU);
    wait_ms(SLIDE_DURATION_MS);
    CHECK(title_is("Now Playing"));
    CHECK(area_shows((Rect){33, 8, 253, 20}, COLOR_RGB(40, 32, 32)));
    CHECK(area_shows((Rect){33, 31, 253, 20}, COLOR_RGB(96, 80, 72)));
}

static void a_theme_worn_while_the_screen_is_idle_is_drawn_on_the_next_step(void)
{
    uint32_t size = 0;
    start_app_with_library();
    wait_ms(IDLE_MS);
    theme_fixture_installed("ember.rippltheme", "Ember.rippltheme", &size);
    CHECK(theme_store_wear("Ember"));
    step();
    CHECK_EQUAL(COLOR_RGB(0x18, 0x12, 0x10), fake_hal_pixel(2, HAL_DISPLAY_HEIGHT - 1));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_notice_is_drawn_at_once_over_the_current_screen),
        TEST_CASE(a_notice_turns_the_display_on),
        TEST_CASE(waking_keeps_the_screen_on_for_a_full_timeout),
        TEST_CASE(a_step_writes_one_full_frame_and_presents_it),
        TEST_CASE(audio_gets_a_turn_after_every_strip),
        TEST_CASE(an_upright_frame_takes_no_more_strips_than_a_wide_one),
        TEST_CASE(bluetooth_gets_a_turn_after_every_strip),
        TEST_CASE(an_unchanged_frame_sends_no_pixels),
        TEST_CASE(moving_the_selection_sends_only_part_of_the_screen),
        TEST_CASE(a_selection_slide_keeps_drawing_before_the_idle_timer),
        TEST_CASE(restarting_the_app_sends_a_whole_frame_again),
        TEST_CASE(the_home_menu_is_the_root),
        TEST_CASE(selecting_music_opens_the_music_menu),
        TEST_CASE(back_returns_to_the_previous_screen),
        TEST_CASE(a_long_back_returns_home_from_deep_screens),
        TEST_CASE(the_frame_overlay_is_off_until_enabled_in_diagnostics),
        TEST_CASE(diagnostics_are_hidden_until_turned_on),
        TEST_CASE(the_setting_shows_diagnostics),
        TEST_CASE(without_a_card_diagnostics_are_shown),
        TEST_CASE(each_setting_saves_its_own_default),
        TEST_CASE(the_brightness_slider_saves_the_shown_level_as_the_default),
        TEST_CASE(the_performance_overlay_takes_three_lines_in_landscape),
        TEST_CASE(the_performance_overlay_takes_five_lines_in_portrait),
        TEST_CASE(the_performance_overlay_fits_the_screen),
        TEST_CASE(diagnostics_shows_the_firmware_version_from_the_hal),
        TEST_CASE(albums_open_from_the_library),
        TEST_CASE(album_rows_show_a_chevron_and_track_rows_do_not),
        TEST_CASE(an_artist_leads_to_their_albums),
        TEST_CASE(back_returns_to_the_previous_list),
        TEST_CASE(folders_can_be_browsed_down_to_an_album),
        TEST_CASE(without_a_library_the_lists_explain_what_is_missing),
        TEST_CASE(without_a_card_the_lists_ask_for_one),
        TEST_CASE(without_a_card_a_setting_change_asks_for_one),
        TEST_CASE(selecting_a_track_plays_it_and_shows_now_playing),
        TEST_CASE(play_on_the_playing_track_opens_now_playing_without_restarting),
        TEST_CASE(play_on_another_track_starts_it),
        TEST_CASE(menu_opens_now_playing_from_anywhere_while_playing),
        TEST_CASE(idling_in_the_menus_stays_put_while_playing),
        TEST_CASE(the_key_test_stays_open_after_waking),
        TEST_CASE(waking_the_screen_shows_now_playing_while_playing),
        TEST_CASE(waking_while_paused_keeps_the_screen),
        TEST_CASE(the_cpu_clock_cycles_through_24_96_and_200_mhz),
        TEST_CASE(ignored_power_taps_leave_the_screen_on_but_a_hold_still_switches_off),
        TEST_CASE(the_accelerator_test_runs_once_per_press),
        TEST_CASE(a_clock_that_does_not_lock_stays_where_it_was),
        TEST_CASE(menu_does_nothing_while_nothing_plays),
        TEST_CASE(now_playing_shows_the_album_cover),
        TEST_CASE(now_playing_without_a_cover_keeps_the_text_layout),
        TEST_CASE(now_playing_keys_control_the_player),
        TEST_CASE(lists_still_move_as_soon_as_a_volume_key_goes_down),
        TEST_CASE(the_home_menu_shows_now_playing_last_once_a_track_is_loaded),
        TEST_CASE(the_home_menu_hides_now_playing_with_nothing_loaded),
        TEST_CASE(home_art_shows_a_library_cover_when_idle),
        TEST_CASE(home_art_moves_on_and_skips_albums_without_a_cover),
        TEST_CASE(home_art_keeps_the_playing_album),
        TEST_CASE(settings_choose_shuffle_and_repeat),
        TEST_CASE(brightness_is_applied_and_saved),
        TEST_CASE(the_balance_is_heard_while_it_moves_and_kept_only_by_play),
        TEST_CASE(menu_centres_the_balance_even_while_a_track_is_loaded),
        TEST_CASE(a_usb_session_drops_an_unsaved_balance),
        TEST_CASE(the_equalizer_opens_from_settings_and_is_applied),
        TEST_CASE(without_presets_settings_has_no_equalizer_row),
        TEST_CASE(holding_menu_on_now_playing_opens_the_equalizer_only_with_presets),
        TEST_CASE(gain_is_applied),
        TEST_CASE(dre_is_applied),
        TEST_CASE(saved_settings_are_restored_at_start),
        TEST_CASE(the_orientation_setting_is_saved),
        TEST_CASE(a_swapping_portrait_turns_the_rocker_around_in_lists),
        TEST_CASE(the_other_portrait_and_landscape_keep_the_rocker),
        TEST_CASE(the_rocker_stays_turned_around_after_a_restart),
        TEST_CASE(choosing_portrait_turns_the_screen),
        TEST_CASE(the_flipped_portrait_turns_the_panel_the_other_way),
        TEST_CASE(the_screen_starts_in_the_saved_orientation),
        TEST_CASE(the_chosen_language_is_loaded_when_the_app_starts_again),
        TEST_CASE(a_pack_on_the_internal_drive_is_listed_and_loaded),
        TEST_CASE(only_english_and_chinese_are_listed_without_packs),
        TEST_CASE(a_language_whose_pack_is_gone_starts_in_english),
        TEST_CASE(english_is_requested_before_the_saved_language_is_known),
        TEST_CASE(choosing_landscape_again_turns_the_screen_back),
        TEST_CASE(a_new_screen_slides_in_from_the_right),
        TEST_CASE(going_back_slides_the_screen_out_to_the_right),
        TEST_CASE(waking_draws_a_frame_before_the_backlight_comes_on),
        TEST_CASE(the_clock_never_changes_with_the_screen_while_audio_is_up),
        TEST_CASE(with_the_screen_off_the_cpu_drops_to_96_mhz_once_audio_is_down),
        TEST_CASE(the_audio_may_slow_the_clock_only_while_the_screen_is_off),
        TEST_CASE(the_player_turns_itself_off_after_five_idle_minutes_on_battery),
        TEST_CASE(playing_or_usb_power_keeps_the_player_on),
        TEST_CASE(the_screen_turns_off_after_the_timeout),
        TEST_CASE(after_a_timeout_volume_changes_without_waking),
        TEST_CASE(the_timeout_setting_is_used),
        TEST_CASE(with_the_screen_off_media_keys_keep_working),
        TEST_CASE(holding_power_saves_and_turns_the_player_off),
        TEST_CASE(a_one_second_power_hold_only_turns_the_screen_off),
        TEST_CASE(a_slightly_long_press_wakes_the_screen_without_switching_off),
        TEST_CASE(a_volume_hold_under_a_second_changes_the_volume),
        TEST_CASE(keys_are_ignored_while_saying_goodbye),
        TEST_CASE(goodbye_still_shows_when_saving_takes_time),
        TEST_CASE(the_splash_ignores_keys_until_it_ends),
        TEST_CASE(the_splash_draws_over_the_home_screen),
        TEST_CASE(the_sleep_timer_turns_the_player_off),
        TEST_CASE(a_refused_track_says_why_it_was_skipped),
        TEST_CASE(music_folders_leaves_an_unticked_folder_out_of_the_rescan),
        TEST_CASE(hidden_and_overlong_entries_are_ignored_by_folders_rescan_and_music_check),
        TEST_CASE(toggling_music_folders_again_and_again_keeps_rescanning),
        TEST_CASE(a_library_segment_that_cannot_be_made_is_not_called_a_full_card),
        TEST_CASE(a_missing_library_file_on_a_full_card_says_there_is_no_room),
        TEST_CASE(rescanning_without_a_card_says_so),
        TEST_CASE(a_rescan_of_an_empty_card_writes_an_empty_library),
        TEST_CASE(a_rescan_keeps_the_stall_watch_fed),
        TEST_CASE(a_rescan_replaces_the_covers),
        TEST_CASE(a_rescan_without_scratch_memory_says_so),
        TEST_CASE(a_rescan_borrows_the_idle_audio_buffer_for_its_listing),
        TEST_CASE(each_way_a_scan_runs_out_has_its_own_message),
        TEST_CASE(pressing_back_once_does_not_cancel_a_rescan),
        TEST_CASE(pressing_back_twice_cancels_a_rescan_and_shows_boot_toast_next_start),
        TEST_CASE(scan_and_cover_cancel_warnings_revert_after_timeout),
        TEST_CASE(a_fresh_card_gets_the_player_files_and_a_first_scan),
        TEST_CASE(a_card_that_has_the_files_is_not_rescanned),
        TEST_CASE(unchanged_music_is_not_rescanned_after_usb),
        TEST_CASE(a_different_stored_fingerprint_is_rescanned_after_usb),
        TEST_CASE(a_new_firmware_checks_the_music_once_without_rescanning),
        TEST_CASE(a_new_firmware_shows_the_splash_then_checks_the_music_on_a_lit_screen),
        TEST_CASE(the_music_check_after_usb_says_so_before_walking_the_card),
        TEST_CASE(a_new_firmware_rescans_music_that_changed),
        TEST_CASE(a_new_firmware_rebuilds_a_library_it_cannot_read),
        TEST_CASE(a_card_that_cannot_be_walked_is_rescanned_after_usb),
        TEST_CASE(a_full_card_says_it_is_full),
        TEST_CASE(an_empty_battery_saves_and_turns_the_player_off),
        TEST_CASE(an_empty_battery_on_usb_power_keeps_playing),
        TEST_CASE(switching_off_on_usb_power_shows_the_charge_screen),
        TEST_CASE(the_charge_screen_goes_dark_and_a_key_lights_it),
        TEST_CASE(holding_power_on_the_charge_screen_turns_the_player_on),
        TEST_CASE(unplugging_on_the_charge_screen_turns_the_player_off),
        TEST_CASE(a_cable_start_opens_the_charge_screen),
        TEST_CASE(holding_play_on_an_album_adds_it_to_favorites),
        TEST_CASE(menu_on_now_playing_opens_up_next),
        TEST_CASE(choosing_a_song_in_up_next_plays_it),
        TEST_CASE(holding_play_on_a_song_offers_up_next),
        TEST_CASE(play_next_from_a_list_queues_the_song),
        TEST_CASE(add_to_up_next_from_a_list_queues_the_song),
        TEST_CASE(play_next_with_nothing_playing_starts_the_song),
        TEST_CASE(holding_play_in_favorites_removes_the_album),
        TEST_CASE(favorites_survive_a_restart),
        TEST_CASE(a_toast_disappears_after_a_while),
        TEST_CASE(playlists_open_from_the_music_menu),
        TEST_CASE(the_start_screen_setting_opens_albums),
        TEST_CASE(the_start_screen_setting_opens_now_playing),
        TEST_CASE(the_header_shows_the_play_state_and_battery),
        TEST_CASE(cover_flow_opens_from_the_music_menu),
        TEST_CASE(cover_flow_needs_a_library),
        TEST_CASE(cover_flow_runs_by_album_artist_and_opens_the_centre_album),
        TEST_CASE(cover_flow_shows_the_centre_cover),
        TEST_CASE(cover_flow_starts_at_the_playing_album),
        TEST_CASE(holding_play_in_cover_flow_toggles_a_favorite),
        TEST_CASE(cover_flow_starts_with_a_random_album),
        TEST_CASE(folders_stay_lists_by_default),
        TEST_CASE(stopping_the_app_saves_the_session),
        TEST_CASE(each_step_records_its_duration),
        TEST_CASE(a_calm_frame_is_not_drawn_again_for_a_while),
        TEST_CASE(a_key_draws_the_next_frame_at_once),
        TEST_CASE(play_opens_a_menu_row_while_the_key_is_still_down),
        TEST_CASE(the_clock_is_under_display_and_date_time_under_system),
        TEST_CASE(a_clock_dated_before_the_firmware_shows_no_time),
        TEST_CASE(the_status_bar_shows_shuffle_and_repeat_only_when_the_setting_is_on),
        TEST_CASE(repeat_takes_the_shuffle_slot_while_shuffle_is_off),
        TEST_CASE(the_landscape_clock_and_battery_show_at_every_minute),
        TEST_CASE(a_new_firmware_asks_once_for_the_clock_after_the_start_up_screen),
        TEST_CASE(set_now_opens_the_date_and_time_at_the_build_date),
        TEST_CASE(a_new_firmware_does_not_ask_when_the_clock_is_set),
        TEST_CASE(back_leaves_a_setting_then_its_group_then_settings),
        TEST_CASE(settings_and_its_groups_keep_their_selected_rows),
        TEST_CASE(holding_menu_opens_settings_once),
        TEST_CASE(the_light_theme_lightens_the_screens_and_keeps_the_accent),
        TEST_CASE(the_dark_and_light_themes_keep_every_colour),
        TEST_CASE(every_theme_redraws_the_screen_in_its_own_background),
        TEST_CASE(choosing_a_theme_redraws_the_screen_in_the_new_background),
        TEST_CASE(every_theme_change_redraws_with_a_large_status_bar),
        TEST_CASE(every_new_palette_meets_the_contrast_floor_of_each_role),
        TEST_CASE(every_new_palette_gradient_steps_its_channels_together),
        TEST_CASE(an_accent_tints_dark_and_light_and_leaves_signature_themes_alone),
        TEST_CASE(the_flat_highlight_changes_only_gradient_themes),
        TEST_CASE(choosing_a_theme_leaves_the_stored_accent_and_highlight_untouched),
        TEST_CASE(cover_flow_keeps_a_dark_themes_text_and_falls_back_to_dark_for_light_themes),
        TEST_CASE(an_unknown_theme_falls_back_to_dark),
        TEST_CASE(a_large_status_bar_grows_the_portrait_status_band),
        TEST_CASE(power_on_hold_is_asked_for_at_the_next_start),
        TEST_CASE(synced_lyrics_beside_a_track_follow_its_position),
        TEST_CASE(lyrics_fade_in_after_the_slide),
        TEST_CASE(lyrics_in_capitals_are_found_and_the_setting_hides_them),
        TEST_CASE(a_track_without_lyrics_shows_none),
        TEST_CASE(the_standard_now_playing_keeps_its_pixels),
        TEST_CASE(a_playing_face_changes_pixels_a_tick_later_and_a_paused_one_does_not),
        TEST_CASE(
            the_turntable_and_cassette_player_redraw_twenty_times_a_second_and_the_mixtape_ten),
        TEST_CASE(cassette_player_writes_landscape_in_steady_portrait_and_restores_on_slide),
        TEST_CASE(lyrics_never_show_on_a_face),
        TEST_CASE(a_face_fills_the_screen_without_the_header_and_status_bar_until_home),
        TEST_CASE(coming_back_to_a_face_takes_the_bars_away_again),
        TEST_CASE(every_face_paints_the_top_of_the_screen),
        TEST_CASE(a_face_theme_chosen_in_settings_applies_without_a_restart),
        TEST_CASE(a_paused_face_frame_followed_by_an_idle_frame_sends_nothing),
        TEST_CASE(the_header_shows_the_time_only_while_the_clock_setting_is_on),
        TEST_CASE(dac_keys_follow_the_swap_setting),
        TEST_CASE(dac_volume_follows_the_top_of_the_rocker_in_portrait),
        TEST_CASE(dac_volume_follows_the_top_of_the_rocker_in_flipped_portrait),
        TEST_CASE(dac_power_tap_toggles_the_screen_and_a_hold_does_nothing),
        TEST_CASE(swapped_volume_buttons_leave_lists_and_skips_alone),
        TEST_CASE(dac_keys_skip_on_a_held_rocker_and_play_pause_on_play),
        TEST_CASE(a_usb_notice_adds_the_status_bar_to_a_notice),
        TEST_CASE(holding_menu_opens_the_dac_stats),
        TEST_CASE(holding_menu_opens_the_dac_stats_when_menu_skips),
        TEST_CASE(dac_keys_keep_changing_the_volume_when_held_right_after_a_tap),
        TEST_CASE(dac_keys_leave_on_a_long_back_press_and_then_serve_the_screens_again),
        TEST_CASE(a_usb_choice_is_picked_with_play),
        TEST_CASE(a_key_on_the_usb_choice_restarts_its_countdown),
        TEST_CASE(back_on_the_usb_choice_picks_the_back_option),
        TEST_CASE(the_usb_choice_lights_the_screen_and_keeps_the_audio_served),
        TEST_CASE(a_setting_from_the_computer_is_applied_and_saved),
        TEST_CASE(a_load_test_plays_a_file_and_leaves_the_equalizer_as_it_was),
        TEST_CASE(a_setting_the_player_does_not_have_is_refused),
        TEST_CASE(a_usb_setting_toggles_the_prompt_on_usb),
        TEST_CASE(always_uac1_is_a_usb_toggle),
        TEST_CASE(choosing_daylight_saving_keeps_the_time_shown),
        TEST_CASE(a_remembered_theme_file_colours_the_screen_from_the_first_frame),
        TEST_CASE(a_theme_file_draws_its_own_selection_box),
        TEST_CASE(a_theme_with_a_scene_draws_now_playing_with_it),
        TEST_CASE(a_scene_hears_the_last_tenths_of_a_second),
        TEST_CASE(a_theme_file_offers_its_accents_and_the_flat_highlight),
        TEST_CASE(without_its_built_in_themes_the_player_still_starts_dark),
        TEST_CASE(a_theme_file_spaces_the_rows_it_draws),
        TEST_CASE(a_theme_file_brings_its_icons_and_a_missing_one_brings_none),
        TEST_CASE(a_theme_file_paints_its_wallpaper_from_the_first_frame),
        TEST_CASE(a_wiped_wallpaper_is_never_drawn_and_comes_back_on_the_next_step),
        TEST_CASE(a_wallpaper_that_fails_its_check_leaves_the_plain_background),
        TEST_CASE(a_small_wallpaper_serves_the_upright_screen_too),
        TEST_CASE(a_remembered_theme_file_that_is_gone_leaves_the_built_in_theme),
        TEST_CASE(the_theme_file_record_is_one_of_the_player_files),
        TEST_CASE(a_theme_chosen_while_a_track_plays_shows_its_text_on_now_playing),
        TEST_CASE(a_theme_worn_while_the_screen_is_idle_is_drawn_on_the_next_step),
        TEST_CASE(capsule_puts_now_playing_first_on_home_and_restores_on_dark),
        TEST_CASE(capsule_home_menu_slides_between_items),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
