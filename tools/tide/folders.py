import os
import struct
from pathlib import Path

from tide import card as cards
from tide import store
from tide.actions import Result, action
from tide.card import AUDIOBOOKS, MUSIC, OFF, PODCASTS, Roles
from tide.hashes import WORD, crc32, path_id
from tide.kinds import Card, Field, Form, Row, Problem

FILE_NAME = "settings.bin"
MAGIC = b"RPST"
VERSION = 1
SLOT_BYTES = 1024
CHECKED_BYTES = SLOT_BYTES - 4
HEADER = struct.Struct("<4sBBHI")
CHECKSUM = struct.Struct("<I")
CORE = 12
CORE_AT_FIRST = bytes((7, 2, 0, 0, 0, 0, 0, 40, 2, 0, 60, 0, 0, 0, 12, 0))
OTHERS_ARE_MUSIC = 376
ROLE_COUNT = 377
ROLES = 384
ROLE = struct.Struct("<QB3x")
MOST_ROLES = 32

NEW_FOLDERS = "*"
ROLE_NAMES = {OFF: "Off", MUSIC: "Music", AUDIOBOOKS: "Audiobooks", PODCASTS: "Podcasts"}
ROLE_WORDS = {name.lower(): role for role, name in ROLE_NAMES.items()}


def sequence_of(slot):
    if (len(slot) < SLOT_BYTES
            or CHECKSUM.unpack_from(slot, CHECKED_BYTES)[0] != crc32(slot[:CHECKED_BYTES])):
        return None
    *header, sequence = HEADER.unpack_from(slot)
    return sequence if header == [MAGIC, VERSION, 0, 0] else None


def seal(slot, sequence):
    HEADER.pack_into(slot, 0, MAGIC, VERSION, 0, 0, sequence & WORD)
    CHECKSUM.pack_into(slot, CHECKED_BYTES, crc32(slot[:CHECKED_BYTES]))
    return slot


def settings_at_first():
    slot = bytearray(SLOT_BYTES)
    slot[CORE:CORE + len(CORE_AT_FIRST)] = CORE_AT_FIRST
    slot[OTHERS_ARE_MUSIC] = 1
    return seal(slot, 1)


def newest_slot(rippl):
    try:
        data = (Path(rippl) / FILE_NAME).read_bytes()
    except FileNotFoundError:
        return None
    found = None
    for place in (0, 1):
        slot = bytearray(data[place * SLOT_BYTES:(place + 1) * SLOT_BYTES])
        sequence = sequence_of(slot)
        if sequence is not None and (found is None or store.newer(sequence, found[1])):
            found = place, sequence, slot
    return found


def load_roles(drive):
    found = newest_slot(drive.rippl)
    if found is None:
        return cards.roles_at_first(drive.root, drive.volume)
    slot = found[2]
    end = ROLES + min(slot[ROLE_COUNT], MOST_ROLES) * ROLE.size
    return Roles(bool(slot[OTHERS_ARE_MUSIC]), dict(ROLE.iter_unpack(slot[ROLES:end])))


def save_roles(rippl, roles):
    if len(roles.by_key) > MOST_ROLES:
        raise Problem(f"The player remembers at most {MOST_ROLES} folders that differ from the "
                          "rest. Change what new folders are, or merge some folders.")
    place, sequence, slot = newest_slot(rippl) or (1, 0, settings_at_first())
    slot[OTHERS_ARE_MUSIC] = roles.others_are_music
    slot[ROLE_COUNT] = len(roles.by_key)
    packed = b"".join(ROLE.pack(key, role) for key, role in roles.by_key.items())
    slot[ROLES:ROLES + MOST_ROLES * ROLE.size] = packed.ljust(MOST_ROLES * ROLE.size, b"\0")
    rippl.mkdir(exist_ok=True)
    path = rippl / FILE_NAME
    with open(path, "r+b" if path.exists() else "w+b") as file:
        if file.seek(0, os.SEEK_END) < 2 * SLOT_BYTES:
            file.truncate(2 * SLOT_BYTES)
        file.seek((place ^ 1) * SLOT_BYTES)
        file.write(seal(slot, sequence + 1))
        file.flush()
        os.fsync(file.fileno())


def folder_names(drive):
    return [entry.name.decode("utf-8", "replace")
            for entry in cards.top_folders(drive.root, drive.volume)]


def changed_roles(roles, names, changes):
    others = changes.pop(NEW_FOLDERS, MUSIC if roles.others_are_music else OFF)
    shown = {name: roles.of(name.encode("utf-8")) for name in names}
    by_name = {name.lower(): name for name in names}
    for name, role in changes.items():
        if name.lower() not in by_name:
            raise Problem(f"There is no folder called {name} at the top of the card.")
        shown[by_name[name.lower()]] = role
    keys = {path_id(name): role for name, role in shown.items()}
    kept = {key: role for key, role in roles.by_key.items() if key not in keys}
    return Roles(others == MUSIC, {key: role for key, role in (keys | kept).items()
                                   if role != others})


class FolderRoles(Field):
    def add_argument(self, parser, name, default):
        parser.add_argument(name, nargs="*", metavar="FOLDER=ROLE",
                            help=f"{', '.join(ROLE_WORDS)}; {NEW_FOLDERS} is new folders")

    def from_words(self, words):
        changes = {}
        for word in words:
            name, _, role = word.rpartition("=")
            if not name or role.lower() not in ROLE_WORDS:
                raise Problem(f"{word}: write FOLDER=ROLE, where the role is one of "
                                 f"{', '.join(ROLE_WORDS)}.")
            changes[name] = ROLE_WORDS[role.lower()]
        if changes.get(NEW_FOLDERS, MUSIC) not in (MUSIC, OFF):
            raise Problem("New folders can only be music or off.")
        return changes

    def words(self, name, value, default):
        return [f"{folder}={ROLE_NAMES[role].lower()}" for folder, role in value.items()]

    def form(self, drive, value):
        roles = load_roles(drive)
        rows = [Row(name, name, chosen=roles.of(name.encode("utf-8")))
                for name in folder_names(drive)]
        rows.append(Row(NEW_FOLDERS, "New folders", chosen=MUSIC if roles.others_are_music else OFF,
                        allowed=(OFF, MUSIC)))
        return Form(rows, tuple(ROLE_NAMES.values()))

    def from_form(self, form):
        return {row.key: row.chosen for row in form.changed()}


@action("Folders", "What each folder holds",
        "Choose what the player does with each folder at the top of the card.", "Save")
def folders(job, card: Card(), roles: FolderRoles() = None):
    current, names = load_roles(card), folder_names(card)
    if roles:
        current = changed_roles(current, names, dict(roles))
        save_roles(card.rippl, current)
        current = load_roles(card)
    rows = [(name, ROLE_NAMES[current.of(name.encode("utf-8"))]) for name in names]
    rows.append(("New folders", ROLE_NAMES[MUSIC if current.others_are_music else OFF]))
    lines = ["Saved. Sync the card, or let the player rescan it."] if roles else []
    return Result(lines, ("Folder", "Holds"), rows)
