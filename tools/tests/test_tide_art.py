import base64
import io
import shutil
import struct
import unittest
from types import SimpleNamespace

from PIL import Image
from tide_fixture import (BLUE, FAT32, FIXTURES, GREEN, RED, TAGS, CardTest, add_picture,
                          ogg_picture, picture, silent_flac)

from tag_fixture import cover_jpeg
from tide import art
from tide.hashes import fnv32

SONG = "Artist/Album/01 - Song.flac"


def stamp(path, *numbers):
    return fnv32(struct.pack("<III", *numbers), fnv32(path))


class FindTest(CardTest):
    def setUp(self):
        super().setUp()
        self.song = silent_flac(self.root / SONG)
        self.album = self.song.parent

    def find(self, *tracks):
        return art.find(self.root, tracks or (SONG,), FAT32)

    def color(self, *tracks):
        return Image.open(io.BytesIO(self.find(*tracks).data)).convert("RGB").getpixel((0, 0))

    def test_a_front_cover_wins_over_other_pictures(self):
        self.assertIsNone(self.find())
        add_picture(self.song, picture(GREEN), 0)
        self.assertEqual(GREEN, self.color())
        add_picture(self.song, picture(RED), 3)
        self.assertEqual(RED, self.color())

    def test_a_later_track_wins_over_a_file_but_only_four_are_read(self):
        (self.album / "Cover.PNG").write_bytes(picture(BLUE))
        tracks = [SONG] + [f"Artist/Album/0{number}.flac" for number in range(2, 6)]
        for track in tracks[1:]:
            silent_flac(self.root / track)
        add_picture(self.root / tracks[4], picture(RED))
        self.assertEqual(BLUE, self.color(*tracks))
        add_picture(self.root / tracks[3], picture(GREEN))
        self.assertEqual(GREEN, self.color(*tracks))

    def test_files_go_by_name_then_by_their_bytes(self):
        for name, color in (("front.png", GREEN), ("folder.png", BLUE), ("Folder.png", RED),
                            ("covers.png", GREEN)):
            (self.album / name).write_bytes(picture(color))
        if len(list(self.album.glob("*older.png"))) < 2:
            self.skipTest("the file system folds case")
        self.assertEqual(RED, self.color())

    def test_an_empty_picture_and_a_missing_track_count_as_none(self):
        add_picture(self.song, b"")
        (self.album / "cover.png").write_bytes(picture(BLUE))
        self.assertEqual(BLUE, self.color("Artist/Album/gone.flac", SONG))

    def test_a_stamp_covers_what_the_player_hashes(self):
        image = self.album / "cover.png"
        image.write_bytes(picture(BLUE))
        info = image.stat()
        self.assertEqual(stamp(b"/Artist/Album/cover.png", info.st_size, FAT32.stamp(info), 2),
                         self.find().stamp)
        shutil.copy(image, self.root)
        silent_flac(self.root / "Top.flac")
        info = (self.root / "cover.png").stat()
        self.assertEqual(stamp(b"/cover.png", info.st_size, FAT32.stamp(info), 2),
                         self.find("Top.flac").stamp)
        add_picture(self.song, picture(RED))
        self.assertEqual(stamp(b"/" + SONG.encode(), self.song.stat().st_size, len(picture(RED)), 1),
                         self.find().stamp)


class PicturesTest(CardTest):
    def test_every_format_gives_its_front_cover(self):
        for path in (*(TAGS / name for name in ("tagged.flac", "id3v24.mp3", "aac.m4a", "alac.m4a",
                                                "tagged.ape", "tagged.wma", "tagged.ogg")),
                     FIXTURES / "opus" / "tagged.opus"):
            with self.subTest(path=path.name):
                self.assertEqual([(3, cover_jpeg())], art.pictures_in(path))

    def test_damaged_ogg_pictures_are_skipped(self):
        from mutagen.oggopus import OggOpus
        path = self.root / "song.opus"
        shutil.copyfile(FIXTURES / "opus" / "tagged.opus", path)
        audio = OggOpus(path)
        audio["metadata_block_picture"] = ["not base64!", ogg_picture(picture(GREEN), 4),
                                          base64.b64encode(b"short").decode(),
                                          ogg_picture(picture(RED))]
        audio.save()
        self.assertEqual([(4, picture(GREEN)), (3, picture(RED))], art.pictures_in(path))

    def test_wma_pictures_skip_their_type_and_description(self):
        def pictures(data):
            return list(art.asf_pictures({"WM/Picture": [SimpleNamespace(value=data)]}))
        texts = "image/png".encode("utf-16-le") + b"\0\0" + "x".encode("utf-16-le") + b"\0\0"
        self.assertEqual([(4, b"png")], pictures(struct.pack("<BI", 4, 3) + texts + b"png"))
        self.assertEqual([], pictures(struct.pack("<BI", 3, 99) + texts))
        self.assertEqual([], pictures(b"\3"))


class PixelsTest(unittest.TestCase):
    def test_colors_are_rgb565(self):
        for color, value in ((RED, 0xF800), (GREEN, 0x07E0), (BLUE, 0x001F)):
            self.assertEqual(struct.pack("<H", value),
                             art.pixels(Image.new("RGB", (4, 4), color), 1))

    def test_the_middle_of_a_wide_picture_is_kept(self):
        image = Image.new("RGB", (30, 10), BLUE)
        image.paste(RED, (10, 0, 20, 10))
        self.assertEqual(struct.pack("<H", 0xF800) * 16, art.pixels(image, 4))

    def test_a_picture_that_cannot_be_opened_gives_no_cover(self):
        self.assertIsNone(art.cover(art.Art(b"not a picture", 1)))


if __name__ == "__main__":
    unittest.main()
