import argparse
import json
import os
import posixpath
import struct
import sys
import unicodedata
from pathlib import Path

import library_index
from tide import rippl_format, settings as tide_settings, store

MAGIC = b"RPBK"
VERSION = 1
HEADER_BYTES = store.SECTOR_SIZE
RECORD_BYTES = 32
RECORDS_PER_SECTOR = 16
RECORDS_PER_SHARD = 512
SHARD_BYTES = HEADER_BYTES + RECORDS_PER_SHARD * RECORD_BYTES
SHARD_CAPACITY = 512
TABLE_ROWS_PER_SECTOR = 127
BOOKMARK_NONE = 0xFFFFFFFF

IN_USE = 1
FINISHED = 2

HEADER = struct.Struct("<4sBBH")
RECORD = struct.Struct("<QQIHB5sI")
SLOT_ENTRY = struct.Struct("<I")


def shard_path(rippl_dir, shard):
    return Path(rippl_dir) / "bookmarks" / f"B{shard:04d}.BIN"


def header_valid(sector, shard):
    body = store.unpack_crc_sector(sector)
    if body is None:
        return False
    magic, version, flags, extra = HEADER.unpack_from(body)
    return (magic, version, flags, extra) == (MAGIC, VERSION, 0, shard)


def encode_header(shard):
    return store.pack_crc_sector(HEADER.pack(MAGIC, VERSION, 0, shard))


def decode_record(data):
    if len(data) != RECORD_BYTES:
        return None
    item_id, chapter_id, position_ms, chapter, flags, _, check = RECORD.unpack(data)
    if check != store.crc32_ieee(data[:-4]):
        return None
    return {
        "item_id": item_id,
        "chapter_id": chapter_id,
        "position_ms": position_ms,
        "chapter": chapter,
        "flags": flags,
        "in_use": bool(flags & IN_USE),
        "finished": bool(flags & FINISHED),
    }


def encode_record(item_id, chapter_id, position_ms, chapter, flags):
    body = struct.pack("<QQIHB5s", item_id, chapter_id, position_ms, chapter, flags, b"\0" * 5)
    return body + struct.pack("<I", store.crc32_ieee(body))


def read_shard_records(path, shard):
    try:
        data = Path(path).read_bytes()
    except OSError:
        return []
    if len(data) < SHARD_BYTES or not header_valid(data[:HEADER_BYTES], shard):
        return []
    found = []
    for index in range(RECORDS_PER_SHARD):
        offset = HEADER_BYTES + index * RECORD_BYTES
        record = decode_record(data[offset:offset + RECORD_BYTES])
        if record is not None and record["in_use"]:
            record["slot"] = shard * RECORDS_PER_SHARD + index
            found.append(record)
    return found


def read_all_bookmarks(rippl_dir):
    marks = []
    for shard in range(SHARD_CAPACITY):
        path = shard_path(rippl_dir, shard)
        if not path.is_file():
            break
        marks.extend(read_shard_records(path, shard))
    return marks


def clear_slot(rippl_dir, slot):
    shard = slot // RECORDS_PER_SHARD
    within = slot % RECORDS_PER_SHARD
    path = shard_path(rippl_dir, shard)
    if not path.is_file():
        return
    offset = HEADER_BYTES + within * RECORD_BYTES
    empty = encode_record(0, 0, 0, 0, 0)
    with open(path, "r+b") as file:
        file.seek(offset)
        file.write(empty)
        file.flush()
        os.fsync(file.fileno())


def audiobook_item_id(model, album):
    if album.track_count == 0:
        return 0
    first_path = model.tracks[album.first_track].path
    parts = first_path.split("/")
    if len(parts) >= 3:
        key_path = f"{parts[0]}/{parts[1]}"
    else:
        key_path = first_path
    return rippl_format.path_id(key_path)


def pack_bookmark_table(slots):
    output = bytearray()
    for start in range(0, len(slots), TABLE_ROWS_PER_SECTOR):
        chunk = slots[start:start + TABLE_ROWS_PER_SECTOR]
        payload = bytearray()
        for slot in chunk:
            payload += SLOT_ENTRY.pack(slot)
        for _ in range(TABLE_ROWS_PER_SECTOR - len(chunk)):
            payload += SLOT_ENTRY.pack(BOOKMARK_NONE)
        output += store.pack_crc_sector(payload)
    return bytes(output)


def rebuild_table(rippl_dir, model, dry_run=False):
    live = read_all_bookmarks(rippl_dir)
    by_item = {}
    for record in live:
        if record["item_id"] not in by_item:
            by_item[record["item_id"]] = record["slot"]
    matched = set()
    slots = []
    for album in model.albums:
        if album.media_type != library_index.MEDIA_AUDIOBOOK:
            continue
        item_id = audiobook_item_id(model, album)
        slot = by_item.get(item_id, BOOKMARK_NONE)
        if slot != BOOKMARK_NONE:
            matched.add(slot)
        slots.append(slot)
    for track in model.tracks:
        if track.media_type != library_index.MEDIA_PODCAST:
            continue
        item_id = rippl_format.path_id(track.path)
        slot = by_item.get(item_id, BOOKMARK_NONE)
        if slot != BOOKMARK_NONE:
            matched.add(slot)
        slots.append(slot)
    if not dry_run:
        for record in live:
            if record["slot"] not in matched:
                clear_slot(rippl_dir, record["slot"])
    return pack_bookmark_table(slots)


def path_spellings(relative):
    spellings = {relative}
    for form in ("NFC", "NFD"):
        spellings.add(unicodedata.normalize(form, relative))
    return spellings


def known_paths(root, roles=None):
    paths = {}
    if not root.is_dir():
        return paths
    active = tide_settings.load_folder_roles(root / ".rippl", root) if roles is None else roles
    for child in sorted(root.iterdir()):
        if not child.is_dir() or child.name.startswith("."):
            continue
        role = active.role_for(child.name)
        if role not in (library_index.FOLDER_ROLE_AUDIOBOOKS, library_index.FOLDER_ROLE_PODCASTS):
            continue
        for item in [child, *sorted(child.rglob("*"))]:
            if item.name.startswith("."):
                continue
            relative = item.relative_to(root).as_posix()
            for spelling in path_spellings(relative):
                paths.setdefault(rippl_format.path_id(spelling), relative)
    return paths


def describe(marks, paths):
    rows = []
    for mark in marks:
        rows.append({
            "path": paths.get(mark["item_id"]),
            "track": paths.get(mark["chapter_id"]),
            "position_ms": mark["position_ms"],
            "chapter": mark["chapter"],
            "finished": mark["finished"],
        })
    return rows


def clock(milliseconds):
    seconds = milliseconds // 1000
    return f"{seconds // 3600}:{seconds // 60 % 60:02d}:{seconds % 60:02d}"


def main(arguments=None):
    parser = argparse.ArgumentParser(
        prog="tide bookmarks",
        description="List the audiobook and podcast bookmarks Rippl keeps on a card.")
    parser.add_argument("card", help="the card's root folder, for example E:\\ or /media/card")
    parser.add_argument("--finished", action="store_true",
                        help="print only the paths of finished episodes and books, one per line")
    parser.add_argument("--json", action="store_true", help="print every bookmark as JSON")
    options = parser.parse_args(arguments)
    root = Path(options.card)
    rippl = root / ".rippl"
    if not (rippl / "bookmarks" / "B0000.BIN").is_file():
        print(f"no bookmark shards at {rippl / 'bookmarks'}", file=sys.stderr)
        return 1
    rows = describe(read_all_bookmarks(rippl), known_paths(root))
    if options.json:
        print(json.dumps(rows, indent=2, ensure_ascii=False))
    elif options.finished:
        for row in rows:
            if row["finished"] and (row["path"] or row["track"]):
                print(row["path"] or row["track"])
    else:
        for row in rows:
            state = "finished" if row["finished"] else clock(row["position_ms"])
            print(f"{state:>9}  {row['track'] or row['path'] or '(not on this card)'}")
    return 0
