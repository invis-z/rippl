import struct
import sys
import tempfile
import unicodedata
import unittest
from pathlib import Path

TOOLS_DIRECTORY = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS_DIRECTORY))

import library_index
from library_fixture import FIXTURE_TRACKS as SAMPLE_TRACKS

HEADER_SIZE = library_index.HEADER_SIZE
SECTION_ENTRY = library_index.SECTION_ENTRY
TRACK_RECORD = library_index.TRACK_RECORD
ALBUM_RECORD = library_index.ALBUM_RECORD
GROUP_RECORD = library_index.GROUP_RECORD


def write_silent_flac(path, seconds):
    sample_rate, channels, bits = 44100, 2, 16
    packed = (sample_rate << 44) | ((channels - 1) << 41) | ((bits - 1) << 36)
    packed |= sample_rate * seconds
    info = struct.pack(">HH", 4096, 4096) + bytes(6) + packed.to_bytes(8, "big") + bytes(16)
    header = bytes([0x80]) + len(info).to_bytes(3, "big")
    path.write_bytes(b"fLaC" + header + info)


class SortKeyTest(unittest.TestCase):
    def test_case_is_ignored(self):
        self.assertEqual(library_index.sort_key("abba"), library_index.sort_key("ABBA"))

    def test_a_leading_the_is_ignored(self):
        self.assertEqual("beatles", library_index.sort_key("The Beatles"))
        self.assertEqual("theatre", library_index.sort_key("Theatre"))
        self.assertEqual("the", library_index.sort_key("The"))

    def test_accents_are_ignored(self):
        self.assertEqual("bjork", library_index.sort_key("Björk"))


class TagParsingTest(unittest.TestCase):
    def test_an_album_version_follows_the_album_title(self):
        track = library_index.track_from_tags("A/B/01 - x.flac", {"album": ["Abbey Road"],
                                              "albumversion": ["", "2019 Remix"]}, 1.0)
        self.assertEqual("Abbey Road (2019 Remix)", track.album)
        track = library_index.track_from_tags("A/B/01 - x.flac", {"albumversion": ["Live"]}, 1.0)
        self.assertEqual("B", track.album)

    def test_numbers_take_the_leading_integer(self):
        self.assertEqual(1, library_index.parse_number("1/10"))
        self.assertEqual(7, library_index.parse_number("07"))
        self.assertEqual(0, library_index.parse_number(""))
        self.assertEqual(0, library_index.parse_number("x"))

    def test_years_take_the_first_four_digits(self):
        self.assertEqual(1980, library_index.parse_year("1980-08-01"))
        self.assertEqual(2025, library_index.parse_year("2025"))
        self.assertEqual(0, library_index.parse_year(""))
        self.assertEqual(0, library_index.parse_year("19"))

    def test_file_names_can_carry_disc_and_track_numbers(self):
        self.assertEqual((1, 7), library_index.numbers_from_filename("1-07 - Get It Hot"))
        self.assertEqual((0, 7), library_index.numbers_from_filename("07 - Shoots"))
        self.assertEqual((0, 0), library_index.numbers_from_filename("Intro"))

    def test_titles_from_file_names_drop_the_number_prefix(self):
        self.assertEqual("Get It Hot", library_index.title_from_filename("1-07 - Get It Hot"))
        self.assertEqual("Shoots", library_index.title_from_filename("07 - Shoots"))
        self.assertEqual("Intro", library_index.title_from_filename("Intro"))


class TrackFromTagsTest(unittest.TestCase):
    def test_tags_are_used_when_present(self):
        tags = {"title": ["Hells Bells"], "artist": ["AC/DC"], "albumartist": ["AC/DC"],
                "album": ["Back In Black"], "genre": ["Metal"], "date": ["1980-08-01"],
                "discnumber": ["1"], "tracknumber": ["1/10"]}
        track = library_index.track_from_tags("AC DC/Back In Black/x.flac", tags, 312.8)
        self.assertEqual(("Hells Bells", "AC/DC", "AC/DC"),
                         (track.title, track.artist, track.album_artist))
        self.assertEqual(("Back In Black", "Metal", 1980), (track.album, track.genre, track.year))
        self.assertEqual((1, 1, 312800), (track.disc, track.number, track.duration_ms))

    def test_missing_tags_fall_back_to_the_path(self):
        track = library_index.track_from_tags("Artist/Some Album/1-03 - A Song.flac", {}, 1.0)
        self.assertEqual("A Song", track.title)
        self.assertEqual("Some Album", track.album)
        self.assertEqual("Unknown Artist", track.artist)
        self.assertEqual("Unknown Artist", track.album_artist)
        self.assertEqual("Unknown Genre", track.genre)
        self.assertEqual((1, 3), (track.disc, track.number))

    def test_artists_fill_in_for_each_other(self):
        only_album_artist = library_index.track_from_tags("a/b/c.flac", {"albumartist": ["X"]}, 1)
        only_artist = library_index.track_from_tags("a/b/c.flac", {"artist": ["Y"]}, 1)
        self.assertEqual("X", only_album_artist.artist)
        self.assertEqual("Y", only_artist.album_artist)

    def test_audiobook_and_podcast_grouping_falls_back_to_book_or_show(self):
        book = library_index.track_from_tags("Audiobooks/Dune/01 - Part 1.mp3", {}, 1.0,
                                             media_type=library_index.MEDIA_AUDIOBOOK)
        loose = library_index.track_from_tags("Audiobooks/Short Story.m4b", {}, 1.0,
                                              media_type=library_index.MEDIA_AUDIOBOOK)
        podcast = library_index.track_from_tags("Podcasts/Daily/01 - Ep.mp3", {}, 1.0,
                                                media_type=library_index.MEDIA_PODCAST)
        self.assertEqual("Dune", book.album)
        self.assertEqual("Short Story", loose.album)
        self.assertEqual("Daily", podcast.album)


class FolderRolesTest(unittest.TestCase):
    def test_keys_fold_ascii_case(self):
        self.assertEqual(library_index.folder_key("Rock"), library_index.folder_key(b"ROCK"))
        self.assertNotEqual(library_index.folder_key("Rock"), library_index.folder_key("Jazz"))

    def test_names_are_read_as_the_player_lists_them(self):
        decomposed = unicodedata.normalize("NFD", "Électro")
        self.assertEqual("Électro".encode(), library_index.name_bytes(decomposed, "darwin"))
        self.assertEqual(decomposed.encode(), library_index.name_bytes(decomposed, "win32"))

    def test_folder_roles_filter_and_assign_media_types(self):
        with tempfile.TemporaryDirectory() as directory:
            card = Path(directory)
            for relative in ("Rock/01.flac", "Jazz/01.flac", "Books/Dune/01.flac",
                             "Shows/Daily/01.flac", "Loose.flac"):
                (card / relative).parent.mkdir(parents=True, exist_ok=True)
                write_silent_flac(card / relative, 1)
            (card / "Jazz" / "Mix.m3u").write_text("01.flac\n", encoding="utf-8")
            roles = library_index.FolderRoles(
                music_all_other=True,
                entries={
                    library_index.folder_key("Jazz"): library_index.FOLDER_ROLE_OFF,
                    library_index.folder_key("Books"): library_index.FOLDER_ROLE_AUDIOBOOKS,
                    library_index.folder_key("Shows"): library_index.FOLDER_ROLE_PODCASTS,
                },
            )
            tracks, playlists, failures = library_index.scan(card, roles)
        self.assertEqual([], failures)
        self.assertEqual([], playlists)
        by_path = {track.path: track.media_type for track in tracks}
        self.assertEqual({
            "Books/Dune/01.flac": library_index.MEDIA_AUDIOBOOK,
            "Loose.flac": library_index.MEDIA_MUSIC,
            "Rock/01.flac": library_index.MEDIA_MUSIC,
            "Shows/Daily/01.flac": library_index.MEDIA_PODCAST,
        }, by_path)

    def test_whitelist_mode_ignores_unlisted_folders_and_root_files(self):
        with tempfile.TemporaryDirectory() as directory:
            card = Path(directory)
            for relative in ("Rock/01.flac", "Other/01.flac", "Loose.flac"):
                (card / relative).parent.mkdir(parents=True, exist_ok=True)
                write_silent_flac(card / relative, 1)
            roles = library_index.FolderRoles(
                music_all_other=False,
                entries={library_index.folder_key("Rock"): library_index.FOLDER_ROLE_MUSIC},
            )
            tracks, _, failures = library_index.scan(card, roles)
        self.assertEqual([], failures)
        self.assertEqual(["Rock/01.flac"], [track.path for track in tracks])


class BuildLibraryTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.library = library_index.build_library(SAMPLE_TRACKS)

    def album_titles(self, indices):
        return [self.library.albums[index].title for index in indices]

    def test_albums_are_sorted_by_title(self):
        titles = [album.title for album in self.library.albums]
        self.assertEqual(["Back In Black", "The Best of Something", "High Voltage", "Homogenic",
                          "This Won't Be The Last Time"], titles)

    def test_album_tracks_are_contiguous_and_in_track_order(self):
        album = self.library.albums[0]
        tracks = self.library.tracks[album.first_track:album.first_track + album.track_count]
        self.assertEqual(["Hells Bells", "Shoot to Thrill"], [track.title for track in tracks])

    def test_artists_are_sorted_and_list_albums_chronologically(self):
        names = [artist.name for artist in self.library.artists]
        self.assertEqual(["AC/DC", "acloudyskye", "The Beatles", "Björk"], names)
        bjork = self.library.artists[3]
        self.assertEqual(["Homogenic", "The Best of Something"], self.album_titles(bjork.albums))
        self.assertEqual(["High Voltage", "Back In Black"],
                         self.album_titles(self.library.artists[0].albums))

    def test_album_artists_group_compilations(self):
        names = [group.name for group in self.library.album_artists]
        self.assertEqual(["AC/DC", "acloudyskye", "Björk", "Various Artists"], names)

    def test_genres_include_unknown_genre(self):
        names = [genre.name for genre in self.library.genres]
        self.assertEqual(["Electronic", "Metal", "Pop", "Unknown Genre"], names)
        self.assertEqual(["Back In Black", "High Voltage"],
                         self.album_titles(self.library.genres[1].albums))

    def test_title_order_sorts_all_songs(self):
        titles = [self.library.tracks[index].title for index in self.library.title_order]
        self.assertEqual(["Army of Me", "Hells Bells", "Help!", "Hunter",
                          "It's a Long Way to the Top", "Jóga", "Shoot to Thrill", "Shoots"],
                         titles)


def guessed_track(path, artist, album):
    return library_index.TrackInfo(path=path, title="Song", artist=artist, album_artist=artist,
                                   album=album, genre="Pop", year=2025, disc=1, number=1,
                                   duration_ms=1000, album_artist_guessed=True)


class GuessedAlbumArtistTest(unittest.TestCase):
    def album_artists_of(self, tracks):
        library = library_index.build_library(tracks)
        return [(album.title, library.album_artists[album.album_artist].name, album.track_count)
                for album in library.albums]

    def test_a_missing_album_artist_tag_is_marked(self):
        untagged = library_index.track_from_tags("a/b/c.flac", {"artist": ["Y"]}, 1)
        tagged = library_index.track_from_tags("a/b/c.flac", {"albumartist": ["X"]}, 1)
        self.assertTrue(untagged.album_artist_guessed)
        self.assertFalse(tagged.album_artist_guessed)

    def test_a_featured_artist_stays_with_the_album(self):
        albums = self.album_artists_of([
            guessed_track("W/Hurry Up Tomorrow/01.flac", "The Weeknd & Justice",
                          "Hurry Up Tomorrow"),
            guessed_track("W/Hurry Up Tomorrow/02.flac", "The Weeknd", "Hurry Up Tomorrow"),
            guessed_track("W/Hurry Up Tomorrow/03.flac", "The Weeknd", "Hurry Up Tomorrow"),
        ])
        self.assertEqual([("Hurry Up Tomorrow", "The Weeknd", 3)], albums)

    def test_a_split_or_compilation_uses_various_artists(self):
        split = self.album_artists_of([
            guessed_track("D/Split/01.flac", "Second", "Split"),
            guessed_track("D/Split/02.flac", "First", "Split"),
        ])
        self.assertEqual([("Split", "Various Artists", 2)], split)
        compilation = self.album_artists_of([
            guessed_track("OST/Mix/01.flac", "Alpha", "Mix"),
            guessed_track("OST/Mix/02.flac", "Alpha", "Mix"),
            guessed_track("OST/Mix/03.flac", "Beta", "Mix"),
            guessed_track("OST/Mix/04.flac", "Gamma", "Mix"),
        ])
        self.assertEqual([("Mix", "Various Artists", 4)], compilation)

    def test_other_folders_keep_their_albums(self):
        albums = self.album_artists_of([
            guessed_track("A/Same Name/01.flac", "Alpha", "Same Name"),
            guessed_track("B/Same Name/01.flac", "Beta", "Same Name"),
        ])
        self.assertEqual(2, len(albums))


def typed_track(path, title, artist, album, media_type):
    return library_index.TrackInfo(path=path, title=title, artist=artist, album_artist=artist,
                                   album=album, genre="Rock", year=0, disc=1, number=1,
                                   duration_ms=1000, media_type=media_type)


class MediaTypePartitionTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.library = library_index.build_library([
            typed_track("Audiobooks/Book/01 Chapter.mp3", "Chapter", "Narrator", "Book",
                        library_index.MEDIA_AUDIOBOOK),
            typed_track("Music/Song.mp3", "Song", "Narrator", "Book", library_index.MEDIA_MUSIC),
            typed_track("Podcasts/Show/Episode.mp3", "Episode", "Host", "Show",
                        library_index.MEDIA_PODCAST),
        ])
        cls.data = library_index.encode_library(cls.library)

    def test_media_types_partition_music_then_audiobooks_then_podcasts(self):
        self.assertEqual(["Song", "Chapter", "Episode"],
                         [track.title for track in self.library.tracks])
        self.assertEqual(["Book", "Book", "Show"], [album.title for album in self.library.albums])
        self.assertEqual(["Narrator", "Narrator", "Host"],
                         [artist.name for artist in self.library.artists])
        self.assertEqual([0], self.library.artists[0].albums)

    def test_the_header_records_per_type_counts(self):
        for section in range(6):
            counts = SECTION_ENTRY.unpack_from(self.data, 8 + section * SECTION_ENTRY.size)[4:7]
            self.assertEqual((1, 1, 1), counts)


class ChapterCountTest(unittest.TestCase):
    def test_a_books_chapter_count_reaches_its_track_record(self):
        book = typed_track("Audiobooks/Book.m4b", "Book", "Reader", "Book",
                           library_index.MEDIA_AUDIOBOOK)
        book.chapters = 13
        song = typed_track("Rock/Song.m4a", "Song", "Band", "Record", library_index.MEDIA_MUSIC)
        library = library_index.build_library([book, song])
        data = library_index.encode_library(library)
        offset = SECTION_ENTRY.unpack_from(data, 8)[0]
        records = [TRACK_RECORD.unpack_from(data, offset + number * TRACK_RECORD.size)
                   for number in range(2)]
        self.assertEqual([(0, 0), (1, 13)], [(record[8], record[9]) for record in records])


class EncodeLibraryTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.library = library_index.build_library(SAMPLE_TRACKS)
        cls.data = library_index.encode_library(cls.library)

    def section(self, number):
        return SECTION_ENTRY.unpack_from(self.data, 8 + number * SECTION_ENTRY.size)

    def string_at(self, offset):
        strings_offset = self.section(8)[0]
        start = strings_offset + offset
        return self.data[start:self.data.index(b"\0", start)].decode("utf-8")

    def test_the_header_identifies_rplb_and_crc32(self):
        magic, version, flags, sections = library_index.HEADER_PREFIX.unpack_from(self.data, 0)
        self.assertEqual((b"RPLB", 1, 0, 12), (magic, version, flags, sections))
        self.assertEqual(HEADER_SIZE, self.section(0)[0])
        stored = struct.unpack_from("<I", self.data, HEADER_SIZE - 4)[0]
        self.assertEqual(library_index.crc32_ieee(self.data[:HEADER_SIZE - 4]), stored)

    def test_sections_declare_their_counts_and_record_sizes(self):
        expected = [(8, 28), (5, 24), (4, 12), (4, 12), (4, 12)]
        for number, (count, size) in enumerate(expected):
            _, actual_count, actual_size, _, _, _, _ = self.section(number)
            self.assertEqual((count, size), (actual_count, actual_size))

    def test_track_records_round_trip(self):
        offset = self.section(0)[0]
        fields = TRACK_RECORD.unpack_from(self.data, offset)
        self.assertEqual("Hells Bells", self.string_at(fields[0]))
        self.assertEqual("AC DC/Back In Black/1-01 - Hells Bells.flac", self.string_at(fields[1]))
        self.assertEqual((0, 0, 1), (fields[2], fields[3], fields[4]))
        self.assertEqual((60000, 1, 1, 0, 0), (fields[5], fields[6], fields[7], fields[8], fields[9]))

    def test_album_records_round_trip(self):
        fields = ALBUM_RECORD.unpack_from(self.data, self.section(1)[0] + ALBUM_RECORD.size)
        self.assertEqual("The Best of Something", self.string_at(fields[0]))
        self.assertEqual((3, 2, 2001, 0), (fields[1], fields[2], fields[5], fields[6]))

    def test_group_links_point_at_albums(self):
        links_offset = self.section(7)[0]
        name, first_link, count = GROUP_RECORD.unpack_from(
            self.data, self.section(2)[0] + 3 * GROUP_RECORD.size)
        self.assertEqual("Björk", self.string_at(name))
        albums = struct.unpack_from(f"<{count}I", self.data, links_offset + 4 * first_link)
        self.assertEqual((3, 1), albums)

    def test_strings_are_stored_once(self):
        strings_offset, strings_size, _, _, _, _, _ = self.section(8)
        blob = self.data[strings_offset:strings_offset + strings_size]
        self.assertEqual(0, blob[0])
        self.assertEqual(1, blob.count(b"\0AC/DC\0"))


class PlaylistParsingTest(unittest.TestCase):
    def test_entries_skip_comments_and_blank_lines(self):
        text = "#EXTM3U\n#EXTINF:312,AC/DC - Hells Bells\nA/B/one.flac\n\n  A/B/two.flac  \n"
        self.assertEqual(["A/B/one.flac", "A/B/two.flac"], library_index.parse_m3u(text))

    def test_utf8_with_a_byte_order_mark_is_decoded(self):
        data = "\ufeffBjörk/Homogenic/01 - Hunter.flac\n".encode("utf-8")
        self.assertEqual("Björk/Homogenic/01 - Hunter.flac\n", library_index.decode_playlist(data))

    def test_windows_1252_is_the_fallback(self):
        data = "Björk\\Homogenic\\01 - Hunter.flac".encode("cp1252")
        self.assertEqual("Björk\\Homogenic\\01 - Hunter.flac", library_index.decode_playlist(data))


class PlaylistResolutionTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.paths = library_index.PathIndex([track.path for track in SAMPLE_TRACKS])

    def resolve(self, entry, playlist_folder="Playlists"):
        index = self.paths.resolve(entry, playlist_folder)
        return SAMPLE_TRACKS[index].title if index is not None else None

    def test_paths_relative_to_the_playlist_resolve(self):
        self.assertEqual("Hells Bells",
                         self.resolve("../AC DC/Back In Black/1-01 - Hells Bells.flac"))

    def test_paths_relative_to_the_music_root_resolve(self):
        self.assertEqual("Hunter", self.resolve("Björk/Homogenic/01 - Hunter.flac"))

    def test_absolute_windows_paths_resolve_by_their_ending(self):
        entry = "C:\\Users\\Me\\Music\\AC DC\\Back In Black\\1-01 - Hells Bells.flac"
        self.assertEqual("Hells Bells", self.resolve(entry))

    def test_matching_ignores_case(self):
        self.assertEqual("Hunter", self.resolve("björk/HOMOGENIC/01 - hunter.FLAC"))

    def test_unknown_files_do_not_resolve(self):
        self.assertIsNone(self.resolve("Nobody/Nothing/01 - Silence.flac"))
        self.assertIsNone(self.resolve("http://radio.example/stream"))


class PlaylistLibraryTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        playlists = [
            library_index.RawPlaylist("Road Trip", "Playlists",
                                      ["../acloudyskye/This Won't Be The Last Time/01 - Shoots.flac",
                                       "../AC DC/Back In Black/1-01 - Hells Bells.flac",
                                       "../Missing/Gone.flac"]),
            library_index.RawPlaylist("Calm", "", ["Björk/Homogenic/02 - Jóga.flac"]),
        ]
        cls.library = library_index.build_library(SAMPLE_TRACKS, playlists)
        cls.data = library_index.encode_library(cls.library)

    def test_playlists_are_sorted_by_name(self):
        self.assertEqual(["Calm", "Road Trip"], [playlist.name for playlist in self.library.playlists])

    def test_playlists_keep_their_resolved_order_and_drop_unknown_entries(self):
        road_trip = self.library.playlists[1]
        self.assertEqual(["Shoots", "Hells Bells"],
                         [self.library.tracks[index].title for index in road_trip.tracks])
        self.assertEqual(1, road_trip.unresolved)

    def test_playlists_are_encoded_with_their_tracks(self):
        offset, count, size, _, _, _, _ = SECTION_ENTRY.unpack_from(
            self.data, 8 + 6 * SECTION_ENTRY.size)
        self.assertEqual((2, 12), (count, size))
        links_offset = SECTION_ENTRY.unpack_from(self.data, 8 + 7 * SECTION_ENTRY.size)[0]
        _, first_link, track_count = GROUP_RECORD.unpack_from(self.data, offset + GROUP_RECORD.size)
        tracks = struct.unpack_from(f"<{track_count}I", self.data, links_offset + 4 * first_link)
        self.assertEqual(["Shoots", "Hells Bells"], [self.library.tracks[index].title for index in tracks])


class ReadTrackTest(unittest.TestCase):
    def test_tags_and_duration_are_read_from_a_flac_file(self):
        from mutagen.flac import FLAC
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            path = root / "Artist" / "Album" / "01 - Song.flac"
            path.parent.mkdir(parents=True)
            write_silent_flac(path, 3)
            audio = FLAC(path)
            audio["title"] = "Tagged Title"
            audio["artist"] = "Tagged Artist"
            audio.save()
            track = library_index.read_track(root, path)
        self.assertEqual("Artist/Album/01 - Song.flac", track.path)
        self.assertEqual(("Tagged Title", "Tagged Artist"), (track.title, track.artist))
        self.assertEqual(3000, track.duration_ms)

    def test_a_qoa_file_without_a_valid_header_is_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            path = root / "bad.qoa"
            path.write_bytes(b"qoaf" + bytes(12))
            with self.assertRaises(ValueError):
                library_index.read_track(root, path)

    def test_a_qoa_file_has_no_tags_and_takes_its_length_from_the_header(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            path = root / "Artist" / "Album" / "01 - Song.QOA"
            path.parent.mkdir(parents=True)
            frame_header = (2 << 56) | (44100 << 32) | (5120 << 16) | 4136
            path.write_bytes(b"qoaf" + struct.pack(">I", 44100) +
                             struct.pack(">Q", frame_header) + bytes(4128))
            track = library_index.read_track(root, path)
        self.assertEqual("Artist/Album/01 - Song.QOA", track.path)
        self.assertEqual("Song", track.title)
        self.assertEqual(("Unknown Artist", "Album"), (track.artist, track.album))
        self.assertEqual(1000, track.duration_ms)


class UnicodeFormTest(unittest.TestCase):
    def test_decomposed_file_names_are_stored_composed(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            path = root / "Sigur Ro\u0301s" / "A\u0301gætis byrjun" / "01 Intro.flac"
            path.parent.mkdir(parents=True)
            write_silent_flac(path, 1)
            track = library_index.read_track(root, path)
        self.assertEqual("Sigur R\u00f3s/\u00c1gætis byrjun/01 Intro.flac", track.path)
        self.assertTrue(unicodedata.is_normalized("NFC", track.path))

    def test_decomposed_tags_are_stored_composed(self):
        from mutagen.flac import FLAC
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            path = root / "song.flac"
            write_silent_flac(path, 1)
            audio = FLAC(path)
            audio["artist"] = "Bjo\u0308rk"
            audio.save()
            track = library_index.read_track(root, path)
        self.assertEqual("Bj\u00f6rk", track.artist)

    def test_invisible_marks_are_dropped_and_windows_1252_bytes_mapped(self):
        self.assertEqual("Title", library_index.tag_text("Title\ufeff"))
        self.assertEqual("AB", library_index.tag_text("A\u200bB\x01"))
        self.assertEqual("It\u2019s \u2026", library_index.tag_text("It\x92s \x85"))
        self.assertEqual("Tab\tkept", library_index.tag_text("Tab\tkept"))

    def test_odd_spaces_become_plain_spaces(self):
        self.assertEqual(" A B C D E F ", library_index.tag_text(
            "\u2003A\u2002B\u202fC\u205fD\u200aE\u2028F\u2009"))
        self.assertEqual("x y", library_index.tag_text("x\u2000y"))
        self.assertEqual("\u5468\u2027\u502b", library_index.tag_text("\u5468\u2027\u502b"))

    def test_decomposed_playlist_entries_and_folders_are_composed(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            path = root / "Lists Ro\u0301s" / "mix.m3u"
            path.parent.mkdir()
            path.write_text("Bjo\u0308rk/Homogenic/01 - Hunter.flac\n", encoding="utf-8")
            playlist = library_index.read_playlist(root, path)
        self.assertEqual("Lists R\u00f3s", playlist.folder)
        self.assertEqual(["Bj\u00f6rk/Homogenic/01 - Hunter.flac"], playlist.entries)


class HiddenEntriesTest(unittest.TestCase):
    def test_windows_and_mac_hidden_stat_flags_are_detected(self):
        class FakeStat:
            def __init__(self, attrs=0, flags=0):
                self.st_file_attributes = attrs
                self.st_flags = flags

        self.assertFalse(library_index.is_hidden_stat(FakeStat()))
        self.assertTrue(library_index.is_hidden_stat(FakeStat(attrs=0x2)))
        self.assertTrue(library_index.is_hidden_stat(FakeStat(flags=0x8000)))

    def test_hidden_files_and_folders_are_skipped_everywhere(self):
        from unittest import mock
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            shown = root / "Music" / "shown.flac"
            secret_file = root / "Music" / "secret.flac"
            secret_dir_track = root / "Secret" / "inside.flac"
            hidden_books = root / "Audiobooks"
            shown.parent.mkdir(parents=True)
            secret_dir_track.parent.mkdir(parents=True)
            hidden_books.mkdir()
            shown.write_bytes(b"a")
            secret_file.write_bytes(b"b")
            secret_dir_track.write_bytes(b"c")
            hidden_inodes = {
                secret_file.lstat().st_ino,
                secret_dir_track.parent.lstat().st_ino,
                hidden_books.lstat().st_ino,
            }

            def fake_hidden(info):
                return getattr(info, "st_ino", None) in hidden_inodes

            with mock.patch.object(library_index, "is_hidden_stat", side_effect=fake_hidden):
                found = list(library_index.visible_files(root, library_index.AUDIO_SUFFIXES))
                roles = library_index.seed_folder_roles(root)
            self.assertEqual([shown], found)
            self.assertEqual({}, roles.entries)


if __name__ == "__main__":
    unittest.main()
