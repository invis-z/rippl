import argparse
import os
import struct
import sys
from pathlib import Path

import library_index
from tide import store

SETTINGS_NAME = "settings.bin"
MAGIC = b"RPST"
VERSION = 1
SLOT_SIZE = 1024
FILE_SIZE = 2 * SLOT_SIZE
CRC_OFFSET = SLOT_SIZE - 4

HEADER = struct.Struct("<4sBBHI")
CORE_OFFSET = 12
MUSIC_ALL_OTHER_OFFSET = 376
FOLDER_ROLE_COUNT_OFFSET = 377
FOLDER_ROLES_OFFSET = 384
FOLDER_ROLE_ENTRY = struct.Struct("<QB3s")

DEFAULT_CORE = bytes([7, 2, 0, 0, 0, 0, 0, 40, 2, 0, 100, 0, 0, 0, 12, 0])

ROLE_NAMES = {
    library_index.FOLDER_ROLE_OFF: "Off",
    library_index.FOLDER_ROLE_MUSIC: "Music",
    library_index.FOLDER_ROLE_AUDIOBOOKS: "Audiobooks",
    library_index.FOLDER_ROLE_PODCASTS: "Podcasts",
}
ROLE_LETTERS = {
    "o": library_index.FOLDER_ROLE_OFF,
    "off": library_index.FOLDER_ROLE_OFF,
    "m": library_index.FOLDER_ROLE_MUSIC,
    "music": library_index.FOLDER_ROLE_MUSIC,
    "a": library_index.FOLDER_ROLE_AUDIOBOOKS,
    "audiobooks": library_index.FOLDER_ROLE_AUDIOBOOKS,
    "p": library_index.FOLDER_ROLE_PODCASTS,
    "podcasts": library_index.FOLDER_ROLE_PODCASTS,
}


def decode_slot(slot_bytes):
    if len(slot_bytes) < SLOT_SIZE:
        return None
    body = slot_bytes[:CRC_OFFSET]
    stored_crc = struct.unpack_from("<I", slot_bytes, CRC_OFFSET)[0]
    if stored_crc != store.crc32_ieee(body):
        return None
    magic, version, flags, extra, sequence = HEADER.unpack_from(body)
    if (magic, version, flags, extra) != (MAGIC, VERSION, 0, 0):
        return None
    return sequence, bytearray(slot_bytes[:SLOT_SIZE])


def default_slot(sequence=0):
    slot = bytearray(SLOT_SIZE)
    HEADER.pack_into(slot, 0, MAGIC, VERSION, 0, 0, sequence & store.WORD)
    slot[CORE_OFFSET:CORE_OFFSET + len(DEFAULT_CORE)] = DEFAULT_CORE
    slot[MUSIC_ALL_OTHER_OFFSET] = 1
    slot[FOLDER_ROLE_COUNT_OFFSET] = 0
    struct.pack_into("<I", slot, CRC_OFFSET, store.crc32_ieee(slot[:CRC_OFFSET]))
    return slot


def read_active_slot(path):
    try:
        data = Path(path).read_bytes()
    except OSError:
        return None
    if len(data) < FILE_SIZE:
        return None
    slots = [decode_slot(data[index * SLOT_SIZE:(index + 1) * SLOT_SIZE]) for index in (0, 1)]
    if slots[0] is None and slots[1] is None:
        return None
    second_wins = slots[1] is not None and (
        slots[0] is None or store.newer(slots[1][0], slots[0][0]))
    index = 1 if second_wins else 0
    return index, slots[index][0], slots[index][1]


def roles_from_slot(slot):
    music_all_other = slot[MUSIC_ALL_OTHER_OFFSET] != 0
    count = min(slot[FOLDER_ROLE_COUNT_OFFSET], library_index.FOLDER_ROLES_MAX)
    entries = {}
    for index in range(count):
        key, role, _ = FOLDER_ROLE_ENTRY.unpack_from(
            slot, FOLDER_ROLES_OFFSET + index * FOLDER_ROLE_ENTRY.size)
        if role < library_index.FOLDER_ROLE_COUNT:
            entries[key] = role
    return library_index.FolderRoles(music_all_other=music_all_other, entries=entries)


def write_roles_into_slot(slot, roles):
    slot[MUSIC_ALL_OTHER_OFFSET] = 1 if roles.music_all_other else 0
    items = list(roles.entries.items())[:library_index.FOLDER_ROLES_MAX]
    slot[FOLDER_ROLE_COUNT_OFFSET] = len(items)
    end = FOLDER_ROLES_OFFSET + library_index.FOLDER_ROLES_MAX * FOLDER_ROLE_ENTRY.size
    slot[FOLDER_ROLES_OFFSET:end] = bytes(end - FOLDER_ROLES_OFFSET)
    for index, (key, role) in enumerate(items):
        FOLDER_ROLE_ENTRY.pack_into(slot, FOLDER_ROLES_OFFSET + index * FOLDER_ROLE_ENTRY.size,
                                    key, role, b"\0\0\0")


def has_saved_settings(rippl_dir):
    return read_active_slot(Path(rippl_dir) / SETTINGS_NAME) is not None


def load_folder_roles(rippl_dir, card_root=None):
    active = read_active_slot(Path(rippl_dir) / SETTINGS_NAME)
    if active is not None:
        return roles_from_slot(active[2])
    return library_index.seed_folder_roles(card_root)


def save_folder_roles(rippl_dir, roles):
    path = Path(rippl_dir) / SETTINGS_NAME
    path.parent.mkdir(parents=True, exist_ok=True)
    active = read_active_slot(path)
    if active is None:
        next_slot = 0
        next_sequence = 1
        slot = default_slot(next_sequence)
    else:
        next_slot = active[0] ^ 1
        next_sequence = (active[1] + 1) & store.WORD
        slot = bytearray(active[2])
        HEADER.pack_into(slot, 0, MAGIC, VERSION, 0, 0, next_sequence)
    write_roles_into_slot(slot, roles)
    struct.pack_into("<I", slot, CRC_OFFSET, store.crc32_ieee(slot[:CRC_OFFSET]))
    with open(path, "r+b" if path.exists() else "w+b") as file:
        if file.seek(0, os.SEEK_END) < FILE_SIZE:
            file.truncate(FILE_SIZE)
        file.seek(next_slot * SLOT_SIZE)
        file.write(slot)
        file.flush()
        os.fsync(file.fileno())


def top_level_folders(card_root):
    if not Path(card_root).is_dir():
        return []
    folders = []
    for entry in sorted(Path(card_root).iterdir(), key=lambda item: item.name.casefold()):
        if not entry.is_dir() or entry.name.startswith("."):
            continue
        if entry.name.encode("utf-8", "surrogateescape").lower() == library_index.SYSTEM_FOLDER:
            continue
        folders.append(entry.name)
    return folders


def compact_roles(roles, folder_names):
    default_role = (library_index.FOLDER_ROLE_MUSIC if roles.music_all_other
                    else library_index.FOLDER_ROLE_OFF)
    shown_keys = {library_index.folder_key(name) for name in folder_names}
    kept = {}
    for name in folder_names:
        role = roles.role_for(name)
        if role != default_role:
            kept[library_index.folder_key(name)] = role
    for key, role in roles.entries.items():
        if key not in shown_keys and len(kept) < library_index.FOLDER_ROLES_MAX:
            kept[key] = role
    return library_index.FolderRoles(music_all_other=roles.music_all_other, entries=kept)


def prompt_folder_roles(card_root, initial, read=input):
    folders = top_level_folders(card_root)
    if not folders:
        return initial
    roles = library_index.FolderRoles(music_all_other=initial.music_all_other,
                                      entries=dict(initial.entries))
    print("Folder roles (M=Music, A=Audiobooks, P=Podcasts, O=Off; Enter keeps default):")
    for name in folders:
        current = roles.role_for(name)
        answer = read(f"  {name} [{ROLE_NAMES[current]}]: ").strip().lower()
        if answer in ROLE_LETTERS:
            roles.entries[library_index.folder_key(name)] = ROLE_LETTERS[answer]
    default_all = "Y/n" if roles.music_all_other else "y/N"
    answer = read(f"  Scan all other folders as Music? [{default_all}]: ").strip().lower()
    if answer in ("y", "yes"):
        roles.music_all_other = True
    elif answer in ("n", "no"):
        roles.music_all_other = False
    return compact_roles(roles, folders)


def main(arguments=None):
    parser = argparse.ArgumentParser(
        prog="tide folders",
        description="Show or configure which top-level folders Rippl scans as Music, Audiobooks, "
                    "Podcasts, or Off.")
    parser.add_argument("card", help="the card's root folder, for example E:\\ or /media/card")
    parser.add_argument("--list", action="store_true", help="only print current folder roles")
    options = parser.parse_args(arguments)
    root = Path(options.card).expanduser().resolve()
    rippl = root / ".rippl"
    roles = load_folder_roles(rippl, root)
    folders = top_level_folders(root)
    if options.list or not sys.stdin.isatty():
        print(f"All other folders: {'Music' if roles.music_all_other else 'Off'}")
        for name in folders:
            print(f"  {name:<28} {ROLE_NAMES[roles.role_for(name)]}")
        return 0
    updated = prompt_folder_roles(root, roles)
    save_folder_roles(rippl, updated)
    print(f"Saved folder roles to {rippl / SETTINGS_NAME}.")
    return 0
