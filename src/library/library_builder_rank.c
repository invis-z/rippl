#include <stddef.h>

#include "builder_internal.h"
#include "library/sort_key.h"

enum {
    STREAM_BUFFER = 4096,
    RECORD_HEADER = 14,
    DISPLAY_SIZE = 8
};

static int compare_bytes(const uint8_t *left, uint32_t left_length, const uint8_t *right,
                         uint32_t right_length)
{
    uint32_t shorter = left_length < right_length ? left_length : right_length;
    for (uint32_t index = 0; index < shorter; index++) {
        if (left[index] != right[index]) {
            return (int)left[index] - (int)right[index];
        }
    }
    return left_length < right_length ? -1 : left_length > right_length ? 1 : 0;
}

static uint32_t key_length_of(const uint8_t *record)
{
    return (uint16_t)bytes_get16(record + 12);
}

static int compare_keys_only(const uint8_t *left, const uint8_t *right)
{
    return compare_bytes(left + RECORD_HEADER, key_length_of(left), right + RECORD_HEADER,
                         key_length_of(right));
}

static int compare_raw_only(const uint8_t *left, const uint8_t *right)
{
    uint32_t left_key = key_length_of(left);
    uint32_t right_key = key_length_of(right);
    return compare_bytes(left + RECORD_HEADER + left_key,
                         (uint16_t)bytes_get16(left) - (uint32_t)RECORD_HEADER - left_key,
                         right + RECORD_HEADER + right_key,
                         (uint16_t)bytes_get16(right) - (uint32_t)RECORD_HEADER - right_key);
}

static int compare_field_keys(const uint8_t *left, const uint8_t *right, const void *context)
{
    (void)context;
    int key = compare_keys_only(left, right);
    return key != 0 ? key : compare_raw_only(left, right);
}

static bool emit_run(Prepared *prepared, Tail *tail, uint32_t run, const TrackRow *row, int field,
                     char *text, char *key)
{
    uint32_t length = row->length[field];
    if (length > 0 && !builder_read_text(&prepared->heap, row->text[field], length, text)) {
        return false;
    }
    text[length] = '\0';
    key[0] = (char)row->type;
    uint32_t key_length = 1u + (uint32_t)sort_key_make(text, key + 1, SORT_KEY_CAPACITY - 1);
    uint8_t header[RECORD_HEADER];
    bytes_put16(header, RECORD_HEADER + key_length + length);
    bytes_put32(header + 2, run);
    bytes_put32(header + 6, row->text[field]);
    bytes_put16(header + 10, length);
    bytes_put16(header + 12, key_length);
    return out_put(&tail->out, header, sizeof header) && out_put(&tail->out, key, key_length) &&
           out_put(&tail->out, text, length);
}

typedef struct RunReader {
    In in;
    uint32_t text;
    uint32_t length;
    uint32_t run;
    uint8_t type;
    bool started;
} RunReader;

static bool next_row(RunReader *reader, int field, TrackRow *row, bool *new_run)
{
    uint8_t bytes[BUILDER_ROW_SIZE];
    if (!in_get(&reader->in, bytes, sizeof bytes)) {
        return false;
    }
    builder_row_decode(bytes, row);
    *new_run = !reader->started || row->text[field] != reader->text ||
               row->length[field] != reader->length || row->type != reader->type;
    if (*new_run) {
        reader->run += reader->started ? 1u : 0u;
        reader->started = true;
        reader->text = row->text[field];
        reader->length = row->length[field];
        reader->type = row->type;
    }
    return true;
}

static void open_rows(BuilderState *state, RunReader *reader, uint8_t *buffer)
{
    *reader = (RunReader){.run = 0, .started = false};
    in_open(&reader->in, &state->store, state->rows.offset,
            state->rows.offset + state->track_count * BUILDER_ROW_SIZE, buffer, STREAM_BUFFER);
}

static bool collect_runs(BuilderState *state, Prepared *prepared, int field, Region *input,
                         uint32_t *runs)
{
    Arena *arena = &state->arena;
    uint8_t *row_buffer = arena_take(arena, STREAM_BUFFER);
    uint8_t *tail_buffer = arena_take(arena, STREAM_BUFFER);
    char *text = arena_take(arena, BUILDER_TEXT_CAPACITY);
    char *key = arena_take(arena, SORT_KEY_CAPACITY);
    Tail tail;
    if (arena->failed || !builder_open_tail(state, &tail, tail_buffer)) {
        return false;
    }
    RunReader reader;
    open_rows(state, &reader, row_buffer);
    for (uint32_t track = 0; track < state->track_count; track++) {
        TrackRow row;
        bool new_run = false;
        if (!next_row(&reader, field, &row, &new_run) ||
            (new_run && !emit_run(prepared, &tail, reader.run, &row, field, text, key))) {
            return false;
        }
    }
    *runs = reader.started ? reader.run + 1 : 0;
    return builder_close_tail(state, &tail, input);
}

typedef struct RankTarget {
    Out rank_pairs;
    Out spelling_pairs;
    bool spellings;
    Region display;
    uint32_t ranks;
    uint32_t type_ranks[MEDIA_TYPE_COUNT];
} RankTarget;

static bool put_display(Out *out, Region display, uint32_t text, uint32_t length)
{
    uint8_t entry[DISPLAY_SIZE];
    bytes_put32(entry, text);
    bytes_put16(entry + 4, length);
    bytes_put16(entry + 6, 0);
    return display.size == 0 || out_put(out, entry, sizeof entry);
}

static bool assign_ranks(BuilderState *state, Region sorted, RankTarget *target)
{
    Arena *arena = &state->arena;
    uint8_t *buffer = arena_take(arena, STREAM_BUFFER);
    uint8_t *record = arena_take(arena, BUILDER_MAX_RECORD);
    uint8_t *previous = arena_take(arena, BUILDER_MAX_RECORD);
    uint8_t *display_buffer = arena_take(arena, STREAM_BUFFER);
    if (arena->failed) {
        return false;
    }
    In in;
    in_open(&in, &state->store, sorted.offset, sorted.offset + sorted.size, buffer, STREAM_BUFFER);
    Out out;
    out_open(&out, &state->store, target->display, display_buffer, STREAM_BUFFER);
    uint32_t ranks = 0;
    uint32_t spellings = 0;
    uint32_t best_run = 0;
    uint32_t best_text = 0;
    uint32_t best_length = 0;
    bool have_previous = false;
    while (!in_done(&in)) {
        if (!in_record(&in, record)) {
            return false;
        }
        uint32_t run = bytes_get32(record + 2);
        bool new_key = !have_previous || compare_keys_only(previous, record) != 0;
        bool new_spelling = new_key || compare_raw_only(previous, record) != 0;
        if (new_key) {
            if (have_previous && !put_display(&out, target->display, best_text, best_length)) {
                return false;
            }
            ranks++;
            uint8_t type = record[RECORD_HEADER];
            if (type < MEDIA_TYPE_COUNT) {
                target->type_ranks[type]++;
            }
            best_run = run;
            best_text = bytes_get32(record + 6);
            best_length = (uint16_t)bytes_get16(record + 10);
        } else if (run < best_run) {
            best_run = run;
            best_text = bytes_get32(record + 6);
            best_length = (uint16_t)bytes_get16(record + 10);
        }
        if (new_spelling) {
            spellings++;
            uint32_t length = (uint16_t)bytes_get16(record);
            for (uint32_t index = 0; index < length; index++) {
                previous[index] = record[index];
            }
            have_previous = true;
        }
        if (!builder_put_pair(&target->rank_pairs, run, ranks - 1) ||
            (target->spellings && !builder_put_pair(&target->spelling_pairs, run, spellings - 1))) {
            return false;
        }
    }
    if (have_previous && !put_display(&out, target->display, best_text, best_length)) {
        return false;
    }
    target->ranks = ranks;
    return out_close(&out) && out_close(&target->rank_pairs) &&
           (!target->spellings || out_close(&target->spelling_pairs));
}

static bool write_rank_column(BuilderState *state, int field, Region rank_of_run, uint32_t runs,
                              Region column)
{
    Arena *arena = &state->arena;
    uint32_t mark = arena->used;
    uint8_t *buffer = arena_take(arena, STREAM_BUFFER);
    uint8_t *run_buffer = arena_take(arena, STREAM_BUFFER);
    uint8_t *out_buffer = arena_take(arena, STREAM_BUFFER);
    if (arena->failed) {
        return false;
    }
    RunReader reader;
    open_rows(state, &reader, buffer);
    In run_ranks;
    in_open(&run_ranks, &state->store, rank_of_run.offset, rank_of_run.offset + runs * 4,
            run_buffer, STREAM_BUFFER);
    Out out;
    out_open(&out, &state->store, column, out_buffer, STREAM_BUFFER);
    uint8_t rank[4] = {0, 0, 0, 0};
    for (uint32_t track = 0; track < state->track_count; track++) {
        TrackRow row;
        bool new_run = false;
        if (!next_row(&reader, field, &row, &new_run) ||
            (new_run && !in_get(&run_ranks, rank, sizeof rank)) ||
            !out_put(&out, rank, sizeof rank)) {
            return false;
        }
    }
    bool written = out_close(&out);
    arena->used = mark;
    return written;
}

static bool open_pairs(BuilderState *state, Out *out, Region *pairs, uint32_t count)
{
    *pairs = store_take(&state->store, count * BUILDER_PAIR_SIZE);
    uint8_t *buffer = arena_take(&state->arena, STREAM_BUFFER);
    if (state->store.failed || buffer == NULL) {
        return false;
    }
    out_open(out, &state->store, *pairs, buffer, STREAM_BUFFER);
    return true;
}

static bool run_column(BuilderState *state, Region pairs, uint32_t runs, Region *column)
{
    *column = store_take(&state->store, runs * 4 + 4);
    pairs.size = runs * BUILDER_PAIR_SIZE;
    return !state->store.failed && builder_scatter(state, pairs, *column, runs);
}

static GroupTable *group_of_field(Prepared *prepared, int field)
{
    switch (field) {
    case BUILDER_ARTIST:
        return &prepared->artists;
    case BUILDER_ALBUM_ARTIST:
        return &prepared->album_artists;
    case BUILDER_GENRE:
        return &prepared->genres;
    default:
        return NULL;
    }
}

static bool rank_field(BuilderState *state, Prepared *prepared, int field)
{
    uint32_t count = state->track_count;
    GroupTable *group = group_of_field(prepared, field);
    prepared->columns[field] = store_take(&state->store, count * 4 + 4);
    RankTarget target = {.display = {.offset = 0, .size = 0}, .type_ranks = {0}};
    if (group != NULL) {
        target.display = store_take(&state->store, count * DISPLAY_SIZE + DISPLAY_SIZE);
        group->display = target.display;
    }
    if (field == BUILDER_GENRE) {
        prepared->genre_spelling = store_take(&state->store, count * 4 + 4);
    }
    if (state->store.failed) {
        return false;
    }
    uint32_t arena_mark = state->arena.used;
    uint32_t store_mark = state->store.end;
    Region input;
    uint32_t runs = 0;
    Region sorted;
    if (!collect_runs(state, prepared, field, &input, &runs)) {
        return false;
    }
    state->arena.used = arena_mark;
    SortJob job = {.store = &state->store,
                   .arena = &state->arena,
                   .input = input,
                   .compare = compare_field_keys,
                   .context = NULL};
    if (!sort_records(&job, &sorted)) {
        return false;
    }
    target.spellings = field == BUILDER_GENRE;
    Region rank_pairs;
    Region spelling_pairs = {.offset = 0, .size = 0};
    Region rank_of_run;
    Region spelling_of_run;
    if (!open_pairs(state, &target.rank_pairs, &rank_pairs, runs) ||
        (target.spellings && !open_pairs(state, &target.spelling_pairs, &spelling_pairs, runs)) ||
        !assign_ranks(state, sorted, &target)) {
        return false;
    }
    state->arena.used = arena_mark;
    if (!run_column(state, rank_pairs, runs, &rank_of_run) ||
        !write_rank_column(state, field, rank_of_run, runs, prepared->columns[field]) ||
        (target.spellings &&
         (!run_column(state, spelling_pairs, runs, &spelling_of_run) ||
          !write_rank_column(state, field, spelling_of_run, runs, prepared->genre_spelling)))) {
        return false;
    }
    prepared->rank_count[field] = target.ranks;
    for (int type = 0; type < MEDIA_TYPE_COUNT; type++) {
        prepared->type_ranks[field][type] = target.type_ranks[type];
    }
    if (group != NULL) {
        group->count = target.ranks;
    }
    state->arena.used = arena_mark;
    state->store.end = store_mark;
    return true;
}

bool builder_rank(BuilderState *state, Prepared *prepared)
{
    for (int field = 0; field < BUILDER_FIELDS - 1; field++) {
        if (!rank_field(state, prepared, field)) {
            return false;
        }
    }
    return true;
}
