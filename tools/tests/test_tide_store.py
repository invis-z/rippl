import unittest

from tide_fixture import CardTest

from tide import records, store
from tide.card import MusicFile
from tide.library import AUDIOBOOK, Track


class StoreTest(CardTest):
    def test_a_commit_reads_back_after_reopening(self):
        card = store.Store(self.rippl)
        self.assertFalse(card.found)
        data = bytes(range(256)) * 5000
        card.write_region(0, 0, data)
        card.set_value(3, 77)
        card.commit()
        reopened = store.Store(self.rippl)
        self.assertTrue(reopened.found)
        self.assertEqual(1, reopened.committed.sequence)
        self.assertEqual(data, reopened.read(0))
        self.assertEqual(data, reopened.read_region(0))
        self.assertEqual(77, reopened.value(3))
        self.assertEqual(2, reopened.committed.streams[0].count)

    def test_commits_alternate_slots_and_reuse_freed_segments(self):
        card = store.Store(self.rippl)
        card.write(0, store.POOL_LIBRARY, b"first" * 1000)
        card.commit()
        card.write(0, store.POOL_LIBRARY, b"second" * 1000)
        card.commit()
        card.write(0, store.POOL_LIBRARY, b"third" * 1000)
        card.commit()
        reopened = store.Store(self.rippl)
        self.assertEqual(3, reopened.committed.sequence)
        self.assertEqual(b"third" * 1000, reopened.read(0))
        self.assertEqual(2, reopened.committed.reserved[store.POOL_LIBRARY])

    def test_a_damaged_newer_copy_falls_back_to_the_older_one(self):
        card = store.Store(self.rippl)
        card.write(0, store.POOL_LIBRARY, b"kept")
        card.commit()
        card.write(0, store.POOL_LIBRARY, b"lost")
        card.commit()
        manifest = self.rippl / store.MANIFEST_NAME
        data = bytearray(manifest.read_bytes())
        data[store.SLOT_SIZE + 20] ^= 1
        manifest.write_bytes(bytes(data))
        self.assertEqual(b"kept", store.Store(self.rippl).read(0))

    def test_the_manifest_has_the_players_size_and_crc32(self):
        state = store.State(sequence=5)
        encoded = store.encode_manifest(state, [store.NONE] * store.TOTAL_CAPACITY)
        self.assertEqual(1700, len(encoded))
        self.assertEqual(store.BODY_SIZE + 4, len(encoded))
        self.assertLessEqual(len(encoded), store.SLOT_SIZE)
        self.assertEqual(5, store.decode_manifest(encoded)[0].sequence)
        self.assertIsNone(store.decode_manifest(encoded[:-1] + bytes([encoded[-1] ^ 1])))


class RecordsTest(unittest.TestCase):
    FILE = MusicFile("", b"B/Album/01.flac", 1234, 99, AUDIOBOOK)
    TRACK = Track("B/Album/01.flac", "One", "Band", "Band", "Album", "Rock", 2001, 1, 2, 1000,
                  True, 3, AUDIOBOOK)

    def test_a_track_record_holds_its_fields(self):
        data = records.encode([(self.FILE, self.TRACK)])
        self.assertEqual((len(data), 1, 1, 1234, 99, 1000, 2001, 1, 2, 1, 3),
                         records.HEADER.unpack_from(data))
        self.assertEqual([b"B/Album/01.flac", b"One", b"Band", b"Band", b"Album", b"Rock"],
                         data[records.HEADER.size:-1].split(b"\0"))

    def test_an_unreadable_file_has_a_record_and_a_long_one_none(self):
        data = records.encode([(self.FILE, None)])
        self.assertEqual(records.UNREADABLE, records.HEADER.unpack_from(data)[1])
        self.assertEqual(b"", records.encode([(self.FILE._replace(relative=b"x" * 5000), None)]))


if __name__ == "__main__":
    unittest.main()
