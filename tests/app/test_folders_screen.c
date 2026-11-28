#include <stdio.h>
#include <string.h>

#include "check.h"
#include "default_theme.h"
#include "fake_hal.h"
#include "screens/folders_screen.h"
#include "settings_store.h"

enum {
    START_MS = 1000,
    MANY_FOLDERS = 40,
    LONG_FOLDERS = 12,
    LONG_NAME = 70
};

static SettingsStore settings;
static Toast toast;
static bool rescan_requested;
static FoldersScreen folders;

static void add_folder(const char *root, const char *name)
{
    fake_hal_add_directory_entry(root, name, true, false);
}

static void start_empty(void)
{
    fake_hal_reset();
    settings_store_load(&settings);
    toast = (Toast){0};
    rescan_requested = false;
}

static void start_card(void)
{
    start_empty();
    add_folder("/", "Rock");
    add_folder("/", "Jazz");
    add_folder("/", ".rippl");
    add_folder("/", "System Volume Information");
    fake_hal_add_directory_entry("/", "$RECYCLE.BIN", true, true);
    fake_hal_add_directory_entry("/", "Root Song.flac", false, false);
    add_folder("/", "Classical");
}

static Screen *init_screen(void)
{
    return folders_screen_init(&folders, (FoldersConfig){.settings = &settings,
                                                         .toast = &toast,
                                                         .rescan_requested = &rescan_requested,
                                                         .theme = &DEFAULT_THEME});
}

static Screen *open_screen(void)
{
    Screen *screen = init_screen();
    ScreenAction open = folders_screen_open(&folders);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, open.type);
    CHECK(open.target == screen);
    screen->enter(screen->context, START_MS);
    return screen;
}

static ScreenAction press(Key key, KeyGesture gesture)
{
    return folders.screen.handle_key(folders.screen.context,
                                     (KeyEvent){.key = key, .gesture = gesture}, START_MS);
}

static ScreenAction tap(Key key)
{
    return press(key, KEY_GESTURE_PRESS);
}

static int rows(void)
{
    return folders.model.count(folders.model.context);
}

static const char *label(int index)
{
    return folders.model.label(folders.model.context, index);
}

static const char *detail(int index)
{
    return folders.model.detail(folders.model.context, index);
}

static FolderRoles saved(void)
{
    SettingsStore reloaded;
    settings_store_load(&reloaded);
    return reloaded.settings.folder_roles;
}

static bool summary_is(const char *expected)
{
    return strcmp(expected, folders_screen_summary(&folders)) == 0;
}

static void pick_role(FolderRole role)
{
    ScreenAction push = tap(KEY_PLAY);
    CHECK_EQUAL(SCREEN_ACTION_PUSH, push.type);
    Screen *picker = push.target;
    picker->enter(picker->context, START_MS);
    while (folders.role_choice.list.selected < (int)role) {
        picker->handle_key(picker->context,
                           (KeyEvent){.key = KEY_VOLUME_UP, .gesture = KEY_GESTURE_PRESS},
                           START_MS);
    }
    while (folders.role_choice.list.selected > (int)role) {
        picker->handle_key(picker->context,
                           (KeyEvent){.key = KEY_VOLUME_DOWN, .gesture = KEY_GESTURE_PRESS},
                           START_MS);
    }
    ScreenAction done = picker->handle_key(
        picker->context, (KeyEvent){.key = KEY_PLAY, .gesture = KEY_GESTURE_PRESS}, START_MS);
    CHECK_EQUAL(SCREEN_ACTION_POP, done.type);
    folders.screen.enter(folders.screen.context, START_MS);
}

static void the_card_folders_are_listed_under_new_folders(void)
{
    start_card();
    open_screen();
    CHECK_EQUAL(4, rows());
    CHECK_EQUAL(0, strcmp("New folders", label(0)));
    CHECK_EQUAL(0, strcmp("Music", detail(0)));
    CHECK(!folders.model.opens(folders.model.context, 0));
    CHECK(folders.model.divider(folders.model.context, 0));
    CHECK_EQUAL(0, strcmp("Classical", label(1)));
    CHECK_EQUAL(0, strcmp("Jazz", label(2)));
    CHECK_EQUAL(0, strcmp("Rock", label(3)));
    for (int index = 1; index <= 3; index++) {
        CHECK_EQUAL(0, strcmp("Music", detail(index)));
        CHECK(folders.model.opens(folders.model.context, index));
        CHECK(!folders.model.divider(folders.model.context, index));
    }
    CHECK(summary_is("All"));
}

static void the_summary_lists_the_card_once_before_the_screen_opens(void)
{
    start_card();
    init_screen();
    int opens = fake_hal_dir_open_count();
    CHECK(summary_is("All"));
    CHECK_EQUAL(opens + 1, fake_hal_dir_open_count());
    CHECK(summary_is("All"));
    CHECK_EQUAL(opens + 1, fake_hal_dir_open_count());
}

static void picking_a_folder_role_saves_it_and_asks_for_a_rescan(void)
{
    start_card();
    open_screen();
    tap(KEY_VOLUME_UP);
    tap(KEY_VOLUME_UP);
    pick_role(FOLDER_ROLE_AUDIOBOOKS);
    CHECK_EQUAL(0, strcmp("Audiobooks", detail(2)));
    CHECK_EQUAL(2, folders.list.selected);
    pick_role(FOLDER_ROLE_PODCASTS);
    CHECK_EQUAL(0, strcmp("Podcasts", detail(2)));
    pick_role(FOLDER_ROLE_OFF);
    CHECK_EQUAL(0, strcmp("Off", detail(2)));
    CHECK(!rescan_requested);
    CHECK(summary_is("2 of 3"));
    CHECK_EQUAL(SCREEN_ACTION_POP, tap(KEY_BACK).type);
    CHECK(rescan_requested);
    FolderRoles stored = saved();
    CHECK_EQUAL(FOLDER_ROLE_OFF, folder_roles_for_name(&stored, "Jazz"));
    CHECK_EQUAL(FOLDER_ROLE_MUSIC, folder_roles_for_name(&stored, "Classical"));
    open_screen();
    CHECK_EQUAL(0, strcmp("Music", detail(1)));
    CHECK_EQUAL(0, strcmp("Off", detail(2)));
    CHECK(summary_is("2 of 3"));
}

static void leaving_without_a_change_saves_nothing(void)
{
    start_card();
    open_screen();
    tap(KEY_PLAY);
    tap(KEY_PLAY);
    int writes = fake_hal_write_count();
    CHECK_EQUAL(SCREEN_ACTION_POP_TO_ROOT, press(KEY_BACK, KEY_GESTURE_LONG_PRESS).type);
    CHECK_EQUAL(writes, fake_hal_write_count());
    CHECK(!rescan_requested);
}

static void ignoring_new_folders_flips_unassigned_rows_to_off(void)
{
    start_card();
    CHECK(folder_roles_set(&settings.settings.folder_roles, folder_roles_key("Rock"),
                           FOLDER_ROLE_AUDIOBOOKS));
    CHECK(settings_store_save(&settings));
    open_screen();
    CHECK_EQUAL(0, strcmp("Audiobooks", detail(3)));
    tap(KEY_PLAY);
    CHECK_EQUAL(0, strcmp("Ignored", detail(0)));
    CHECK_EQUAL(0, strcmp("Off", detail(1)));
    CHECK_EQUAL(0, strcmp("Off", detail(2)));
    CHECK_EQUAL(0, strcmp("Audiobooks", detail(3)));
    CHECK(summary_is("1 of 3"));
    tap(KEY_BACK);
    CHECK(rescan_requested);
    FolderRoles stored = saved();
    CHECK(!stored.music_all_other);
    CHECK_EQUAL(FOLDER_ROLE_AUDIOBOOKS, folder_roles_for_name(&stored, "Rock"));
    CHECK_EQUAL(FOLDER_ROLE_OFF, folder_roles_for_name(&stored, "Jazz"));
}

static void folders_not_on_the_list_keep_their_choice(void)
{
    start_card();
    uint64_t hidden = folder_roles_key("Missing");
    CHECK(folder_roles_set(&settings.settings.folder_roles, hidden, FOLDER_ROLE_PODCASTS));
    CHECK(settings_store_save(&settings));
    open_screen();
    CHECK(summary_is("All"));
    tap(KEY_VOLUME_UP);
    pick_role(FOLDER_ROLE_AUDIOBOOKS);
    tap(KEY_BACK);
    FolderRoles kept = saved();
    bool has_hidden = false;
    CHECK_EQUAL(FOLDER_ROLE_PODCASTS, folder_roles_get(&kept, hidden, &has_hidden));
    CHECK(has_hidden);
    CHECK_EQUAL(FOLDER_ROLE_AUDIOBOOKS, folder_roles_for_name(&kept, "Classical"));
}

static void at_most_thirty_two_folders_are_listed(void)
{
    static char names[MANY_FOLDERS][8];
    start_empty();
    for (int index = 0; index < MANY_FOLDERS; index++) {
        snprintf(names[index], sizeof names[index], "F%02d", MANY_FOLDERS - 1 - index);
        add_folder("/", names[index]);
    }
    open_screen();
    CHECK_EQUAL(1 + FOLDERS_SCREEN_ROWS, rows());
    CHECK_EQUAL(0, strcmp("F08", label(1)));
    CHECK_EQUAL(0, strcmp("F39", label(FOLDERS_SCREEN_ROWS)));
}

static void long_names_share_the_name_space(void)
{
    static char names[LONG_FOLDERS][LONG_NAME + 1];
    start_empty();
    for (int index = 0; index < LONG_FOLDERS; index++) {
        memset(names[index], 'a' + index, LONG_NAME);
        names[index][LONG_NAME] = '\0';
        add_folder("/", names[index]);
    }
    open_screen();
    CHECK(rows() >= 1 + FOLDER_NAMES_CAPACITY / (LONG_NAME + 1));
    CHECK(rows() < 1 + LONG_FOLDERS);
    CHECK_EQUAL((size_t)LONG_NAME, strlen(label(1)));
    for (int index = 1; index < rows(); index++) {
        CHECK(label(index)[0] == 'a' + index - 1);
    }
}

static void an_empty_card_says_so(void)
{
    start_empty();
    fake_hal_add_directory_entry("/", "Root Song.flac", false, false);
    open_screen();
    CHECK_EQUAL(2, rows());
    CHECK_EQUAL(0, strcmp("New folders", label(0)));
    CHECK_EQUAL(0, strcmp("No folders on the card", label(1)));
    CHECK(!folders.model.opens(folders.model.context, 1));
    CHECK(detail(1) == NULL);
    tap(KEY_VOLUME_UP);
    CHECK_EQUAL(SCREEN_ACTION_NONE, tap(KEY_PLAY).type);
    tap(KEY_BACK);
    CHECK(!rescan_requested);
    CHECK(summary_is("All"));
}

static void a_failed_save_says_so_and_keeps_the_library(void)
{
    start_card();
    open_screen();
    tap(KEY_VOLUME_UP);
    pick_role(FOLDER_ROLE_AUDIOBOOKS);
    fake_hal_set_card_missing(true);
    tap(KEY_BACK);
    CHECK(!rescan_requested);
    CHECK(toast.text != NULL);
    CHECK_EQUAL(0, strcmp("Could not save settings", toast.text));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(the_card_folders_are_listed_under_new_folders),
        TEST_CASE(the_summary_lists_the_card_once_before_the_screen_opens),
        TEST_CASE(picking_a_folder_role_saves_it_and_asks_for_a_rescan),
        TEST_CASE(leaving_without_a_change_saves_nothing),
        TEST_CASE(ignoring_new_folders_flips_unassigned_rows_to_off),
        TEST_CASE(folders_not_on_the_list_keep_their_choice),
        TEST_CASE(at_most_thirty_two_folders_are_listed),
        TEST_CASE(long_names_share_the_name_space),
        TEST_CASE(an_empty_card_says_so),
        TEST_CASE(a_failed_save_says_so_and_keeps_the_library),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
