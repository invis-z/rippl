import struct
import unittest
from pathlib import Path

from tide_fixture import CardTest

from tide import eq, eq_band, eq_files, eq_fit, eq_text, hashes
from tide.actions import Job

PRESETS = Path(__file__).with_name("eq_presets")
SIMPLE = b"Preamp: -3 dB\nFilter 1: ON PK Fc 9000 Hz Gain 4 dB Q 1.4\n"
OTHER = b"Preamp: -2 dB\nFilter 1: ON HS Fc 7000 Hz Gain 3 dB Q 0.7\n"


def quick_fits(curve):
    return [eq_fit.Fit(rate=44100, target_rate=curve.target(), worst_hundredths=3,
                       stages=[eq_band.design(curve.bands[0], 44100)])]


class ParseTest(unittest.TestCase):
    def test_a_preset_reads_into_tenths_and_hundredths(self):
        curve = eq_text.parse(b"\xef\xbb\xbfPreamp: -1.45 dB\r\n"
                              b"Filter 1: ON PK Fc 105 Hz Gain 6.55 dB Q 0.707\n"
                              b"Filter 2: OFF PK Fc 30 Hz Gain 1 dB Q 1\n"
                              b"Filter 3: ON LP Fc 18000 Hz Q 0.7\n")
        self.assertEqual(-15, curve.preamp_tenths)
        self.assertEqual([eq_text.Band(105, 66, 71, eq_text.PEAK)], curve.bands)

    def test_a_sample_rate_comment_sets_the_target(self):
        curve = eq_text.parse(b"# Sample rate: 44100 Hz\nPreamp: 0 dB\n")
        self.assertEqual(44100, curve.target())
        self.assertEqual(48000, eq_text.parse(b"# Sample rate: 7000\nPreamp: 0 dB\n").target())

    def test_errors_are_refused_as_on_the_player(self):
        for text in (b"", b"Preamp: 13 dB\n", b"Filter 1: ON PK Fc 100 Hz Gain 13 dB Q 1\n",
                     b"Preamp: 0 dB\nPreamp: 0 dB\n", b"Bass: 3 dB\n", b"x" * 161 + b"\n"):
            with self.subTest(text=text[:20]), self.assertRaises(eq_text.ParseError):
                eq_text.parse(text)


class FileTest(unittest.TestCase):
    def test_a_fit_file_fills_a_slot_and_reads_back(self):
        curve = eq_text.parse(SIMPLE)
        data = eq_files.fit_file(eq_files.curve_key(curve), curve.target(), quick_fits(curve))
        self.assertEqual(eq_files.SLOT_BYTES, len(data))
        self.assertEqual((eq_files.curve_key(curve), 48000, 1), eq_files.read_header(data))
        damaged = bytearray(data)
        damaged[20] ^= 1
        self.assertIsNone(eq_files.read_header(bytes(damaged)))

    def test_slot_names_have_two_digits(self):
        self.assertEqual("E07.BIN", eq_files.slot_name(7))
        self.assertEqual(42, eq_files.slot_of("e42.bin"))
        self.assertIsNone(eq_files.slot_of("E7.BIN"))


class PresetsTest(CardTest):
    def fit(self, dry_run=False, **texts):
        folder = self.root / "EQ"
        folder.mkdir(exist_ok=True)
        for path in folder.iterdir():
            path.unlink()
        for name, text in texts.items():
            (folder / f"{name}.txt").write_bytes(text)
        presets = eq.fit_presets(Job(), self.drive, dry_run, quick_fits)
        return {preset.name.removesuffix(".txt"): preset.state for preset in presets}

    def slots(self):
        return sorted(path.name for path in (self.rippl / "equaliser").glob("E*.BIN"))

    def test_presets_are_fitted_kept_and_removed(self):
        self.assertEqual({"A": "fitted", "B": "fitted"}, self.fit(A=SIMPLE, B=OTHER))
        (self.rippl / "equaliser" / "E05.BIN").write_bytes(b"damaged")
        self.assertEqual({"B": "already fitted", "C": "fitted"},
                         self.fit(B=OTHER, C=b"Filter 1: ON PK Fc 8000 Hz Gain 2 dB Q 1\n"))
        self.assertEqual(["E00.BIN", "E01.BIN"], self.slots())

    def test_the_map_names_each_fit(self):
        self.fit(A=SIMPLE, Same=SIMPLE, B=OTHER)
        data = (self.rippl / "equaliser" / "map.bin").read_bytes()
        self.assertEqual((b"RPEM", 1, 0, 100), struct.unpack_from("<4sBBH", data))
        self.assertEqual(hashes.crc32(data[:408]), struct.unpack_from("<I", data, 408)[0])
        for slot, key in enumerate(struct.unpack_from("<100I", data, 8)):
            path = self.rippl / "equaliser" / eq_files.slot_name(slot)
            self.assertEqual(key, eq_files.read_header(path.read_bytes())[0] if path.exists() else 0)
        self.assertEqual(["E00.BIN", "E01.BIN"], self.slots())

    def test_presets_that_cannot_be_used_say_why(self):
        self.assertEqual({"Bad": "skipped: unsupported directive", "Flat": "needs no fitting"},
                         self.fit(Bad=b"Bass: 3 dB\n", Flat=b"Preamp: 0 dB\n"))

    def test_a_dry_run_writes_nothing(self):
        self.assertEqual({"A": "would be fitted"}, self.fit(dry_run=True, A=SIMPLE))
        self.assertFalse(self.rippl.exists())


class FitTest(unittest.TestCase):
    def test_a_fit_beats_the_usual_filters_at_every_rate_it_keeps(self):
        curve = eq_text.parse((PRESETS / "Treble 20k.txt").read_bytes())
        found, usual = eq_fit.fit(curve, 44100)
        self.assertIsNotNone(found)
        self.assertLess(found.worst_hundredths, usual)
        self.assertTrue(all(eq_fit.usable(stage) for stage in found.stages))


if __name__ == "__main__":
    unittest.main()
