import json
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MOST_NAME_BYTES = 23


class ThemeNamesTest(unittest.TestCase):
    def test_every_name_is_for_one_of_our_themes_and_fits(self):
        names = json.loads((ROOT / "assets/lang/theme_names.json").read_text(encoding="utf-8"))
        languages = json.loads((ROOT / "assets/lang/languages.json").read_text(encoding="utf-8"))
        ours = {re.match('name = "(.+)"', path.read_text(encoding="utf-8")).group(1)
                for path in (ROOT / "assets/themes").glob("*.toml")}
        self.assertLessEqual(set(names), {each["code"] for each in languages["languages"]})
        for titles in names.values():
            self.assertLessEqual(set(titles), ours)
            self.assertEqual(len(titles), len(set(titles.values())))
            for title in titles.values():
                self.assertLessEqual(len(title.encode("utf-8")), MOST_NAME_BYTES)


if __name__ == "__main__":
    unittest.main()
