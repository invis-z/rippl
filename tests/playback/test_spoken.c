#include <string.h>

#include "check.h"
#include "core/hash.h"
#include "playback/spoken.h"
#include "spoken_library.h"

static SpokenLibrary spoken;

static void folders_named_audiobooks_or_podcasts_hold_spoken_word(void)
{
    CHECK_EQUAL(SPOKEN_AUDIOBOOK, spoken_kind_of("/Audiobooks/Book/01.mp3"));
    CHECK_EQUAL(SPOKEN_AUDIOBOOK, spoken_kind_of("AUDIOBOOK/Book.m4a"));
    CHECK_EQUAL(SPOKEN_PODCAST, spoken_kind_of("/podcasts/Show/Episode.mp3"));
    CHECK_EQUAL(SPOKEN_PODCAST, spoken_kind_of("Podcast/Episode.mp3"));
}

static void other_paths_are_music(void)
{
    CHECK_EQUAL(SPOKEN_NONE, spoken_kind_of("/Music/Audiobooks/x.mp3"));
    CHECK_EQUAL(SPOKEN_NONE, spoken_kind_of("/Audiobooks.mp3"));
    CHECK_EQUAL(SPOKEN_NONE, spoken_kind_of("/Audiobookshelf/x.mp3"));
    CHECK_EQUAL(SPOKEN_NONE, spoken_kind_of(""));
}

static void media_types_map_to_spoken_kinds(void)
{
    CHECK(!spoken_is_spoken_type(MEDIA_MUSIC));
    CHECK(spoken_is_spoken_type(MEDIA_AUDIOBOOK));
    CHECK(spoken_is_spoken_type(MEDIA_PODCAST));
    CHECK_EQUAL(SPOKEN_NONE, spoken_kind_from_media(MEDIA_MUSIC));
    CHECK_EQUAL(SPOKEN_AUDIOBOOK, spoken_kind_from_media(MEDIA_AUDIOBOOK));
    CHECK_EQUAL(SPOKEN_PODCAST, spoken_kind_from_media(MEDIA_PODCAST));
}

static void the_end_of_a_track_is_its_last_tenth_up_to_30_seconds(void)
{
    CHECK(!spoken_near_end(0, 0));
    CHECK(!spoken_near_end(500000, 600000));
    CHECK(spoken_near_end(570000, 600000));
    CHECK(!spoken_near_end(80000, 100000));
    CHECK(spoken_near_end(90000, 100000));
}

static void chapters_are_counted_in_album_order(void)
{
    Library *library = spoken_library_open(&spoken);
    uint32_t three = spoken_library_track(library, SPOKEN_CHAPTER_THREE_PATH);
    LibraryTrack record;
    uint32_t chapter = 0;
    uint32_t found = 0;
    CHECK(spoken_chapter_of(library, three, &chapter));
    CHECK_EQUAL(2u, chapter);
    CHECK(library_read_track(library, three, &record));
    CHECK(spoken_chapter_track(library, record.album, 2, &found));
    CHECK_EQUAL(three, found);
    CHECK(!spoken_chapter_track(library, record.album, 3, &found));
}

static void audiobook_ids_match_book_folder_or_loose_file(void)
{
    Library *library = &spoken.library;
    uint32_t multi = spoken_library_track(library, SPOKEN_CHAPTER_ONE_PATH);
    uint32_t loose = spoken_library_track(library, SPOKEN_SINGLE_BOOK_PATH);
    LibraryTrack multi_record;
    LibraryTrack loose_record;
    CHECK(library_read_track(library, multi, &multi_record));
    CHECK(library_read_track(library, loose, &loose_record));
    uint64_t multi_id = 0;
    uint64_t loose_id = 0;
    CHECK(library_audiobook_id(library, multi_record.album, &multi_id));
    CHECK(library_audiobook_id(library, loose_record.album, &loose_id));
    const char *folder = "Audiobooks/Book One";
    const char *loose_path = SPOKEN_SINGLE_BOOK_PATH;
    CHECK(multi_id == library_path_id(HASH64_START, folder, (uint32_t)strlen(folder)));
    CHECK(loose_id == library_path_id(HASH64_START, loose_path, (uint32_t)strlen(loose_path)));
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(folders_named_audiobooks_or_podcasts_hold_spoken_word),
        TEST_CASE(other_paths_are_music),
        TEST_CASE(media_types_map_to_spoken_kinds),
        TEST_CASE(the_end_of_a_track_is_its_last_tenth_up_to_30_seconds),
        TEST_CASE(chapters_are_counted_in_album_order),
        TEST_CASE(audiobook_ids_match_book_folder_or_loose_file),
    };
    int result = test_run_all(cases, TEST_CASE_COUNT(cases));
    spoken_library_close(&spoken);
    return result;
}
