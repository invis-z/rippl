#include "playback/resume_state.h"

#include "core/bytes.h"
#include "core/record.h"

enum {
    VERSION = 1,
    FLAG_FROM_UP_NEXT = 0x01,
    MAGIC_FIELD = 0,
    VERSION_FIELD = 4,
    FLAGS_FIELD = 5,
    EXTRA_FIELD = 6,
    SEQUENCE_FIELD = 8,
    SEED_FIELD = 12,
    SOURCE_KIND_FIELD = 16,
    SOURCE_GROUP_FIELD = 17,
    SOURCE_SUBJECT_FIELD = 20,
    SOURCE_ARTIST_FIELD = 24,
    ANCHOR_FIELD = 28,
    CURSOR_POSITION_FIELD = 32,
    CURSOR_ALBUM_TRACK_FIELD = 36,
    TRACK_ID_FIELD = 40,
    POSITION_FIELD = 48,
    CHECKSUM_FIELD = 52,
    MAGIC_SIZE = 4
};

static const uint8_t MAGIC[MAGIC_SIZE] = {'R', 'P', 'R', 'S'};

void resume_state_encode(const ResumeState *state, uint8_t *bytes)
{
    for (int index = 0; index < RESUME_STATE_SIZE; index++) {
        bytes[index] = index < MAGIC_SIZE ? MAGIC[index] : 0;
    }
    bytes[VERSION_FIELD] = VERSION;
    bytes[FLAGS_FIELD] = state->from_up_next ? FLAG_FROM_UP_NEXT : 0;
    bytes_put16_at(bytes, EXTRA_FIELD, 0);
    bytes_put32_at(bytes, SEQUENCE_FIELD, state->manifest_sequence);
    bytes_put32_at(bytes, SEED_FIELD, state->plan.seed);
    bytes[SOURCE_KIND_FIELD] = (uint8_t)state->plan.source.kind;
    bytes[SOURCE_GROUP_FIELD] = (uint8_t)state->plan.source.group;
    bytes_put32_at(bytes, SOURCE_SUBJECT_FIELD, state->plan.source.subject);
    bytes_put32_at(bytes, SOURCE_ARTIST_FIELD, state->plan.source.artist);
    bytes_put32_at(bytes, ANCHOR_FIELD, state->plan.anchor_track);
    bytes_put32_at(bytes, CURSOR_POSITION_FIELD, state->cursor.position);
    bytes_put32_at(bytes, CURSOR_ALBUM_TRACK_FIELD, state->cursor.album_track);
    bytes_put32_at(bytes, TRACK_ID_FIELD, (uint32_t)state->track_id);
    bytes_put32_at(bytes, TRACK_ID_FIELD + 4, (uint32_t)(state->track_id >> 32));
    bytes_put32_at(bytes, POSITION_FIELD, state->position_ms);
    record_seal(bytes, CHECKSUM_FIELD);
}

static bool header_valid(const uint8_t *bytes)
{
    return record_magic_ok(bytes + MAGIC_FIELD, MAGIC, MAGIC_SIZE) &&
           bytes[VERSION_FIELD] == VERSION &&
           (bytes[FLAGS_FIELD] & (uint8_t)~FLAG_FROM_UP_NEXT) == 0 &&
           bytes_get16_at(bytes, EXTRA_FIELD) == 0 && record_checksum_ok(bytes, CHECKSUM_FIELD);
}

static bool group_valid(uint8_t group)
{
    return (group >= LIBRARY_ARTISTS && group <= LIBRARY_GENRES) || group == LIBRARY_PLAYLISTS;
}

static bool modes_valid(const uint8_t *bytes)
{
    return bytes[SOURCE_KIND_FIELD] <= BROWSE_GROUP_TRACKS &&
           group_valid(bytes[SOURCE_GROUP_FIELD]);
}

bool resume_state_decode(const uint8_t *bytes, uint32_t length, ResumeState *state)
{
    if (length < RESUME_STATE_SIZE || !header_valid(bytes) || !modes_valid(bytes)) {
        return false;
    }
    *state = (ResumeState){
        .manifest_sequence = bytes_get32_at(bytes, SEQUENCE_FIELD),
        .plan =
            {
                .source =
                    {
                        .kind = (BrowseKind)bytes[SOURCE_KIND_FIELD],
                        .group = (LibrarySection)bytes[SOURCE_GROUP_FIELD],
                        .subject = bytes_get32_at(bytes, SOURCE_SUBJECT_FIELD),
                        .artist = bytes_get32_at(bytes, SOURCE_ARTIST_FIELD),
                    },
                .anchor_track = bytes_get32_at(bytes, ANCHOR_FIELD),
                .shuffle = SHUFFLE_OFF,
                .seed = bytes_get32_at(bytes, SEED_FIELD),
            },
        .cursor = {bytes_get32_at(bytes, CURSOR_POSITION_FIELD),
                   bytes_get32_at(bytes, CURSOR_ALBUM_TRACK_FIELD)},
        .track_id = (uint64_t)bytes_get32_at(bytes, TRACK_ID_FIELD + 4) << 32 |
                    bytes_get32_at(bytes, TRACK_ID_FIELD),
        .position_ms = bytes_get32_at(bytes, POSITION_FIELD),
        .from_up_next = (bytes[FLAGS_FIELD] & FLAG_FROM_UP_NEXT) != 0,
    };
    return true;
}
