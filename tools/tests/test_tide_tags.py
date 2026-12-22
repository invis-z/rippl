import io
import struct
import unittest
from pathlib import Path

from tide_fixture import TAGS, CardTest, silent_flac

from tide import card, library, skim, tags

FULL = {"title": "Svefn-g-englar ✓", "artist": "Sigur Rós", "album_artist": "Sigur Rós & Friends",
        "album": "Ágætis byrjun", "genre": "Post-Rock", "year": 1999, "disc": 1, "number": 4,
        "chapters": 0}
EXPECTED = {
    "tagged.flac": FULL | {"duration_ms": 1000},
    "tagged.ogg": FULL | {"duration_ms": 1001},
    "id3v24.mp3": FULL | {"duration_ms": 1045},
    "id3v23_vbr.mp3": FULL | {"genre": "Rock", "duration_ms": 1032},
    "aac.m4a": FULL | {"duration_ms": 1023},
    "alac.m4a": FULL | {"duration_ms": 1000},
    "chapters.m4b": FULL | {"duration_ms": 3023, "chapters": 3},
    "tagged.wav": FULL | {"duration_ms": 1000},
    "tagged.wma": FULL | {"duration_ms": 1000},
    "tagged.ape": FULL | {"duration_ms": 3442},
    "tagged.dsf": FULL | {"duration_ms": 100},
    "tagged.dff": FULL | {"duration_ms": 100},
    "id3v1_no_xing.mp3": {"title": "Old Song", "artist": "Old Artist", "album_artist": "Old Artist",
                          "album": "Old Album", "genre": "Rock", "year": 1987, "disc": 1,
                          "number": 7, "duration_ms": 947},
    "untagged.flac": {"title": "untagged", "artist": "Unknown Artist", "album": "tags",
                      "album_artist": "Unknown Artist", "genre": "Unknown Genre", "year": 0,
                      "disc": 1, "number": 0, "duration_ms": 1000},
}


class ReadTrackTest(CardTest):
    def test_every_format_gives_its_tags_and_duration(self):
        for name, expected in EXPECTED.items():
            track = tags.read_track(TAGS / name, f"tags/{name}")
            with self.subTest(name=name):
                self.assertEqual(expected, {field: getattr(track, field) for field in expected})
                self.assertIn(Path(name).suffix.encode(), card.AUDIO_SUFFIXES)

    def test_a_qoa_file_takes_everything_from_its_name_and_header(self):
        path = self.root / "01 - Song.QOA"
        path.write_bytes(b"qoaf" + struct.pack(">IQ", 44100, 2 << 56 | 44100 << 32))
        track = tags.read_track(path, "Artist/Album/01 - Song.QOA")
        self.assertEqual(("Song", "Album", 1, 1000),
                         (track.title, track.album, track.number, track.duration_ms))
        path.write_bytes(b"qoaf" + bytes(12))
        self.assertRaises(ValueError, tags.read_track, path, "x.qoa")

    def test_decomposed_names_and_tags_are_composed(self):
        from mutagen.flac import FLAC
        path = silent_flac(self.root / "song.flac")
        audio = FLAC(path)
        audio["artist"] = "Bjo\u0308rk"
        audio.save()
        track = tags.read_track(path, "Ro\u0301s/song.flac")
        self.assertEqual(("R\u00f3s/song.flac", "Bj\u00f6rk"), (track.path, track.artist))


class FieldsTest(unittest.TestCase):
    def test_missing_tags_come_from_the_path(self):
        track = tags.track_from("Artist/Some Album/1-03 - A Song.flac", {}, 1)
        self.assertEqual(("A Song", "Some Album", "Unknown Artist", "Unknown Genre", 1, 3, True),
                         (track.title, track.album, track.artist, track.genre, track.disc,
                          track.number, track.album_artist_guessed))

    def test_numbers_leave_the_name_when_they_lead_it(self):
        for stem, parts in (("1-07 - Get It Hot", (1, 7, "Get It Hot")), ("07 - Shoots", (0, 7, "Shoots")),
                            ("07. Shoots", (0, 7, "Shoots")), ("Intro", (0, 0, "Intro")),
                            ("1999", (0, 0, "1999"))):
            self.assertEqual(parts, tags.name_parts(stem))

    def test_tags_take_their_leading_number_or_year(self):
        track = tags.track_from("a/b/c.flac", {"tracknumber": "7/10", "discnumber": "x",
                                              "date": "1980-08-01"}, 1)
        self.assertEqual((7, 1, 1980), (track.number, track.disc, track.year))

    def test_the_artists_fill_in_for_each_other(self):
        self.assertEqual("X", tags.track_from("a/b.flac", {"albumartist": "X"}, 1).artist)
        self.assertEqual("Y", tags.track_from("a/b.flac", {"artist": "Y"}, 1).album_artist)

    def test_an_album_version_follows_the_album(self):
        fields = {"album": "Abbey Road", "albumversion": "2019 Remix"}
        self.assertEqual("Abbey Road (2019 Remix)", tags.track_from("a/b.flac", fields, 1).album)
        self.assertEqual("a", tags.track_from("a/b.flac", {"albumversion": "Live"}, 1).album)

    def test_books_and_shows_are_named_by_their_folder(self):
        for path, kind, album in (("Audiobooks/Dune/CD 1/01.mp3", library.AUDIOBOOK, "Dune"),
                                  ("Audiobooks/Short Story.m4b", library.AUDIOBOOK, "Short Story"),
                                  ("Podcasts/Daily/01.mp3", library.PODCAST, "Daily")):
            self.assertEqual(album, tags.track_from(path, {}, 1, kind=kind).album)

    def test_invisible_marks_go_and_odd_characters_are_repaired(self):
        for text, cleaned in (("Title\ufeff", "Title"), ("A\u200bB\x01", "AB"),
                              ("It\x92s \x85", "It\u2019s \u2026"), ("Tab\tkept", "Tab\tkept"),
                              ("\u2003A\u2002B\u202fC", "A B C"), ("\u5468\u2027", "\u5468\u2027")):
            self.assertEqual(cleaned, tags.clean(text))


class PlaylistFileTest(CardTest):
    def read(self, data, relative="Lists/mix.m3u"):
        path = self.root / "mix.m3u"
        path.write_bytes(data)
        return tags.read_playlist(path, relative)

    def test_comments_and_blank_lines_are_skipped(self):
        playlist = self.read(b"#EXTM3U\n#EXTINF:1,x\nA/one.flac\n\n  B/two.flac  \n")
        self.assertEqual(library.PlaylistFile("mix", "Lists", ["A/one.flac", "B/two.flac"]), playlist)
        self.assertEqual("", self.read(b"", "mix.m3u").folder)

    def test_utf_8_and_windows_1252_are_read(self):
        for data in ("\ufeffBjörk.flac".encode(), "Björk.flac".encode("cp1252"),
                     "Bjo\u0308rk.flac".encode()):
            self.assertEqual(["Björk.flac"], self.read(data).entries)


class SkimTest(unittest.TestCase):
    def test_pictures_and_padding_are_the_only_holes(self):
        for name, hole in (("tagged.flac", (292, 926)), ("id3v24.mp3", (226, 874))):
            with open(TAGS / name, "rb") as file:
                self.assertIn(hole, skim.picture_holes(file))
        padded = b"fLaC\0\0\0\x22" + bytes(34) + b"\x81\0\0\x64" + bytes(100)
        self.assertEqual([(46, 146)], skim.picture_holes(io.BytesIO(padded)))
        self.assertEqual([], skim.picture_holes(io.BytesIO(b"RIFF" + bytes(64))))
        whole = b"ID3\x04\0\x80\0\0\0\x0eAPIC\0\0\0\x04\0\0data"
        self.assertEqual([], skim.picture_holes(io.BytesIO(whole)))

    def test_holes_read_as_zeros_and_the_rest_as_the_file(self):
        path = TAGS / "id3v24.mp3"
        whole = path.read_bytes()
        with skim.SkimmedFile(path) as file:
            data = file.read()
            self.assertEqual(len(whole) - 648, file.bytes_read)
        self.assertEqual(whole[:226] + bytes(648) + whole[874:], data)


if __name__ == "__main__":
    unittest.main()
