import io
import json
import struct
import tarfile
import time
import unittest
from unittest import mock

from fake_player import BLOCKS, FakeDevice, connect, stored
from tide_fixture import CardTest

from tide import player, player_files
from tide.actions import Job
from tide.kinds import ConnectedPlayer, Problem

TARGET = ConnectedPlayer("1A2B3C4D", "1.0.0")
THEME = "themes/Night Owl.rippltheme"


class PlayerFilesTest(unittest.TestCase):
    def setUp(self):
        self.device = FakeDevice()
        connect(self, self.device)

    def change(self, new, gone=()):
        self.device.commands, self.device.writes, self.device.trims = [], [], []
        player_files.change(TARGET, new, set(gone), Job())

    def test_files_are_added_replaced_and_removed(self):
        german, theme = bytes(range(256)) * 60, b"theme" * 40000
        self.change({"languages/de.bin": german, THEME: b"old"})
        self.assertEqual({"languages/de.bin": german, THEME: b"old"}, stored())
        self.change({THEME: theme}, ["languages/de.bin"])
        self.assertEqual({THEME: theme}, stored())
        self.change({}, [THEME])
        self.assertEqual({}, stored())

    def test_the_volume_is_a_plain_tar_file(self):
        self.change({THEME: b"theme"})
        with tarfile.open(fileobj=io.BytesIO(self.device.volume)) as tar:
            self.assertEqual([THEME], tar.getnames())
            self.assertEqual(b"ustar\x00", self.device.volume[257:263])

    def test_themes_are_linked_under_their_names_in_the_languages_there(self):
        tape, own = "themes/tape-deck.rippltheme", "themes/owl.rippltheme"
        names = {"en": "Tape Deck", "zh": "磁带机", "de": "Kassettendeck", "fr": "Platine cassette"}
        text = json.dumps(names, ensure_ascii=False).encode()
        named = b"tape" + text + struct.pack("<I4s", len(text), b"RPTN")
        self.change({tape: named, own: b"own", "languages/de.bin": b"de"})
        for _ in range(2):
            with tarfile.open(fileobj=io.BytesIO(self.device.volume)) as tar:
                self.assertEqual(
                    [("languages/de.bin", ""), (own, ""), (tape, ""),
                     ("themes/de/Kassettendeck.rippltheme", tape),
                     ("themes/en/Tape Deck.rippltheme", tape),
                     ("themes/zh/磁带机.rippltheme", tape)],
                    [(member.name, member.linkname) for member in tar])
                self.assertEqual(named, tar.extractfile("themes/zh/磁带机.rippltheme").read())
            self.assertEqual({tape, own, "languages/de.bin"}, set(stored()))
            with player.player("") as found:
                self.assertEqual({tape: "Tape Deck"}, player_files.titles(found))
            self.change({})
        self.change({}, ["languages/de.bin", tape])
        with tarfile.open(fileobj=io.BytesIO(self.device.volume)) as tar:
            self.assertEqual([own], tar.getnames())

    def test_the_first_blocks_are_cleared_first_and_written_last(self):
        self.change({THEME: bytes(100000)})
        self.assertEqual((0, bytes(player.CHUNK)), self.device.writes[0])
        self.assertEqual(0, self.device.writes[-1][0])
        self.assertTrue(all(block for block, _ in self.device.writes[1:-1]))
        self.assertIn(player.Command.RELOAD, self.device.commands)

    def test_what_was_there_before_is_trimmed_once(self):
        self.device.volume[:4096] = b"\xEB\x58\x90MSDOS5.0" + bytes(4085)
        self.change({THEME: bytes(10)})
        self.assertEqual(BLOCKS, sum(self.device.trims[-1]))
        self.change({"languages/de.bin": bytes(10)})
        self.assertEqual([], self.device.trims)

    def test_a_set_that_is_too_big_changes_nothing(self):
        self.change({THEME: b"theme"})
        self.assertRaisesRegex(Problem, "no room", self.change,
                               {"languages/de.bin": bytes(len(self.device.volume))})
        self.assertEqual([], self.device.writes)
        self.assertEqual({THEME: b"theme"}, stored())

    def test_a_file_that_runs_past_the_end_is_left_out(self):
        self.change({THEME: b"theme"})
        header = tarfile.TarInfo("themes/Zebra.rippltheme")
        header.size = len(self.device.volume)
        self.device.volume[1024:1536] = header.tobuf(tarfile.USTAR_FORMAT)
        self.assertEqual({THEME: b"theme"}, stored())
        with player.player("") as found:
            self.assertEqual([THEME], player_files.names(found))

    def test_what_is_left_over_from_before_is_dropped(self):
        with player.player(""):
            self.assertEqual([0x81, 0x01], self.device.cleared)

    def test_a_smaller_set_trims_only_what_it_leaves(self):
        self.change({THEME: bytes(400000)})
        self.change({THEME: bytes(10)})
        [(first, count)] = self.device.trims
        self.assertEqual(-(-(512 + 400000) // 512), first + count)


class PlayerTest(CardTest):
    def test_no_player_and_several_players_are_said(self):
        connect(self)
        self.assertIn("No player found", self.tide("languages")[2])
        connect(self, FakeDevice("A"), FakeDevice("B"))
        self.assertIn("--player: A, B", self.tide("languages")[2])
        self.assertEqual(0, self.tide("languages", "--player", "B")[0])

    def test_a_player_that_is_a_drive_asks_for_an_eject(self):
        connect(self, FakeDevice(mode=player.Mode.STORAGE))
        code, _, said = self.tide("languages")
        self.assertEqual(2, code)
        self.assertIn("Eject it first", said)
        self.assertIn("Eject it first", self.tide("player", "--mode", "dac")[2])

    def test_the_clock_mode_and_rescan_are_sent(self):
        device = FakeDevice()
        connect(self, device)
        self.assertEqual(2, self.tide("player", "--rescan", "--mode", "dac")[0])
        self.assertEqual(0, self.tide("player", "--rescan")[0])
        code, shown, _ = self.tide("player", "--clock", "--mode", "dac")
        self.assertEqual(0, code)
        self.assertIn("1A2B3C4D", shown)
        self.assertLess(abs(device.clock[0] - time.time()), 5)
        self.assertEqual(time.localtime().tm_gmtoff // 60 & 0xFFFFFFFF, device.clock[1])
        self.assertEqual(player.Mode.DAC, device.asked)
        self.assertIn(player.Command.RESCAN, device.commands)

    def test_nothing_asked_only_tells_about_the_player(self):
        device = FakeDevice()
        connect(self, device)
        self.assertIn("1.0.0", self.tide("player")[1])
        self.assertEqual({player.Command.HELLO}, set(device.commands))

    def test_a_lost_connection_is_a_problem(self):
        device = FakeDevice()
        connect(self, device)
        with player.player("") as found:
            device.at = None
            device.carry_out = lambda *_: (0, 0, 0, "")
            self.assertRaises(Problem, found.write, 0, bytes(player.CHUNK))


if __name__ == "__main__":
    unittest.main()
