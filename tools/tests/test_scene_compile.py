import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import scene_compile

NAMES = scene_compile.definitions(ROOT / "src" / "np_faces" / "include" / "np_faces")
SCRIPT = """const INK = #ffffff
let edge = x + 4
if 0 { rect(1, 1, 1, 1, INK) }
repeat at from 0 to 3 {
    rect(edge + at * 9, max(y, 2), 5, 5, INK)
}
"""


class OutlineTest(unittest.TestCase):
    def setUp(self):
        self.outline = scene_compile.outline(SCRIPT, NAMES)

    def text(self, span):
        return SCRIPT[slice(*span)]

    def test_calls_and_their_values_are_found_in_the_script(self):
        call = self.outline["calls"][1]
        self.assertEqual("rect(edge + at * 9, max(y, 2), 5, 5, INK)", self.text(call["span"]))
        self.assertEqual(["edge + at * 9", "max(y, 2)", "5", "5", "INK"],
                         [self.text(span) for span in call["arguments"]])

    def test_only_calls_that_are_compiled_are_drawn(self):
        self.assertEqual([1], [entry["call"] for entry in self.outline["drawn"]])

    def test_a_drawn_place_is_the_call_in_the_code(self):
        code, _ = scene_compile.compile_scene(SCRIPT, NAMES)
        self.assertEqual(NAMES["ops"]["rect"]["code"], code[self.outline["drawn"][0]["at"]])

    def test_names_say_where_their_value_is_kept(self):
        ink, edge = self.outline["names"]
        self.assertEqual(("const", "#ffffff", 0xFFFF),
                         (ink["kind"], self.text(ink["value"]), ink["constant"]))
        self.assertEqual(("let", "x + 4", len(NAMES["inputs"])),
                         (edge["kind"], self.text(edge["value"]), edge["register"]))


if __name__ == "__main__":
    unittest.main()
