import unittest
from unittest import mock

from tide_fixture import FAT32, CardTest, silent_flac

from textual.widgets import Input

from tide import drives, folders, themes
from tide.actions import Cancelled, Job
from tide.card import AUDIOBOOKS, Volume
from tide.catalogue import ACTIONS
from tide.form_rows import FormRows
from tide.pickers import DrivePicker, PathPicker
from tide.screens import Tide


class ScreensTest(CardTest, unittest.IsolatedAsyncioTestCase):
    def setUp(self):
        super().setUp()
        self.card, self.internal = self.root / "card", self.root / "internal"
        silent_flac(self.card / "Books" / "One" / "01.flac")
        (self.card / ".rippl").mkdir()
        self.internal.mkdir()
        found = [drives.FoundDrive(self.root, 1 << 40, Volume("NTFS")),
                 drives.FoundDrive(self.card, 1 << 37, FAT32),
                 drives.FoundDrive(self.internal, 1 << 33, FAT32)]
        patch = mock.patch.object(drives, "drives", lambda: found)
        patch.start()
        self.addCleanup(patch.stop)

    async def settle(self, app, pilot):
        await pilot.pause()
        await app.workers.wait_for_complete()
        await pilot.pause()

    async def open_page(self, app, pilot, name):
        app.query_one("#nav").focus()
        app.query_one("#nav").highlighted = list(ACTIONS).index(name)
        await self.settle(app, pilot)

    async def choose_drive(self, app, pilot, *keys):
        self.assertIsInstance(app.screen, DrivePicker)
        await pilot.press(*keys, "enter")
        await self.settle(app, pilot)

    def text(self, app):
        return "\n".join(str(each.render()) for each in app.query("#body Static"))

    async def test_a_sync_runs_and_says_what_it_did(self):
        app = Tide()
        async with app.run_test() as pilot:
            await self.settle(app, pilot)
            await self.choose_drive(app, pilot)
            self.assertEqual(f"Same as:  tide sync {self.card}",
                             str(app.query_one("#command").render()))
            await pilot.press("enter", "space", "down", "space")
            self.assertIn("--no-covers --no-eq", str(app.query_one("#command").render()))
            await pilot.press("ctrl+r")
            await self.settle(app, pilot)
            self.assertIn("1 track, 1 album", self.text(app))
            self.assertIn("Eject the card", self.text(app))
            self.assertTrue((self.card / ".rippl" / "manifest.bin").is_file())
            await pilot.press("enter")
            await self.settle(app, pilot)
            await pilot.click(".alternative")
            await self.settle(app, pilot)
            self.assertIn("They match", self.text(app))

    async def test_a_sync_can_be_cancelled(self):
        app = Tide()
        async with app.run_test() as pilot:
            await self.settle(app, pilot)
            await self.choose_drive(app, pilot)
            with mock.patch.object(Job, "check", side_effect=Cancelled):
                await pilot.press("ctrl+r")
                await self.settle(app, pilot)
            self.assertIn("Stopped", self.text(app))
            self.assertFalse((self.card / ".rippl" / "manifest.bin").exists())

    async def test_folders_are_changed_and_saved(self):
        app = Tide()
        async with app.run_test() as pilot:
            await self.settle(app, pilot)
            await self.choose_drive(app, pilot)
            await self.open_page(app, pilot, "folders")
            await pilot.press("enter", "right")
            self.assertIn("Books=audiobooks", str(app.query_one("#command").render()))
            await pilot.press("ctrl+r")
            await self.settle(app, pilot)
            self.assertIn("Saved", self.text(app))
        roles = folders.load_roles(ACTIONS["folders"].kinds["card"].from_words(str(self.card)))
        self.assertEqual(AUDIOBOOKS, roles.of(b"Books"))

    async def test_bookmarks_show_without_a_button(self):
        app = Tide()
        async with app.run_test() as pilot:
            await self.settle(app, pilot)
            await self.choose_drive(app, pilot)
            await self.open_page(app, pilot, "bookmarks")
            self.assertIn("No bookmarks", self.text(app))
            self.assertFalse(app.query("#run"))

    async def test_languages_ask_for_the_internal_drive(self):
        app = Tide()
        async with app.run_test(size=(100, 40)) as pilot:
            await self.settle(app, pilot)
            await pilot.press("escape")
            await self.open_page(app, pilot, "languages")
            await pilot.click("#drive")
            await self.choose_drive(app, pilot)
            self.assertIn("is a music card", str(app.screen.query_one(".problem").render()))
            await self.choose_drive(app, pilot, "down")
            await pilot.press("enter", "space")
            await pilot.press("ctrl+r")
            await self.settle(app, pilot)
            self.assertTrue((self.internal / "Languages" / "ja.bin").is_file())
            self.assertEqual("日本語", app.query_one(FormRows).form.rows[0].label)
            self.assertEqual(1, app.query_one(FormRows).form.rows[0].before)

    async def test_a_theme_file_is_added_by_its_path(self):
        head = bytes(32)
        file = self.root / "Night.rippltheme"
        app = Tide()
        async with app.run_test(size=(100, 40)) as pilot:
            await self.settle(app, pilot)
            await pilot.press("escape")
            await self.open_page(app, pilot, "themes")
            await pilot.press("d")
            await self.choose_drive(app, pilot, "down")
            await pilot.click(".add")
            await pilot.pause()
            self.assertIsInstance(app.screen, PathPicker)
            app.screen.query_one(Input).value = str(file)
            await pilot.press("enter")
            self.assertIsInstance(app.screen, PathPicker)
            file.write_bytes(themes.HEADER.pack(b"RPTH", 1, 0, 48, 48, themes.crc32(head)) + head)
            await pilot.press("enter")
            await pilot.pause()
            await pilot.press("ctrl+r")
            await self.settle(app, pilot)
            self.assertTrue((self.internal / "Themes" / "Night.rippltheme").is_file())

    async def test_a_drive_that_went_away_is_said(self):
        app = Tide()
        async with app.run_test() as pilot:
            await self.settle(app, pilot)
            await self.choose_drive(app, pilot)
            self.card.rename(self.root / "gone")
            await self.open_page(app, pilot, "folders")
            self.assertIn("card", str(app.query_one(".problem").render()))


if __name__ == "__main__":
    unittest.main()
