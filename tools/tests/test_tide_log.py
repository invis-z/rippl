import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from tide import log


def make_banner(flags, session):
    crc = log.banner_crc(flags, session)
    top = f"### {flags:08X} {session:08X} {crc:08X} " + "#" * 32 + "\n"
    lines = [top.encode("ascii")]
    for _ in range(6):
        lines.append((b" " * 63) + b"\n")
    lines.append((b"#" * 63) + b"\n")
    return b"".join(lines)


class TideLogBannerTest(unittest.TestCase):
    def test_parses_clean_and_flagged_banners(self):
        clean = log.parse_banner(make_banner(0, 0))
        self.assertIsNotNone(clean)
        self.assertEqual(0, clean.flags)
        self.assertEqual([], clean.labels())

        flags = log.FLAG_CARD_FULL | log.FLAG_SAVE_SETTINGS | log.FLAG_UPDATE_FAILED
        flagged = log.parse_banner(make_banner(flags, 42))
        self.assertIsNotNone(flagged)
        self.assertEqual(42, flagged.session)
        self.assertEqual(["card full", "couldn't save settings", "last update failed"],
                         flagged.labels())

    def test_rejects_bad_crc_and_short_banners(self):
        damaged = bytearray(make_banner(log.FLAG_CARD_FULL, 1))
        damaged[4] = ord("F")
        self.assertIsNone(log.parse_banner(bytes(damaged)))
        self.assertIsNone(log.parse_banner(bytes(100)))

    def test_reads_banner_from_card(self):
        with tempfile.TemporaryDirectory() as folder:
            card = Path(folder)
            self.assertIsNone(log.read_card_banner(card))
            log_file = card / log.LOG_PATH
            log_file.parent.mkdir(parents=True)
            log_file.write_bytes(make_banner(log.FLAG_SAVE_LIBRARY, 3) + b"[0000-00-00 00:00:01] x\n")
            banner = log.read_card_banner(card)
            self.assertIsNotNone(banner)
            self.assertEqual(log.FLAG_SAVE_LIBRARY, banner.flags)
            self.assertEqual(3, banner.session)


if __name__ == "__main__":
    unittest.main()
