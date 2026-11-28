import contextlib
import io
import os
import sys
import tempfile
import unicodedata
import unittest
from datetime import datetime, timezone
from pathlib import Path
from unittest import mock

TOOLS_DIRECTORY = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS_DIRECTORY))

import cover_export
import library_index
from tide import covers as tide_covers
from tide import rippl_format, settings as tide_settings, store as tide_store
from tide import sync as tide_sync
from test_cover_export import image_bytes
from test_library_index import write_silent_flac

FIXED_UTC = tide_sync.CardVolume("FAT32", True, False, 0, "")
EXFAT = tide_sync.CardVolume("exFAT", True, True, 0, "")


class MemoryCard:
    def __init__(self):
        self.nodes = []

    def add(self, parent, name, directory, size, modified):
        self.nodes.append([parent, name, directory, size, modified])

    def node(self, name):
        return next(node for node in self.nodes if node[1] == name)

    def list_folder(self, path):
        if path != "/" and not any(node[0] == path for node in self.nodes):
            return None
        return [tide_sync.CardEntry(name.encode("utf-8"), directory, size, modified,
                                    tide_sync.child_path(parent.encode(), name.encode()).decode())
                for parent, name, directory, size, modified in self.nodes if parent == path]

    def fingerprint(self, roles=None):
        return tide_sync.music_fingerprint(self.list_folder, "/", roles)


def players_test_card():
    card = MemoryCard()
    card.add("/", "AC DC", True, 0, 1)
    card.add("/AC DC", "Back In Black", True, 0, 2)
    card.add("/AC DC/Back In Black", "01 - Hells Bells.flac", False, 31000000, 100)
    card.add("/AC DC/Back In Black", "02 - Shoot to Thrill.flac", False, 29000000, 101)
    card.add("/AC DC/Back In Black", "cover.jpg", False, 80000, 102)
    card.add("/", "Mix.m3u8", False, 400, 3)
    card.add("/", ".rippl", True, 0, 4)
    card.add("/.rippl", "manifest.bin", False, 8192, 5)
    return card


class PlayerFingerprintTest(unittest.TestCase):
    def test_roles_change_the_fingerprint_and_off_folders_disappear(self):
        card = players_test_card()
        before = card.fingerprint()
        card.add("/", "Spoken", True, 0, 20)
        card.add("/Spoken", "Talk.mp3", False, 3000, 21)
        off_roles = library_index.FolderRoles(
            music_all_other=True,
            entries={library_index.folder_key("Spoken"): library_index.FOLDER_ROLE_OFF},
        )
        book_roles = library_index.FolderRoles(
            music_all_other=True,
            entries={library_index.folder_key("Spoken"): library_index.FOLDER_ROLE_AUDIOBOOKS},
        )
        self.assertNotEqual(before, card.fingerprint())
        self.assertEqual(before, card.fingerprint(off_roles))
        self.assertNotEqual(card.fingerprint(), card.fingerprint(book_roles))
        card.add("/AC DC", "Spoken", True, 0, 22)
        card.add("/AC DC/Spoken", "Inner.mp3", False, 3000, 23)
        self.assertNotEqual(before, card.fingerprint(off_roles))

    def test_whitelist_mode_skips_root_files(self):
        card = players_test_card()
        roles = library_index.FolderRoles(
            music_all_other=False,
            entries={library_index.folder_key("AC DC"): library_index.FOLDER_ROLE_MUSIC},
        )
        result = card.fingerprint(roles)
        self.assertTrue(result.complete)
        self.assertEqual(5, result.entries)

    def test_hidden_entries_do_not_count(self):
        card = players_test_card()
        before = card.fingerprint()
        card.add("/", ".fseventsd", True, 0, 9)
        card.add("/.fseventsd", "0000000001", False, 77, 9)
        card.add("/AC DC/Back In Black", "._01 - Hells Bells.flac", False, 4096, 9)
        card.node("manifest.bin")[4] = 999
        self.assertEqual(before, card.fingerprint())

    def test_files_the_library_ignores_do_not_count(self):
        card = players_test_card()
        before = card.fingerprint()
        card.add("/", "probe1.bin", False, 65536, 9)
        card.add("/AC DC/Back In Black", "notes.txt", False, 120, 9)
        card.add("/AC DC/Back In Black", "scan 01.jpg", False, 900000, 9)
        card.add("/", "System Volume Information", True, 0, 9)
        card.add("/System Volume Information", "WPSettings.dat", False, 12, 9)
        self.assertEqual(before, card.fingerprint())

    def test_the_counted_names_are_the_players(self):
        counted = ["a.flac", "a.ogg", "a.opus", "a.mp3", "a.m4a", "a.m4b", "a.wav", "a.wma", "a.ape",
                   "a.dsf", "a.dff", "a.qoa", "A.FLAC", "A.QOA", "b.m3u", "b.M3U8", "Folder.JPG",
                   "front.png", "albumart.jpeg", "cover.png"]
        ignored = ["x.aac", "x.txt", "x.aiff", "x.mp4", "x.flac.txt", "scan 01.jpg",
                   "covers.jpg", "folder.gif"]
        for name in counted:
            self.assertTrue(tide_sync.fingerprint_counts(name.encode(), False), name)
        for name in ignored:
            self.assertFalse(tide_sync.fingerprint_counts(name.encode(), False), name)
        self.assertTrue(tide_sync.fingerprint_counts(b"notes.txt", True))
        self.assertFalse(tide_sync.fingerprint_counts(b"SYSTEM VOLUME INFORMATION", True))

    def test_a_changed_stamp_size_or_name_changes_it(self):
        before = players_test_card().fingerprint()
        for index, field in ((2, 4), (4, 3)):
            card = players_test_card()
            card.nodes[index][field] += 1
            self.assertNotEqual(before, card.fingerprint())
        card = players_test_card()
        card.node("Mix.m3u8")[1] = "Mix 2.m3u8"
        self.assertNotEqual(before, card.fingerprint())

    def test_a_card_deeper_than_the_player_walks_is_incomplete(self):
        card = MemoryCard()
        parent = "/"
        for _ in range(tide_sync.MAX_DEPTH + 1):
            card.add(parent, "d", True, 0, 1)
            parent = tide_sync.child_path(parent.encode(), b"d").decode()
        self.assertFalse(card.fingerprint().complete)

    def test_the_deepest_folder_the_player_walks_is_complete(self):
        card = MemoryCard()
        parent = "/"
        for _ in range(tide_sync.MAX_DEPTH - 1):
            card.add(parent, "d", True, 0, 1)
            parent = tide_sync.child_path(parent.encode(), b"d").decode()
        self.assertTrue(card.fingerprint().complete)

    def test_a_path_longer_than_the_player_holds_is_incomplete(self):
        card = MemoryCard()
        card.add("/", "a" * 1022, True, 0, 1)
        self.assertTrue(card.fingerprint().complete)
        card = MemoryCard()
        card.add("/", "a" * 1023, True, 0, 1)
        self.assertFalse(card.fingerprint().complete)

    def test_a_card_without_a_root_is_incomplete(self):
        self.assertFalse(tide_sync.music_fingerprint(lambda location: None, "/").complete)


class StampTest(unittest.TestCase):
    def test_dates_and_times_pack_like_a_fat_directory_entry(self):
        seconds = int(datetime(2026, 1, 1, tzinfo=timezone.utc).timestamp())
        self.assertEqual(0x5C210000, tide_sync.dos_stamp(seconds))
        seconds = int(datetime(2024, 7, 9, 13, 45, 59, tzinfo=timezone.utc).timestamp())
        expected = ((2024 - 1980) << 9 | 7 << 5 | 9) << 16 | 13 << 11 | 45 << 5 | 29
        self.assertEqual(expected, tide_sync.dos_stamp(seconds))

    def test_times_fat_cannot_hold_are_zero(self):
        self.assertEqual(0, tide_sync.dos_stamp(0))
        self.assertEqual(0, tide_sync.dos_stamp(-11644473600))

    def test_a_fixed_offset_shifts_utc_to_the_cards_clock(self):
        volume = tide_sync.CardVolume("FAT32", True, False, 3600, "")
        stat = FakeStat(datetime(2025, 3, 1, 10, 0, 0, tzinfo=timezone.utc))
        entry = tide_sync.host_entry(FakeEntry("a.flac", stat), volume)
        self.assertEqual(tide_sync.dos_stamp(stat.st_mtime_ns // 10 ** 9 + 3600), entry.modified)

    def test_hundredths_of_a_second_are_dropped_as_the_player_does(self):
        written = datetime(2025, 3, 1, 10, 0, 0, tzinfo=timezone.utc)
        exact = tide_sync.host_entry(FakeEntry("a.flac", FakeStat(written)), FIXED_UTC)
        later = FakeStat(written, extra_ns=1_990_000_000)
        self.assertEqual(exact.modified,
                         tide_sync.host_entry(FakeEntry("a.flac", later), FIXED_UTC).modified)

    def test_exfat_times_are_utc_half_seconds_as_the_player_computes(self):
        written = datetime(2026, 7, 11, 13, 32, 22, tzinfo=timezone.utc)
        entry = tide_sync.host_entry(FakeEntry("a.flac", FakeStat(written)), EXFAT)
        self.assertEqual(891888371, entry.modified)
        later = FakeStat(written, extra_ns=1_990_000_000)
        self.assertEqual(891888371, tide_sync.host_entry(FakeEntry("a.flac", later), EXFAT).modified)

    def test_exfat_needs_no_time_zone_guess_on_any_computer(self):
        for platform in ("win32", "darwin", "linux"):
            volume = tide_sync.card_volume("exFAT", "", platform)
            self.assertTrue(volume.exfat)
            self.assertEqual("", volume.caveat)

    def test_exfat_files_of_4_gib_or_more_are_left_out_as_the_player_does(self):
        volume = EXFAT
        stat = FakeStat(datetime(2025, 1, 1, tzinfo=timezone.utc), size=1 << 32)
        self.assertIsNone(tide_sync.host_entry(FakeEntry("big.wav", stat), volume))
        self.assertIsNotNone(tide_sync.host_entry(FakeEntry("big.wav", stat), FIXED_UTC))

    def test_folders_count_with_size_zero(self):
        stat = FakeStat(datetime(2025, 1, 1, tzinfo=timezone.utc), size=4096)
        entry = tide_sync.host_entry(FakeEntry("Album", stat, directory=True), FIXED_UTC)
        self.assertEqual((True, 0), (entry.directory, entry.size))


class FakeStat:
    def __init__(self, moment, size=1000, birth=None, extra_ns=0):
        self.st_mtime_ns = int(moment.timestamp()) * 10 ** 9 + extra_ns
        self.st_mtime = self.st_mtime_ns / 10 ** 9
        self.st_birthtime = self.st_mtime if birth is None else birth
        self.st_size = size


class FakeEntry:
    def __init__(self, name, stat, directory=False):
        self.name, self.path, self.stat_result, self.directory = name, name, stat, directory

    def stat(self, follow_symlinks=True):
        return self.stat_result

    def is_dir(self, follow_symlinks=True):
        return self.directory


class NameTest(unittest.TestCase):
    def test_names_are_utf8(self):
        self.assertEqual("Ältere.m3u".encode("utf-8"), tide_sync.card_name("Ältere.m3u", "win32"))

    def test_a_mac_lists_names_decomposed_and_they_are_recomposed(self):
        decomposed = unicodedata.normalize("NFD", "Ältere.m3u")
        self.assertEqual("Ältere.m3u".encode("utf-8"), tide_sync.card_name(decomposed, "darwin"))

    def test_an_unpaired_surrogate_is_encoded_as_the_player_does(self):
        self.assertEqual(b"a\xed\xa0\x80", tide_sync.card_name("a\ud800", "win32"))


class HostCardTest(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.root = Path(self.directory.name)

    def tearDown(self):
        self.directory.cleanup()

    def make(self, relative, data=b"x", moment=datetime(2024, 5, 6, 7, 8, 10, tzinfo=timezone.utc)):
        path = self.root / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        seconds = moment.timestamp()
        os.utime(path, (seconds, seconds))
        return path

    def listed_card(self):
        card = MemoryCard()
        folders = [(str(self.root), "/")]
        while folders:
            folder, card_folder = folders.pop(0)
            for entry in os.scandir(folder):
                stat = entry.stat()
                modified = tide_sync.dos_stamp(stat.st_mtime_ns // 10 ** 9)
                card.add(card_folder, entry.name, entry.is_dir(),
                         0 if entry.is_dir() else stat.st_size, modified)
                if entry.is_dir():
                    path = tide_sync.child_path(card_folder.encode(), entry.name.encode())
                    folders.append((entry.path, path.decode()))
        return card

    def test_a_folder_on_disk_gives_the_fingerprint_of_its_listing(self):
        self.make("Artist/Album/01 - Song.flac", b"12345")
        self.make("Artist/Album/cover.jpg", b"123")
        self.make("Artist/Album/notes.txt")
        self.make(".rippl/manifest.bin")
        self.make("Mix.m3u8", b"#EXTM3U")
        computed = tide_sync.card_fingerprint(self.root, FIXED_UTC)
        self.assertEqual(self.listed_card().fingerprint(), computed)
        self.assertEqual(5, computed.entries)


class SyncTest(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.card = Path(self.directory.name)
        self.rippl = self.card / ".rippl"
        album = self.card / "Artist" / "Album"
        album.mkdir(parents=True)
        write_silent_flac(album / "01 - Song.flac", 1)
        (album / "cover.png").write_bytes(image_bytes((255, 0, 0)))

    def tearDown(self):
        self.directory.cleanup()

    def run_sync(self, *arguments):
        output = io.StringIO()
        with contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
            status = tide_sync.main([str(self.card), *arguments])
        return status, output.getvalue()

    def prepare_rippl(self):
        self.rippl.mkdir()

    def library(self):
        card_store = tide_store.Store(self.rippl)
        region = card_store.region(tide_store.REGION_INDEX)
        return card_store.read(region.stream, region.offset, region.length)

    def cover_rows(self, count=1):
        card_store = tide_store.Store(self.rippl)
        region = card_store.region(tide_store.REGION_ALBUM_TABLE)
        data = card_store.read(region.stream, region.offset, region.length)
        return tide_covers.unpack_album_table(data, count)

    def expected_library(self, roles=None):
        return rippl_format.encode_library(library_index.build_library(
            *library_index.scan(self.card, roles)[:2]))

    def test_a_sync_writes_the_library_the_covers_and_manifest_fingerprint(self):
        self.prepare_rippl()
        status, output = self.run_sync()
        self.assertEqual(0, status, output)
        self.assertEqual(self.expected_library(), self.library())
        rows = self.cover_rows()
        self.assertEqual([(0, rows[0][1], False)], rows)
        self.assertTrue((self.rippl / "library" / "L0000.BIN").exists())
        self.assertTrue((self.rippl / "covers" / "C0000.BIN").exists())
        self.assertEqual(b"RPCV", (self.rippl / "covers" / "C0000.BIN").read_bytes()[:4])
        self.assertFalse((self.rippl / "scan.bin").exists())
        self.assertFalse((self.rippl / "clock.bin").exists())
        volume = tide_sync.detect_volume(self.card)
        card_store = tide_store.Store(self.rippl)
        self.assertEqual(tide_sync.card_fingerprint(self.card, volume),
                         tide_sync.stored_fingerprint(card_store))
        self.assertEqual(0, self.run_sync("--check")[0])

    def test_covers_carry_the_players_stamp_and_preserve_favourites(self):
        self.prepare_rippl()
        patcher = mock.patch.object(tide_sync, "detect_volume", lambda root: FIXED_UTC)
        patcher.start()
        self.addCleanup(patcher.stop)
        status, output = self.run_sync()
        self.assertEqual(0, status, output)
        art = cover_export.locate_art(self.card, ["Artist/Album/01 - Song.flac"])
        describe = tide_sync.art_describer(FIXED_UTC)
        stamp = cover_export.stamp_for(art, describe)
        self.assertEqual([(0, stamp, False)], self.cover_rows())
        card_store = tide_store.Store(self.rippl)
        table = tide_covers.pack_album_table([(0, stamp, True)])
        card_store.write(tide_store.STREAM_ALBUM_TABLE, tide_store.POOL_LIBRARY, table)
        card_store.set_region(tide_store.REGION_ALBUM_TABLE, tide_store.STREAM_ALBUM_TABLE,
                              0, len(table))
        card_store.commit()
        status, output = self.run_sync()
        self.assertIn("1 cover (1 kept)", output)
        self.assertEqual([(0, stamp, True)], self.cover_rows())

    def test_cover_files_are_described_with_the_players_name_and_time(self):
        image = self.card / "Artist" / "Album" / "cover.png"
        describe = tide_sync.art_describer(FIXED_UTC)
        expected = tide_sync.card_stamp(image.stat(), FIXED_UTC)
        self.assertEqual((b"cover.png", expected), describe(image))
        unsupported = tide_sync.CardVolume("NTFS", False, False, 0, "")
        self.assertIsNone(tide_sync.art_describer(unsupported))

    def test_a_dry_run_writes_nothing(self):
        self.prepare_rippl()
        status, output = self.run_sync("--dry-run")
        self.assertEqual(0, status, output)
        self.assertEqual([], sorted(path.name for path in self.rippl.iterdir()))
        self.assertIn("would write the library", output)

    def test_without_a_fingerprint_manifest_stores_zero_fingerprint(self):
        self.prepare_rippl()
        self.run_sync("--no-fingerprint")
        card_store = tide_store.Store(self.rippl)
        self.assertTrue(card_store.found)
        self.assertIsNone(tide_sync.stored_fingerprint(card_store))

    def test_no_covers_keeps_the_covers_the_card_has(self):
        self.prepare_rippl()
        self.run_sync()
        before = self.cover_rows()
        (self.card / "Artist" / "Album" / "cover.png").write_bytes(image_bytes((0, 0, 255)))
        status, output = self.run_sync("--no-covers")
        self.assertEqual(0, status, output)
        self.assertEqual(before, self.cover_rows())
        self.assertIn("Covers were kept as they were", output)

    def test_off_folders_in_settings_are_left_out_of_library_and_fingerprint(self):
        self.prepare_rippl()
        spoken = self.card / "Talks" / "Episode"
        spoken.mkdir(parents=True)
        write_silent_flac(spoken / "01 - Talk.flac", 1)
        roles = library_index.FolderRoles(
            music_all_other=True,
            entries={library_index.folder_key("Talks"): library_index.FOLDER_ROLE_OFF},
        )
        tide_settings.save_folder_roles(self.rippl, roles)
        status, output = self.run_sync()
        self.assertEqual(0, status, output)
        library = self.library()
        self.assertIn(b"Artist/Album/01 - Song.flac", library)
        self.assertNotIn(b"Talks", library)
        self.assertEqual(self.expected_library(roles), library)
        volume = tide_sync.detect_volume(self.card)
        stored = tide_sync.stored_fingerprint(tide_store.Store(self.rippl))
        self.assertEqual(tide_sync.card_fingerprint(self.card, volume, roles), stored)
        self.assertNotEqual(tide_sync.card_fingerprint(self.card, volume), stored)
        self.assertEqual(0, self.run_sync("--check")[0])
        write_silent_flac(spoken / "02 - More.flac", 1)
        self.assertEqual(0, self.run_sync("--check")[0])

    def test_a_folder_that_is_not_a_card_is_refused(self):
        status, output = self.run_sync()
        self.assertEqual(2, status)
        self.assertIn("isn't the top of a memory card", output)
        self.assertFalse(self.rippl.exists())


class AskForCardTest(unittest.TestCase):
    def test_dragged_and_quoted_paths_are_cleaned_up(self):
        self.assertEqual("E:\\Music", tide_sync.typed_path('  "E:\\Music" ', "win32"))
        self.assertEqual("/Volumes/MY CARD", tide_sync.typed_path("/Volumes/MY\\ CARD ", "darwin"))
        self.assertEqual("/Volumes/MY CARD", tide_sync.typed_path("'/Volumes/MY CARD'", "darwin"))

    def test_only_folders_with_a_rippl_folder_are_offered(self):
        with tempfile.TemporaryDirectory() as directory:
            player, other = Path(directory, "player"), Path(directory, "other")
            (player / ".rippl").mkdir(parents=True)
            other.mkdir()
            self.assertEqual([player], tide_sync.player_cards([other, player,
                                                               Path(directory, "missing")]))

    def test_one_known_card_is_the_default(self):
        card = Path("/Volumes/CARD")
        self.assertEqual(str(card), tide_sync.ask_for_card([card], read=lambda prompt: ""))
        self.assertEqual("/elsewhere",
                         tide_sync.ask_for_card([card], read=lambda prompt: "/elsewhere"))

    def test_an_empty_answer_without_a_known_card_writes_nothing(self):
        with self.assertRaises(tide_sync.SyncError):
            tide_sync.ask_for_card([], read=lambda prompt: " ")

    def test_the_card_can_be_left_out_of_the_command(self):
        self.assertIsNone(tide_sync.parse_arguments([]).card)


if __name__ == "__main__":
    unittest.main()
