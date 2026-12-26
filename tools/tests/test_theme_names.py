import json
import re
import sys
import tomllib
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import theme_pack
from tide import theme_names


class ThemeNamesTest(unittest.TestCase):
    def setUp(self):
        self.themes = [tomllib.loads(path.read_text(encoding="utf-8"))
                       for path in sorted((ROOT / "assets/themes").glob("*.toml"))]

    def test_every_theme_has_an_id_and_names_nobody_mixes_up(self):
        languages = json.loads((ROOT / "assets/lang/languages.json").read_text(encoding="utf-8"))
        codes = {each["code"] for each in languages["languages"]}
        self.assertEqual(len(self.themes), len({theme["id"] for theme in self.themes}))
        for code in codes:
            names = [theme.get("names", {}).get(code, theme["name"]) for theme in self.themes]
            self.assertEqual(len(names), len(set(names)), code)
        for theme in self.themes:
            self.assertLessEqual(set(theme.get("names", {})), codes - {"en"})

    def test_an_id_comes_from_the_name_when_there_is_none(self):
        for name, wanted in (("High contrast", "high-contrast"), ("Nuit d'été", "nuit-d-ete"),
                             ("磁带", "theme"), ("A" * 30, "a" * 23), ("a" * 22 + " bc", "a" * 22)):
            self.assertEqual(wanted, theme_pack.id_from(name))
            self.assertEqual(wanted, theme_names.id_from(name))
            self.assertTrue(re.fullmatch(theme_pack.THEME_ID, wanted))

    def test_names_that_do_not_fit_are_refused(self):
        def both(theme):
            return theme_pack.names_of(theme, "t"), theme_pack.id_bytes(theme, "t")
        for theme in ({"name": ""}, {"name": "a/b"}, {"name": "é" * 32}, {"name": "A", "id": "Not an id"},
                      {"name": "A", "names": {"en": "B"}}, {"name": "A", "names": {"de": ""}}):
            self.assertRaises(theme_pack.ThemeError, both, theme)
        names, key = both({"name": "A", "names": {"de": "B"}})
        self.assertEqual(({"en": "A", "de": "B"}, b"a"), (names, key.rstrip(b"\0")))


if __name__ == "__main__":
    unittest.main()
