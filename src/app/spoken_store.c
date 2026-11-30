#include "spoken_store.h"
#include "core/resident.h"

#include "app/rippl_log.h"
#include "core/format.h"
#include "core/i18n.h"
#include "core/string_builder.h"

enum {
    TIME_CAPACITY = 16
};

void spoken_store_load(SpokenStore *store, const Library *library, SegmentStore *segments)
{
    *store = (SpokenStore){
        .library = library,
        .segments = segments,
        .follow = {.known = false, .active = false, .slot = BOOKMARK_NONE},
        .last_state = PLAYER_IDLE,
        .dirty = false,
        .last_put_ms = 0,
        .last_save_ms = 0,
    };
}

static bool read_row_bookmark(const SpokenStore *store, uint32_t row, Bookmark *bookmark)
{
    if (store->follow.active && store->follow.row == row && store->follow.bookmark.item_id != 0) {
        *bookmark = store->follow.bookmark;
        return true;
    }
    uint32_t slot = BOOKMARK_NONE;
    if (store->segments == NULL || !bookmark_table_get(store->segments, row, &slot)) {
        return false;
    }
    return bookmark_read_slot(store->segments->files, slot, bookmark);
}

static void save(SpokenStore *store, uint32_t now_ms)
{
    if (store->segments == NULL || store->follow.bookmark.item_id == 0) {
        store->dirty = false;
        return;
    }
    Bookmark to_write = store->follow.bookmark;
    to_write.flags |= BOOKMARK_IN_USE;
    if (store->follow.slot == BOOKMARK_NONE) {
        uint32_t slot = BOOKMARK_NONE;
        if (!bookmark_alloc_slot(store->segments->files, &slot) ||
            !bookmark_write_slot(store->segments->files, slot, to_write) ||
            !bookmark_table_set(store->segments, store->follow.row, slot)) {
            rippl_log_mark_save_failed(RIPPL_LOG_FLAG_SAVE_BOOKMARK);
            return;
        }
        store->follow.slot = slot;
    } else if (!bookmark_write_slot(store->segments->files, store->follow.slot, to_write)) {
        rippl_log_mark_save_failed(RIPPL_LOG_FLAG_SAVE_BOOKMARK);
        return;
    }
    store->dirty = false;
    store->last_save_ms = now_ms;
    rippl_log_clear_save_failed(RIPPL_LOG_FLAG_SAVE_BOOKMARK);
}

static void put(SpokenStore *store, Bookmark bookmark, uint32_t now_ms)
{
    store->follow.bookmark = bookmark;
    store->dirty = true;
    store->last_put_ms = now_ms;
}

static void leave(SpokenStore *store, uint32_t now_ms)
{
    Bookmark bookmark = store->follow.bookmark;
    if (spoken_near_end(bookmark.position_ms, store->follow.duration_ms)) {
        bookmark.flags = BOOKMARK_IN_USE | BOOKMARK_FINISHED;
        bookmark.position_ms = 0;
    }
    put(store, bookmark, now_ms);
    save(store, now_ms);
    store->follow.active = false;
}

static void begin(SpokenStore *store, uint32_t track)
{
    LibraryTrack record;
    LibraryAlbum album;
    uint32_t chapter = 0;
    store->follow =
        (SpokenFollow){.known = true, .active = false, .track = track, .slot = BOOKMARK_NONE};
    if (store->library == NULL || !library_read_track(store->library, track, &record) ||
        !spoken_is_spoken_type(record.type) ||
        !library_read_album(store->library, record.album, &album)) {
        return;
    }
    uint64_t item_id = 0;
    uint64_t chapter_id = 0;
    uint32_t row = 0;
    if (!library_track_id(store->library, track, &chapter_id)) {
        return;
    }
    if (record.type == MEDIA_AUDIOBOOK) {
        if (!library_audiobook_id(store->library, record.album, &item_id) ||
            !bookmark_table_row_for_album(store->library, record.album, &row)) {
            return;
        }
        spoken_chapter_of(store->library, track, &chapter);
    } else {
        item_id = chapter_id;
        if (!bookmark_table_row_for_track(store->library, track, &row)) {
            return;
        }
    }
    uint32_t slot = BOOKMARK_NONE;
    if (store->segments != NULL) {
        (void)bookmark_table_get(store->segments, row, &slot);
    }
    store->follow.embedded =
        record.type == MEDIA_AUDIOBOOK && album.track_count == 1 && record.chapters > 0;
    store->follow.active = true;
    store->follow.row = row;
    store->follow.slot = slot;
    store->follow.duration_ms = record.duration_ms;
    store->follow.bookmark =
        (Bookmark){.item_id = item_id,
                   .chapter_id = chapter_id,
                   .position_ms = 0,
                   .chapter = (uint16_t)(chapter < UINT16_MAX ? chapter : UINT16_MAX),
                   .flags = BOOKMARK_IN_USE};
}

static void record(SpokenStore *store, PlayerStatus status, uint32_t now_ms)
{
    store->follow.bookmark.position_ms = status.position_ms;
    store->follow.bookmark.flags = BOOKMARK_IN_USE;
    if (store->follow.embedded) {
        store->follow.bookmark.chapter = status.chapter;
    }
    bool state_changed = status.state != store->last_state;
    if (state_changed || now_ms - store->last_put_ms >= SPOKEN_PUT_INTERVAL_MS) {
        put(store, store->follow.bookmark, now_ms);
    }
}

static void save_when_due(SpokenStore *store, PlayerState state, uint32_t now_ms)
{
    bool stopped_playing = state != PLAYER_PLAYING && store->last_state == PLAYER_PLAYING;
    bool due = now_ms - store->last_save_ms >= SPOKEN_SAVE_INTERVAL_MS;
    if (store->dirty && (stopped_playing || !store->follow.active || due)) {
        save(store, now_ms);
    }
}

static bool listening(PlayerStatus status)
{
    return status.has_track && status.state != PLAYER_IDLE && status.spoken;
}

void spoken_store_follow(SpokenStore *store, PlayerStatus status, uint32_t now_ms)
{
    bool moved = !store->follow.known || status.track != store->follow.track;
    if (store->follow.active && (!listening(status) || moved)) {
        leave(store, now_ms);
    }
    if (!listening(status)) {
        store->follow.known = false;
    } else if (moved) {
        begin(store, status.track);
        store->last_put_ms = now_ms - SPOKEN_PUT_INTERVAL_MS;
    }
    if (store->follow.active) {
        record(store, status, now_ms);
    }
    save_when_due(store, status.state, now_ms);
    store->last_state = status.state;
}

void spoken_store_flush(SpokenStore *store, PlayerStatus status, uint32_t now_ms)
{
    spoken_store_follow(store, status, now_ms);
    if (store->follow.active) {
        put(store, store->follow.bookmark, now_ms);
    }
    if (store->dirty) {
        save(store, now_ms);
    }
}

bool spoken_store_track(const SpokenStore *store, uint32_t track, Bookmark *bookmark)
{
    LibraryTrack record;
    uint64_t chapter_id = 0;
    uint32_t row = 0;
    if (store->library == NULL || !library_read_track(store->library, track, &record) ||
        !spoken_is_spoken_type(record.type) ||
        !library_track_id(store->library, track, &chapter_id)) {
        return false;
    }
    bool has_row = record.type == MEDIA_AUDIOBOOK
                       ? bookmark_table_row_for_album(store->library, record.album, &row)
                       : bookmark_table_row_for_track(store->library, track, &row);
    return has_row && read_row_bookmark(store, row, bookmark) && bookmark->chapter_id == chapter_id;
}

static uint32_t resume_position(void *context, uint32_t track)
{
    Bookmark bookmark;
    if (!spoken_store_track(context, track, &bookmark) || bookmark_finished(bookmark)) {
        return 0;
    }
    return bookmark.position_ms;
}

PlayerResume spoken_store_resume(SpokenStore *store)
{
    return (PlayerResume){.position_for = resume_position, .context = store};
}

bool spoken_store_book(const SpokenStore *store, uint32_t album, Bookmark *bookmark)
{
    uint32_t row = 0;
    return store->library != NULL && bookmark_table_row_for_album(store->library, album, &row) &&
           read_row_bookmark(store, row, bookmark);
}

static bool chapter_matches(const SpokenStore *store, uint32_t album, uint32_t chapter,
                            uint64_t chapter_id)
{
    uint32_t track = 0;
    uint64_t id = 0;
    return spoken_chapter_track(store->library, album, chapter, &track) &&
           library_track_id(store->library, track, &id) && id == chapter_id;
}

uint32_t spoken_store_resume_chapter(const SpokenStore *store, uint32_t album)
{
    Bookmark bookmark;
    LibraryAlbum record;
    if (!spoken_store_book(store, album, &bookmark) || bookmark_finished(bookmark) ||
        !library_read_album(store->library, album, &record)) {
        return 0;
    }
    if (chapter_matches(store, album, bookmark.chapter, bookmark.chapter_id)) {
        return bookmark.chapter;
    }
    for (uint32_t chapter = 0; chapter < record.track_count; chapter++) {
        if (chapter_matches(store, album, chapter, bookmark.chapter_id)) {
            return chapter;
        }
    }
    return 0;
}

static void append_count(StringBuilder *builder, uint32_t count, StringId one, StringId many)
{
    char number[TIME_CAPACITY];
    StringBuilder digits = string_builder_make(number, sizeof number);
    string_builder_append_unsigned(&digits, count);
    const char *arguments[] = {number};
    i18n_format(builder, count == 1 ? one : many, arguments, 1);
}

static void append_progress(StringBuilder *builder, uint32_t chapter, uint32_t total)
{
    char chapter_text[TIME_CAPACITY];
    char total_text[TIME_CAPACITY];
    StringBuilder chapter_digits = string_builder_make(chapter_text, sizeof chapter_text);
    StringBuilder total_digits = string_builder_make(total_text, sizeof total_text);
    string_builder_append_unsigned(&chapter_digits, chapter + 1u);
    string_builder_append_unsigned(&total_digits, total);
    const char *arguments[] = {chapter_text, total_text};
    i18n_format(builder, STR_MENU_CHAPTER_PROGRESS, arguments, 2);
}

static void describe_book(StringBuilder *builder, uint32_t count, const Bookmark *bookmark)
{
    if (bookmark == NULL) {
        append_count(builder, count, STR_MENU_CHAPTER_ONE, STR_MENU_CHAPTER_MANY);
    } else if (bookmark_finished(*bookmark)) {
        string_builder_append(builder, i18n_text(STR_MENU_FINISHED));
    } else {
        append_progress(builder, bookmark->chapter, count);
    }
}

static uint16_t embedded_chapters(const SpokenStore *store, const LibraryAlbum *album)
{
    LibraryTrack record;
    return album->track_count == 1 &&
                   library_read_track(store->library, album->first_track, &record)
               ? record.chapters
               : 0;
}

static bool describe_album(const SpokenStore *store, SpokenRow row, StringBuilder *builder)
{
    LibraryAlbum album;
    Bookmark bookmark;
    if (store->library == NULL || !library_read_album(store->library, row.item.index, &album) ||
        album.track_count == 0) {
        return false;
    }
    if (row.shelf == SPOKEN_PODCAST) {
        append_count(builder, album.track_count, STR_MENU_EPISODE_ONE, STR_MENU_EPISODE_MANY);
        return true;
    }
    uint16_t embedded = embedded_chapters(store, &album);
    bool started =
        row.shelf == SPOKEN_AUDIOBOOK && spoken_store_book(store, row.item.index, &bookmark);
    describe_book(builder, embedded > 0 ? embedded : album.track_count, started ? &bookmark : NULL);
    return true;
}

static bool describe_track(const SpokenStore *store, SpokenRow row, StringBuilder *builder)
{
    Bookmark bookmark;
    LibraryTrack record;
    if (store->library == NULL || !library_read_track(store->library, row.item.index, &record)) {
        return false;
    }
    bool started = spoken_store_track(store, row.item.index, &bookmark);
    if (!started) {
        return false;
    }
    if (bookmark_finished(bookmark)) {
        string_builder_append(builder, i18n_text(STR_DIAG_TONE_PLAYED));
        return true;
    }
    if (bookmark.position_ms == 0 || bookmark.position_ms >= record.duration_ms) {
        return false;
    }
    char left[TIME_CAPACITY];
    format_duration(record.duration_ms - bookmark.position_ms, left, sizeof left);
    const char *arguments[] = {left};
    i18n_format(builder, STR_MENU_TIME_LEFT, arguments, 1);
    return true;
}

bool spoken_store_describe(const SpokenStore *store, SpokenRow row)
{
    char detail[TIME_CAPACITY * 2];
    StringBuilder builder = string_builder_make(detail, sizeof detail);
    bool described = row.item.kind == BROWSE_ITEM_ALBUM   ? describe_album(store, row, &builder)
                     : row.item.kind == BROWSE_ITEM_TRACK ? describe_track(store, row, &builder)
                                                          : false;
    if (!described) {
        return false;
    }
    StringBuilder out = string_builder_make(row.detail, row.capacity);
    string_builder_append(&out, detail);
    return true;
}
