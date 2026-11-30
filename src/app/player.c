#include "player.h"
#include "core/resident.h"

#include <stddef.h>

#include "app/rippl_log.h"
#include "core/format.h"
#include "core/hash.h"
#include "core/i18n.h"
#include "core/string_builder.h"
#include "hal/storage.h"
#include "library/music_fingerprint.h"
#include "playback/resume_state.h"
#include "playback/spoken.h"

const char PLAYER_RESUME_PATH[] = "/.rippl/resume.bin";
const char PLAYER_UP_NEXT_PATH[] = "/.rippl/queue.bin";

static uint32_t current_position(const Player *player)
{
    return player->loaded ? hal_audio_status().position_ms : player->paused_position_ms;
}

static void save_later(Player *player)
{
    player->save_pending = true;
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

static bool join_folder_file(const char *folder, const char *name, char *buffer, size_t capacity)
{
    StringBuilder builder = string_builder_make(buffer, capacity);
    if (folder[0] != '/') {
        string_builder_append_char(&builder, '/');
    }
    string_builder_append(&builder, folder);
    if (builder.length > 0 && buffer[builder.length - 1] != '/') {
        string_builder_append_char(&builder, '/');
    }
    string_builder_append(&builder, name);
    return !builder.overflowed;
}

typedef struct FolderNeighbor {
    char prev[PLAYER_NAME_CAPACITY];
    char next[PLAYER_NAME_CAPACITY];
    char first[PLAYER_NAME_CAPACITY];
    char last[PLAYER_NAME_CAPACITY];
    uint32_t position;
    uint32_t count;
} FolderNeighbor;

static bool name_fits(const char *name, size_t capacity)
{
    size_t index = 0;
    while (index < capacity && name[index] != '\0') {
        index++;
    }
    return index < capacity;
}

static void scan_folder(const char *folder, const char *current, FolderNeighbor *out)
{
    *out = (FolderNeighbor){.position = 1, .count = 0};
    HalDir dir;
    HalDirEntry entry;
    if (!hal_dir_open(&dir, folder)) {
        return;
    }
    while (hal_dir_next(&dir, &entry)) {
        if (entry.directory || entry.hidden || entry.name[0] == '.' ||
            !name_fits(entry.name, PLAYER_NAME_CAPACITY) ||
            !music_fingerprint_is_audio(entry.name)) {
            continue;
        }
        out->count++;
        if (out->first[0] == '\0' || compare_folded(entry.name, out->first) < 0) {
            copy_text(out->first, sizeof out->first, entry.name);
        }
        if (out->last[0] == '\0' || compare_folded(entry.name, out->last) > 0) {
            copy_text(out->last, sizeof out->last, entry.name);
        }
        int cmp = compare_folded(entry.name, current);
        if (cmp < 0) {
            out->position++;
            if (out->prev[0] == '\0' || compare_folded(entry.name, out->prev) > 0) {
                copy_text(out->prev, sizeof out->prev, entry.name);
            }
        } else if (cmp > 0) {
            if (out->next[0] == '\0' || compare_folded(entry.name, out->next) < 0) {
                copy_text(out->next, sizeof out->next, entry.name);
            }
        }
    }
    hal_dir_close(&dir);
}

static bool track_path(const Player *player, uint32_t track, char *buffer, size_t capacity)
{
    LibraryTrack record;
    buffer[0] = '/';
    if (player->library == NULL || !library_read_track(player->library, track, &record) ||
        !library_read_string(player->library, record.path, buffer + 1, capacity - 1)) {
        return false;
    }
    size_t length = 1;
    while (buffer[length] != '\0') {
        length++;
    }
    if (length + 1 == capacity) {
        rippl_log_add("path too long", buffer);
        return false;
    }
    return true;
}

static uint32_t new_token(Player *player)
{
    return ++player->token_counter;
}

static void become_idle(Player *player)
{
    player->state = PLAYER_IDLE;
    player->loaded = false;
    player->has_next = false;
    player->paused_position_ms = 0;
}

static void save_up_next(const Player *player)
{
    if (player->library == NULL) {
        return;
    }
    uint8_t bytes[UP_NEXT_FILE_SIZE];
    for (uint32_t index = 0; index < sizeof bytes; index++) {
        bytes[index] = 0;
    }
    up_next_encode(&player->up_next, player->library, bytes);
    if (!hal_file_write_at(PLAYER_UP_NEXT_PATH, 0, bytes, sizeof bytes)) {
        (void)hal_file_write(PLAYER_UP_NEXT_PATH, bytes, sizeof bytes);
    }
}

static bool current_track(const Player *player, uint32_t *track)
{
    if (player->from_up_next) {
        *track = player->track;
        return true;
    }
    return play_queue_current(&player->queue, track);
}

static bool upcoming_track(Player *player, PlayQueueCursor *cursor, uint32_t *track)
{
    if (player->repeat == REPEAT_ONE && player->from_up_next) {
        player->next_source = PLAYER_NEXT_SAME_SONG;
        *track = player->track;
        return true;
    }
    if (player->repeat != REPEAT_ONE && up_next_first(&player->up_next, track)) {
        player->next_source = PLAYER_NEXT_FROM_UP_NEXT;
        return true;
    }
    player->next_source = PLAYER_NEXT_FROM_QUEUE;
    return play_queue_upcoming(&player->queue, player->repeat, cursor) &&
           play_queue_track_at(&player->queue, *cursor, track);
}

static bool queue_folder_upcoming(Player *player)
{
    char path[PLAYER_PATH_CAPACITY];
    FolderNeighbor neighbor;
    scan_folder(player->folder_path, player->folder_file, &neighbor);
    player->folder_index = neighbor.position;
    player->folder_count = neighbor.count;
    const char *target = NULL;
    if (player->repeat == REPEAT_ONE) {
        target = player->folder_file;
    } else if (neighbor.next[0] != '\0') {
        target = neighbor.next;
    } else if (player->repeat == REPEAT_ALL && neighbor.first[0] != '\0') {
        target = neighbor.first;
    }
    bool found = target != NULL && join_folder_file(player->folder_path, target, path, sizeof path);
    if (!hal_audio_queue_next(found ? path : NULL, player->token_counter + 1)) {
        return false;
    }
    if (!found) {
        player->has_next = false;
        player->folder_next[0] = '\0';
        return true;
    }
    copy_text(player->folder_next, sizeof player->folder_next, target);
    player->next_source = PLAYER_NEXT_FROM_FOLDER;
    player->has_next = true;
    player->next_token = new_token(player);
    return true;
}

static bool queue_upcoming(Player *player)
{
    if (player->folder_mode) {
        return queue_folder_upcoming(player);
    }
    char path[PLAYER_PATH_CAPACITY];
    PlayQueueCursor upcoming = player->queue.cursor;
    PlayerNextSource kept_source = player->next_source;
    uint32_t track = 0;
    bool found =
        upcoming_track(player, &upcoming, &track) && track_path(player, track, path, sizeof path);
    if (!hal_audio_queue_next(found ? path : NULL, player->token_counter + 1)) {
        player->next_source = kept_source;
        return false;
    }
    player->has_next = found;
    if (found) {
        player->next_cursor = upcoming;
        player->next_token = new_token(player);
    }
    return true;
}

static bool read_book_file(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    return hal_file_read(*(const HalFile *)context, offset, buffer, length);
}

static bool open_book(const Player *player, uint32_t track, HalFile *file)
{
    char path[PLAYER_PATH_CAPACITY];
    return track_path(player, track, path, sizeof path) && hal_file_open(file, path);
}

static void load_chapters(Player *player, uint32_t track)
{
    LibraryTrack record;
    HalFile file;
    player->chapters.count = 0;
    if (!player->spoken || player->library == NULL ||
        !library_read_track(player->library, track, &record) || record.chapters == 0 ||
        !open_book(player, track, &file)) {
        return;
    }
    (void)mp4_chapters_read(&player->chapters, (ByteSource){read_book_file, &file}, file.size);
    if (player->chapters.count > MP4_CHAPTERS_KEPT) {
        player->chapters.count = 0;
    }
    hal_file_close(&file);
}

static void note_spoken(Player *player, uint32_t track)
{
    LibraryTrack record;
    player->spoken = player->library != NULL && track != LIBRARY_NONE &&
                     library_read_track(player->library, track, &record) &&
                     spoken_is_spoken_type(record.type);
    load_chapters(player, track);
}

static uint32_t resume_point(const Player *player, uint32_t track, uint32_t start_ms)
{
    if (start_ms != 0 || !player->spoken || player->resume.position_for == NULL) {
        return start_ms;
    }
    return player->resume.position_for(player->resume.context, track);
}

static void resolve_folder_track(Player *player, const char *full_path)
{
    const char *relative = full_path[0] == '/' ? full_path + 1 : full_path;
    uint32_t length = 0;
    while (relative[length] != '\0') {
        length++;
    }
    uint32_t found = 0;
    if (player->library != NULL &&
        library_find_track(player->library, library_path_id(HASH64_START, relative, length),
                           &found)) {
        player->folder_indexed = true;
        player->track = found;
        note_spoken(player, found);
        return;
    }
    player->folder_indexed = false;
    player->track = LIBRARY_NONE;
    player->spoken = false;
    player->chapters.count = 0;
}

static const char *refusal_reason(HalAudioProblem problem)
{
    switch (problem) {
    case HAL_AUDIO_PROBLEM_FORMAT:
        return "can't play this format";
    case HAL_AUDIO_PROBLEM_RATE:
        return "can't play this sample rate";
    case HAL_AUDIO_PROBLEM_DEPTH:
        return "can't play this sample depth at this rate";
    case HAL_AUDIO_PROBLEM_UNREADABLE:
    case HAL_AUDIO_PROBLEM_NONE:
        break;
    }
    return "can't open the track";
}

static bool start_folder_current(Player *player, uint32_t start_ms)
{
    char path[PLAYER_PATH_CAPACITY];
    if (!join_folder_file(player->folder_path, player->folder_file, path, sizeof path)) {
        become_idle(player);
        return false;
    }
    resolve_folder_track(player, path);
    if (player->folder_indexed) {
        start_ms = resume_point(player, player->track, start_ms);
    }
    player->has_track = true;
    player->current_token = new_token(player);
    player->loaded = hal_audio_play(path, start_ms, player->current_token);
    if (!player->loaded) {
        player->refusal = hal_audio_refusal();
        player->refusal_count++;
        rippl_log_add(refusal_reason(player->refusal.problem), path);
        become_idle(player);
        return false;
    }
    player->state = PLAYER_PLAYING;
    queue_folder_upcoming(player);
    return true;
}

static bool start_current(Player *player, uint32_t start_ms)
{
    if (player->folder_mode) {
        return start_folder_current(player, start_ms);
    }
    char path[PLAYER_PATH_CAPACITY];
    uint32_t track = 0;
    if (!current_track(player, &track) || !track_path(player, track, path, sizeof path)) {
        become_idle(player);
        return false;
    }
    note_spoken(player, track);
    start_ms = resume_point(player, track, start_ms);
    player->track = track;
    player->has_track = true;
    player->current_token = new_token(player);
    if (player->cueing) {
        player->loaded = false;
        player->has_next = false;
        player->paused_position_ms = start_ms;
        player->state = PLAYER_PAUSED;
        save_later(player);
        return true;
    }
    player->loaded = hal_audio_play(path, start_ms, player->current_token);
    if (!player->loaded) {
        player->refusal = hal_audio_refusal();
        player->refusal_count++;
        rippl_log_add(refusal_reason(player->refusal.problem), path);
        become_idle(player);
        return false;
    }
    player->state = PLAYER_PLAYING;
    queue_upcoming(player);
    return true;
}

static void restart_track(Player *player)
{
    if (player->loaded) {
        hal_audio_seek(0);
    } else {
        player->paused_position_ms = 0;
    }
    save_later(player);
}

static bool start_playable(Player *player, uint32_t start_ms, int direction, bool wrap)
{
    if (start_current(player, start_ms)) {
        return true;
    }
    for (uint32_t tries = 1; tries < player->queue.count; tries++) {
        PlayQueueCursor target;
        if (!play_queue_neighbor(&player->queue, direction, wrap, &target)) {
            break;
        }
        play_queue_move_to(&player->queue, target);
        if (start_current(player, 0)) {
            return true;
        }
    }
    become_idle(player);
    return false;
}

static bool start_up_next(Player *player)
{
    uint32_t track = 0;
    bool started = false;
    while (!started && up_next_first(&player->up_next, &track)) {
        up_next_drop(&player->up_next, 1);
        player->folder_mode = false;
        player->from_up_next = true;
        player->track = track;
        started = start_current(player, 0);
    }
    if (!started) {
        player->from_up_next = false;
    }
    save_up_next(player);
    return started;
}

static bool move_folder(Player *player, int direction, bool wrap)
{
    FolderNeighbor neighbor;
    scan_folder(player->folder_path, player->folder_file, &neighbor);
    const char *target = NULL;
    if (direction > 0) {
        target = neighbor.next[0] != '\0'            ? neighbor.next
                 : wrap && neighbor.first[0] != '\0' ? neighbor.first
                                                     : NULL;
    } else {
        target = neighbor.prev[0] != '\0'           ? neighbor.prev
                 : wrap && neighbor.last[0] != '\0' ? neighbor.last
                                                    : NULL;
    }
    if (target == NULL) {
        return false;
    }
    copy_text(player->folder_file, sizeof player->folder_file, target);
    return start_folder_current(player, 0);
}

static bool move_and_start(Player *player, int direction, bool wrap)
{
    if (player->folder_mode) {
        return move_folder(player, direction, wrap);
    }
    if (direction > 0 && player->up_next.count > 0 && start_up_next(player)) {
        return true;
    }
    if (direction < 0 && player->from_up_next) {
        player->from_up_next = false;
        return start_playable(player, 0, direction, wrap);
    }
    PlayQueueCursor target;
    if (!play_queue_neighbor(&player->queue, direction, wrap, &target)) {
        return false;
    }
    player->from_up_next = false;
    play_queue_move_to(&player->queue, target);
    return start_playable(player, 0, direction, wrap);
}

void player_init(Player *player, const Library *library)
{
    player->library = library;
    player->queue.library = library;
    player->queue.count = 0;
    up_next_clear(&player->up_next);
    player->from_up_next = false;
    player->next_source = PLAYER_NEXT_FROM_QUEUE;
    player->repeat = REPEAT_OFF;
    player->shuffle = SHUFFLE_OFF;
    player->volume = PLAYER_DEFAULT_VOLUME;
    player->has_track = false;
    player->cueing = false;
    player->track = 0;
    player->token_counter = 0;
    player->current_token = 0;
    player->save_pending = false;
    player->jack = hal_audio_jack();
    player->refusal_count = 0;
    player->refusal = (HalAudioRefusal){.problem = HAL_AUDIO_PROBLEM_NONE};
    player->spoken = false;
    player->resume = (PlayerResume){.position_for = NULL, .context = NULL};
    player->chapters.count = 0;
    player->folder_mode = false;
    player->folder_indexed = false;
    player->folder_index = 0;
    player->folder_count = 0;
    player->folder_path[0] = '\0';
    player->folder_file[0] = '\0';
    player->folder_next[0] = '\0';
    become_idle(player);
    hal_audio_set_volume(player->volume);
}

void player_set_resume(Player *player, PlayerResume resume)
{
    player->resume = resume;
}

bool player_play_list(Player *player, BrowseQuery source, uint32_t position, uint32_t seed)
{
    PlayerListStart start = {
        .source = source, .position = position, .seed = seed, .in_order = false};
    return player_play_from(player, start);
}

bool player_play_from(Player *player, PlayerListStart start)
{
    BrowseItem item;
    if (!browse_item(player->library, start.source, start.position, &item) ||
        item.kind != BROWSE_ITEM_TRACK) {
        return false;
    }
    player->folder_mode = false;
    player->folder_indexed = false;
    player->from_up_next = false;
    PlayQueuePlan plan = {.source = start.source,
                          .anchor_track = item.index,
                          .shuffle = start.in_order   ? SHUFFLE_OFF
                                     : start.shuffled ? SHUFFLE_SONGS
                                                      : player->shuffle,
                          .seed = start.seed,
                          .anchor_position = start.position};
    if (!play_queue_build(&player->queue, player->library, plan) ||
        !start_playable(player, 0, 1, player->repeat == REPEAT_ALL)) {
        return false;
    }
    save_later(player);
    return true;
}

bool player_play_folder(Player *player, const char *folder_path, const char *filename)
{
    player->folder_mode = true;
    player->from_up_next = false;
    copy_text(player->folder_path, sizeof player->folder_path, folder_path);
    copy_text(player->folder_file, sizeof player->folder_file, filename);
    player->folder_next[0] = '\0';
    if (!start_folder_current(player, 0)) {
        return false;
    }
    if (player->folder_indexed) {
        save_later(player);
    }
    return true;
}

void player_toggle_pause(Player *player)
{
    switch (player->state) {
    case PLAYER_PLAYING:
        hal_audio_pause();
        player->state = PLAYER_PAUSED;
        save_later(player);
        return;
    case PLAYER_PAUSED:
        if (player->loaded) {
            hal_audio_resume();
            player->state = PLAYER_PLAYING;
            return;
        }
        start_current(player, player->paused_position_ms);
        return;
    case PLAYER_IDLE:
        if (player->has_track) {
            start_current(player, 0);
        }
        return;
    }
}

static uint32_t track_duration(const Player *player)
{
    LibraryTrack record;
    if (player->library == NULL || player->track == LIBRARY_NONE) {
        return 0;
    }
    return library_read_track(player->library, player->track, &record) ? record.duration_ms : 0;
}

void player_jump(Player *player, int32_t delta_ms)
{
    if (!player->has_track) {
        return;
    }
    uint32_t position = current_position(player);
    uint32_t duration = track_duration(player);
    if (delta_ms < 0) {
        uint32_t back = (uint32_t)-delta_ms;
        player_seek(player, position > back ? position - back : 0);
        return;
    }
    uint32_t target = position + (uint32_t)delta_ms;
    if (duration > 0 && target >= duration) {
        if (move_and_start(player, 1, player->repeat != REPEAT_OFF)) {
            save_later(player);
        }
        return;
    }
    player_seek(player, target);
}

void player_skip(Player *player, int direction)
{
    if (!player->has_track) {
        return;
    }
    if (player->spoken) {
        player_jump(player, direction > 0 ? SPOKEN_JUMP_FORWARD_MS : -SPOKEN_JUMP_BACK_MS);
        return;
    }
    if (direction < 0 && current_position(player) > PLAYER_RESTART_THRESHOLD_MS) {
        restart_track(player);
        return;
    }
    bool wrap = direction > 0 ? player->repeat != REPEAT_OFF : player->repeat == REPEAT_ALL;
    player->cueing = player->state == PLAYER_PAUSED;
    bool moved = move_and_start(player, direction, wrap);
    player->cueing = false;
    if (moved) {
        save_later(player);
    } else if (direction < 0) {
        restart_track(player);
    }
}

void player_seek(Player *player, uint32_t position_ms)
{
    if (!player->has_track) {
        return;
    }
    if (player->loaded) {
        hal_audio_seek(position_ms);
    } else {
        player->paused_position_ms = position_ms;
    }
    save_later(player);
}

void player_change_volume(Player *player, int delta)
{
    int level = player->volume + delta;
    if (level < 0) {
        level = 0;
    }
    if (level > HAL_AUDIO_VOLUME_MAX) {
        level = HAL_AUDIO_VOLUME_MAX;
    }
    player->volume = (uint8_t)level;
    hal_audio_set_volume(player->volume);
}

void player_set_shuffle(Player *player, ShuffleMode shuffle, uint32_t seed)
{
    player->shuffle = shuffle;
    if (!player->has_track || player->folder_mode) {
        return;
    }
    PlayQueuePlan plan = player->queue.plan;
    bool taken = player->has_next && player->next_source == PLAYER_NEXT_FROM_QUEUE &&
                 !hal_audio_queue_next(NULL, 0);
    PlayQueueCursor anchor = taken ? player->next_cursor : player->queue.cursor;
    if (!play_queue_track_at(&player->queue, anchor, &plan.anchor_track)) {
        plan.anchor_track = player->track;
    }
    plan.shuffle = player->spoken ? SHUFFLE_OFF : shuffle;
    plan.seed = seed;
    if (play_queue_build(&player->queue, player->library, plan) && player->loaded &&
        !queue_upcoming(player) && taken) {
        player->next_cursor = player->queue.cursor;
    }
    save_later(player);
}

void player_set_repeat(Player *player, RepeatMode repeat)
{
    player->repeat = repeat;
    if (player->loaded) {
        queue_upcoming(player);
    }
}

static void take_next(Player *player)
{
    switch (player->next_source) {
    case PLAYER_NEXT_FROM_FOLDER: {
        char path[PLAYER_PATH_CAPACITY];
        copy_text(player->folder_file, sizeof player->folder_file, player->folder_next);
        if (join_folder_file(player->folder_path, player->folder_file, path, sizeof path)) {
            resolve_folder_track(player, path);
        }
        return;
    }
    case PLAYER_NEXT_FROM_UP_NEXT:
        up_next_first(&player->up_next, &player->track);
        up_next_drop(&player->up_next, 1);
        player->from_up_next = true;
        save_up_next(player);
        return;
    case PLAYER_NEXT_SAME_SONG:
        return;
    case PLAYER_NEXT_FROM_QUEUE:
        break;
    }
    play_queue_move_to(&player->queue, player->next_cursor);
    play_queue_current(&player->queue, &player->track);
    player->from_up_next = false;
}

static void advance_to_next(Player *player)
{
    take_next(player);
    if (!player->folder_mode) {
        note_spoken(player, player->track);
    }
    player->current_token = player->next_token;
    player->has_next = false;
    queue_upcoming(player);
    save_later(player);
}

static void finish_track(Player *player, bool failed)
{
    if (failed && move_and_start(player, 1, player->repeat != REPEAT_OFF)) {
        save_later(player);
        return;
    }
    become_idle(player);
    save_later(player);
}

static PlayerUpNextResult enqueue(Player *player, uint32_t track, bool next)
{
    if (!player->has_track) {
        player->folder_mode = false;
        player->from_up_next = true;
        player->track = track;
        return start_current(player, 0) ? PLAYER_UP_NEXT_STARTED : PLAYER_UP_NEXT_FAILED;
    }
    bool added =
        next ? up_next_play_next(&player->up_next, track) : up_next_add(&player->up_next, track);
    if (!added) {
        return PLAYER_UP_NEXT_FULL;
    }
    if (player->loaded && !player->folder_mode && !queue_upcoming(player) && next &&
        player->next_source == PLAYER_NEXT_FROM_UP_NEXT) {
        uint32_t *tracks = player->up_next.tracks;
        tracks[0] = tracks[1];
        tracks[1] = track;
    }
    save_up_next(player);
    return PLAYER_UP_NEXT_ADDED;
}

PlayerUpNextResult player_play_next(Player *player, uint32_t track)
{
    return enqueue(player, track, true);
}

PlayerUpNextResult player_add_to_up_next(Player *player, uint32_t track)
{
    return enqueue(player, track, false);
}

bool player_jump_to_up_next(Player *player, uint32_t index)
{
    if (index >= player->up_next.count) {
        return false;
    }
    up_next_drop(&player->up_next, index);
    bool started = start_up_next(player);
    save_later(player);
    return started;
}

bool player_jump_to_queue(Player *player, PlayQueueCursor cursor)
{
    up_next_clear(&player->up_next);
    save_up_next(player);
    player->folder_mode = false;
    player->from_up_next = false;
    play_queue_move_to(&player->queue, cursor);
    bool started = start_playable(player, 0, 1, player->repeat == REPEAT_ALL);
    save_later(player);
    return started;
}

void player_release_output(Player *player)
{
    if (!player->loaded) {
        return;
    }
    player->paused_position_ms = hal_audio_status().position_ms;
    player_save(player);
    player->loaded = false;
    player->has_next = false;
    if (player->state == PLAYER_PLAYING) {
        player->state = PLAYER_PAUSED;
    }
}

static void follow_jack(Player *player)
{
    HalAudioJack jack = hal_audio_jack();
    bool unplugged = player->jack != HAL_AUDIO_JACK_NONE && jack == HAL_AUDIO_JACK_NONE;
    player->jack = jack;
    if (unplugged && player->state == PLAYER_PLAYING) {
        player_toggle_pause(player);
    }
}

void player_sync(Player *player)
{
    if (!player->loaded) {
        return;
    }
    HalAudioStatus status = hal_audio_status();
    if (player->has_next && status.token == player->next_token) {
        advance_to_next(player);
    } else if (status.state == HAL_AUDIO_STOPPED && status.token == player->current_token) {
        finish_track(player, status.failed);
    }
}

void player_update(Player *player, uint32_t now_ms)
{
    (void)now_ms;
    follow_jack(player);
    player_sync(player);
}

void player_flush_save(Player *player)
{
    if (player->save_pending) {
        player_save(player);
    }
}

bool player_save(Player *player)
{
    player->save_pending = false;
    uint64_t id = 0;
    if (!player->has_track || (player->folder_mode && !player->folder_indexed) ||
        player->library == NULL || player->track == LIBRARY_NONE ||
        !library_track_id(player->library, player->track, &id)) {
        return false;
    }
    ResumeState state = {
        .manifest_sequence = player->library->generation,
        .plan = player->queue.plan,
        .cursor = player->queue.cursor,
        .track_id = id,
        .position_ms = current_position(player),
        .from_up_next = player->from_up_next,
    };
    if (player->folder_mode) {
        state.manifest_sequence = player->library->generation ^ 1u;
    }
    uint8_t bytes[RESUME_FILE_SIZE];
    for (uint32_t index = 0; index < sizeof bytes; index++) {
        bytes[index] = 0;
    }
    resume_state_encode(&state, bytes);
    return hal_file_write_at(PLAYER_RESUME_PATH, 0, bytes, sizeof bytes) ||
           hal_file_write(PLAYER_RESUME_PATH, bytes, sizeof bytes);
}

static bool read_resume_state(ResumeState *state)
{
    HalFile file;
    uint8_t bytes[RESUME_STATE_SIZE];
    if (!hal_file_open(&file, PLAYER_RESUME_PATH)) {
        return false;
    }
    bool read = file.size >= RESUME_STATE_SIZE && hal_file_read(file, 0, bytes, sizeof bytes);
    hal_file_close(&file);
    return read && resume_state_decode(bytes, sizeof bytes, state);
}

static bool rebuild_queue(Player *player, const ResumeState *state, uint32_t track,
                          ShuffleMode shuffle)
{
    uint32_t current = 0;
    PlayQueuePlan plan = state->plan;
    plan.shuffle = shuffle;
    if (state->manifest_sequence != player->library->generation ||
        !play_queue_build(&player->queue, player->library, plan)) {
        return false;
    }
    play_queue_move_to(&player->queue, state->cursor);
    return play_queue_current(&player->queue, &current) &&
           (state->from_up_next || current == track);
}

static bool album_queue(Player *player, const ResumeState *state, uint32_t track,
                        ShuffleMode shuffle)
{
    LibraryTrack record;
    if (!library_read_track(player->library, track, &record)) {
        return false;
    }
    PlayQueuePlan plan = {
        .source = {.kind = BROWSE_ALBUM_TRACKS,
                   .group = LIBRARY_ARTISTS,
                   .subject = record.album,
                   .artist = LIBRARY_NONE},
        .anchor_track = track,
        .shuffle = shuffle,
        .seed = state->plan.seed,
    };
    uint32_t current = 0;
    return play_queue_build(&player->queue, player->library, plan) &&
           play_queue_current(&player->queue, &current) && current == track;
}

static void load_up_next(Player *player)
{
    HalFile file;
    uint8_t bytes[UP_NEXT_STATE_SIZE];
    if (player->library == NULL || !hal_file_open(&file, PLAYER_UP_NEXT_PATH)) {
        return;
    }
    bool read = file.size >= UP_NEXT_STATE_SIZE && hal_file_read(file, 0, bytes, sizeof bytes);
    hal_file_close(&file);
    if (!read || !up_next_decode(bytes, sizeof bytes, player->library, &player->up_next)) {
        up_next_clear(&player->up_next);
    }
}

bool player_restore(Player *player)
{
    ResumeState state;
    load_up_next(player);
    uint32_t track = 0;
    if (player->library == NULL || !read_resume_state(&state) ||
        !library_find_track(player->library, state.track_id, &track)) {
        return false;
    }
    LibraryTrack record;
    bool is_spoken =
        library_read_track(player->library, track, &record) && spoken_is_spoken_type(record.type);
    ShuffleMode shuffle = is_spoken ? SHUFFLE_OFF : player->shuffle;
    if (!rebuild_queue(player, &state, track, shuffle)) {
        if (!album_queue(player, &state, track, shuffle)) {
            return false;
        }
        state.from_up_next = false;
    }
    player->folder_mode = false;
    player->track = track;
    player->from_up_next = state.from_up_next;
    player->has_track = true;
    player->state = PLAYER_PAUSED;
    player->paused_position_ms = state.position_ms;
    note_spoken(player, player->track);
    return true;
}

PlayerStatus player_status(const Player *player)
{
    LibraryTrack record;
    bool known = player->has_track && player->library != NULL && player->track != LIBRARY_NONE &&
                 library_read_track(player->library, player->track, &record);
    HalAudioFormat format = {.codec = HAL_AUDIO_CODEC_UNKNOWN};
    uint32_t position_ms = player->paused_position_ms;
    if (player->loaded) {
        HalAudioStatus audio = hal_audio_status();
        position_ms = audio.position_ms;
        if (audio.token == player->current_token) {
            format = audio.format;
        }
    }
    PlayQueuePlace place = {0, 0};
    if (player->has_track) {
        place = player->folder_mode ? (PlayQueuePlace){player->folder_index, player->folder_count}
                                    : play_queue_place(&player->queue);
    }
    return (PlayerStatus){
        .state = player->state,
        .has_track = player->has_track,
        .track = player->track,
        .position_ms = position_ms,
        .duration_ms = known ? record.duration_ms : 0,
        .volume = player->volume,
        .shuffle = player->folder_mode ? SHUFFLE_OFF : player->shuffle,
        .repeat = player->repeat,
        .place = place,
        .format = format,
        .spoken = player->has_track && player->spoken,
        .chapters = player->has_track ? player->chapters.count : 0,
        .chapter = player->has_track && player->chapters.count > 0
                       ? mp4_chapter_at(&player->chapters, position_ms)
                       : 0,
    };
}

bool player_folder_title(const Player *player, char *buffer, size_t capacity)
{
    if (!player->folder_mode || player->folder_file[0] == '\0' || capacity == 0) {
        return false;
    }
    size_t length = 0;
    size_t dot = 0;
    for (; player->folder_file[length] != '\0'; length++) {
        if (player->folder_file[length] == '.') {
            dot = length;
        }
    }
    size_t stem = dot > 0 ? dot : length;
    size_t copy = stem + 1 < capacity ? stem : capacity - 1;
    for (size_t index = 0; index < copy; index++) {
        buffer[index] = player->folder_file[index];
    }
    buffer[copy] = '\0';
    return true;
}

bool player_folder_subtitle(const Player *player, char *buffer, size_t capacity)
{
    if (!player->folder_mode || capacity == 0) {
        return false;
    }
    const char *start = player->folder_path;
    const char *last = start;
    for (const char *cursor = start; *cursor != '\0'; cursor++) {
        if (*cursor == '/' && cursor[1] != '\0') {
            last = cursor + 1;
        }
    }
    copy_text(buffer, capacity, last[0] == '/' ? "/" : last);
    return true;
}

void player_refusal_text(HalAudioRefusal refusal, char *text, size_t capacity)
{
    StringBuilder builder = string_builder_make(text, capacity);
    switch (refusal.problem) {
    case HAL_AUDIO_PROBLEM_RATE:
    case HAL_AUDIO_PROBLEM_DEPTH: {
        char rate[16];
        format_sample_rate(refusal.sample_rate, rate, sizeof rate);
        char label[24];
        StringBuilder labelled = string_builder_make(label, sizeof label);
        string_builder_append(&labelled, rate);
        if (refusal.problem == HAL_AUDIO_PROBLEM_DEPTH) {
            string_builder_append_char(&labelled, ' ');
            string_builder_append_unsigned(&labelled, refusal.bits);
            string_builder_append(&labelled, "-bit");
        }
        const char *arguments[] = {label};
        i18n_format(&builder, STR_PLAYER_RATE_UNSUPPORTED, arguments, 1);
        return;
    }
    case HAL_AUDIO_PROBLEM_FORMAT:
        string_builder_append(&builder, i18n_text(STR_PLAYER_FILE_UNSUPPORTED));
        return;
    case HAL_AUDIO_PROBLEM_UNREADABLE:
    case HAL_AUDIO_PROBLEM_NONE:
        break;
    }
    string_builder_append(&builder, i18n_text(STR_PLAYER_UNREADABLE));
}
