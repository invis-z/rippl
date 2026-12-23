import unittest
from unittest import mock

from fake_player import FakeDevice, connect
from tide_fixture import FAT32, CardTest

import make_image
from tide import drives, player, update


class UpdateTest(CardTest):
    def setUp(self):
        super().setUp()
        self.device = FakeDevice()
        connect(self, self.device)
        self.firmware = self.root / "new.uf2"
        self.firmware.write_bytes(make_image.pack_uf2(bytes(range(256)) * 9))
        self.recovery = self.root / update.RECOVERY
        self.recovery.mkdir()
        patches = (mock.patch.object(drives, "drives", self.drives),
                   mock.patch.object(update, "LOOK_SECONDS", 0))
        for patch in patches:
            patch.start()
            self.addCleanup(patch.stop)

    def drives(self):
        if player.Command.UPDATE not in self.device.commands:
            return []
        return [drives.FoundDrive(self.recovery, 1 << 23, FAT32, update.RECOVERY)]

    def test_the_file_goes_to_the_recovery_drive(self):
        self.assertEqual(0, self.tide("update", self.firmware)[0])
        self.assertEqual(self.firmware.read_bytes(), (self.recovery / "RIPPL.UF2").read_bytes())

    def test_a_cut_or_strange_file_never_restarts_the_player(self):
        data = self.firmware.read_bytes()
        for bad in (b"", data[:-1], data[:-512], b"X" + data[1:]):
            self.firmware.write_bytes(bad)
            self.assertEqual(2, self.tide("update", self.firmware)[0])
        self.assertEqual(2, self.tide("update")[0])
        self.assertNotIn(player.Command.UPDATE, self.device.commands)

    def test_a_drive_that_never_appears_is_said(self):
        with mock.patch.object(drives, "drives", list):
            self.assertIn("RIPPLBOOT", self.tide("update", self.firmware)[2])


if __name__ == "__main__":
    unittest.main()
