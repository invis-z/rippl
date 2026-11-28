#include <string.h>

#include "check.h"
#include "core/hash.h"
#include "fake_card.h"
#include "library/bookmarks.h"
#include "library/store_layout.h"
#include "spoken_library.h"

static uint8_t scratch[32768];

static void shard_header_and_record_crc_round_trip(void)
{
    uint8_t header[BOOKMARK_HEADER_BYTES];
    bookmark_header_encode(3, header);
    CHECK(bookmark_header_valid(header, 3));
    CHECK(!bookmark_header_valid(header, 4));
    header[10] ^= 1;
    CHECK(!bookmark_header_valid(header, 3));

    Bookmark input = {
        .item_id = UINT64_C(0x1122334455667788),
        .chapter_id = UINT64_C(0x99AABBCCDDEEFF00),
        .position_ms = 42000,
        .chapter = 5,
        .flags = BOOKMARK_IN_USE | BOOKMARK_FINISHED,
    };
    uint8_t raw[BOOKMARK_RECORD_BYTES];
    Bookmark decoded;
    bookmark_record_encode(input, raw);
    CHECK(bookmark_record_decode(raw, &decoded));
    CHECK(decoded.item_id == input.item_id);
    CHECK(decoded.chapter_id == input.chapter_id);
    CHECK_EQUAL(input.position_ms, decoded.position_ms);
    CHECK_EQUAL(input.chapter, decoded.chapter);
    CHECK_EQUAL(input.flags, decoded.flags);
    CHECK(bookmark_finished(decoded));

    raw[12] ^= 1;
    CHECK(!bookmark_record_decode(raw, &decoded));
}

static void slots_allocate_read_write_and_rebuild_stream_2(void)
{
    FakeCard card;
    fake_card_init(&card, 16u * 1024u * 1024u);
    SegmentFiles files = fake_card_files(&card);
    SegmentStore store;
    segment_store_open(&store, files);

    SpokenLibrary spoken;
    Library *library = spoken_library_open(&spoken);

    uint32_t book_track = spoken_library_track(library, SPOKEN_CHAPTER_ONE_PATH);
    uint32_t ep_track = spoken_library_track(library, SPOKEN_EPISODE_A_PATH);
    LibraryTrack book_record;
    CHECK(library_read_track(library, book_track, &book_record));
    uint64_t book_id = 0;
    uint64_t ep_id = 0;
    CHECK(library_audiobook_id(library, book_record.album, &book_id));
    CHECK(library_track_id(library, ep_track, &ep_id));

    uint32_t slot_a = BOOKMARK_NONE;
    uint32_t slot_b = BOOKMARK_NONE;
    uint32_t slot_stale = BOOKMARK_NONE;
    CHECK(bookmark_alloc_slot(files, &slot_a));
    CHECK_EQUAL(0u, slot_a);
    const char *chapter_two = SPOKEN_CHAPTER_TWO_PATH;
    Bookmark bm_book = {
        .item_id = book_id,
        .chapter_id = library_path_id(HASH64_START, chapter_two, (uint32_t)strlen(chapter_two)),
        .position_ms = 90000,
        .chapter = 1,
        .flags = BOOKMARK_IN_USE};
    CHECK(bookmark_write_slot(files, slot_a, bm_book));

    CHECK(bookmark_alloc_slot(files, &slot_stale));
    CHECK_EQUAL(1u, slot_stale);
    Bookmark bm_stale = {.item_id = UINT64_C(0xDEADBEEF),
                         .chapter_id = UINT64_C(0xCAFEBABE),
                         .position_ms = 5000,
                         .chapter = 0,
                         .flags = BOOKMARK_IN_USE};
    CHECK(bookmark_write_slot(files, slot_stale, bm_stale));

    CHECK(bookmark_alloc_slot(files, &slot_b));
    CHECK_EQUAL(2u, slot_b);
    Bookmark bm_ep = {.item_id = ep_id,
                      .chapter_id = ep_id,
                      .position_ms = 123000,
                      .chapter = 0,
                      .flags = BOOKMARK_IN_USE | BOOKMARK_FINISHED};
    CHECK(bookmark_write_slot(files, slot_b, bm_ep));

    segment_store_begin(&store);
    CHECK_EQUAL(SCAN_OK, bookmark_table_rebuild(&store, library, scratch, sizeof scratch));
    CHECK_EQUAL(SEGMENT_OK, segment_store_commit(&store));

    uint32_t first_book = 0;
    uint32_t book_count = 0;
    uint32_t first_pod = 0;
    uint32_t pod_count = 0;
    library_type_range(library, LIBRARY_ALBUMS, MEDIA_AUDIOBOOK, &first_book, &book_count);
    library_type_range(library, LIBRARY_TRACKS, MEDIA_PODCAST, &first_pod, &pod_count);

    uint32_t found_slot = BOOKMARK_NONE;
    CHECK(bookmark_table_get(&store, book_record.album - first_book, &found_slot));
    CHECK_EQUAL(slot_a, found_slot);
    CHECK(bookmark_table_get(&store, book_count + (ep_track - first_pod), &found_slot));
    CHECK_EQUAL(slot_b, found_slot);

    Bookmark cleared;
    CHECK(!bookmark_read_slot(files, slot_stale, &cleared));
    uint32_t reused = BOOKMARK_NONE;
    CHECK(bookmark_alloc_slot(files, &reused));
    CHECK_EQUAL(slot_stale, reused);

    spoken_library_close(&spoken);
    fake_card_free(&card);
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(shard_header_and_record_crc_round_trip),
        TEST_CASE(slots_allocate_read_write_and_rebuild_stream_2),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
