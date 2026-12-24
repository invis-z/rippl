import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import theme_pack

FORM = theme_pack.format_of(ROOT / "src" / "ui" / "include" / "ui")
BASE = theme_pack.read_source(ROOT / "assets" / "themes" / "dark.toml")


def warnings(theme):
    package = theme_pack.pack({"name": "Test", **theme}, BASE, **FORM)
    return theme_pack.lint(package, FORM["colors"], FORM["boxes"])


class CoverFlowCheckTest(unittest.TestCase):
    DARK_ON_LIGHT = {"colors": {"background": "#ffffff", "text": "#202020",
                                "text_secondary": "#404040"}}

    def stage_warnings(self, theme):
        return [text for text in warnings(theme) if "Cover Flow" in text]

    def test_dark_text_on_the_black_stage_is_reported(self):
        self.assertEqual(2, len(self.stage_warnings(self.DARK_ON_LIGHT)))

    def test_the_dark_stage_has_its_own_colours(self):
        self.assertEqual([], self.stage_warnings({**self.DARK_ON_LIGHT, "cover_flow": "dark"}))

    def test_the_base_theme_reads_well(self):
        self.assertEqual([], warnings({}))


class BatteryCheckTest(unittest.TestCase):
    LIGHT = {"background": "#ffffff", "text": "#000000", "text_secondary": "#303030",
             "text_tertiary": "#404040", "chevron": "#404040"}
    ON_LIGHT = {"danger": "#b3261e", "success": "#1f7a45"}

    def battery_warnings(self, colors):
        found = warnings({"colors": {**self.LIGHT, **self.ON_LIGHT, **colors}})
        return [text for text in found if "battery" in text or "charging" in text]

    def test_the_battery_is_checked_on_the_header_it_is_drawn_on(self):
        dark = {"header_top": "#565656", "header_background": "#313131"}
        self.assertEqual(["The low battery colour on the header", "The charging colour on the header"],
                         [text.split(":")[0] for text in self.battery_warnings(dark)])

    def test_a_light_header_suits_dark_battery_colours(self):
        light = {"header_top": "#e0e0e0", "header_background": "#f0f0f0", "header_text": "#000000"}
        self.assertEqual([], self.battery_warnings(light))


class SceneRoomTest(unittest.TestCase):
    def test_scenes_the_player_has_no_room_for_are_refused(self):
        script = "rect(0, 0, 1, 1, #ffffff)\n"
        fits = {"home_scene": {"script": script * 338}}
        self.assertTrue(theme_pack.pack({"name": "Test", **fits}, BASE, **FORM))
        with self.assertRaises(theme_pack.ThemeError):
            theme_pack.pack({"name": "Test", "home_scene": {"script": script * 339}}, BASE, **FORM)


if __name__ == "__main__":
    unittest.main()
