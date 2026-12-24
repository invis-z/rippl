import json
import sys
from functools import cache
from pathlib import Path

FOLDER = "themes/"
SUFFIX = ".rippltheme"
LANGUAGES = "languages/"
PACK = ".bin"


def source_root():
    return Path(getattr(sys, "_MEIPASS", Path(__file__).resolve().parents[2]))


@cache
def names():
    path = source_root() / "assets" / "lang" / "theme_names.json"
    return json.loads(path.read_text(encoding="utf-8"))


@cache
def builtin_languages():
    path = source_root() / "assets" / "lang" / "languages.json"
    return {language["code"] for language in json.loads(path.read_text(encoding="utf-8"))["languages"]
            if language.get("builtin")}


def links(files):
    """Hard links that give the themes among these files their names in each language there."""
    there = builtin_languages() | {name.removeprefix(LANGUAGES).removesuffix(PACK)
                                   for name in files if name.startswith(LANGUAGES)}
    return [(f"{FOLDER}{code}/{title}{SUFFIX}", f"{FOLDER}{name}{SUFFIX}")
            for code, titles in sorted(names().items()) if code in there
            for name, title in sorted(titles.items()) if f"{FOLDER}{name}{SUFFIX}" in files]
