#include "live_folders_screen.h"

#include <stddef.h>

#include "core/i18n.h"
#include "core/string_builder.h"
#include "hal/audio.h"
#include "hal/storage.h"
#include "library/music_fingerprint.h"
#include "ui/header.h"
#include "ui/label.h"
#include "ui/list_navigation.h"
#include "ui/navigation.h"

static int min_of(int first, int second)
{
    return first < second ? first : second;
}

static void copy_text(char *dst, size_t capacity, const char *src)
{
    size_t index = 0;
    for (; index + 1 < capacity && src[index] != '\0'; index++) {
        dst[index] = src[index];
    }
    dst[index] = '\0';
}

static int compare_folded(const char *left, const char *right)
{
    const unsigned char *a = (const unsigned char *)left;
    const unsigned char *b = (const unsigned char *)right;
    while (*a != '\0' && *b != '\0') {
        unsigned char ca = *a >= 'A' && *a <= 'Z' ? (unsigned char)(*a - 'A' + 'a') : *a;
        unsigned char cb = *b >= 'A' && *b <= 'Z' ? (unsigned char)(*b - 'A' + 'a') : *b;
        if (ca != cb) {
            return (int)ca - (int)cb;
        }
        a++;
        b++;
    }
    if (*a != *b) {
        return (int)*a - (int)*b;
    }
    a = (const unsigned char *)left;
    b = (const unsigned char *)right;
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return (int)*a - (int)*b;
}

static bool name_fits(const char *name, size_t capacity)
{
    size_t index = 0;
    while (index < capacity && name[index] != '\0') {
        index++;
    }
    return index < capacity;
}

static bool visible_entry(const HalDirEntry *entry)
{
    if (entry->hidden || entry->name[0] == '.' ||
        !name_fits(entry->name, LIVE_FOLDERS_NAME_CAPACITY)) {
        return false;
    }
    if (entry->directory) {
        return music_fingerprint_counts(entry->name, true);
    }
    return music_fingerprint_is_audio(entry->name);
}

static void update_title(LiveFoldersScreen *folders)
{
    if (folders->depth == 0) {
        copy_text(folders->title, sizeof folders->title, i18n_text(STR_MENU_FOLDERS));
        return;
    }
    const char *slash = folders->path;
    for (const char *cursor = folders->path; *cursor != '\0'; cursor++) {
        if (*cursor == '/' && cursor[1] != '\0') {
            slash = cursor + 1;
        }
    }
    copy_text(folders->title, sizeof folders->title, slash);
}

static void count_entries(LiveFoldersScreen *folders)
{
    folders->total_dirs = 0;
    folders->total_files = 0;
    folders->count = 0;
    folders->window_first = -1;
    folders->window_count = 0;
    HalDir dir;
    HalDirEntry entry;
    if (!hal_dir_open(&dir, folders->path)) {
        return;
    }
    while (hal_dir_next(&dir, &entry)) {
        if (!visible_entry(&entry)) {
            continue;
        }
        if (entry.directory) {
            folders->total_dirs++;
        } else {
            folders->total_files++;
        }
    }
    hal_dir_close(&dir);
    folders->count = folders->total_dirs + folders->total_files;
}

static void insert_smallest(char names[][LIVE_FOLDERS_NAME_CAPACITY], int *filled, int capacity,
                            const char *name)
{
    if (capacity <= 0) {
        return;
    }
    if (*filled == capacity && compare_folded(name, names[capacity - 1]) >= 0) {
        return;
    }
    int pos = *filled < capacity ? *filled : capacity - 1;
    while (pos > 0 && compare_folded(names[pos - 1], name) > 0) {
        copy_text(names[pos], LIVE_FOLDERS_NAME_CAPACITY, names[pos - 1]);
        pos--;
    }
    copy_text(names[pos], LIVE_FOLDERS_NAME_CAPACITY, name);
    if (*filled < capacity) {
        (*filled)++;
    }
}

static int scan_next_sorted(const char *path, bool want_dir, const char *after,
                            char out[][LIVE_FOLDERS_NAME_CAPACITY], int want)
{
    int filled = 0;
    HalDir dir;
    HalDirEntry entry;
    if (want <= 0 || !hal_dir_open(&dir, path)) {
        return 0;
    }
    while (hal_dir_next(&dir, &entry)) {
        if (!visible_entry(&entry) || entry.directory != want_dir) {
            continue;
        }
        if (after[0] != '\0' && compare_folded(entry.name, after) <= 0) {
            continue;
        }
        insert_smallest(out, &filled, want, entry.name);
        hal_audio_service();
    }
    hal_dir_close(&dir);
    return filled;
}

static int fill_kind_slice(const char *path, bool want_dir, int first, int want,
                           char out[][LIVE_FOLDERS_NAME_CAPACITY])
{
    char after[LIVE_FOLDERS_NAME_CAPACITY] = "";
    int skipped = 0;
    while (skipped < first) {
        int step = min_of(want, first - skipped);
        int got = scan_next_sorted(path, want_dir, after, out, step);
        if (got == 0) {
            return 0;
        }
        copy_text(after, sizeof after, out[got - 1]);
        skipped += got;
    }
    return scan_next_sorted(path, want_dir, after, out, want);
}

static int rows_wanted(const LiveFoldersScreen *folders)
{
    int top = list_view_top(&folders->list);
    return min_of(min_of(list_view_rows(&folders->list), LIVE_FOLDERS_ROWS), folders->count - top);
}

static void refresh_window(LiveFoldersScreen *folders)
{
    int top = list_view_top(&folders->list);
    int want = rows_wanted(folders);
    if (want <= 0) {
        folders->window_first = top;
        folders->window_count = 0;
        return;
    }
    if (folders->window_first == top && folders->window_count >= want) {
        return;
    }
    int filled = 0;
    if (top < folders->total_dirs) {
        int dir_want = min_of(want, folders->total_dirs - top);
        int got = fill_kind_slice(folders->path, true, top, dir_want, folders->names);
        for (int index = 0; index < got; index++) {
            folders->is_dir[index] = true;
        }
        filled = got;
    }
    if (filled < want) {
        int file_first = top + filled - folders->total_dirs;
        int file_want = want - filled;
        int got =
            fill_kind_slice(folders->path, false, file_first, file_want, folders->names + filled);
        for (int index = 0; index < got; index++) {
            folders->is_dir[filled + index] = false;
        }
        filled += got;
    }
    folders->window_first = top;
    folders->window_count = filled;
}

static int row_count(const void *context)
{
    const LiveFoldersScreen *folders = context;
    return folders->count;
}

static const char *row_label(const void *context, int index)
{
    const LiveFoldersScreen *folders = context;
    int row = index - folders->window_first;
    if (folders->window_first < 0 || row < 0 || row >= folders->window_count) {
        return "";
    }
    return folders->names[row];
}

static bool row_opens(const void *context, int index)
{
    const LiveFoldersScreen *folders = context;
    int row = index - folders->window_first;
    return folders->window_first >= 0 && row >= 0 && row < folders->window_count &&
           folders->is_dir[row];
}

static bool enter_subfolder(LiveFoldersScreen *folders, const char *name)
{
    if (folders->depth >= LIVE_FOLDERS_MAX_DEPTH) {
        return false;
    }
    char next[PLAYER_PATH_CAPACITY];
    StringBuilder builder = string_builder_make(next, sizeof next);
    string_builder_append(&builder, folders->path);
    if (builder.length > 0 && next[builder.length - 1] != '/') {
        string_builder_append_char(&builder, '/');
    }
    string_builder_append(&builder, name);
    if (builder.overflowed) {
        return false;
    }
    folders->selected_stack[folders->depth++] = folders->list.selected;
    copy_text(folders->path, sizeof folders->path, next);
    update_title(folders);
    count_entries(folders);
    list_view_init(&folders->list, &folders->model, folders->config.theme, folders->now_ms);
    list_view_select(&folders->list, 0, folders->now_ms);
    refresh_window(folders);
    return true;
}

static void leave_subfolder(LiveFoldersScreen *folders)
{
    size_t length = 0;
    size_t slash = 0;
    for (; folders->path[length] != '\0'; length++) {
        if (folders->path[length] == '/') {
            slash = length;
        }
    }
    if (slash == 0) {
        folders->path[0] = '/';
        folders->path[1] = '\0';
    } else {
        folders->path[slash] = '\0';
    }
    int previous = folders->selected_stack[--folders->depth];
    update_title(folders);
    count_entries(folders);
    list_view_init(&folders->list, &folders->model, folders->config.theme, folders->now_ms);
    list_view_select(&folders->list, previous, folders->now_ms);
    refresh_window(folders);
}

static ScreenAction select_row(void *context, int index)
{
    LiveFoldersScreen *folders = context;
    int row = index - folders->window_first;
    if (folders->window_first < 0 || row < 0 || row >= folders->window_count) {
        return screen_action_none();
    }
    if (folders->is_dir[row]) {
        (void)enter_subfolder(folders, folders->names[row]);
        return screen_action_none();
    }
    if (folders->config.player != NULL &&
        player_play_folder(folders->config.player, folders->path, folders->names[row])) {
        return screen_action_push(folders->config.now_playing);
    }
    return screen_action_none();
}

static ScreenAction handle_key(void *context, KeyEvent event, uint32_t now_ms)
{
    LiveFoldersScreen *folders = context;
    folders->now_ms = now_ms;
    Navigation navigation = navigation_from_key(event);
    if (navigation.intent == NAVIGATION_BACK && folders->depth > 0) {
        leave_subfolder(folders);
        return screen_action_none();
    }
    ListSelection selection = {.select = select_row, .hold = NULL, .context = folders};
    ScreenAction action = list_navigation_handle(&folders->list, event, now_ms, selection);
    if (action.type == SCREEN_ACTION_NONE) {
        refresh_window(folders);
    }
    return action;
}

static void enter(void *context, uint32_t now_ms)
{
    LiveFoldersScreen *folders = context;
    folders->now_ms = now_ms;
    int selected = folders->list.selected;
    count_entries(folders);
    list_view_init(&folders->list, &folders->model, folders->config.theme, now_ms);
    list_view_select(&folders->list, selected, now_ms);
    refresh_window(folders);
}

static void update(void *context, uint32_t now_ms)
{
    LiveFoldersScreen *folders = context;
    folders->now_ms = now_ms;
    refresh_window(folders);
}

static void draw(void *context, Canvas *canvas)
{
    const LiveFoldersScreen *folders = context;
    const Theme *theme = folders->config.theme;
    Rect content = theme_content_area(theme);
    header_draw(canvas, theme, folders->title);
    if (folders->count == 0) {
        TextStyle style = {.font = theme->fonts.body, .color = theme->colors->text_secondary};
        canvas_fill_rect(canvas, content, theme->colors->background);
        const char *message =
            i18n_text(hal_storage_card_ready() ? STR_MENU_NOTHING_HERE : STR_MENU_NO_CARD);
        Rect area = label_centered_area(style.font, content, message);
        label_draw(canvas, style, (Label){.area = area, .text = message});
        return;
    }
    list_view_draw(&folders->list, canvas, content, folders->now_ms);
}

Screen *live_folders_screen_init(LiveFoldersScreen *folders, LiveFoldersConfig config)
{
    *folders = (LiveFoldersScreen){.config = config, .window_first = -1};
    copy_text(folders->path, sizeof folders->path, "/");
    update_title(folders);
    folders->model =
        (ListModel){.context = folders, .count = row_count, .label = row_label, .opens = row_opens};
    list_view_init(&folders->list, &folders->model, config.theme, 0);
    folders->screen = (Screen){
        .title = folders->title,
        .context = folders,
        .enter = enter,
        .handle_key = handle_key,
        .update = update,
        .draw = draw,
    };
    return &folders->screen;
}

Screen *live_folders_screen_open(LiveFoldersScreen *folders)
{
    folders->depth = 0;
    copy_text(folders->path, sizeof folders->path, "/");
    update_title(folders);
    count_entries(folders);
    list_view_init(&folders->list, &folders->model, folders->config.theme, 0);
    list_view_select(&folders->list, 0, 0);
    return &folders->screen;
}
