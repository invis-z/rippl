#include <stddef.h>

#include "builder_internal.h"

enum {
    STREAM_BUFFER = 4096,
    COLUMN_BUFFER = 1024,
    ALBUM_TUPLE = 30,
    ALBUM_PRE = 26,
    ORDER_TUPLE = 18 + ALBUM_PRE,
    PLACE_SIZE = 16,
    ALBUM_FINAL = 28,
    GROUP_TUPLE = 16,
    GROUP_ENTRY = 8,
    TITLE_TUPLE = 14
};

static int compare_u16(const uint8_t *left, const uint8_t *right, uint32_t offset)
{
    uint32_t a = (uint16_t)bytes_get16(left + offset);
    uint32_t b = (uint16_t)bytes_get16(right + offset);
    return a < b ? -1 : a > b ? 1 : 0;
}

static int compare_u32(const uint8_t *left, const uint8_t *right, uint32_t offset)
{
    uint32_t a = bytes_get32(left + offset);
    uint32_t b = bytes_get32(right + offset);
    return a < b ? -1 : a > b ? 1 : 0;
}

static int compare_u8(const uint8_t *left, const uint8_t *right, uint32_t offset)
{
    return (int)left[offset] - (int)right[offset];
}

typedef struct Column {
    In in;
} Column;

static bool open_column(BuilderState *state, Column *column, Region region, uint32_t count)
{
    uint8_t *buffer = arena_take(&state->arena, COLUMN_BUFFER);
    if (buffer == NULL) {
        return false;
    }
    in_open(&column->in, &state->store, region.offset, region.offset + count * 4, buffer,
            COLUMN_BUFFER);
    return true;
}

static bool next_value(Column *column, uint32_t *value)
{
    uint8_t bytes[4];
    if (!in_get(&column->in, bytes, sizeof bytes)) {
        return false;
    }
    *value = bytes_get32(bytes);
    return true;
}

static int by_album_key(const uint8_t *left, const uint8_t *right, const void *context)
{
    (void)context;
    int artist = compare_u32(left, right, 2);
    return artist != 0 ? artist : compare_u32(left, right, 6);
}

static int by_album_genre(const uint8_t *left, const uint8_t *right, const void *context)
{
    int album = by_album_key(left, right, context);
    return album != 0 ? album : compare_u32(left, right, 14);
}

static int by_album_track(const uint8_t *left, const uint8_t *right, const void *context)
{
    int album = by_album_key(left, right, context);
    if (album != 0) {
        return album;
    }
    int disc = compare_u8(left, right, 24);
    if (disc != 0) {
        return disc;
    }
    int number = compare_u8(left, right, 25);
    return number != 0 ? number : compare_u32(left, right, 20);
}

static bool emit_album_tuples(BuilderState *state, Prepared *prepared, Region *input)
{
    uint32_t mark = state->arena.used;
    Column album_artist;
    Column album;
    Column genre;
    Column genre_key;
    Column title;
    uint8_t *row_buffer = arena_take(&state->arena, STREAM_BUFFER);
    uint8_t *tail_buffer = arena_take(&state->arena, STREAM_BUFFER);
    uint32_t count = state->track_count;
    Tail tail;
    if (row_buffer == NULL || tail_buffer == NULL ||
        !open_column(state, &album_artist, prepared->columns[BUILDER_ALBUM_ARTIST], count) ||
        !open_column(state, &album, prepared->columns[BUILDER_ALBUM], count) ||
        !open_column(state, &genre, prepared->genre_spelling, count) ||
        !open_column(state, &genre_key, prepared->columns[BUILDER_GENRE], count) ||
        !open_column(state, &title, prepared->columns[BUILDER_TITLE], count) ||
        !builder_open_tail(state, &tail, tail_buffer)) {
        return false;
    }
    In rows;
    in_open(&rows, &state->store, state->rows.offset, state->rows.offset + count * BUILDER_ROW_SIZE,
            row_buffer, STREAM_BUFFER);
    for (uint32_t track = 0; track < count; track++) {
        uint8_t bytes[BUILDER_ROW_SIZE];
        TrackRow row;
        uint32_t values[5];
        if (!in_get(&rows, bytes, sizeof bytes) || !next_value(&album_artist, &values[0]) ||
            !next_value(&album, &values[1]) || !next_value(&genre, &values[2]) ||
            !next_value(&title, &values[3]) || !next_value(&genre_key, &values[4])) {
            return false;
        }
        builder_row_decode(bytes, &row);
        uint8_t tuple[ALBUM_TUPLE];
        bytes_put16(tuple, ALBUM_TUPLE);
        bytes_put32(tuple + 2, values[0]);
        bytes_put32(tuple + 6, values[1]);
        bytes_put32(tuple + 10, track);
        bytes_put32(tuple + 14, values[2]);
        bytes_put16(tuple + 18, row.year);
        bytes_put32(tuple + 20, values[3]);
        tuple[24] = row.disc;
        tuple[25] = row.number;
        bytes_put32(tuple + 26, values[4]);
        if (!out_put(&tail.out, tuple, sizeof tuple)) {
            return false;
        }
    }
    bool closed = builder_close_tail(state, &tail, input);
    state->arena.used = mark;
    return closed;
}

static bool album_genres(BuilderState *state, Region sorted, Region genres, uint32_t *albums)
{
    uint32_t mark = state->arena.used;
    Stream stream;
    uint8_t *previous = arena_take(&state->arena, ALBUM_TUPLE);
    uint8_t *buffer = arena_take(&state->arena, STREAM_BUFFER);
    if (previous == NULL || buffer == NULL || !builder_open_stream(state, &stream, sorted) ||
        !builder_pull(&stream)) {
        return false;
    }
    Out out;
    out_open(&out, &state->store, genres, buffer, STREAM_BUFFER);
    uint32_t album = 0;
    while (stream.live) {
        for (uint32_t index = 0; index < ALBUM_TUPLE; index++) {
            previous[index] = stream.record[index];
        }
        uint32_t best_genre = bytes_get32(previous + 26);
        uint32_t best_count = 0;
        uint32_t best_first = BUILDER_UNSET;
        while (stream.live && by_album_key(previous, stream.record, NULL) == 0) {
            uint32_t genre = bytes_get32(stream.record + 14);
            uint32_t genre_key = bytes_get32(stream.record + 26);
            uint32_t first = bytes_get32(stream.record + 10);
            uint32_t occurrences = 0;
            while (stream.live && by_album_key(previous, stream.record, NULL) == 0 &&
                   bytes_get32(stream.record + 14) == genre) {
                occurrences++;
                if (!builder_pull(&stream)) {
                    return false;
                }
            }
            if (occurrences > best_count || (occurrences == best_count && first < best_first)) {
                best_count = occurrences;
                best_first = first;
                best_genre = genre_key;
            }
        }
        uint8_t value[4];
        bytes_put32(value, best_genre);
        if (!out_put(&out, value, sizeof value)) {
            return false;
        }
        album++;
    }
    *albums = album;
    bool closed = out_close(&out);
    state->arena.used = mark;
    return closed && !state->store.io_failed;
}

static bool write_album_rows(BuilderState *state, Region sorted, Region genres, uint32_t count,
                             Region albums)
{
    uint32_t mark = state->arena.used;
    Stream stream;
    uint8_t *buffer = arena_take(&state->arena, STREAM_BUFFER);
    uint8_t *genre_buffer = arena_take(&state->arena, STREAM_BUFFER);
    uint8_t *previous = arena_take(&state->arena, ALBUM_TUPLE);
    if (buffer == NULL || genre_buffer == NULL || previous == NULL ||
        !builder_open_stream(state, &stream, sorted) || !builder_pull(&stream)) {
        return false;
    }
    Out out;
    out_open(&out, &state->store, albums, buffer, STREAM_BUFFER);
    In genre_of_album;
    in_open(&genre_of_album, &state->store, genres.offset, genres.offset + count * 4, genre_buffer,
            STREAM_BUFFER);
    uint32_t member_start = 0;
    while (stream.live) {
        for (uint32_t index = 0; index < ALBUM_TUPLE; index++) {
            previous[index] = stream.record[index];
        }
        uint32_t members = 0;
        uint32_t year = 0;
        while (stream.live && by_album_key(previous, stream.record, NULL) == 0) {
            uint32_t candidate = (uint16_t)bytes_get16(stream.record + 18);
            if (candidate != 0 && (year == 0 || candidate < year)) {
                year = candidate;
            }
            members++;
            if (!builder_pull(&stream)) {
                return false;
            }
        }
        uint8_t genre[4];
        if (!in_get(&genre_of_album, genre, sizeof genre)) {
            return false;
        }
        uint8_t row[ALBUM_PRE];
        bytes_put32(row, bytes_get32(previous + 10));
        bytes_put32(row + 4, bytes_get32(previous + 2));
        bytes_put32(row + 8, bytes_get32(previous + 6));
        bytes_put16(row + 12, year);
        bytes_put32(row + 14, members);
        bytes_put32(row + 18, bytes_get32(genre));
        bytes_put32(row + 22, member_start);
        member_start += members;
        if (!out_put(&out, row, sizeof row)) {
            return false;
        }
    }
    bool closed = out_close(&out);
    state->arena.used = mark;
    return closed;
}

static bool write_members(BuilderState *state, Region sorted, Region members)
{
    uint32_t mark = state->arena.used;
    Stream stream;
    uint8_t *buffer = arena_take(&state->arena, STREAM_BUFFER);
    if (buffer == NULL || !builder_open_stream(state, &stream, sorted) || !builder_pull(&stream)) {
        return false;
    }
    Out out;
    out_open(&out, &state->store, members, buffer, STREAM_BUFFER);
    while (stream.live) {
        if (!out_put(&out, stream.record + 10, 4) || !builder_pull(&stream)) {
            return false;
        }
    }
    bool closed = out_close(&out);
    state->arena.used = mark;
    return closed;
}

typedef struct AlbumPhase {
    Region pre;
    Region members;
    uint32_t count;
} AlbumPhase;

static bool group_albums(BuilderState *state, Prepared *prepared, AlbumPhase *albums)
{
    uint32_t count = state->track_count;
    albums->pre = store_take(&state->store, count * ALBUM_PRE + ALBUM_PRE);
    albums->members = store_take(&state->store, count * 4 + 4);
    if (state->store.failed) {
        return false;
    }
    uint32_t arena_mark = state->arena.used;
    uint32_t store_mark = state->store.end;
    Region genres = store_take(&state->store, count * 4 + 4);
    Region input;
    Region sorted;
    if (state->store.failed || !emit_album_tuples(state, prepared, &input) ||
        !builder_sort(state, input, by_album_genre, &sorted) ||
        !album_genres(state, sorted, genres, &albums->count)) {
        return false;
    }
    state->store.end = (input.offset + input.size + 3) & ~3u;
    if (!builder_sort(state, input, by_album_key, &sorted) ||
        !write_album_rows(state, sorted, genres, albums->count, albums->pre)) {
        return false;
    }
    state->store.end = (input.offset + input.size + 3) & ~3u;
    if (!builder_sort(state, input, by_album_track, &sorted) ||
        !write_members(state, sorted, albums->members)) {
        return false;
    }
    state->arena.used = arena_mark;
    state->store.end = store_mark;
    return true;
}

static int by_album_order(const uint8_t *left, const uint8_t *right, const void *context)
{
    (void)context;
    int title = compare_u32(left, right, 2);
    if (title != 0) {
        return title;
    }
    int artist = compare_u32(left, right, 6);
    return artist != 0 ? artist : compare_u32(left, right, 10);
}

static bool order_albums(BuilderState *state, const AlbumPhase *albums, Region *sorted)
{
    uint32_t arena_mark = state->arena.used;
    uint8_t *buffer = arena_take(&state->arena, STREAM_BUFFER);
    uint8_t *pre_buffer = arena_take(&state->arena, STREAM_BUFFER);
    Tail tail;
    if (buffer == NULL || pre_buffer == NULL || !builder_open_tail(state, &tail, buffer)) {
        return false;
    }
    In pre;
    in_open(&pre, &state->store, albums->pre.offset, albums->pre.offset + albums->count * ALBUM_PRE,
            pre_buffer, STREAM_BUFFER);
    for (uint32_t album = 0; album < albums->count; album++) {
        uint8_t tuple[ORDER_TUPLE];
        if (!in_get(&pre, tuple + 18, ALBUM_PRE)) {
            return false;
        }
        bytes_put16(tuple, ORDER_TUPLE);
        bytes_put32(tuple + 2, bytes_get32(tuple + 18 + 8));
        bytes_put32(tuple + 6, bytes_get32(tuple + 18 + 4));
        bytes_put32(tuple + 10, bytes_get32(tuple + 18));
        bytes_put32(tuple + 14, album);
        if (!out_put(&tail.out, tuple, sizeof tuple)) {
            return false;
        }
    }
    Region input;
    if (!builder_close_tail(state, &tail, &input)) {
        return false;
    }
    state->arena.used = arena_mark;
    return builder_sort(state, input, by_album_order, sorted);
}

typedef struct Placing {
    Out albums;
    Out final_tracks;
    Out track_album;
    Out places;
    Region place_pairs;
} Placing;

static bool open_placing(BuilderState *state, Prepared *prepared, Placing *placing)
{
    uint32_t count = state->track_count;
    placing->place_pairs =
        store_take(&state->store, count * (BUILDER_ENTRY_HEADER + PLACE_SIZE) + 4);
    uint8_t *buffers[4];
    for (int index = 0; index < 4; index++) {
        buffers[index] = arena_take(&state->arena, STREAM_BUFFER);
    }
    if (state->store.failed || state->arena.failed) {
        return false;
    }
    out_open(&placing->albums, &state->store, prepared->albums, buffers[0], STREAM_BUFFER);
    out_open(&placing->final_tracks, &state->store, prepared->final_tracks, buffers[1],
             STREAM_BUFFER);
    out_open(&placing->track_album, &state->store, prepared->track_album, buffers[2],
             STREAM_BUFFER);
    out_open(&placing->places, &state->store, placing->place_pairs, buffers[3], STREAM_BUFFER);
    return true;
}

static bool place_member(Placing *placing, uint32_t track, uint32_t position, uint32_t album,
                         const uint8_t *pre)
{
    uint8_t value[4];
    uint8_t place[PLACE_SIZE];
    bytes_put32(place, position);
    bytes_put32(place + 4, album);
    bytes_put32(place + 8, (uint16_t)bytes_get16(pre + 12));
    bytes_put32(place + 12, bytes_get32(pre + 8));
    bytes_put32(value, track);
    if (!out_put(&placing->final_tracks, value, sizeof value)) {
        return false;
    }
    bytes_put32(value, album);
    return out_put(&placing->track_album, value, sizeof value) &&
           builder_put_entry(&placing->places, track, place, sizeof place);
}

static bool place_album(BuilderState *state, Prepared *prepared, const AlbumPhase *albums,
                        Placing *placing, uint32_t final, const uint8_t *pre, uint32_t *position,
                        uint8_t *members)
{
    uint32_t first_seen = bytes_get32(pre);
    uint32_t member_count = bytes_get32(pre + 14);
    uint32_t member_start = bytes_get32(pre + 22);
    uint32_t first_track = *position;
    for (uint32_t done = 0; done < member_count;) {
        uint32_t step =
            member_count - done < STREAM_BUFFER / 4 ? member_count - done : STREAM_BUFFER / 4;
        if (!store_read(&state->store, albums->members.offset + (member_start + done) * 4, members,
                        step * 4)) {
            return false;
        }
        for (uint32_t index = 0; index < step; index++) {
            if (!place_member(placing, bytes_get32(members + 4 * index), (*position)++, final,
                              pre)) {
                return false;
            }
        }
        done += step;
    }
    TrackRow row;
    if (!builder_read_row(&prepared->rows, state, first_seen, &row)) {
        return false;
    }
    if (row.type < MEDIA_TYPE_COUNT) {
        prepared->type_albums[row.type]++;
        prepared->type_tracks[row.type] += member_count;
    }
    uint8_t record[ALBUM_FINAL];
    bytes_put32(record, row.text[BUILDER_ALBUM]);
    bytes_put16(record + 4, row.length[BUILDER_ALBUM]);
    bytes_put32(record + 6, bytes_get32(pre + 4));
    bytes_put32(record + 10, bytes_get32(pre + 18));
    bytes_put16(record + 14, (uint16_t)bytes_get16(pre + 12));
    bytes_put32(record + 16, first_track);
    bytes_put32(record + 20, member_count);
    record[24] = row.type;
    record[25] = 0;
    record[26] = 0;
    record[27] = 0;
    return out_put(&placing->albums, record, sizeof record);
}

static bool place_tracks(BuilderState *state, Prepared *prepared, const AlbumPhase *albums,
                         Region order)
{
    uint32_t mark = state->arena.used;
    Placing placing;
    Stream stream;
    uint8_t *members = arena_take(&state->arena, STREAM_BUFFER);
    if (members == NULL || !open_placing(state, prepared, &placing) ||
        !builder_open_stream(state, &stream, order) || !builder_pull(&stream)) {
        return false;
    }
    uint32_t position = 0;
    for (int type = 0; type < MEDIA_TYPE_COUNT; type++) {
        prepared->type_albums[type] = 0;
        prepared->type_tracks[type] = 0;
    }
    for (uint32_t final = 0; stream.live; final++) {
        if (!place_album(state, prepared, albums, &placing, final, stream.record + 18, &position,
                         members) ||
            !builder_pull(&stream)) {
            return false;
        }
    }
    bool done = out_close(&placing.albums) && out_close(&placing.final_tracks) &&
                out_close(&placing.track_album) && out_close(&placing.places);
    placing.place_pairs.size = state->track_count * (BUILDER_ENTRY_HEADER + PLACE_SIZE);
    state->arena.used = mark;
    done = done && builder_scatter_values(state, placing.place_pairs, prepared->track_place,
                                          state->track_count, PLACE_SIZE);
    return done;
}

static bool build_albums(BuilderState *state, Prepared *prepared)
{
    uint32_t count = state->track_count;
    prepared->final_tracks = store_take(&state->store, count * 4 + 4);
    prepared->track_album = store_take(&state->store, count * 4 + 4);
    prepared->track_place = store_take(&state->store, count * PLACE_SIZE + PLACE_SIZE);
    prepared->albums = store_take(&state->store, count * ALBUM_FINAL + ALBUM_FINAL);
    if (state->store.failed) {
        return false;
    }
    uint32_t arena_mark = state->arena.used;
    uint32_t store_mark = state->store.end;
    AlbumPhase albums = {.count = 0};
    Region order;
    if (!group_albums(state, prepared, &albums) || !order_albums(state, &albums, &order) ||
        !place_tracks(state, prepared, &albums, order)) {
        return false;
    }
    prepared->album_count = albums.count;
    state->arena.used = arena_mark;
    state->store.end = store_mark;
    return true;
}

typedef struct TrackPlaces {
    In in;
    uint32_t position;
    uint32_t album;
    uint32_t year;
    uint32_t title;
} TrackPlaces;

static bool open_places(BuilderState *state, Prepared *prepared, TrackPlaces *places)
{
    uint8_t *buffer = arena_take(&state->arena, STREAM_BUFFER);
    if (buffer == NULL) {
        return false;
    }
    in_open(&places->in, &state->store, prepared->track_place.offset,
            prepared->track_place.offset + state->track_count * PLACE_SIZE, buffer, STREAM_BUFFER);
    return true;
}

static bool next_place(TrackPlaces *places)
{
    uint8_t place[PLACE_SIZE];
    if (!in_get(&places->in, place, sizeof place)) {
        return false;
    }
    places->position = bytes_get32(place);
    places->album = bytes_get32(place + 4);
    places->year = bytes_get32(place + 8);
    places->title = bytes_get32(place + 12);
    return true;
}

static int by_group_chronology(const uint8_t *left, const uint8_t *right, const void *context)
{
    (void)context;
    int group = compare_u32(left, right, 2);
    if (group != 0) {
        return group;
    }
    int year = compare_u16(left, right, 6);
    if (year != 0) {
        return year;
    }
    int title = compare_u32(left, right, 8);
    return title != 0 ? title : compare_u32(left, right, 12);
}

static int by_group_title(const uint8_t *left, const uint8_t *right, const void *context)
{
    (void)context;
    int group = compare_u32(left, right, 2);
    if (group != 0) {
        return group;
    }
    int title = compare_u32(left, right, 8);
    return title != 0 ? title : compare_u32(left, right, 12);
}

static bool emit_group_tuples(BuilderState *state, Prepared *prepared, int field, Region *input)
{
    uint8_t *buffer = arena_take(&state->arena, STREAM_BUFFER);
    Column groups;
    TrackPlaces places;
    Tail tail;
    if (buffer == NULL ||
        !open_column(state, &groups, prepared->columns[field], state->track_count) ||
        !open_places(state, prepared, &places) || !builder_open_tail(state, &tail, buffer)) {
        return false;
    }
    for (uint32_t track = 0; track < state->track_count; track++) {
        uint32_t group = 0;
        if (!next_value(&groups, &group) || !next_place(&places)) {
            return false;
        }
        uint8_t tuple[GROUP_TUPLE];
        bytes_put16(tuple, GROUP_TUPLE);
        bytes_put32(tuple + 2, group);
        bytes_put16(tuple + 6, places.year);
        bytes_put32(tuple + 8, places.title);
        bytes_put32(tuple + 12, places.album);
        if (!out_put(&tail.out, tuple, sizeof tuple)) {
            return false;
        }
    }
    return builder_close_tail(state, &tail, input);
}

static bool write_group_links(BuilderState *state, Region sorted, GroupTable *table)
{
    Stream stream;
    uint8_t *link_buffer = arena_take(&state->arena, STREAM_BUFFER);
    uint8_t *group_buffer = arena_take(&state->arena, STREAM_BUFFER);
    if (link_buffer == NULL || group_buffer == NULL ||
        !builder_open_stream(state, &stream, sorted) || !builder_pull(&stream)) {
        return false;
    }
    Out links;
    Out groups;
    out_open(&links, &state->store, table->links, link_buffer, STREAM_BUFFER);
    out_open(&groups, &state->store, table->groups, group_buffer, STREAM_BUFFER);
    uint32_t total = 0;
    for (uint32_t group = 0; group < table->count; group++) {
        uint32_t first = total;
        uint32_t last_album = BUILDER_UNSET;
        while (stream.live && bytes_get32(stream.record + 2) == group) {
            uint32_t album = bytes_get32(stream.record + 12);
            if (album != last_album) {
                uint8_t value[4];
                bytes_put32(value, album);
                if (!out_put(&links, value, sizeof value)) {
                    return false;
                }
                total++;
                last_album = album;
            }
            if (!builder_pull(&stream)) {
                return false;
            }
        }
        uint8_t entry[GROUP_ENTRY];
        bytes_put32(entry, first);
        bytes_put32(entry + 4, total - first);
        if (!out_put(&groups, entry, sizeof entry)) {
            return false;
        }
    }
    table->link_count = total;
    return out_close(&links) && out_close(&groups);
}

static bool build_group(BuilderState *state, Prepared *prepared, int field, GroupTable *table,
                        SortCompare order)
{
    table->groups = store_take(&state->store, table->count * GROUP_ENTRY + GROUP_ENTRY);
    table->links = store_take(&state->store, state->track_count * 4 + 4);
    if (state->store.failed) {
        return false;
    }
    uint32_t arena_mark = state->arena.used;
    uint32_t store_mark = state->store.end;
    Region input;
    Region sorted;
    if (!emit_group_tuples(state, prepared, field, &input)) {
        return false;
    }
    state->arena.used = arena_mark;
    if (!builder_sort(state, input, order, &sorted) || !write_group_links(state, sorted, table)) {
        return false;
    }
    state->arena.used = arena_mark;
    state->store.end = store_mark;
    return true;
}

static int by_title_then_artist(const uint8_t *left, const uint8_t *right, const void *context)
{
    (void)context;
    int title = compare_u32(left, right, 2);
    return title != 0 ? title : compare_u32(left, right, 6);
}

static bool emit_title_tuples(BuilderState *state, Prepared *prepared, Region *input)
{
    uint32_t count = state->track_count;
    Column titles;
    Column artists;
    TrackPlaces places;
    uint8_t *buffer = arena_take(&state->arena, STREAM_BUFFER);
    Tail tail;
    if (buffer == NULL || !open_column(state, &titles, prepared->columns[BUILDER_TITLE], count) ||
        !open_column(state, &artists, prepared->columns[BUILDER_ARTIST], count) ||
        !open_places(state, prepared, &places) || !builder_open_tail(state, &tail, buffer)) {
        return false;
    }
    for (uint32_t track = 0; track < count; track++) {
        uint32_t title = 0;
        uint32_t artist = 0;
        if (!next_value(&titles, &title) || !next_value(&artists, &artist) ||
            !next_place(&places)) {
            return false;
        }
        uint8_t tuple[TITLE_TUPLE];
        bytes_put16(tuple, TITLE_TUPLE);
        bytes_put32(tuple + 2, title);
        bytes_put32(tuple + 6, artist);
        bytes_put32(tuple + 10, places.position);
        if (!out_put(&tail.out, tuple, sizeof tuple)) {
            return false;
        }
    }
    return builder_close_tail(state, &tail, input);
}

static int by_title_order(const uint8_t *left, const uint8_t *right, const void *context)
{
    int order = by_title_then_artist(left, right, context);
    return order != 0 ? order : compare_u32(left, right, 10);
}

static bool build_title_order(BuilderState *state, Prepared *prepared)
{
    uint32_t count = state->track_count;
    prepared->title_order = store_take(&state->store, count * 4 + 4);
    if (state->store.failed) {
        return false;
    }
    uint32_t arena_mark = state->arena.used;
    uint32_t store_mark = state->store.end;
    Region input;
    Region sorted;
    if (!emit_title_tuples(state, prepared, &input)) {
        return false;
    }
    state->arena.used = arena_mark;
    if (!builder_sort(state, input, by_title_order, &sorted)) {
        return false;
    }
    Stream stream;
    uint8_t *out_buffer = arena_take(&state->arena, STREAM_BUFFER);
    if (out_buffer == NULL || !builder_open_stream(state, &stream, sorted) ||
        !builder_pull(&stream)) {
        return false;
    }
    Out out;
    out_open(&out, &state->store, prepared->title_order, out_buffer, STREAM_BUFFER);
    while (stream.live) {
        if (!out_put(&out, stream.record + 10, 4) || !builder_pull(&stream)) {
            return false;
        }
    }
    bool closed = out_close(&out);
    state->arena.used = arena_mark;
    state->store.end = store_mark;
    return closed;
}

bool builder_model(BuilderState *state, Prepared *prepared)
{
    return build_albums(state, prepared) &&
           build_group(state, prepared, BUILDER_ARTIST, &prepared->artists, by_group_chronology) &&
           build_group(state, prepared, BUILDER_ALBUM_ARTIST, &prepared->album_artists,
                       by_group_chronology) &&
           build_group(state, prepared, BUILDER_GENRE, &prepared->genres, by_group_title) &&
           build_title_order(state, prepared);
}
