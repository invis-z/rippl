#include <string.h>

#include "check.h"
#include "core/crc32.h"
#include "playback/resume_state.h"

enum {
    SOURCE_KIND_FIELD = 16,
    CRC_FIELD = RESUME_STATE_SIZE - 4
};

static ResumeState sample_state(void)
{
    return (ResumeState){
        .manifest_sequence = 0xCAFEF00Du,
        .plan =
            {
                .source = {.kind = BROWSE_GROUP_ALBUMS,
                           .group = LIBRARY_GENRES,
                           .subject = 3,
                           .artist = LIBRARY_NONE},
                .anchor_track = 1234,
                .shuffle = SHUFFLE_OFF,
                .seed = 0x12345678u,
            },
        .cursor = {.position = 17, .album_track = 4},
        .track_id = UINT64_C(0x0123456789ABCDEF),
        .position_ms = 183456,
    };
}

static void rewrite_crc(uint8_t *bytes)
{
    uint32_t crc = crc32_ieee(bytes, CRC_FIELD);
    for (int index = 0; index < 4; index++) {
        bytes[CRC_FIELD + index] = (uint8_t)(crc >> (8 * index));
    }
}

static void a_state_survives_a_round_trip(void)
{
    ResumeState original = sample_state();
    uint8_t bytes[RESUME_STATE_SIZE];
    ResumeState decoded;
    resume_state_encode(&original, bytes);
    CHECK(memcmp(bytes, "RPRS", 4) == 0);
    CHECK_EQUAL(56, RESUME_STATE_SIZE);
    CHECK_EQUAL(512, RESUME_FILE_SIZE);
    CHECK(resume_state_decode(bytes, sizeof bytes, &decoded));
    CHECK_EQUAL(original.manifest_sequence, decoded.manifest_sequence);
    CHECK_EQUAL(original.plan.source.kind, decoded.plan.source.kind);
    CHECK_EQUAL(original.plan.source.group, decoded.plan.source.group);
    CHECK_EQUAL(original.plan.source.subject, decoded.plan.source.subject);
    CHECK_EQUAL(original.plan.source.artist, decoded.plan.source.artist);
    CHECK_EQUAL(original.plan.anchor_track, decoded.plan.anchor_track);
    CHECK_EQUAL(original.plan.seed, decoded.plan.seed);
    CHECK_EQUAL(original.cursor.position, decoded.cursor.position);
    CHECK_EQUAL(original.cursor.album_track, decoded.cursor.album_track);
    CHECK(original.track_id == decoded.track_id);
    CHECK_EQUAL(original.position_ms, decoded.position_ms);
    CHECK(!decoded.from_up_next);
}

static void a_song_from_up_next_is_remembered(void)
{
    ResumeState original = sample_state();
    original.from_up_next = true;
    uint8_t bytes[RESUME_STATE_SIZE];
    ResumeState decoded;
    resume_state_encode(&original, bytes);
    CHECK(resume_state_decode(bytes, sizeof bytes, &decoded));
    CHECK(decoded.from_up_next);
}

static void a_wrong_magic_is_rejected(void)
{
    ResumeState state = sample_state();
    uint8_t bytes[RESUME_STATE_SIZE];
    resume_state_encode(&state, bytes);
    bytes[0] = 'X';
    rewrite_crc(bytes);
    CHECK(!resume_state_decode(bytes, sizeof bytes, &state));
}

static void a_corrupted_byte_fails_the_crc(void)
{
    ResumeState state = sample_state();
    uint8_t bytes[RESUME_STATE_SIZE];
    resume_state_encode(&state, bytes);
    bytes[33] ^= 0x01;
    CHECK(!resume_state_decode(bytes, sizeof bytes, &state));
}

static void a_short_file_is_rejected(void)
{
    ResumeState state = sample_state();
    uint8_t bytes[RESUME_STATE_SIZE];
    resume_state_encode(&state, bytes);
    CHECK(!resume_state_decode(bytes, RESUME_STATE_SIZE - 1, &state));
}

static void unknown_sources_are_rejected(void)
{
    ResumeState state = sample_state();
    uint8_t bytes[RESUME_STATE_SIZE];
    resume_state_encode(&state, bytes);
    bytes[SOURCE_KIND_FIELD] = 99;
    rewrite_crc(bytes);
    CHECK(!resume_state_decode(bytes, sizeof bytes, &state));
}

static void playlist_sources_are_accepted(void)
{
    ResumeState state = sample_state();
    state.plan.source = (BrowseQuery){.kind = BROWSE_PLAYLIST_TRACKS,
                                      .group = LIBRARY_PLAYLISTS,
                                      .subject = 0,
                                      .artist = LIBRARY_NONE};
    uint8_t bytes[RESUME_STATE_SIZE];
    ResumeState decoded;
    resume_state_encode(&state, bytes);
    CHECK(resume_state_decode(bytes, sizeof bytes, &decoded));
    CHECK_EQUAL(BROWSE_PLAYLIST_TRACKS, decoded.plan.source.kind);
    CHECK_EQUAL(LIBRARY_PLAYLISTS, decoded.plan.source.group);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(a_state_survives_a_round_trip),     TEST_CASE(a_wrong_magic_is_rejected),
        TEST_CASE(a_corrupted_byte_fails_the_crc),    TEST_CASE(a_short_file_is_rejected),
        TEST_CASE(unknown_sources_are_rejected),      TEST_CASE(playlist_sources_are_accepted),
        TEST_CASE(a_song_from_up_next_is_remembered),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
