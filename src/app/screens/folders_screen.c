#include "folders_screen.h"

#include <stddef.h>

#include "core/i18n.h"
#include "core/string_builder.h"
#include "hal/clock.h"
#include "hal/storage.h"
#include "library/music_fingerprint.h"
#include "ui/header.h"
#include "ui/list_navigation.h"

enum {
    NUMBER_CAPACITY = 12,
    MINIMUM_ROOM = 8
};

static const char CARD_ROOT[] = "/";

static int compare_texts(const char *left, const char *right)
{
    const unsigned char *a = (const unsigned char *)left;
    const unsigned char *b = (const unsigned char *)right;
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return (int)*a - (int)*b;
}

static const char *label_of(const FoldersScreen *folders, int index)
{
    return folders->names + folders->rows[index].label;
}

static FolderRole default_role(bool all_other)
{
    return all_other ? FOLDER_ROLE_MUSIC : FOLDER_ROLE_OFF;
}

static const char *role_text(uint8_t role)
{
    switch ((FolderRole)role) {
    case FOLDER_ROLE_OFF:
        return i18n_text(STR_OFF);
    case FOLDER_ROLE_MUSIC:
        return i18n_text(STR_RESCAN_MUSIC_TITLE);
    case FOLDER_ROLE_AUDIOBOOKS:
        return i18n_text(STR_MENU_AUDIOBOOKS);
    case FOLDER_ROLE_PODCASTS:
        return i18n_text(STR_MENU_PODCASTS);
    case FOLDER_ROLE_COUNT:
        break;
    }
    return i18n_text(STR_OFF);
}

static void add_row(FoldersScreen *folders, const FolderRoles *stored, const char *name)
{
    uint32_t room = FOLDER_NAMES_CAPACITY - folders->used;
    if (folders->count == FOLDERS_SCREEN_ROWS || room < MINIMUM_ROOM) {
        return;
    }
    bool has_entry = false;
    uint64_t key = folder_roles_key(name);
    FolderRole role = folder_roles_get(stored, key, &has_entry);
    FolderRow row = {
        .key = key,
        .label = (uint16_t)folders->used,
        .role = (uint8_t)role,
        .was_role = (uint8_t)role,
        .has_override = has_entry,
    };
    StringBuilder label = string_builder_make(folders->names + folders->used, room);
    string_builder_append(&label, name);
    folders->used += (uint32_t)label.length + 1;
    int at = folders->count++;
    while (at > 0 && compare_texts(label_of(folders, at - 1), folders->names + row.label) > 0) {
        folders->rows[at] = folders->rows[at - 1];
        at--;
    }
    folders->rows[at] = row;
}

static void list_folders(FoldersScreen *folders)
{
    FolderRoles defaults = folder_roles_defaults();
    const FolderRoles *stored = folders->config.settings != NULL
                                    ? &folders->config.settings->settings.folder_roles
                                    : &defaults;
    folders->all_other = stored->music_all_other;
    folders->was_all_other = folders->all_other;
    folders->count = 0;
    folders->used = 0;
    HalDir dir;
    HalDirEntry entry;
    if (hal_dir_open(&dir, CARD_ROOT)) {
        while (hal_dir_next(&dir, &entry)) {
            if (!entry.directory || entry.hidden || entry.name[0] == '.' ||
                !music_fingerprint_counts(entry.name, true)) {
                continue;
            }
            add_row(folders, stored, entry.name);
        }
        hal_dir_close(&dir);
    }
    folders->listed = true;
}

static int row_count(const void *context)
{
    const FoldersScreen *folders = context;
    return 1 + (folders->count > 0 ? folders->count : 1);
}

static const StringId ROLE_OPTIONS[FOLDER_ROLE_COUNT] = {STR_OFF, STR_RESCAN_MUSIC_TITLE,
                                                         STR_MENU_AUDIOBOOKS, STR_MENU_PODCASTS};

static const char *row_label(const void *context, int index)
{
    const FoldersScreen *folders = context;
    if (index == 0) {
        return i18n_text(STR_SETTINGS_NEW_FOLDERS);
    }
    return folders->count > 0 ? label_of(folders, index - 1) : i18n_text(STR_SETTINGS_NO_FOLDERS);
}

static const char *row_detail(const void *context, int index)
{
    const FoldersScreen *folders = context;
    if (index == 0) {
        return i18n_text(folders->all_other ? STR_RESCAN_MUSIC_TITLE : STR_SETTINGS_IGNORED);
    }
    return folders->count > 0 ? role_text(folders->rows[index - 1].role) : NULL;
}

static bool row_opens(const void *context, int index)
{
    const FoldersScreen *folders = context;
    return index > 0 && folders->count > 0;
}

static bool row_divider(const void *context, int index)
{
    (void)context;
    return index == 0;
}

static int current_role(const void *context)
{
    const FoldersScreen *folders = context;
    return folders->rows[folders->editing_folder].role;
}

static void choose_role(void *context, int index)
{
    FoldersScreen *folders = context;
    if (index < 0 || index >= FOLDER_ROLE_COUNT) {
        return;
    }
    folders->rows[folders->editing_folder].role = (uint8_t)index;
    folders->rows[folders->editing_folder].has_override = true;
}

static ScreenAction select_row(void *context, int index)
{
    FoldersScreen *folders = context;
    if (index == 0) {
        folders->all_other = !folders->all_other;
        uint8_t fallback = (uint8_t)default_role(folders->all_other);
        for (int row = 0; row < folders->count; row++) {
            if (!folders->rows[row].has_override) {
                folders->rows[row].role = fallback;
            }
        }
        return screen_action_none();
    }
    int folder = index - 1;
    if (folder < folders->count) {
        folders->editing_folder = folder;
        ChoiceConfig choice = {
            .title = label_of(folders, folder),
            .option_ids = ROLE_OPTIONS,
            .option_count = FOLDER_ROLE_COUNT,
            .current = current_role,
            .choose = choose_role,
            .context = folders,
            .theme = folders->config.theme,
        };
        return screen_action_push(choice_screen_init(&folders->role_choice, choice));
    }
    return screen_action_none();
}

static bool shown_key(const FoldersScreen *folders, uint64_t key)
{
    for (int index = 0; index < folders->count; index++) {
        if (folders->rows[index].key == key) {
            return true;
        }
    }
    return false;
}

static bool rows_changed(const FoldersScreen *folders)
{
    if (folders->all_other != folders->was_all_other) {
        return true;
    }
    for (int index = 0; index < folders->count; index++) {
        if (folders->rows[index].role != folders->rows[index].was_role) {
            return true;
        }
    }
    return false;
}

static void save(FoldersScreen *folders)
{
    if (folders->config.settings == NULL) {
        return;
    }
    FolderRoles stored = folders->config.settings->settings.folder_roles;
    FolderRoles kept = {.music_all_other = folders->all_other, .count = 0};
    FolderRole fallback = default_role(folders->all_other);
    for (int index = 0; index < folders->count; index++) {
        FolderRole role = (FolderRole)folders->rows[index].role;
        if (role != fallback) {
            folder_roles_set(&kept, folders->rows[index].key, role);
        }
    }
    for (uint8_t index = 0; index < stored.count; index++) {
        if (!shown_key(folders, stored.entries[index].key)) {
            folder_roles_set(&kept, stored.entries[index].key,
                             (FolderRole)stored.entries[index].role);
        }
    }
    folders->config.settings->settings.folder_roles = kept;
    if (!settings_store_save(folders->config.settings)) {
        toast_show(folders->config.toast, i18n_text(STR_SETTINGS_SAVE_FAILED),
                   hal_clock_milliseconds());
        return;
    }
    folders->was_all_other = folders->all_other;
    for (int index = 0; index < folders->count; index++) {
        folders->rows[index].was_role = folders->rows[index].role;
        folders->rows[index].has_override = (FolderRole)folders->rows[index].role != fallback;
    }
    if (folders->config.rescan_requested != NULL) {
        *folders->config.rescan_requested = true;
    }
}

static ScreenAction handle_key(void *context, KeyEvent event, uint32_t now_ms)
{
    FoldersScreen *folders = context;
    ListSelection selection = {.select = select_row, .hold = NULL, .context = folders};
    ScreenAction action = list_navigation_handle(&folders->list, event, now_ms, selection);
    bool leaving = action.type == SCREEN_ACTION_POP || action.type == SCREEN_ACTION_POP_TO_ROOT;
    if (leaving && rows_changed(folders)) {
        save(folders);
    }
    return action;
}

static void enter(void *context, uint32_t now_ms)
{
    FoldersScreen *folders = context;
    folders->now_ms = now_ms;
    list_view_restart_marquee(&folders->list, now_ms);
}

static void update(void *context, uint32_t now_ms)
{
    FoldersScreen *folders = context;
    folders->now_ms = now_ms;
}

static void draw(void *context, Canvas *canvas)
{
    const FoldersScreen *folders = context;
    const Theme *theme = folders->config.theme;
    header_draw(canvas, theme, folders->screen.title);
    list_view_draw(&folders->list, canvas, theme_content_area(theme), folders->now_ms);
}

Screen *folders_screen_init(FoldersScreen *folders, FoldersConfig config)
{
    *folders = (FoldersScreen){.self = folders, .config = config};
    folders->model = (ListModel){.context = folders,
                                 .count = row_count,
                                 .label = row_label,
                                 .detail = row_detail,
                                 .opens = row_opens,
                                 .divider = row_divider};
    list_view_init(&folders->list, &folders->model, config.theme, 0);
    folders->screen = (Screen){
        .title = i18n_text(STR_MENU_FOLDERS),
        .context = folders,
        .select_on_press = true,
        .enter = enter,
        .handle_key = handle_key,
        .update = update,
        .draw = draw,
    };
    return &folders->screen;
}

ScreenAction folders_screen_open(void *context)
{
    FoldersScreen *folders = context;
    list_folders(folders);
    list_view_select(&folders->list, 0, 0);
    return screen_action_push(&folders->screen);
}

static void number_text(char *text, uint32_t value)
{
    StringBuilder builder = string_builder_make(text, NUMBER_CAPACITY);
    string_builder_append_unsigned(&builder, value);
}

const char *folders_screen_summary(const void *context)
{
    FoldersScreen *folders = ((const FoldersScreen *)context)->self;
    if (!folders->listed) {
        list_folders(folders);
    }
    uint32_t shown = 0;
    for (int index = 0; index < folders->count; index++) {
        shown += folders->rows[index].role != FOLDER_ROLE_OFF ? 1u : 0u;
    }
    if (folders->all_other && shown == (uint32_t)folders->count) {
        return i18n_text(STR_SETTINGS_ALL);
    }
    char included[NUMBER_CAPACITY];
    char total[NUMBER_CAPACITY];
    number_text(included, shown);
    number_text(total, (uint32_t)folders->count);
    const char *arguments[] = {included, total};
    StringBuilder builder = string_builder_make(folders->summary, sizeof folders->summary);
    i18n_format(&builder, STR_SETTINGS_FOLDERS_SHOWN, arguments, 2);
    return folders->summary;
}
