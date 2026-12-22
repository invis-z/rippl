import unittest
from unittest import mock

from tide_fixture import BLUE, RED, CardTest, picture, silent_flac

from tide import bookmarks, card, covers, store, sync
from tide.actions import Cancelled, Job
from tide.hashes import path_id


class SyncTest(CardTest):
    def setUp(self):
        super().setUp()
        self.rippl.mkdir()
        self.song = silent_flac(self.root / "Artist" / "Album" / "01 - Song.flac")
        self.cover = self.song.with_name("cover.png")
        self.cover.write_bytes(picture(RED))

    def sync(self, *options, code=0):
        status, shown, said = self.tide("sync", self.root, *options)
        self.assertEqual(code, status, shown + said)
        return shown + said

    def store(self):
        return store.Store(self.rippl)

    def rows(self):
        return covers.decode_table(self.store().read_region(store.REGION_ALBUM_TABLE))[:1]

    def test_a_sync_writes_a_library_the_player_need_not_scan(self):
        said = self.sync()
        self.assertIn("1 track, 1 album, 0 playlists", said)
        self.assertIn("without scanning", said)
        self.assertIn(b"Artist/Album/01 - Song.flac\0",
                      self.store().read_region(store.REGION_INDEX))
        self.assertEqual(0, self.rows()[0].slot)
        self.assertEqual(b"RPCV", (self.rippl / "covers" / "C0000.BIN").read_bytes()[:4])
        self.assertIn("They match", self.sync("--check"))
        silent_flac(self.song.with_name("02.flac"))
        self.assertIn("They differ", self.sync("--check", code=1))

    def test_covers_and_favourites_are_kept_while_their_art_is_the_same(self):
        self.sync()
        card_store = self.store()
        favourite = self.rows()[0]._replace(favourite=True)
        card_store.write_region(store.REGION_ALBUM_TABLE, store.STREAM_ALBUM_TABLE,
                                covers.encode_table([favourite]))
        card_store.commit()
        self.assertIn("1 cover (1 kept)", self.sync())
        self.assertEqual([favourite], self.rows())
        self.cover.write_bytes(picture(BLUE, (50, 50)))
        self.assertIn("1 cover (1 kept)", self.sync("--no-covers"))
        self.assertEqual([favourite], self.rows())
        self.assertIn("1 cover (0 kept)", self.sync())
        self.assertNotEqual(favourite.stamp, self.rows()[0].stamp)
        self.cover.unlink()
        self.assertIn("0 covers (0 kept), 1 without", self.sync())
        self.assertEqual([covers.EMPTY._replace(favourite=True)], self.rows())

    def test_a_dry_run_writes_nothing(self):
        (self.root / "EQ").mkdir()
        (self.root / "EQ" / "A.txt").write_text("Filter 1: ON PK Fc 9000 Hz Gain 4 dB Q 1.4\n")
        self.assertIn("Nothing was written", self.sync("--dry-run"))
        self.assertEqual([], list(self.rippl.iterdir()))

    def test_without_a_fingerprint_the_player_scans(self):
        self.sync("--no-fingerprint")
        self.assertIsNone(sync.stored_fingerprint(self.store()))
        self.assertIn("no record", self.sync("--check", code=1))

    def test_music_that_changes_meanwhile_is_not_recorded(self):
        prints = iter((card.Fingerprint(1, 2, 3), card.Fingerprint(1, 2, 4)))
        with mock.patch.object(card, "fingerprint", lambda *_: next(prints)):
            self.assertIn("scan the card once more", self.sync())
        self.assertIsNone(sync.stored_fingerprint(self.store()))

    def test_folders_that_are_off_are_left_out(self):
        silent_flac(self.root / "Talks" / "01.flac")
        self.tide("folders", self.root, "Talks=off")
        self.sync()
        self.assertNotIn(b"Talks", self.store().read_region(store.REGION_INDEX))
        silent_flac(self.root / "Talks" / "02.flac")
        self.sync("--check")

    def test_flags_are_cleared_for_what_was_done(self):
        both = store.FLAG_SCAN_INCOMPLETE | store.FLAG_COVERS_INCOMPLETE
        for options, left in (((), 0), (("--no-covers",), store.FLAG_COVERS_INCOMPLETE)):
            card_store = self.store()
            card_store.set_value(store.VALUE_FLAGS, both)
            card_store.commit()
            self.sync(*options)
            self.assertEqual(left, self.store().value(store.VALUE_FLAGS))

    def test_an_unreadable_file_is_named_and_skipped(self):
        (self.root / "bad.flac").write_bytes(b"nonsense")
        self.assertIn("Skipped bad.flac", self.sync())

    def test_a_cancelled_sync_leaves_the_card_as_it_was(self):
        self.sync()
        before = (self.rippl / "manifest.bin").read_bytes()
        for step in (sync.READ, sync.COVERS, sync.CHECK):
            def stop_at(job, step=step):
                job.cancelled |= any(each.name == step and each.state == "running"
                                    for each in job.steps)
            with self.assertRaises(Cancelled):
                sync.sync(Job(stop_at), self.drive, eq=False)
            self.assertEqual(before, (self.rippl / "manifest.bin").read_bytes())

    def test_bookmarks_stay_with_their_book_and_lost_ones_are_cleared(self):
        silent_flac(self.root / "Audiobooks" / "Book" / "01.flac")
        book, lost = path_id("Audiobooks/Book"), path_id("Audiobooks/Gone")
        shard = bookmarks.shard_path(self.rippl, 0)
        shard.parent.mkdir()
        marks = b"".join(bookmarks.encode_record(item, 0, 5, 0, bookmarks.IN_USE)
                         for item in (lost, book))
        shard.write_bytes((bookmarks.encode_header(0) + marks).ljust(bookmarks.SHARD_BYTES, b"\0"))
        self.sync()
        self.assertEqual([book], [mark.item for mark in bookmarks.read_bookmarks(self.rippl)])
        table = self.store().read_region(store.REGION_BOOKMARK_TABLE)
        self.assertEqual((1).to_bytes(4, "little") + b"\xff" * 4, table[:8])


class CoverTableTest(unittest.TestCase):
    def test_a_table_reads_back_and_a_damaged_sector_reads_empty(self):
        rows = [covers.Row(number, number + 1, number % 2 == 0) for number in range(70)]
        data = covers.encode_table(rows)
        self.assertEqual(rows, covers.decode_table(data)[:70])
        damaged = bytes([data[0] ^ 1]) + data[1:]
        self.assertEqual([covers.EMPTY] * 63 + rows[63:], covers.decode_table(damaged)[:70])

    def test_covers_fill_segments_as_the_player_lays_them_out(self):
        new = covers.NewCovers()
        for _ in range(covers.PER_SEGMENT + 1):
            new.add(bytes(covers.COVER_BYTES))
        self.assertEqual((132, 4 << 20), (covers.PER_SEGMENT, covers.SEGMENT_BYTES))
        self.assertEqual(covers.slot_offset(132) + covers.SLOT_BYTES, len(new.data))
        self.assertEqual(b"RPCV", new.data[4 << 20:][:4])


if __name__ == "__main__":
    unittest.main()
