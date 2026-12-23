#include "music_check.h"

#include <stddef.h>
#include <stdint.h>

#include "core/hash.h"
#include "hal/storage.h"
#include "hal/system.h"
#include "library/library_scan.h"
#include "library/store_layout.h"

typedef struct MusicWalk {
    HalDir dirs[FINGERPRINT_MAX_DEPTH];
    HalDirEntry entry;
} MusicWalk;

static bool open_dir(void *context, uint32_t level, const char *path)
{
    MusicWalk *state = context;
    hal_system_keep_alive();
    return hal_dir_open(&state->dirs[level], path);
}

static bool next_entry(void *context, uint32_t level, FingerprintEntry *entry)
{
    MusicWalk *state = context;
    bool listed = false;
    do {
        hal_system_keep_alive();
        listed = hal_dir_next(&state->dirs[level], &state->entry);
    } while (listed && state->entry.hidden);
    if (!listed) {
        return false;
    }
    entry->directory = state->entry.directory;
    entry->size = state->entry.size;
    entry->modified = state->entry.modified;
    for (size_t index = 0; index < sizeof entry->name; index++) {
        entry->name[index] = state->entry.name[index];
    }
    return true;
}

static void close_dir(void *context, uint32_t level)
{
    MusicWalk *state = context;
    hal_dir_close(&state->dirs[level]);
}

MusicFingerprint music_check_fingerprint(const FolderRoles *roles)
{
    const LibraryScanEntry *entry = hal_system_load_rescan_code();
    if (entry == NULL || entry->magic != LIBRARY_SCAN_MAGIC || entry->fingerprint == NULL) {
        return (MusicFingerprint){0};
    }
    MusicWalk walk;
    FingerprintWork work;
    FingerprintFiles files = {open_dir, next_entry, close_dir, &walk, roles};
    return entry->fingerprint(&files, &work);
}

bool music_check_unchanged(const SegmentStore *segments, const FolderRoles *roles)
{
    if (segments == NULL || !segment_store_found(segments)) {
        return false;
    }
    MusicFingerprint stored = {
        .complete = true,
        .first = segment_store_value(segments, LIBRARY_VALUE_FINGERPRINT_A),
        .second = segment_store_value(segments, LIBRARY_VALUE_FINGERPRINT_B),
        .entries = segment_store_value(segments, LIBRARY_VALUE_FINGERPRINT_ENTRIES),
    };
    if (stored.first == 0 && stored.second == 0 && stored.entries == 0) {
        return false;
    }
    MusicFingerprint found = music_check_fingerprint(roles);
    hal_system_drop_code();
    return music_fingerprints_match(stored, found);
}

uint32_t music_check_firmware_id(void)
{
    const char *version = hal_system_version();
    size_t length = 0;
    while (version != NULL && version[length] != '\0') {
        length++;
    }
    uint32_t id = hash_update(HASH_START, version != NULL ? version : "", length);
    return id != 0 ? id : 1u;
}

bool music_check_firmware_is_new(const SegmentStore *segments)
{
    if (segments == NULL || !segment_store_found(segments)) {
        return false;
    }
    uint32_t stored = segment_store_value(segments, LIBRARY_VALUE_FIRMWARE);
    return stored != 0 && stored != music_check_firmware_id();
}

void music_check_note_firmware(SegmentStore *segments)
{
    if (!music_check_firmware_is_new(segments)) {
        return;
    }
    segment_store_begin(segments);
    segment_store_set_value(segments, LIBRARY_VALUE_FIRMWARE, music_check_firmware_id());
    (void)segment_store_commit(segments);
}
