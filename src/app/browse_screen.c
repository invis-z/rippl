#include "browse_screen.h"

#include <stdbool.h>
#include <stddef.h>

#include "core/i18n.h"
#include "core/string_builder.h"
#include "hal/audio.h"
#include "hal/clock.h"
#include "library/sort_key.h"
#include "settings/settings.h"
#include "ui/backdrop.h"
#include "ui/header.h"
#include "ui/label.h"
#include "ui/list_navigation.h"

enum {
    NO_LEVEL = -1
};

static const char STAR[] = "\xE2\x98\x85";

static int min_of(int first, int second)
{
    return first < second ? first : second;
}

static BrowseRows *rows_of_level(BrowsePool *pool, int level)
{
    for (int slot = 0; slot < BROWSE_ROW_CACHES; slot++) {
        if (pool->rows[slot].level == level) {
            return &pool->rows[slot];
        }
    }
    return NULL;
}

static const BrowseRows *cached_rows(const BrowseScreen *browse)
{
    const BrowsePool *pool = browse->pool;
    for (int slot = 0; slot < BROWSE_ROW_CACHES; slot++) {
        if (pool->rows[slot].level == browse->level) {
            return &pool->rows[slot];
        }
    }
    return NULL;
}

static BrowseRows *rows_to_fill(BrowseScreen *browse)
{
    BrowsePool *pool = browse->pool;
    BrowseRows *rows = rows_of_level(pool, browse->level);
    if (rows == NULL) {
        rows = &pool->rows[0];
        for (int slot = 1; slot < BROWSE_ROW_CACHES; slot++) {
            if (pool->rows[slot].used < rows->used) {
                rows = &pool->rows[slot];
            }
        }
    }
    rows->used = ++pool->row_uses;
    return rows;
}

static void forget_rows(BrowseScreen *browse)
{
    BrowseRows *rows = rows_of_level(browse->pool, browse->level);
    if (rows != NULL) {
        rows->level = NO_LEVEL;
    }
}

static BrowseRowStamp row_stamp(const BrowseScreen *browse)
{
    const BrowsePoolConfig *config = &browse->pool->config;
    return (BrowseRowStamp){.favorites_revision = cover_cache_favorites_revision(config->covers),
                            .portrait = theme_is_portrait(config->theme)};
}

static bool stamps_match(BrowseRowStamp first, BrowseRowStamp second)
{
    return first.favorites_revision == second.favorites_revision &&
           first.portrait == second.portrait;
}

static void forget_stale_rows(BrowseScreen *browse)
{
    BrowseRows *rows = rows_of_level(browse->pool, browse->level);
    if (rows != NULL && !stamps_match(rows->stamp, row_stamp(browse))) {
        rows->level = NO_LEVEL;
    }
}

static int rows_wanted(const BrowseScreen *browse)
{
    int top = list_view_top(&browse->list);
    return min_of(min_of(list_view_rows(&browse->list), BROWSE_ROWS), (int)browse->count - top);
}

static bool rows_current(const BrowseScreen *browse)
{
    const BrowseRows *rows = cached_rows(browse);
    return rows != NULL && rows->first == list_view_top(&browse->list) &&
           rows->count >= rows_wanted(browse);
}

static void load_favorite_page(BrowsePool *pool, uint32_t target)
{
    CoverCache *covers = pool->config.covers;
    uint32_t revision = cover_cache_favorites_revision(covers);
    if (pool->favorites_collected && pool->favorites_revision == revision &&
        target >= pool->favorite_page_first &&
        target < pool->favorite_page_first + pool->favorite_page_count) {
        return;
    }
    uint32_t first = 0;
    uint32_t min_album = 0;
    if (pool->favorites_collected && pool->favorites_revision == revision &&
        pool->favorite_page_count > 0 &&
        target >= pool->favorite_page_first + pool->favorite_page_count) {
        first = pool->favorite_page_first + pool->favorite_page_count;
        min_album = pool->favorite_page[pool->favorite_page_count - 1] + 1u;
    }
    uint32_t total = 0;
    for (;;) {
        uint32_t got = cover_cache_favorite_page(covers, min_album, pool->favorite_page,
                                                 BROWSE_FAVORITE_PAGE, &total);
        hal_audio_service();
        pool->favorite_page_first = first;
        pool->favorite_page_count = got;
        pool->favorite_count = total;
        pool->favorites_revision = revision;
        pool->favorites_collected = true;
        if (got == 0 || target < first + got) {
            return;
        }
        first += got;
        min_album = pool->favorite_page[got - 1] + 1u;
    }
}

static bool source_position(const BrowseScreen *browse, int index, uint32_t *position)
{
    if (!browse->favorites_only) {
        *position = (uint32_t)index;
        return true;
    }
    BrowsePool *pool = browse->pool;
    uint32_t target = (uint32_t)index;
    load_favorite_page(pool, target);
    if (target < pool->favorite_page_first ||
        target >= pool->favorite_page_first + pool->favorite_page_count) {
        return false;
    }
    *position = pool->favorite_page[target - pool->favorite_page_first];
    return true;
}

static bool item_at(const BrowseScreen *browse, int index, BrowseItem *item)
{
    index -= browse->extra;
    uint32_t position = 0;
    return index >= 0 && source_position(browse, index, &position) &&
           browse_item(browse->pool->config.library, browse->query, position, item);
}

static bool is_favorite(const BrowseScreen *browse, BrowseItem item)
{
    CoverCache *covers = browse->pool->config.covers;
    return browse->shelf == SPOKEN_NONE && item.kind == BROWSE_ITEM_ALBUM && covers != NULL &&
           cover_cache_is_favorite(covers, item.index);
}

static void mark_favorite(char *detail)
{
    char year[BROWSE_DETAIL_CAPACITY];
    StringBuilder copy = string_builder_make(year, sizeof year);
    string_builder_append(&copy, detail);
    StringBuilder builder = string_builder_make(detail, BROWSE_DETAIL_CAPACITY);
    string_builder_append(&builder, STAR);
    if (year[0] != '\0') {
        string_builder_append_char(&builder, ' ');
        string_builder_append(&builder, year);
    }
}

static void describe_spoken(const BrowseScreen *browse, BrowseItem item, char *detail)
{
    const SpokenStore *spoken = browse->pool->config.spoken;
    if (browse->shelf == SPOKEN_NONE || spoken == NULL) {
        return;
    }
    SpokenRow row = {
        .shelf = browse->shelf, .item = item, .detail = detail, .capacity = BROWSE_DETAIL_CAPACITY};
    spoken_store_describe(spoken, row);
}

static void load_row(BrowseScreen *browse, BrowseRows *rows, int row, int index)
{
    BrowseText text = {rows->labels[row], BROWSE_LABEL_CAPACITY, rows->details[row],
                       BROWSE_DETAIL_CAPACITY};
    BrowseItem item;
    rows->details[row][0] = '\0';
    rows->opens[row] = false;
    if (index < browse->extra) {
        StringBuilder label = string_builder_make(rows->labels[row], BROWSE_LABEL_CAPACITY);
        string_builder_append(&label, i18n_text(index == browse->extra - 1 ? STR_MENU_SHUFFLE_ALL
                                                                           : STR_MENU_PLAY_ALL));
        return;
    }
    if (!item_at(browse, index, &item) ||
        !browse_item_text(browse->pool->config.library, browse->query, item, text)) {
        rows->labels[row][0] = '\0';
        rows->details[row][0] = '\0';
        return;
    }
    rows->opens[row] = item.kind != BROWSE_ITEM_TRACK;
    if (item.kind == BROWSE_ITEM_ALBUM && browse->shelf == SPOKEN_NONE &&
        theme_is_portrait(browse->pool->config.theme)) {
        rows->details[row][0] = '\0';
    }
    if (is_favorite(browse, item)) {
        mark_favorite(rows->details[row]);
    }
    describe_spoken(browse, item, rows->details[row]);
}

typedef struct RowWindow {
    int first;
    int count;
} RowWindow;

static void copy_text(char *target, const char *source, int capacity)
{
    int length = 0;
    for (; length < capacity - 1 && source[length] != '\0'; length++) {
        target[length] = source[length];
    }
    target[length] = '\0';
}

static void copy_row(BrowseRows *rows, int target, int source)
{
    copy_text(rows->labels[target], rows->labels[source], BROWSE_LABEL_CAPACITY);
    copy_text(rows->details[target], rows->details[source], BROWSE_DETAIL_CAPACITY);
    rows->opens[target] = rows->opens[source];
}

static bool window_has(RowWindow window, int index)
{
    return index >= window.first && index < window.first + window.count;
}

static void keep_rows(BrowseRows *rows, RowWindow old, RowWindow now)
{
    bool forward = now.first >= old.first;
    for (int step = 0; step < now.count; step++) {
        int row = forward ? step : now.count - 1 - step;
        int source = now.first + row - old.first;
        if (window_has((RowWindow){0, old.count}, source) && source != row) {
            copy_row(rows, row, source);
        }
    }
}

static RowWindow cached_window(BrowseScreen *browse)
{
    const BrowseRows *rows = rows_of_level(browse->pool, browse->level);
    return rows != NULL ? (RowWindow){rows->first, rows->count} : (RowWindow){0, 0};
}

static void refresh_rows(BrowseScreen *browse)
{
    forget_stale_rows(browse);
    if (rows_current(browse)) {
        return;
    }
    RowWindow old = cached_window(browse);
    RowWindow now = {list_view_top(&browse->list), rows_wanted(browse)};
    BrowseRows *rows = rows_to_fill(browse);
    rows->level = NO_LEVEL;
    keep_rows(rows, old, now);
    for (int row = 0; row < now.count; row++) {
        if (!window_has(old, now.first + row)) {
            load_row(browse, rows, row, now.first + row);
        }
    }
    rows->level = browse->level;
    rows->first = now.first;
    rows->count = now.count;
    rows->stamp = row_stamp(browse);
}

static const char *cached_text(const BrowseScreen *browse, int index, bool detail)
{
    const BrowseRows *rows = cached_rows(browse);
    int row = rows != NULL ? index - rows->first : -1;
    if (rows == NULL || row < 0 || row >= rows->count) {
        return "";
    }
    return detail ? rows->details[row] : rows->labels[row];
}

static int row_count(const void *context)
{
    const BrowseScreen *browse = context;
    return (int)browse->count;
}

static const char *row_label(const void *context, int index)
{
    return cached_text(context, index, false);
}

static const char *row_detail(const void *context, int index)
{
    const char *detail = cached_text(context, index, true);
    return detail[0] != '\0' ? detail : NULL;
}

static bool row_opens(const void *context, int index)
{
    const BrowseRows *rows = cached_rows(context);
    int row = rows != NULL ? index - rows->first : -1;
    return rows != NULL && row >= 0 && row < rows->count && rows->opens[row];
}

static bool is_lettered(BrowseKind kind)
{
    switch (kind) {
    case BROWSE_ARTISTS:
    case BROWSE_ALBUM_ARTISTS:
    case BROWSE_GENRES:
    case BROWSE_ALBUMS:
    case BROWSE_ALL_SONGS:
    case BROWSE_AUDIOBOOKS:
    case BROWSE_PODCASTS:
    case BROWSE_PLAYLISTS:
        return true;
    case BROWSE_GROUP_ALBUMS:
    case BROWSE_ALBUM_TRACKS:
    case BROWSE_PLAYLIST_TRACKS:
    case BROWSE_GROUP_TRACKS:
        break;
    }
    return false;
}

static int row_section(const void *context, int index)
{
    const BrowseScreen *browse = context;
    char label[BROWSE_LABEL_CAPACITY];
    char detail[BROWSE_DETAIL_CAPACITY];
    BrowseText text = {label, sizeof label, detail, sizeof detail};
    BrowseItem item;
    label[0] = '\0';
    if (item_at(browse, index, &item)) {
        browse_item_text(browse->pool->config.library, browse->query, item, text);
    }
    char initial[2] = {sort_key_initial(label), '\0'};
    return list_section_of_key(initial);
}

static bool is_loaded_track(const BrowseScreen *browse, int index)
{
    BrowseItem item;
    PlayerStatus status = player_status(browse->pool->config.player);
    return status.has_track && status.state != PLAYER_IDLE && status.track != LIBRARY_NONE &&
           item_at(browse, index, &item) && item.kind == BROWSE_ITEM_TRACK &&
           item.index == status.track;
}

static ScreenAction start_from(BrowseScreen *browse, PlayerListStart start)
{
    BrowsePoolConfig *config = &browse->pool->config;
    if (!player_play_from(config->player, start)) {
        return screen_action_none();
    }
    return screen_action_push(config->now_playing);
}

static ScreenAction start_list(BrowseScreen *browse, BrowseQuery source, uint32_t position)
{
    PlayerListStart start = {.source = source,
                             .position = position,
                             .seed = hal_clock_microseconds(),
                             .in_order = browse->shelf != SPOKEN_NONE};
    return start_from(browse, start);
}

static ScreenAction play_from(BrowseScreen *browse, int index)
{
    if (is_loaded_track(browse, index)) {
        return screen_action_push(browse->pool->config.now_playing);
    }
    return start_list(browse, browse->query, (uint32_t)(index - browse->extra));
}

static ScreenAction play_all(BrowseScreen *browse, bool shuffled)
{
    BrowseQuery source = browse->query.kind == BROWSE_GROUP_ALBUMS
                             ? browse_group_tracks(browse->query)
                             : browse->query;
    uint32_t count = browse_count(browse->pool->config.library, source);
    uint32_t seed = hal_clock_microseconds();
    if (count == 0) {
        return screen_action_none();
    }
    PlayerListStart start = {.source = source,
                             .position = shuffled ? seed % count : 0,
                             .seed = seed,
                             .in_order = !shuffled,
                             .shuffled = shuffled};
    return start_from(browse, start);
}

static bool opens_flow(const BrowseScreen *browse, BrowseItem item)
{
    const BrowsePoolConfig *config = &browse->pool->config;
    if (config->open_flow == NULL || config->options == NULL || browse->in_flow) {
        return false;
    }
    return item.kind == BROWSE_ITEM_GROUP && item.group != LIBRARY_PLAYLISTS &&
           config->options[OPTION_ARTIST_VIEW] != 0;
}

static ScreenAction open_child(BrowseScreen *browse, BrowseItem item)
{
    if (opens_flow(browse, item)) {
        BrowsePoolConfig *config = &browse->pool->config;
        Screen *flow =
            config->open_flow(config->flow_context, item.group, item.index, browse->level + 1);
        if (flow != NULL) {
            return screen_action_push(flow);
        }
    }
    BrowseQuery child;
    if (!browse_child(browse->query, item, &child)) {
        return screen_action_none();
    }
    Screen *next = browse_pool_open(browse->pool, browse->level + 1, child);
    if (next == NULL) {
        return screen_action_none();
    }
    browse->pool->screens[browse->level + 1].shelf = browse->shelf;
    browse->pool->screens[browse->level + 1].in_flow = browse->in_flow;
    return screen_action_push(next);
}

static bool playing_album(const BrowseScreen *browse, uint32_t album)
{
    LibraryTrack record;
    PlayerStatus status = player_status(browse->pool->config.player);
    return status.has_track && status.state != PLAYER_IDLE && status.track != LIBRARY_NONE &&
           library_read_track(browse->pool->config.library, status.track, &record) &&
           record.album == album;
}

static ScreenAction resume_book(BrowseScreen *browse, BrowseItem item)
{
    const BrowsePoolConfig *config = &browse->pool->config;
    LibraryAlbum album;
    BrowseQuery child;
    if (config->spoken == NULL || !library_read_album(config->library, item.index, &album) ||
        album.track_count == 0 || !browse_child(browse->query, item, &child)) {
        return open_child(browse, item);
    }
    if (playing_album(browse, item.index)) {
        if (player_status(config->player).state == PLAYER_PAUSED) {
            player_toggle_pause(config->player);
        }
        return screen_action_push(config->now_playing);
    }
    uint32_t chapter = spoken_store_resume_chapter(config->spoken, item.index);
    return start_list(browse, child, chapter);
}

static bool resumes_books(const BrowseScreen *browse, BrowseItem item)
{
    return browse->shelf == SPOKEN_AUDIOBOOK && browse->shelf_root &&
           item.kind == BROWSE_ITEM_ALBUM;
}

static ScreenAction select_row(void *context, int index)
{
    BrowseScreen *browse = context;
    BrowseItem item;
    if (index < browse->extra) {
        return play_all(browse, index == browse->extra - 1);
    }
    if (!item_at(browse, index, &item)) {
        return screen_action_none();
    }
    if (item.kind == BROWSE_ITEM_TRACK) {
        return play_from(browse, index);
    }
    if (resumes_books(browse, item)) {
        return resume_book(browse, item);
    }
    return open_child(browse, item);
}

static void collect_favorites(BrowseScreen *browse)
{
    BrowsePool *pool = browse->pool;
    uint32_t target = browse->list.selected > 0 ? (uint32_t)browse->list.selected : 0u;
    load_favorite_page(pool, target);
    browse->count = pool->favorite_count;
    list_view_select(&browse->list, browse->list.selected, browse->now_ms);
}

static ScreenAction toggle_favorite(void *context, int index)
{
    BrowseScreen *browse = context;
    BrowsePoolConfig *config = &browse->pool->config;
    BrowseItem item;
    if (browse->shelf != SPOKEN_NONE || config->covers == NULL || !item_at(browse, index, &item) ||
        item.kind != BROWSE_ITEM_ALBUM) {
        return screen_action_none();
    }
    CoverFavoriteResult result = cover_cache_toggle_favorite(config->covers, item.index);
    if (config->toast != NULL) {
        toast_show(config->toast, cover_cache_favorite_message(result), browse->now_ms);
    }
    forget_rows(browse);
    if (browse->favorites_only) {
        collect_favorites(browse);
    }
    return screen_action_none();
}

static const char *up_next_message(PlayerUpNextResult result, bool next)
{
    switch (result) {
    case PLAYER_UP_NEXT_ADDED:
        return i18n_text(next ? STR_MENU_PLAYING_NEXT : STR_MENU_ADDED_TO_UP_NEXT);
    case PLAYER_UP_NEXT_STARTED:
        return i18n_text(STR_BT_PLAYING);
    case PLAYER_UP_NEXT_FULL:
        return i18n_text(STR_MENU_UP_NEXT_FULL);
    case PLAYER_UP_NEXT_FAILED:
        break;
    }
    return i18n_text(STR_MENU_COULDNT_PLAY);
}

static ScreenAction queue_song(BrowsePool *pool, bool next)
{
    SongActions *actions = &pool->song_actions;
    Player *player = pool->config.player;
    PlayerUpNextResult result = next ? player_play_next(player, actions->track)
                                     : player_add_to_up_next(player, actions->track);
    if (pool->config.toast != NULL) {
        toast_show(pool->config.toast, up_next_message(result, next), actions->now_ms);
    }
    return screen_action_pop();
}

static ScreenAction play_song_next(void *context)
{
    return queue_song(context, true);
}

static ScreenAction add_song_to_up_next(void *context)
{
    return queue_song(context, false);
}

static ScreenAction open_song_actions(BrowseScreen *browse, int index, uint32_t track)
{
    BrowsePool *pool = browse->pool;
    SongActions *actions = &pool->song_actions;
    actions->track = track;
    actions->now_ms = browse->now_ms;
    StringBuilder title = string_builder_make(actions->title, sizeof actions->title);
    string_builder_append(&title, row_label(browse, index));
    actions->items[0] = (MenuItem){
        .label = i18n_text(STR_MENU_PLAY_NEXT), .select = play_song_next, .context = pool};
    actions->items[1] = (MenuItem){.label = i18n_text(STR_MENU_ADD_TO_UP_NEXT),
                                   .select = add_song_to_up_next,
                                   .context = pool};
    MenuConfig config = {.title = actions->title,
                         .items = actions->items,
                         .item_count = SONG_ACTION_COUNT,
                         .theme = pool->config.theme};
    return screen_action_push(menu_screen_init(&actions->menu, config));
}

static ScreenAction hold_row(void *context, int index)
{
    BrowseScreen *browse = context;
    BrowseItem item;
    if (!item_at(browse, index, &item)) {
        return screen_action_none();
    }
    if (browse->pool->config.player != NULL && item.kind == BROWSE_ITEM_TRACK) {
        return open_song_actions(browse, index, item.index);
    }
    if (browse->shelf != SPOKEN_NONE && item.kind == BROWSE_ITEM_ALBUM) {
        return open_child(browse, item);
    }
    return toggle_favorite(context, index);
}

static ScreenAction handle_key(void *context, KeyEvent event, uint32_t now_ms)
{
    BrowseScreen *browse = context;
    browse->now_ms = now_ms;
    ListSelection selection = {.select = select_row, .hold = hold_row, .context = browse};
    return list_navigation_handle(&browse->list, event, now_ms, selection);
}

static void enter(void *context, uint32_t now_ms)
{
    BrowseScreen *browse = context;
    if (browse->shelf != SPOKEN_NONE) {
        forget_rows(browse);
    }
    browse->now_ms = now_ms;
    if (browse->favorites_only) {
        collect_favorites(browse);
    }
    list_view_restart_marquee(&browse->list, now_ms);
    refresh_rows(browse);
}

static void update(void *context, uint32_t now_ms)
{
    BrowseScreen *browse = context;
    browse->now_ms = now_ms;
    refresh_rows(browse);
}

static void draw_empty(Canvas *canvas, const Theme *theme, Rect content, const char *message)
{
    TextStyle style = {.font = theme->fonts.body, .color = theme->colors->text_secondary};
    backdrop_paint(canvas, theme, content);
    Rect area = label_centered_area(style.font, content, message);
    label_draw(canvas, style, (Label){.area = area, .text = message});
}

static const char *empty_message(const BrowseScreen *browse)
{
    if (browse->favorites_only) {
        return i18n_text(STR_MENU_NO_FAVORITES);
    }
    if (browse->shelf_root) {
        return i18n_text(browse->shelf == SPOKEN_PODCAST ? STR_MENU_NO_SHOWS : STR_MENU_NO_BOOKS);
    }
    return i18n_text(STR_MENU_NOTHING_HERE);
}

static void draw(void *context, Canvas *canvas)
{
    const BrowseScreen *browse = context;
    const Theme *theme = browse->pool->config.theme;
    Rect content = theme_content_area(theme);
    header_draw(canvas, theme, browse->title);
    if (browse->count == 0) {
        draw_empty(canvas, theme, content, empty_message(browse));
        return;
    }
    list_view_draw(&browse->list, canvas, content, browse->now_ms);
}

void browse_pool_init(BrowsePool *pool, BrowsePoolConfig config)
{
    pool->config = config;
    pool->row_uses = 0;
    pool->favorites_collected = false;
    pool->favorite_page_first = 0;
    pool->favorite_page_count = 0;
    pool->favorite_count = 0;
    for (int slot = 0; slot < BROWSE_ROW_CACHES; slot++) {
        pool->rows[slot] = (BrowseRows){.level = NO_LEVEL};
    }
}

Screen *browse_pool_open(BrowsePool *pool, int level, BrowseQuery query)
{
    if (level < 0 || level >= BROWSE_DEPTH) {
        return NULL;
    }
    BrowseScreen *browse = &pool->screens[level];
    browse->pool = pool;
    browse->level = level;
    forget_rows(browse);
    browse->query = query;
    browse->favorites_only = false;
    browse->shelf = SPOKEN_NONE;
    browse->shelf_root = false;
    browse->in_flow = false;
    browse->count = browse_count(pool->config.library, query);
    browse->extra = 0;
    if (browse->count > 0 && pool->config.player != NULL) {
        bool group = query.kind == BROWSE_GROUP_ALBUMS && query.group != LIBRARY_PLAYLISTS;
        bool songs = query.kind == BROWSE_ALL_SONGS || query.kind == BROWSE_PLAYLIST_TRACKS;
        browse->extra = group ? 2 : songs ? 1 : 0;
    }
    browse->count += (uint32_t)browse->extra;
    browse_title(pool->config.library, query, browse->title, sizeof browse->title);
    browse->model = (ListModel){.context = browse,
                                .count = row_count,
                                .label = row_label,
                                .detail = row_detail,
                                .opens = row_opens,
                                .section = is_lettered(query.kind) ? row_section : NULL};
    list_view_init(&browse->list, &browse->model, pool->config.theme, 0);
    list_view_select(&browse->list, browse->extra, 0);
    browse->screen = (Screen){
        .title = browse->title,
        .context = browse,
        .enter = enter,
        .handle_key = handle_key,
        .update = update,
        .draw = draw,
    };
    return &browse->screen;
}

Screen *browse_pool_open_favorites(BrowsePool *pool, int level)
{
    if (pool->config.covers == NULL) {
        return NULL;
    }
    Screen *screen = browse_pool_open(pool, level, browse_root_query(BROWSE_ALBUMS));
    if (screen == NULL) {
        return NULL;
    }
    BrowseScreen *browse = &pool->screens[level];
    StringBuilder title = string_builder_make(browse->title, sizeof browse->title);
    string_builder_append(&title, i18n_text(STR_MENU_FAVORITES));
    browse->favorites_only = true;
    browse->model.section = NULL;
    collect_favorites(browse);
    return screen;
}

Screen *browse_pool_open_shelf(BrowsePool *pool, int level, SpokenKind shelf)
{
    BrowseKind kind = shelf == SPOKEN_PODCAST ? BROWSE_PODCASTS : BROWSE_AUDIOBOOKS;
    Screen *screen = browse_pool_open(pool, level, browse_root_query(kind));
    if (screen == NULL) {
        return NULL;
    }
    BrowseScreen *browse = &pool->screens[level];
    browse->shelf = shelf;
    browse->shelf_root = true;
    return screen;
}
