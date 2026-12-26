import json
import re
import struct
import sys
import unicodedata
from functools import cache
from pathlib import Path

FOLDER = "themes/"
SUFFIX = ".rippltheme"
LANGUAGES = "languages/"
PACK = ".bin"
ID = slice(24, 48)
MOST_ID_BYTES = 23
MOST_NAME_BYTES = 63
UNFIT = re.compile(r"[\x00-\x1f/]")
THEME_ID = re.compile(r"[a-z0-9]+(-[a-z0-9]+)*")
NAMES_END = struct.Struct("<I4s")
NAMES_MAGIC = b"RPTN"


def source_root():
    return Path(getattr(sys, "_MEIPASS", Path(__file__).resolve().parents[2]))


@cache
def builtin_languages():
    path = source_root() / "assets" / "lang" / "languages.json"
    return {language["code"] for language in json.loads(path.read_text(encoding="utf-8"))["languages"]
            if language.get("builtin")}


def id_from(name):
    plain = unicodedata.normalize("NFKD", name).encode("ascii", "ignore").decode("ascii").lower()
    return re.sub(r"[^a-z0-9]+", "-", plain).strip("-")[:MOST_ID_BYTES].strip("-") or "theme"


def id_in(data):
    return data[ID].split(b"\0")[0].decode("utf-8", "ignore")


def names_in(data):
    """The names a theme file carries, by language. Older files have one in place of the id."""
    end = len(data) - NAMES_END.size
    size, magic = NAMES_END.unpack_from(data, end) if end >= 0 else (0, b"")
    inside = id_in(data)
    names = {} if THEME_ID.fullmatch(inside) else {"en": inside}
    if magic == NAMES_MAGIC and size <= end:
        try:
            names = json.loads(data[end - size:end])
        except ValueError:
            return {}
    return {code: name for code, name in names.items()
            if 1 <= len(name.encode("utf-8")) <= MOST_NAME_BYTES and not UNFIT.search(name)}


def about(data, file_name):
    """A theme file's id and its name in English."""
    inside = id_in(data)
    name = names_in(data).get("en") or inside or file_name
    return (inside if THEME_ID.fullmatch(inside) else id_from(name)), name


def links(files):
    """Hard links that give the themes among these files their names in each language there."""
    there = builtin_languages() | {name.removeprefix(LANGUAGES).removesuffix(PACK)
                                   for name in files if name.startswith(LANGUAGES)}
    themes = {name: names_in(data) for name, data in files.items() if name.startswith(FOLDER)}
    return sorted((f"{FOLDER}{code}/{title}{SUFFIX}", name)
                  for name, titles in themes.items()
                  for code, title in titles.items() if code in there)
