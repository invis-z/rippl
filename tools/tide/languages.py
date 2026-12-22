import json
import re
import struct
import sys
from functools import cache
from pathlib import Path

from tide.actions import Result, action
from tide.hashes import crc32
from tide.kinds import Change, Installed, InternalDrive, Problem, Row

FOLDER = "Languages"
MAGIC = b"RPLN"
VERSION = 1
HEADER = struct.Struct("<4sBBHI")
CHECKSUM = struct.Struct("<I")
MOST_BYTES = 0x4000


def source_root():
    return Path(getattr(sys, "_MEIPASS", Path(__file__).resolve().parents[2]))


@cache
def own_names():
    path = source_root() / "src" / "core" / "include" / "core" / "strings_language.def"
    found = re.findall(r'STR_LANGUAGE_(\w\w), "(.+)"', path.read_text(encoding="utf-8"))
    return {code.lower(): name for code, name in found}


@cache
def names():
    path = source_root() / "assets" / "lang" / "languages.json"
    return {language["code"]: language["name"]
            for language in json.loads(path.read_text(encoding="utf-8"))["languages"]
            if not language.get("builtin")}


def pack(code):
    built = source_root() / "lang" / "packs" / f"{code}.bin"
    if built.is_file():
        return built.read_bytes()
    import lang_pack
    catalogue = lang_pack.read_catalogue(source_root() / "src" / "core" / "include" / "core")
    return lang_pack.build_pack(catalogue, lang_pack.read_translations(
        source_root() / "assets" / "lang" / f"{code}.txt", catalogue))


def is_pack(data):
    if not HEADER.size + CHECKSUM.size < len(data) <= MOST_BYTES:
        return False
    magic, version, flags, _, size = HEADER.unpack_from(data)
    checked = size - CHECKSUM.size
    return ((magic, version, flags) == (MAGIC, VERSION, 0) and HEADER.size < size <= len(data)
            and CHECKSUM.unpack_from(data, checked)[0] == crc32(data[:checked]))


def pack_file(drive, code):
    return drive.root / FOLDER / f"{code}.bin"


class Languages(Installed):
    example = "de fr"

    def installed(self, drive):
        return [Row(code, own_names()[code], name, int(pack_file(drive, code).is_file()))
                for code, name in names().items()]


@action("Languages", "Languages on the player",
        "English and Simplified Chinese are built in. Choose the others you want on the player's "
        "internal drive.", "Apply")
def languages(job, drive: InternalDrive(), change: Languages() = Change()):
    unknown = [code for code in change.install + change.remove if code not in names()]
    if unknown:
        raise Problem(f"No language pack called {', '.join(unknown)}. Choose from "
                      f"{', '.join(names())}.")
    for code in change.install:
        data = pack(code)
        if not is_pack(data):
            raise Problem(f"The {names()[code]} pack is damaged.")
        pack_file(drive, code).parent.mkdir(exist_ok=True)
        pack_file(drive, code).write_bytes(data)
    for code in change.remove:
        pack_file(drive, code).unlink(missing_ok=True)
    changed = change.install or change.remove
    lines = ["Done. Restart the player, then choose under Settings, System, Language."]
    return Result(lines if changed else [], ("Code", "Language", "", ""),
                  [(row.key, row.note, row.label, "installed" if row.chosen else "")
                   for row in Languages().installed(drive)])
