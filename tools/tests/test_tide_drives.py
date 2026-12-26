import json
import struct
import unittest

from fake_player import FakeDevice, connect, stored
from tide_fixture import FIXTURES, CardTest, silent_flac

from tide import bookmarks, folders, languages, themes
from tide.card import AUDIOBOOKS, MUSIC, OFF, PODCASTS
from tide.hashes import path_id


class FoldersTest(CardTest):
    def setUp(self):
        super().setUp()
        self.rippl.mkdir()
        for name in ("Rock", "Talks", "Audiobooks"):
            (self.root / name).mkdir()

    def roles(self):
        roles = folders.load_roles(self.drive)
        return {name: roles.of(name.encode()) for name in ("Rock", "Talks", "Audiobooks", "New")}

    def test_new_settings_are_the_players_own(self):
        self.assertEqual((FIXTURES / "settings_at_first.bin").read_bytes(),
                         folders.settings_at_first())

    def test_roles_are_saved_and_read_back(self):
        self.assertEqual(0, self.tide("folders", self.root, "talks=podcasts", "Rock=off")[0])
        self.assertEqual({"Rock": OFF, "Talks": PODCASTS, "Audiobooks": AUDIOBOOKS, "New": MUSIC},
                         self.roles())

    def test_new_folders_can_be_off_while_the_others_stay(self):
        self.tide("folders", self.root, "*=off")
        self.assertEqual({"Rock": MUSIC, "Talks": MUSIC, "Audiobooks": AUDIOBOOKS, "New": OFF},
                         self.roles())

    def test_the_other_settings_and_the_older_copy_are_kept(self):
        self.tide("folders", self.root, "Rock=off")
        path = self.rippl / "settings.bin"
        slot = bytearray(path.read_bytes()[:1024])
        slot[folders.CORE] = 3
        path.write_bytes(bytes(folders.seal(slot, 0xFFFFFFFF)) + bytes(1024))
        self.tide("folders", self.root, "Rock=music")
        data = path.read_bytes()
        self.assertEqual(slot, data[:1024])
        self.assertEqual((3, 0), (data[1024 + folders.CORE], folders.sequence_of(data[1024:])))
        self.assertEqual(MUSIC, self.roles()["Rock"])

    def test_wrong_folders_roles_and_too_many_are_refused(self):
        for word in ("Rock", "Rock=loud", "Nowhere=music", "*=podcasts"):
            self.assertEqual(2, self.tide("folders", self.root, word)[0], word)
        for number in range(33):
            (self.root / f"F{number}").mkdir()
        code, _, said = self.tide("folders", self.root, *(f"F{number}=off" for number in range(33)))
        self.assertEqual(2, code)
        self.assertIn("at most 32", said)
        self.assertFalse((self.rippl / "settings.bin").exists())


class BookmarksTest(CardTest):
    BOOK, EPISODE = "Audiobooks/Book", "Podcasts/Show/One.flac"

    def setUp(self):
        super().setUp()
        silent_flac(self.root / self.BOOK / "01.flac")
        silent_flac(self.root / self.EPISODE)
        marks = ((path_id(self.BOOK), path_id(self.BOOK + "/01.flac"), 0, 0, 3),
                 (path_id(self.EPISODE), path_id(self.EPISODE), 61000, 0, 1), (5, 5, 0, 0, 1),
                 (6, 6, 0, 0, 0))
        self.shard = bookmarks.shard_path(self.rippl, 0)
        self.shard.parent.mkdir(parents=True)
        data = bookmarks.encode_header(0) + b"".join(bookmarks.encode_record(*mark) for mark in marks)
        self.shard.write_bytes(data.ljust(bookmarks.SHARD_BYTES, b"\0"))

    def test_bookmarks_are_listed_with_their_place(self):
        lines = self.tide("bookmarks", self.root)[1].splitlines()
        self.assertEqual(["Book", "Audiobooks", "01", "finished"], lines[1].split())
        self.assertEqual(["One", "Podcasts/Show", "0:01:01"], lines[2].split())
        self.assertIn("Not on this card", lines[3])
        self.assertEqual(4, len(lines))

    def test_finished_ones_are_paths_one_to_a_line(self):
        self.assertEqual(self.BOOK + "\n", self.tide("bookmarks", self.root, "--finished")[1])

    def test_json_has_every_number(self):
        found = json.loads(self.tide("bookmarks", self.root, "--json")[1])
        self.assertEqual({"path": self.EPISODE, "track": self.EPISODE, "position_ms": 61000,
                          "chapter": 0, "finished": False}, found[1])

    def test_a_damaged_file_or_record_is_skipped(self):
        data = bytearray(self.shard.read_bytes())
        data[512] ^= 1
        self.shard.write_bytes(data)
        self.assertEqual(2, len(bookmarks.read_bookmarks(self.rippl)))
        data[0] ^= 1
        self.shard.write_bytes(data)
        self.assertEqual([], bookmarks.read_bookmarks(self.rippl))


class LanguagesTest(CardTest):
    def test_every_language_has_a_good_pack_and_its_own_name(self):
        self.assertEqual(16, len(languages.names()))
        self.assertNotIn("zh", languages.names())
        for code in languages.names():
            self.assertTrue(languages.is_pack(languages.pack(code)), code)
            self.assertTrue(languages.own_names()[code])

    def test_damaged_packs_are_seen(self):
        good = languages.pack("de")
        for bad in (b"", b"RPLN", b"X" + good[1:], good[:-1] + bytes([good[-1] ^ 1]),
                    good + bytes(languages.MOST_BYTES)):
            self.assertFalse(languages.is_pack(bad))

    def test_packs_are_installed_and_removed(self):
        connect(self, FakeDevice())
        self.assertEqual(0, self.tide("languages", "install", "de", "ru")[0])
        self.tide("languages", "remove", "de", "install", "fr")
        self.assertEqual({f"languages/{code}.bin": languages.pack(code) for code in ("fr", "ru")},
                         stored())

    def test_unknown_codes_are_refused(self):
        device = FakeDevice()
        connect(self, device)
        for words in (("install", "zh"), ("install",), ("de",)):
            self.assertEqual(2, self.tide("languages", *words)[0])
        self.assertEqual([], device.writes)


def named_theme(key, names):
    head = bytes(8) + key.encode().ljust(24, b"\0")
    text = json.dumps(names, ensure_ascii=False).encode()
    return (themes.HEADER.pack(b"RPTH", 1, 0, 48, 48, themes.crc32(head)) + head + text
            + struct.pack("<I4s", len(text), b"RPTN"))


class ThemesTest(CardTest):
    def setUp(self):
        super().setUp()
        self.file = self.root / "Midnight.rippltheme"
        head = bytes(32)
        self.data = themes.HEADER.pack(b"RPTH", 1, 0, 48, 48, themes.crc32(head)) + head
        self.file.write_bytes(self.data)
        connect(self, FakeDevice())

    def test_themes_are_installed_listed_and_removed(self):
        self.assertIn("midnight", self.tide("themes", "install", self.file)[1])
        self.assertEqual({"themes/midnight.rippltheme": self.data}, stored())
        self.assertIn("No theme files", self.tide("themes", "remove", "midnight")[1])
        self.assertEqual(2, self.tide("themes", "remove", "midnight")[0])

    def test_a_theme_goes_under_its_id_and_is_shown_by_name(self):
        data = named_theme("tape-deck", {"en": "Tape Deck", "zh": "磁带机", "de": "Kassettendeck"})
        path = self.root / "whatever.rippltheme"
        path.write_bytes(data)
        self.assertIn("Tape Deck", self.tide("themes", "install", path)[1])
        self.assertEqual({"themes/tape-deck.rippltheme": data}, stored())
        self.assertIn("Tape Deck", self.tide("themes")[1])

    def test_a_theme_from_before_gets_its_id_from_its_name(self):
        head = bytes(8) + "Nuit d'été".encode().ljust(24, b"\0")
        path = self.root / "old.rippltheme"
        path.write_bytes(themes.HEADER.pack(b"RPTH", 1, 0, 48, 48, themes.crc32(head)) + head)
        self.tide("themes", "install", path)
        self.assertEqual(["themes/nuit-d-ete.rippltheme"], list(stored()))

    def test_files_the_player_would_refuse_are_refused(self):
        bad = (self.root / "Bad.rippltheme", self.root / "theme.toml")
        bad[0].write_bytes(self.data[:-1] + b"\1")
        bad[1].write_bytes(self.data)
        for path in bad:
            self.assertEqual(2, self.tide("themes", "install", self.file, path)[0])
        self.assertEqual({}, stored())

    def test_the_same_theme_in_other_letters_takes_its_place(self):
        self.tide("themes", "install", self.file)
        other = self.file.rename(self.root / "MIDNIGHT.rippltheme")
        self.tide("themes", "install", other)
        self.assertEqual(["themes/midnight.rippltheme"], list(stored()))


if __name__ == "__main__":
    unittest.main()
