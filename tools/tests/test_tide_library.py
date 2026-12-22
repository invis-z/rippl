import unittest

from tide_fixture import FIXTURES

from library_fixture import FIXTURE_TRACKS
from tide import library
from tide.library import AUDIOBOOK, MUSIC, PODCAST, PlaylistFile, Track

HELLS_BELLS = "AC DC/Back In Black/1-01 - Hells Bells.flac"


def track(path, artist="Band", album="Record", title="Song", **fields):
    values = {"album_artist": artist, "genre": "Rock", "year": 0, "disc": 1, "number": 1,
              "duration_ms": 1000} | fields
    return Track(path=path, title=title, artist=artist, album=album, **values)


def names(groups):
    return [group.name for group in groups]


class SortKeyTest(unittest.TestCase):
    def test_case_accents_and_a_leading_the_are_ignored(self):
        for text, key in (("ABBA", "abba"), ("Björk", "bjork"), ("The Beatles", "beatles"),
                          ("Theatre", "theatre"), ("The", "the"), ("  Spaced  ", "spaced")):
            self.assertEqual(key, library.sort_key(text))


class BuildTest(unittest.TestCase):
    def setUp(self):
        self.library = library.build(FIXTURE_TRACKS)

    def titles(self, group):
        return [self.library.albums[index].title for index in group.members]

    def test_albums_are_in_title_order_with_their_tracks_together(self):
        self.assertEqual(["Back In Black", "The Best of Something", "High Voltage", "Homogenic",
                          "This Won't Be The Last Time"],
                         [album.title for album in self.library.albums])
        self.assertEqual(["Hells Bells", "Shoot to Thrill"],
                         [track.title for track in self.library.tracks[:2]])

    def test_an_artists_albums_are_by_year_and_a_genres_by_title(self):
        self.assertEqual(["AC/DC", "acloudyskye", "The Beatles", "Björk"],
                         names(self.library.artists))
        self.assertEqual(["High Voltage", "Back In Black"], self.titles(self.library.artists[0]))
        self.assertEqual(["Back In Black", "High Voltage"], self.titles(self.library.genres[1]))
        self.assertIn("Various Artists", names(self.library.album_artists))

    def test_all_songs_are_in_title_order(self):
        self.assertEqual(["Army of Me", "Hells Bells", "Help!", "Hunter",
                          "It's a Long Way to the Top", "Jóga", "Shoot to Thrill", "Shoots"],
                         [self.library.tracks[index].title for index in self.library.titles])

    def test_spoken_word_comes_after_music_and_shares_nothing_with_it(self):
        built = library.build([
            track("Audiobooks/Book/01.mp3", "Reader", "Book", kind=AUDIOBOOK),
            track("Podcasts/Show/1.mp3", "Host", "Show", kind=PODCAST),
            track("Music/Song.mp3", "Reader", "Book")])
        self.assertEqual([MUSIC, AUDIOBOOK, PODCAST], [track.kind for track in built.tracks])
        self.assertEqual(["Reader", "Reader", "Host"], names(built.artists))
        self.assertEqual([(1, 1, 1)] * 6, [part.kinds for part in library.sections(built)[:6]])


class SharedAlbumArtistTest(unittest.TestCase):
    def album_artists(self, *artists, folders=("Folder",)):
        built = library.build([
            track(f"{folder}/{number}.flac", artist, album_artist_guessed=True)
            for folder in folders for number, artist in enumerate(artists)])
        return [album.artist for album in built.albums]

    def test_a_guest_does_not_split_an_album(self):
        self.assertEqual(["Main"], self.album_artists("Main & Guest", "Main", "Main"))

    def test_an_album_without_a_main_artist_is_by_various_artists(self):
        self.assertEqual(["Various Artists"], self.album_artists("Second", "First"))
        self.assertEqual(["Various Artists"], self.album_artists("A", "A", "B", "C"))

    def test_folders_are_counted_apart(self):
        self.assertEqual(["Main"], self.album_artists("Main", folders=("One", "Two")))
        built = library.build([track("One/1.flac", "A", album_artist_guessed=True),
                               track("Two/1.flac", "B", album_artist_guessed=True)])
        self.assertEqual(["A", "B"], [album.artist for album in built.albums])


class PlaylistTest(unittest.TestCase):
    def found(self, entry, folder="Playlists"):
        paths = [track.path for track in FIXTURE_TRACKS]
        index = library.PathFinder(paths).find(entry, folder)
        return None if index is None else paths[index]

    def test_an_entry_is_found_from_its_folder_the_card_or_its_ending(self):
        for entry in (f"../{HELLS_BELLS}", HELLS_BELLS, HELLS_BELLS.upper(),
                      "C:\\Music\\" + HELLS_BELLS.replace("/", "\\")):
            self.assertEqual(HELLS_BELLS, self.found(entry), entry)

    def test_an_unknown_or_doubtful_entry_is_not_found(self):
        self.assertIsNone(self.found("Nobody/Nothing.flac"))
        self.assertIsNone(self.found("http://radio.example/stream"))
        self.assertIsNone(library.PathFinder(["A/x.mp3", "B/x.mp3"]).find("x.mp3", "Lists"))

    def test_playlists_are_by_name_and_count_what_is_missing(self):
        built = library.build(FIXTURE_TRACKS, [PlaylistFile("Road", "", [HELLS_BELLS, "gone.mp3"]),
                                               PlaylistFile("Calm", "", [])])
        self.assertEqual([("Calm", [], 0), ("Road", [0], 1)],
                         [(each.name, each.tracks, each.missing) for each in built.playlists])


class EncodeTest(unittest.TestCase):
    def test_a_library_reads_as_the_committed_fixture(self):
        self.assertEqual((FIXTURES / "small_library_tracks.db").read_bytes(),
                         library.encode(library.build(FIXTURE_TRACKS)))

    def test_an_empty_library_has_every_section(self):
        data = library.encode(library.build([]))
        self.assertEqual((b"RPLB", 1, 0, 12), library.HEADER.unpack_from(data))


if __name__ == "__main__":
    unittest.main()
