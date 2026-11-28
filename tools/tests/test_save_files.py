import sys
import tempfile
import unittest
from pathlib import Path

TOOLS_DIRECTORY = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS_DIRECTORY))

import save_files


class SaveFilesTest(unittest.TestCase):
    def test_missing_files_are_created_zero_filled(self):
        with tempfile.TemporaryDirectory() as directory:
            rippl = Path(directory)
            save_files.prepare(rippl)
            for name, size in save_files.SAVE_FILES:
                data = (rippl / name).read_bytes()
                self.assertEqual(size, len(data))
                self.assertEqual(bytes(size), data)

    def test_short_files_keep_their_bytes_and_are_padded(self):
        with tempfile.TemporaryDirectory() as directory:
            rippl = Path(directory)
            (rippl / "settings.bin").write_bytes(b"RPST" + bytes(range(20)))
            save_files.prepare(rippl)
            data = (rippl / "settings.bin").read_bytes()
            self.assertEqual(2048, len(data))
            self.assertEqual(b"RPST" + bytes(range(20)), data[:24])
            self.assertEqual(bytes(2048 - 24), data[24:])

    def test_files_already_big_enough_are_left_alone(self):
        with tempfile.TemporaryDirectory() as directory:
            rippl = Path(directory)
            original = bytes([7]) * 3000
            (rippl / "queue.bin").write_bytes(original)
            save_files.prepare(rippl)
            self.assertEqual(original, (rippl / "queue.bin").read_bytes())

    def test_the_folder_is_created_when_missing(self):
        with tempfile.TemporaryDirectory() as directory:
            rippl = Path(directory) / ".rippl"
            save_files.prepare(rippl)
            self.assertTrue((rippl / "resume.bin").is_file())
            self.assertEqual(512, (rippl / "resume.bin").stat().st_size)


if __name__ == "__main__":
    unittest.main()
