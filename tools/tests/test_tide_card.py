import os
import unicodedata
import unittest
from datetime import UTC, datetime
from types import SimpleNamespace
from unittest import mock

from tide_fixture import EXFAT, FAT32, CardTest, silent_flac

from tide import card
from tide.card import AUDIOBOOKS, MUSIC, OFF, Entry, Roles, Volume
from tide.hashes import path_id

EVERYTHING = Roles(True, {})
PLAYERS_TREE = (("/", "Rock", True, 0, 1), ("/Rock", "Álbum", True, 0, 2),
                ("/Rock/Álbum", "01.flac", False, 31000000, 100),
                ("/Rock/Álbum", "Cover.JPG", False, 80000, 102),
                ("/Rock/Álbum", "notes.txt", False, 9, 103),
                ("/", "Books", True, 0, 3), ("/Books", "One.m4b", False, 4000, 104),
                ("/", "Mix.m3u8", False, 400, 105), ("/", "System Volume Information", True, 0, 4))
PLAYERS_NUMBERS = (3411820533, 3414444162, 7)


def fingerprint(tree, roles=EVERYTHING):
    def listing(folder, volume):
        return [Entry(name.encode(), directory, size, modified, f"{folder.rstrip('/')}/{name}")
                for parent, name, directory, size, modified in tree if parent == folder]
    return card.fingerprint("/", FAT32, roles, listing)


def nested(depth):
    return [("/" + "/".join(["d"] * level), "d", True, 0, 1) for level in range(depth)]


class FingerprintTest(CardTest):
    def test_it_is_the_players(self):
        roles = Roles(True, {path_id("Books"): AUDIOBOOKS})
        self.assertEqual(PLAYERS_NUMBERS, fingerprint(PLAYERS_TREE, roles))

    def test_any_name_size_or_time_changes_it(self):
        before = fingerprint(PLAYERS_TREE)
        for place, change in ((1, "02.flac"), (3, 7), (4, 7)):
            tree = [list(entry) for entry in PLAYERS_TREE]
            tree[2][place] = change
            self.assertNotEqual(before, fingerprint(tree))

    def test_roles_change_it_and_folders_that_are_off_vanish(self):
        without = [entry for entry in PLAYERS_TREE if "Books" not in entry[0] + entry[1]]
        key = path_id("books")
        self.assertEqual(fingerprint(without), fingerprint(PLAYERS_TREE, Roles(True, {key: OFF})))
        self.assertNotEqual(fingerprint(PLAYERS_TREE),
                            fingerprint(PLAYERS_TREE, Roles(True, {key: AUDIOBOOKS})))
        self.assertEqual(2, fingerprint(PLAYERS_TREE, Roles(False, {key: MUSIC})).entries)

    def test_folders_deeper_than_the_player_goes_give_none(self):
        self.assertIsNotNone(fingerprint(nested(card.MAX_DEPTH - 1)))
        self.assertIsNone(fingerprint(nested(card.MAX_DEPTH)))
        self.assertIsNotNone(fingerprint([("/", "a" * 1022, True, 0, 1)]))
        self.assertIsNone(fingerprint([("/", "a" * 1023, True, 0, 1)]))

    def test_the_counted_names_are_the_players(self):
        for name, counted in (("a.FLAC", True), ("a.m3u8", True), ("Folder.jpeg", True),
                              ("covers.jpg", False), ("folder.gif", False), ("a.aac", False),
                              ("a.flac.txt", False)):
            self.assertEqual(counted, card.counts(Entry(name.encode(), False, 0, 0, "")), name)


class VolumeTest(unittest.TestCase):
    MOMENT = datetime(2026, 7, 11, 13, 32, 22, tzinfo=UTC)

    def info(self, moment=MOMENT, extra=0):
        return SimpleNamespace(st_mtime_ns=int(moment.timestamp()) * 10 ** 9 + extra)

    def test_fat_times_pack_as_on_the_card(self):
        self.assertEqual((46 << 9 | 7 << 5 | 11) << 16 | 13 << 11 | 32 << 5 | 11,
                         FAT32.stamp(self.info()))
        self.assertEqual(0, FAT32.stamp(self.info(datetime(1970, 1, 1, tzinfo=UTC))))

    def test_exfat_times_are_half_the_seconds_everywhere(self):
        for platform in ("win32", "darwin", "linux"):
            volume = Volume("exFAT", "", platform)
            self.assertEqual(891888371, volume.stamp(self.info(extra=1_990_000_000)))
            self.assertEqual("", volume.caveat)

    def test_linux_mount_options_shift_fat_times(self):
        self.assertEqual(3600, Volume("vfat", "rw,time_offset=60", "linux").offset)

    def test_names_are_bytes_as_the_player_reads_them(self):
        name = "Ältere.m3u"
        apart = unicodedata.normalize("NFD", name)
        self.assertEqual(name.encode(), Volume(platform="darwin").name(apart))
        self.assertEqual(apart.encode(), Volume(platform="win32").name(apart))
        self.assertEqual(b"a\xed\xa0\x80", Volume(platform="win32").name("a\ud800"))


class FilesTest(CardTest):
    def paths(self, roles=EVERYTHING, volume=FAT32):
        found = card.music_files(self.root, volume, roles, card.AUDIO_SUFFIXES)
        return [(file.relative.decode(), file.kind) for file in found]

    def test_files_come_in_the_players_order_with_their_kind(self):
        for path in ("Rock/b.flac", "Rock/A/1.flac", "Books/One/1.flac", "Off/1.flac", "Top.flac",
                     ".hidden/1.flac", "System Volume Information/1.flac"):
            silent_flac(self.root / path)
        roles = Roles(True, {path_id("Books"): AUDIOBOOKS, path_id("Off"): OFF})
        self.assertEqual([("Books/One/1.flac", 1), ("Rock/A/1.flac", 0), ("Rock/b.flac", 0),
                          ("Top.flac", 0)], self.paths(roles))
        self.assertEqual([("Books/One/1.flac", 1)],
                         self.paths(Roles(False, {path_id("Books"): AUDIOBOOKS})))

    def test_hidden_files_and_huge_ones_on_exfat_are_left_out(self):
        silent_flac(self.root / "Song.flac")
        with mock.patch.object(card, "hidden", lambda info: True):
            self.assertEqual([], self.paths())
        self.assertTrue(card.hidden(SimpleNamespace(st_file_attributes=2)))
        self.assertTrue(card.hidden(SimpleNamespace(st_flags=0x8000)))
        with open(self.root / "Song.flac", "r+b") as file:
            file.truncate(card.EXFAT_SIZE_LIMIT)
        self.assertEqual([], self.paths(volume=EXFAT))

    def test_spoken_word_folders_have_their_role_from_the_start(self):
        for name in ("AUDIOBOOKS", "Podcast", "Rock"):
            os.mkdir(self.root / name)
        roles = card.roles_at_first(self.root, FAT32)
        self.assertEqual({path_id("audiobooks"): AUDIOBOOKS, path_id("podcast"): card.PODCASTS},
                         roles.by_key)


if __name__ == "__main__":
    unittest.main()
