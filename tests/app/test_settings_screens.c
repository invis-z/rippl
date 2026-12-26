#include <stdio.h>
#include <string.h>

#include "check.h"
#include "core/crc32.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "gfx/text.h"
#include "hal/audio.h"
#include "internal_files.h"
#include "settings/settings.h"
#include "settings_screens.h"
#include "theme_fixture.h"
#include "theme_store.h"
#include "ui/theme_package.h"

enum {
    TOP_GROUPS = 5,
    SYSTEM_USB_ROW = 5,
    SYSTEM_DIAGNOSTICS_ROW = 6
};

static SettingsScreens screens;

static const char *const TOP[SETTINGS_TOP_COUNT] = {
    "Shuffle", "Repeat",  "Bluetooth", "Equaliser", "Sleep timer",
    "Sound",   "Display", "Library",   "Buttons",   "System"};

static const char *const SOUND[] = {"Gain",    "Output", "Filter",
                                    "Balance", "DRE",    "EQ on 32-bit tracks"};
static const char *const DISPLAY[] = {"Theme",
                                      "Accent colour",
                                      "Highlight",
                                      "Lyrics",
                                      "Brightness",
                                      "Screen timeout",
                                      "Orientation",
                                      "Animations",
                                      "Battery percentage",
                                      "Portrait status bar",
                                      "Clock",
                                      "Shuffle and repeat icons"};
static const char *const LIBRARY[] = {"Folders", "Rescan library", "Cover Flow", "Cover Flow order",
                                      "Artist albums"};
static const char *const BUTTONS[] = {"Volume buttons", "Swap volume buttons", "Menu button",
                                      "Power on"};
static const char *const SYSTEM[] = {"Language", "Date & time", "Daylight saving", "Start screen",
                                     "Auto off", "USB",         "Diagnostics"};
static const char *const USB[] = {"Mode", "Ask when connected", "Always UAC1"};

typedef struct GroupRows {
    const char *title;
    const char *const *labels;
    int count;
} GroupRows;

static const GroupRows GROUPS[SETTINGS_GROUP_COUNT] = {
    {"Sound", SOUND, (int)(sizeof SOUND / sizeof SOUND[0])},
    {"Display", DISPLAY, (int)(sizeof DISPLAY / sizeof DISPLAY[0])},
    {"Library", LIBRARY, (int)(sizeof LIBRARY / sizeof LIBRARY[0])},
    {"Buttons", BUTTONS, (int)(sizeof BUTTONS / sizeof BUTTONS[0])},
    {"System", SYSTEM, (int)(sizeof SYSTEM / sizeof SYSTEM[0])},
    {"USB", USB, (int)(sizeof USB / sizeof USB[0])},
};

static SettingsStore default_store;

static Screen *start(void)
{
    default_store = (SettingsStore){.settings = settings_defaults()};
    fake_hal_reset();
    return settings_screens_init(&screens, (SettingsContext){.store = &default_store},
                                 &DEFAULT_THEME);
}

static Screen *open_group(SettingsGroup group)
{
    const MenuItem *item = &screens.items[TOP_GROUPS + group];
    ScreenAction action = item->select(item->context);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, action.type);
    return action.target;
}

static void the_top_level_lists_the_quick_settings_then_the_groups(void)
{
    Screen *top = start();
    CHECK_EQUAL(0, strcmp("Settings", top->title));
    CHECK_EQUAL(SETTINGS_TOP_COUNT, screens.menu.config.item_count);
    for (int index = 0; index < SETTINGS_TOP_COUNT; index++) {
        CHECK_EQUAL(0, strcmp(TOP[index], screens.items[index].label));
        CHECK(screens.items[index].opens);
    }
    for (int group = 0; group < SETTINGS_USB; group++) {
        CHECK(screens.items[TOP_GROUPS + group].value == NULL);
    }
}

static void each_group_lists_its_rows_in_order(void)
{
    start();
    for (int group = 0; group < SETTINGS_USB; group++) {
        Screen *screen = open_group((SettingsGroup)group);
        CHECK(screen == &screens.group.screen);
        CHECK_EQUAL(0, strcmp(GROUPS[group].title, screen->title));
        CHECK_EQUAL(GROUPS[group].count, screens.group.config.item_count);
        for (int row = 0; row < GROUPS[group].count; row++) {
            CHECK_EQUAL(0, strcmp(GROUPS[group].labels[row], screens.rows[row].label));
        }
    }
}

static void every_row_but_the_toggles_and_rescan_opens_a_screen(void)
{
    start();
    for (int group = 0; group < SETTINGS_USB; group++) {
        open_group((SettingsGroup)group);
        for (int row = 0; row < GROUPS[group].count; row++) {
            bool inline_row = strcmp("Rescan library", screens.rows[row].label) == 0 ||
                              strcmp("Diagnostics", screens.rows[row].label) == 0 ||
                              strcmp("EQ on 32-bit tracks", screens.rows[row].label) == 0;
            CHECK_EQUAL(!inline_row, screens.rows[row].opens);
        }
    }
}

static Screen *open_usb(void)
{
    open_group(SETTINGS_SYSTEM);
    const MenuItem *item = &screens.rows[SYSTEM_USB_ROW];
    ScreenAction action = item->select(item->context);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, action.type);
    return action.target;
}

static void system_opens_usb_with_mode_and_two_toggles(void)
{
    start();
    Screen *screen = open_usb();
    CHECK(screen == &screens.usb.screen);
    CHECK_EQUAL(0, strcmp("USB", screen->title));
    CHECK_EQUAL(SETTINGS_USB_ROWS, screens.usb.config.item_count);
    for (int row = 0; row < SETTINGS_USB_ROWS; row++) {
        CHECK_EQUAL(0, strcmp(USB[row], screens.usb_rows[row].label));
        CHECK_EQUAL(row == 0, screens.usb_rows[row].opens);
    }
    CHECK_EQUAL(0, strcmp("System", screens.group.config.title));
}

static void eq_on_32_bit_tracks_flips_and_reaches_the_audio(void)
{
    static Player player;
    static Toast toast;
    default_store = (SettingsStore){.settings = settings_defaults()};
    player = (Player){0};
    toast = (Toast){0};
    fake_hal_reset();
    settings_screens_init(
        &screens, (SettingsContext){.store = &default_store, .player = &player, .toast = &toast},
        &DEFAULT_THEME);
    open_group(SETTINGS_SOUND);
    const MenuItem *row = &screens.rows[5];
    CHECK_EQUAL(0, strcmp("Off", row->value(row->context)));
    CHECK_EQUAL(SCREEN_ACTION_NONE, row->select(row->context).type);
    CHECK_EQUAL(0, strcmp("On", row->value(row->context)));
    CHECK_EQUAL(1, default_store.settings.options[OPTION_WIDE_EQUALIZER]);
    CHECK(hal_audio_wide_equalizer());
    row->select(row->context);
    CHECK(!hal_audio_wide_equalizer());
}

static void usb_toggles_flip_and_save(void)
{
    static Player player;
    static Toast toast;
    default_store = (SettingsStore){.settings = settings_defaults()};
    player = (Player){0};
    toast = (Toast){0};
    fake_hal_reset();
    settings_screens_init(
        &screens, (SettingsContext){.store = &default_store, .player = &player, .toast = &toast},
        &DEFAULT_THEME);
    open_usb();
    const MenuItem *ask = &screens.usb_rows[1];
    const MenuItem *always = &screens.usb_rows[2];
    CHECK_EQUAL(0, strcmp("On", ask->value(ask->context)));
    CHECK_EQUAL(0, strcmp("Off", always->value(always->context)));
    CHECK_EQUAL(SCREEN_ACTION_NONE, ask->select(ask->context).type);
    CHECK_EQUAL(USB_PROMPT_OFF, default_store.settings.options[OPTION_USB_PROMPT]);
    CHECK_EQUAL(0, strcmp("Off", ask->value(ask->context)));
    CHECK(!fake_hal_usb_prompt());
    CHECK_EQUAL(SCREEN_ACTION_NONE, always->select(always->context).type);
    CHECK_EQUAL(1, default_store.settings.options[OPTION_ALWAYS_UAC1]);
    CHECK_EQUAL(0, strcmp("On", always->value(always->context)));
    CHECK(fake_hal_usb_always_uac1());
    CHECK_EQUAL(SCREEN_ACTION_NONE, ask->select(ask->context).type);
    CHECK_EQUAL(USB_PROMPT_ON, default_store.settings.options[OPTION_USB_PROMPT]);
}

static void a_group_remembers_its_selected_row(void)
{
    start();
    open_group(SETTINGS_DISPLAY);
    list_view_select(&screens.group.list, 5, 0);
    open_group(SETTINGS_LIBRARY);
    CHECK_EQUAL(0, screens.group.list.selected);
    list_view_select(&screens.group.list, 2, 0);
    open_group(SETTINGS_DISPLAY);
    CHECK_EQUAL(5, screens.group.list.selected);
    open_group(SETTINGS_LIBRARY);
    CHECK_EQUAL(2, screens.group.list.selected);
}

static void starting_again_forgets_the_selected_rows(void)
{
    start();
    open_group(SETTINGS_DISPLAY);
    list_view_select(&screens.group.list, 5, 0);
    open_group(SETTINGS_SOUND);
    start();
    open_group(SETTINGS_DISPLAY);
    CHECK_EQUAL(0, screens.group.list.selected);
}

static const char *const THEME_NAMES[THEME_COUNT] = {"Dark", "Light", "High contrast"};

static void start_with_theme(SettingsStore *store, int theme)
{
    *store = (SettingsStore){.settings = settings_defaults()};
    store->settings.options[OPTION_THEME] = (uint8_t)theme;
    fake_hal_reset();
    theme_store_start(theme, store->settings.theme_name, LANGUAGE_CHINESE);
    static Player player;
    static Toast toast;
    SettingsContext context = {.store = store, .player = &player, .toast = &toast};
    settings_screens_init(&screens, context, &DEFAULT_THEME);
    open_group(SETTINGS_DISPLAY);
}

static int shown_display_rows(void)
{
    return screens.group.model.count(screens.group.model.context);
}

static bool row_is_shown(int row)
{
    const MenuItem *item = &screens.rows[row];
    return item->shown == NULL || item->shown(item->shown_context);
}

static void the_theme_choice_lists_every_theme_in_stored_order(void)
{
    SettingsStore store;
    start_with_theme(&store, THEME_DARK);
    screens.rows[0].select(screens.rows[0].context);
    CHECK_EQUAL(THEME_COUNT, screens.choice.config.option_count);
    for (int theme = 0; theme < THEME_COUNT; theme++) {
        CHECK_EQUAL(0, strcmp(THEME_NAMES[theme], screens.choice.config.options[theme]));
    }
}

static void the_accent_row_shows_only_on_dark_and_light(void)
{
    SettingsStore store;
    for (int theme = 0; theme < THEME_COUNT; theme++) {
        start_with_theme(&store, theme);
        CHECK_EQUAL(theme == THEME_DARK || theme == THEME_LIGHT, row_is_shown(1));
    }
}

static void the_highlight_row_shows_only_on_gradient_themes(void)
{
    SettingsStore store;
    for (int theme = 0; theme < THEME_COUNT; theme++) {
        start_with_theme(&store, theme);
        bool gradient = theme == THEME_DARK || theme == THEME_LIGHT;
        CHECK_EQUAL(gradient, row_is_shown(2));
    }
}

static void open_theme_choice(void)
{
    screens.rows[0].select(screens.rows[0].context);
}

static void choose_theme_option(int option)
{
    screens.choice.config.choose(screens.choice.config.context, option);
}

static void the_theme_choice_lists_theme_files_after_the_built_in_themes(void)
{
    SettingsStore store;
    uint32_t size = 0;
    start_with_theme(&store, THEME_DARK);
    theme_fixture_installed("ember.rippltheme", "Ember.rippltheme", &size);
    theme_fixture_installed("dark.rippltheme", "Night Owl.rippltheme", &size);
    fake_hal_add_internal_file("themes/notes.txt", NULL, 0);
    fake_hal_add_internal_file("languages/de.bin", NULL, 0);
    fake_hal_add_internal_file("themes/A name far too long to show.rippltheme", NULL, 0);
    fake_hal_add_internal_file("themes/.rippltheme", NULL, 0);
    open_theme_choice();
    CHECK_EQUAL(THEME_COUNT + 2, screens.choice.config.option_count);
    CHECK_EQUAL(0, strcmp("Ember", screens.choice.config.options[THEME_COUNT]));
    CHECK_EQUAL(0, strcmp("Night Owl", screens.choice.config.options[THEME_COUNT + 1]));
    CHECK_EQUAL(THEME_DARK, screens.choice.config.current(screens.choice.config.context));
}

static void a_card_without_a_themes_folder_lists_only_the_built_in_themes(void)
{
    SettingsStore store;
    start_with_theme(&store, THEME_LIGHT);
    open_theme_choice();
    CHECK_EQUAL(THEME_COUNT, screens.choice.config.option_count);
    CHECK_EQUAL(THEME_LIGHT, screens.choice.config.current(screens.choice.config.context));
}

static void a_chosen_theme_file_is_worn_named_and_remembered(void)
{
    SettingsStore store;
    uint32_t size = 0;
    start_with_theme(&store, THEME_LIGHT);
    theme_fixture_installed("ember.rippltheme", "Ember.rippltheme", &size);
    open_theme_choice();
    uint8_t revision = theme_store_revision();
    choose_theme_option(THEME_COUNT);
    const ThemePackage *package = theme_store_package();
    CHECK(package != NULL);
    CHECK(theme_store_revision() != revision);
    CHECK_EQUAL(COLOR_RGB(0x18, 0x12, 0x10), package->colors.background);
    CHECK_EQUAL(THEME_COUNT, screens.choice.config.current(screens.choice.config.context));
    CHECK_EQUAL(0, strcmp("Ember", screens.rows[0].value(screens.rows[0].context)));
    CHECK_EQUAL(THEME_LIGHT, store.settings.options[OPTION_THEME]);
    CHECK_EQUAL(0, strcmp("Ember", store.settings.theme_name));
    const uint8_t *record = fake_hal_file_bytes(SETTINGS_STORE_PATH, &size);
    Settings decoded;
    CHECK(record != NULL && settings_decode(record, size, &decoded));
    CHECK_EQUAL(0, strcmp("Ember", decoded.theme_name));
}

static void a_long_name_is_shown_whole_and_a_longer_one_not_at_all(void)
{
    static const char LONG[] = "Кассетный плеер из 80-х, с радио........";
    SettingsStore store;
    uint32_t size = 0;
    char path[INTERNAL_FILE_NAME_CAPACITY];
    start_with_theme(&store, THEME_DARK);
    theme_fixture_installed("ember.rippltheme", "ember.rippltheme", &size);
    theme_fixture_installed("dark.rippltheme", "owl.rippltheme", &size);
    snprintf(path, sizeof path, "themes/zh/%s.rippltheme", LONG);
    fake_hal_add_internal_link(path, "themes/ember.rippltheme");
    snprintf(path, sizeof path, "themes/zh/%sx.rippltheme", LONG);
    fake_hal_add_internal_link(path, "themes/owl.rippltheme");
    open_theme_choice();
    CHECK_EQUAL(0, strcmp(LONG, screens.choice.config.options[THEME_COUNT]));
    CHECK_EQUAL(0, strcmp("owl", screens.choice.config.options[THEME_COUNT + 1]));
}

static void theme_files_show_their_name_in_the_language(void)
{
    SettingsStore store;
    uint32_t size = 0;
    start_with_theme(&store, THEME_DARK);
    theme_fixture_installed("ember.rippltheme", "Ember.rippltheme", &size);
    theme_fixture_installed("dark.rippltheme", "Night Owl.rippltheme", &size);
    fake_hal_add_internal_link("themes/de/Glut.rippltheme", "themes/Ember.rippltheme");
    fake_hal_add_internal_link("themes/zh/Gone.rippltheme", "themes/Fjord.rippltheme");
    fake_hal_add_internal_link("themes/zh/余烬.rippltheme", "themes/Ember.rippltheme");
    fake_hal_add_internal_link("themes/en/Ember, warm.rippltheme", "themes/Ember.rippltheme");
    fake_hal_add_internal_link("themes/zh/notes.txt", "themes/Night Owl.rippltheme");
    open_theme_choice();
    CHECK_EQUAL(THEME_COUNT + 2, screens.choice.config.option_count);
    CHECK_EQUAL(0, strcmp("余烬", screens.choice.config.options[THEME_COUNT]));
    CHECK_EQUAL(0, strcmp("Night Owl", screens.choice.config.options[THEME_COUNT + 1]));
    choose_theme_option(THEME_COUNT);
    CHECK_EQUAL(0, strcmp("Ember", store.settings.theme_name));
    CHECK_EQUAL(THEME_COUNT, screens.choice.config.current(screens.choice.config.context));
    CHECK_EQUAL(0, strcmp("余烬", screens.rows[0].value(screens.rows[0].context)));
    theme_store_start(THEME_DARK, store.settings.theme_name, LANGUAGE_GERMAN);
    CHECK_EQUAL(0, strcmp("Glut", screens.rows[0].value(screens.rows[0].context)));
    theme_store_start(THEME_DARK, store.settings.theme_name, LANGUAGE_FRENCH);
    CHECK_EQUAL(0, strcmp("Ember, warm", screens.rows[0].value(screens.rows[0].context)));
}

static void a_theme_file_without_accents_hides_the_accent_row(void)
{
    SettingsStore store;
    uint32_t size = 0;
    start_with_theme(&store, THEME_DARK);
    CHECK(row_is_shown(1));
    CHECK(row_is_shown(2));
    theme_fixture_installed("ember.rippltheme", "Ember.rippltheme", &size);
    open_theme_choice();
    choose_theme_option(THEME_COUNT);
    CHECK(!row_is_shown(1));
    CHECK(row_is_shown(2));
}

static void choosing_a_built_in_theme_takes_the_theme_file_off(void)
{
    SettingsStore store;
    uint32_t size = 0;
    start_with_theme(&store, THEME_DARK);
    theme_fixture_installed("ember.rippltheme", "Ember.rippltheme", &size);
    open_theme_choice();
    choose_theme_option(THEME_COUNT);
    choose_theme_option(THEME_HIGH_CONTRAST);
    CHECK(!theme_store_own());
    CHECK_EQUAL(0, strcmp("high-contrast", theme_store_package()->name));
    CHECK_EQUAL(THEME_HIGH_CONTRAST, store.settings.options[OPTION_THEME]);
    CHECK_EQUAL(THEME_HIGH_CONTRAST, screens.choice.config.current(screens.choice.config.context));
    CHECK_EQUAL('\0', store.settings.theme_name[0]);
    const uint8_t *record = fake_hal_file_bytes(SETTINGS_STORE_PATH, &size);
    Settings decoded;
    CHECK(record != NULL && settings_decode(record, size, &decoded));
    CHECK_EQUAL('\0', decoded.theme_name[0]);
}

static void a_damaged_theme_file_is_not_worn(void)
{
    SettingsStore store;
    uint32_t size = 0;
    start_with_theme(&store, THEME_DARK);
    uint8_t *bytes = theme_fixture_installed("ember.rippltheme", "Ember.rippltheme", &size);
    bytes[60] ^= 0x40;
    open_theme_choice();
    choose_theme_option(THEME_COUNT);
    CHECK(!theme_store_own());
    CHECK(row_is_shown(1));
    CHECK_EQUAL(THEME_DARK, screens.choice.config.current(screens.choice.config.context));
}

static void rename_accent(uint8_t *bytes, uint32_t size, int accent, const char *name)
{
    ThemePackage package = {0};
    CHECK(theme_package_decode(bytes, size, &package));
    uint8_t *entry = bytes + package.accents_at + accent * THEME_PACKAGE_ACCENT_BYTES;
    entry[6] = THEME_ACCENT_CUSTOM;
    memset(entry + THEME_ACCENT_NAME_FIELD, 0, THEME_ACCENT_NAME_BYTES);
    memcpy(entry + THEME_ACCENT_NAME_FIELD, name, strlen(name));
    uint32_t core = (uint32_t)bytes[8] | (uint32_t)bytes[9] << 8 | (uint32_t)bytes[10] << 16 |
                    (uint32_t)bytes[11] << 24;
    uint32_t sum = crc32_ieee(bytes + 16, core - 16);
    for (int index = 0; index < 4; index++) {
        bytes[12 + index] = (uint8_t)(sum >> (8 * index));
    }
}

static void open_accent_choice(void)
{
    screens.rows[1].select(screens.rows[1].context);
}

static void the_accent_choice_lists_the_accents_the_theme_offers(void)
{
    SettingsStore store;
    uint32_t size = 0;
    start_with_theme(&store, THEME_DARK);
    open_accent_choice();
    CHECK_EQUAL(8, screens.choice.config.option_count);
    CHECK_EQUAL(0, strcmp("Blue", screens.choice.config.options[0]));
    CHECK_EQUAL(0, strcmp("Graphite", screens.choice.config.options[7]));
    uint8_t *bytes = theme_fixture_installed("light.rippltheme", "Mine.rippltheme", &size);
    rename_accent(bytes, size, 2, "Ruby");
    rename_accent(bytes, size, 3, "Garnet");
    open_theme_choice();
    choose_theme_option(THEME_COUNT);
    CHECK(theme_store_own());
    open_accent_choice();
    CHECK_EQUAL(0, strcmp("Red", screens.choice.config.options[1]));
    CHECK_EQUAL(0, strcmp("Ruby", screens.choice.config.options[2]));
    CHECK_EQUAL(0, strcmp("Garnet", screens.choice.config.options[3]));
    screens.choice.config.choose(screens.choice.config.context, 2);
    CHECK_EQUAL(2, store.settings.options[OPTION_ACCENT]);
    CHECK_EQUAL(0, strcmp("Ruby", screens.rows[1].value(screens.rows[1].context)));
}

static bool shown_display_row_is(int position, const char *label)
{
    return strcmp(label, screens.group.model.label(screens.group.model.context, position)) == 0;
}

static void hidden_rows_leave_the_other_display_rows_in_place(void)
{
    SettingsStore store;
    uint32_t size = 0;
    start_with_theme(&store, THEME_DARK);
    CHECK_EQUAL(12, shown_display_rows());
    start_with_theme(&store, THEME_HIGH_CONTRAST);
    CHECK_EQUAL(10, shown_display_rows());
    CHECK(shown_display_row_is(0, "Theme"));
    CHECK(shown_display_row_is(1, "Lyrics"));
    CHECK(shown_display_row_is(2, "Brightness"));
    theme_fixture_installed("fjord.rippltheme", "Fjord.rippltheme", &size);
    open_theme_choice();
    choose_theme_option(THEME_COUNT);
    CHECK_EQUAL(11, shown_display_rows());
    CHECK(shown_display_row_is(1, "Highlight"));
    CHECK(shown_display_row_is(2, "Lyrics"));
    CHECK(shown_display_row_is(3, "Brightness"));
}

static void diagnostics_toggles_inline_and_saves(void)
{
    static Player player;
    static Toast toast;
    default_store = (SettingsStore){.settings = settings_defaults()};
    player = (Player){0};
    toast = (Toast){0};
    fake_hal_reset();
    settings_screens_init(
        &screens, (SettingsContext){.store = &default_store, .player = &player, .toast = &toast},
        &DEFAULT_THEME);
    open_group(SETTINGS_SYSTEM);
    const MenuItem *row = &screens.rows[SYSTEM_DIAGNOSTICS_ROW];
    CHECK_EQUAL(0, strcmp("Diagnostics", row->label));
    CHECK(!row->opens);
    CHECK_EQUAL(0, strcmp("Off", row->value(row->context)));
    CHECK_EQUAL(SCREEN_ACTION_NONE, row->select(row->context).type);
    CHECK_EQUAL(1, default_store.settings.options[OPTION_DIAGNOSTICS]);
    CHECK_EQUAL(0, strcmp("On", row->value(row->context)));
    CHECK_EQUAL(SCREEN_ACTION_NONE, row->select(row->context).type);
    CHECK_EQUAL(0, default_store.settings.options[OPTION_DIAGNOSTICS]);
    CHECK_EQUAL(0, strcmp("Off", row->value(row->context)));
}

int main(void)
{
    const TestCase cases[] = {
        TEST_CASE(the_top_level_lists_the_quick_settings_then_the_groups),
        TEST_CASE(each_group_lists_its_rows_in_order),
        TEST_CASE(every_row_but_the_toggles_and_rescan_opens_a_screen),
        TEST_CASE(eq_on_32_bit_tracks_flips_and_reaches_the_audio),
        TEST_CASE(diagnostics_toggles_inline_and_saves),
        TEST_CASE(system_opens_usb_with_mode_and_two_toggles),
        TEST_CASE(usb_toggles_flip_and_save),
        TEST_CASE(a_group_remembers_its_selected_row),
        TEST_CASE(starting_again_forgets_the_selected_rows),
        TEST_CASE(the_theme_choice_lists_every_theme_in_stored_order),
        TEST_CASE(the_accent_row_shows_only_on_dark_and_light),
        TEST_CASE(the_highlight_row_shows_only_on_gradient_themes),
        TEST_CASE(the_theme_choice_lists_theme_files_after_the_built_in_themes),
        TEST_CASE(a_card_without_a_themes_folder_lists_only_the_built_in_themes),
        TEST_CASE(a_chosen_theme_file_is_worn_named_and_remembered),
        TEST_CASE(theme_files_show_their_name_in_the_language),
        TEST_CASE(a_long_name_is_shown_whole_and_a_longer_one_not_at_all),
        TEST_CASE(a_theme_file_without_accents_hides_the_accent_row),
        TEST_CASE(choosing_a_built_in_theme_takes_the_theme_file_off),
        TEST_CASE(a_damaged_theme_file_is_not_worn),
        TEST_CASE(the_accent_choice_lists_the_accents_the_theme_offers),
        TEST_CASE(hidden_rows_leave_the_other_display_rows_in_place),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
