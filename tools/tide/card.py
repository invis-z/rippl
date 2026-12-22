import os
import stat
import struct
import sys
import time
import unicodedata
from collections import namedtuple
from dataclasses import dataclass
from datetime import UTC, datetime

from tide import library
from tide.hashes import FNV32_START, WORD, fnv32, path_id

RIPPL_FOLDER = ".rippl"
AUDIO_SUFFIXES = (b".flac", b".ogg", b".opus", b".mp3", b".m4a", b".m4b", b".wav", b".wma",
                  b".ape", b".dsf", b".dff", b".qoa")
PLAYLIST_SUFFIXES = (b".m3u", b".m3u8")
ART_STEMS = (b"cover", b"folder", b"front", b"albumart")
ART_SUFFIXES = (b".jpg", b".jpeg", b".png")
SYSTEM_FOLDER = b"system volume information"

FAT = ("fat", "fat12", "fat16", "fat32", "vfat", "msdos")
EXFAT = ("exfat",)
EXFAT_SIZE_LIMIT = 1 << 32
PATH_CAPACITY = 1024
MAX_DEPTH = 32
SECOND_SEED = FNV32_START ^ 0x5BD1E995
ENTRY_NUMBERS = struct.Struct("<III")

OFF = 0
MUSIC = 1
AUDIOBOOKS = 2
PODCASTS = 3
ROLE_KINDS = {MUSIC: library.MUSIC, AUDIOBOOKS: library.AUDIOBOOK, PODCASTS: library.PODCAST}
ROLES_AT_FIRST = {b"audiobooks": AUDIOBOOKS, b"audiobook": AUDIOBOOKS,
                  b"podcasts": PODCASTS, b"podcast": PODCASTS}

Entry = namedtuple("Entry", "name directory size modified path")
Fingerprint = namedtuple("Fingerprint", "first second entries")
MusicFile = namedtuple("MusicFile", "path relative size modified kind")


def fat_stamp(seconds):
    moment = datetime.fromtimestamp(seconds, UTC)
    if not 1980 <= moment.year <= 2107:
        return 0
    date = moment.year - 1980 << 9 | moment.month << 5 | moment.day
    return date << 16 | moment.hour << 11 | moment.minute << 5 | moment.second // 2


@dataclass(frozen=True)
class Volume:
    file_system: str = ""
    options: str = ""
    platform: str = sys.platform

    @property
    def exfat(self):
        return self.file_system.lower() in EXFAT

    @property
    def readable(self):
        return self.exfat or self.file_system.lower() in FAT

    @property
    def offset(self):
        if not self.platform.startswith("linux"):
            return time.localtime().tm_gmtoff
        for option in self.options.split(","):
            if option.startswith("time_offset="):
                return int(option.partition("=")[2]) * 60
        return 0

    @property
    def caveat(self):
        if not self.readable:
            return "This isn't a FAT32 or exFAT card, so the player may scan it anyway."
        if self.exfat or self.platform == "win32":
            return ""
        return ("On FAT32 this computer's file times may differ from the player's. After the player "
                "has scanned the card, Check only shows whether they match.")

    def stamp(self, info):
        seconds = info.st_mtime_ns // 10 ** 9
        return seconds // 2 & WORD if self.exfat else fat_stamp(seconds + self.offset)

    def name(self, name):
        if self.platform == "win32":
            return name.encode("utf-8", "surrogatepass")
        if self.platform == "darwin":
            name = unicodedata.normalize("NFC", name)
        return name.encode("utf-8", "surrogateescape")


@dataclass
class Roles:
    others_are_music: bool
    by_key: dict

    def of(self, name):
        return self.by_key.get(path_id(name), MUSIC if self.others_are_music else OFF)


def hidden(info):
    return bool(getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_HIDDEN
                or getattr(info, "st_flags", 0) & stat.UF_HIDDEN)


def listing(folder, volume):
    entries = []
    with os.scandir(folder) as found:
        for item in found:
            if item.name.startswith("."):
                continue
            info = item.stat(follow_symlinks=False)
            directory = stat.S_ISDIR(info.st_mode)
            if hidden(info) or not (directory or stat.S_ISREG(info.st_mode)):
                continue
            if not directory and volume.exfat and info.st_size >= EXFAT_SIZE_LIMIT:
                continue
            entries.append(Entry(volume.name(item.name), directory, 0 if directory else info.st_size,
                                 volume.stamp(info), item.path))
    return entries


def is_system_folder(entry):
    return entry.directory and entry.name.lower() == SYSTEM_FOLDER


def is_art(name):
    stem, suffix = os.path.splitext(name.lower())
    return stem in ART_STEMS and suffix in ART_SUFFIXES


def counts(entry):
    if entry.directory:
        return not is_system_folder(entry)
    return is_art(entry.name) or has_suffix(entry.name, AUDIO_SUFFIXES + PLAYLIST_SUFFIXES)


def has_suffix(name, suffixes):
    return os.path.splitext(name.lower())[1] in suffixes


class TooDeep(Exception):
    pass


class FingerprintWalk:
    def __init__(self, volume, roles, list_folder=listing):
        self.volume, self.roles, self.list_folder = volume, roles, list_folder
        self.first, self.second, self.entries = FNV32_START, SECOND_SEED, 0

    def mix(self, data):
        self.first, self.second = fnv32(data, self.first), fnv32(data, self.second)

    def takes(self, entry, depth):
        if depth or not counts(entry):
            return counts(entry)
        if not entry.directory:
            return self.roles.others_are_music
        role = self.roles.of(entry.name)
        if role != OFF:
            self.mix(role.to_bytes(4, "little"))
        return role != OFF

    def walk(self, folder, path=b"", depth=0):
        for entry in self.list_folder(folder, self.volume):
            if not self.takes(entry, depth):
                continue
            entry_path = path + b"/" + entry.name
            self.mix((path or b"/") + b"/" + entry.name + ENTRY_NUMBERS.pack(
                entry.directory, entry.size & WORD, entry.modified))
            self.entries += 1
            if entry.directory:
                if depth + 1 >= MAX_DEPTH or len(entry_path) >= PATH_CAPACITY:
                    raise TooDeep
                self.walk(entry.path, entry_path, depth + 1)


def fingerprint(root, volume, roles, list_folder=listing):
    walk = FingerprintWalk(volume, roles, list_folder)
    try:
        walk.walk(root)
    except TooDeep:
        return None
    return Fingerprint(walk.first, walk.second, walk.entries)


def files_below(folder, volume, suffixes, relative, kind):
    for entry in sorted(listing(folder, volume)):
        path = relative + entry.name
        if entry.directory:
            yield from files_below(entry.path, volume, suffixes, path + b"/", kind)
        elif has_suffix(entry.name, suffixes):
            yield MusicFile(entry.path, path, entry.size, entry.modified, kind)


def music_files(root, volume, roles, suffixes):
    for entry in sorted(listing(root, volume)):
        if entry.directory:
            role = OFF if is_system_folder(entry) else roles.of(entry.name)
            if role != OFF:
                yield from files_below(entry.path, volume, suffixes, entry.name + b"/",
                                       ROLE_KINDS[role])
        elif roles.others_are_music and has_suffix(entry.name, suffixes):
            yield MusicFile(entry.path, entry.name, entry.size, entry.modified, library.MUSIC)


def top_folders(root, volume):
    return [entry for entry in sorted(listing(root, volume), key=lambda entry: entry.name.lower())
            if entry.directory and not is_system_folder(entry)]


def roles_at_first(root, volume):
    return Roles(True, {path_id(entry.name): ROLES_AT_FIRST[entry.name.lower()]
                        for entry in top_folders(root, volume)
                        if entry.name.lower() in ROLES_AT_FIRST})
