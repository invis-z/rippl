import contextlib
import io
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS_DIRECTORY = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS_DIRECTORY))

from tide import bookmarks as tide_bookmarks
from tide import rippl_format


def bookmark_shard(records):
    data = bytearray(tide_bookmarks.encode_header(0))
    for item_id, chapter_id, position_ms, chapter, finished in records:
        flags = tide_bookmarks.IN_USE | (tide_bookmarks.FINISHED if finished else 0)
        data += tide_bookmarks.encode_record(item_id, chapter_id, position_ms, chapter, flags)
    data += bytes(tide_bookmarks.SHARD_BYTES - len(data))
    return bytes(data)


def key(path):
    return rippl_format.path_id(path)


class BookmarksTest(unittest.TestCase):
    def make_card(self, directory, records):
        root = Path(directory)
        for relative in ("Podcasts/Show/Episode 1.mp3", "Podcasts/Show/Episode 2.mp3",
                         "Audiobooks/The Long Road/01.mp3"):
            (root / relative).parent.mkdir(parents=True, exist_ok=True)
            (root / relative).write_bytes(b"")
        shard = root / ".rippl" / "bookmarks" / "B0000.BIN"
        shard.parent.mkdir(parents=True)
        shard.write_bytes(bookmark_shard(records))
        return root

    def run_tool(self, root, *options):
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            self.assertEqual(0, tide_bookmarks.main([str(root), *options]))
        return output.getvalue()

    def test_a_damaged_shard_reads_as_no_bookmarks(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "B0000.BIN"
            data = bytearray(bookmark_shard([(1, 2, 3, 0, False)]))
            data[0] ^= 1
            path.write_bytes(bytes(data))
            self.assertEqual([], tide_bookmarks.read_shard_records(path, 0))
            path.write_bytes(bytes(tide_bookmarks.SHARD_BYTES))
            self.assertEqual([], tide_bookmarks.read_shard_records(path, 0))

    def test_finished_episodes_and_books_are_listed_by_path(self):
        episode = "Podcasts/Show/Episode 1.mp3"
        book = "Audiobooks/The Long Road"
        records = [(key(episode), key(episode), 0, 0, True),
                   (key("Podcasts/Show/Episode 2.mp3"), key("Podcasts/Show/Episode 2.mp3"),
                    61000, 1, False),
                   (key(book), key(book + "/01.mp3"), 0, 0, True)]
        with tempfile.TemporaryDirectory() as directory:
            root = self.make_card(directory, records)
            finished = self.run_tool(root, "--finished").splitlines()
            listing = self.run_tool(root)
        self.assertEqual([episode, book], finished)
        self.assertIn("0:01:01  Podcasts/Show/Episode 2.mp3", listing)


if __name__ == "__main__":
    unittest.main()
