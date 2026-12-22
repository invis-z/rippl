import os
import struct
import unicodedata
from collections import namedtuple
from pathlib import PurePosixPath

from tide import card as cards
from tide import library, store
from tide.actions import Result, action
from tide.folders import load_roles
from tide.hashes import crc32, path_id
from tide.kinds import Card, Tick

MAGIC = b"RPBK"
VERSION = 1
RECORD_BYTES = 32
PER_SHARD = 512
SHARD_BYTES = store.SECTOR_SIZE + PER_SHARD * RECORD_BYTES
MOST_SHARDS = 512
NO_BOOKMARK = 0xFFFFFFFF
PER_TABLE_SECTOR = 127
IN_USE = 1
FINISHED = 2

HEADER = struct.Struct("<4sBBH")
RECORD = struct.Struct("<QQIHB5x")
CHECKSUM = struct.Struct("<I")

Bookmark = namedtuple("Bookmark", "slot item chapter_file position_ms chapter finished")


def encode_header(shard):
    return store.pack_crc_sector(HEADER.pack(MAGIC, VERSION, 0, shard))


def encode_record(item, chapter_file, position_ms, chapter, flags):
    body = RECORD.pack(item, chapter_file, position_ms, chapter, flags)
    return body + CHECKSUM.pack(crc32(body))


def shard_path(rippl, shard):
    return rippl / "bookmarks" / f"B{shard:04d}.BIN"


def shard_bookmarks(data, shard):
    if len(data) < SHARD_BYTES or data[:store.SECTOR_SIZE] != encode_header(shard):
        return
    for index in range(PER_SHARD):
        start = store.SECTOR_SIZE + index * RECORD_BYTES
        body = data[start:start + RECORD.size]
        item, chapter_file, position_ms, chapter, flags = RECORD.unpack(body)
        if flags & IN_USE and CHECKSUM.unpack_from(data, start + RECORD.size)[0] == crc32(body):
            yield Bookmark(shard * PER_SHARD + index, item, chapter_file, position_ms, chapter,
                           bool(flags & FINISHED))


def read_bookmarks(rippl):
    found = []
    for shard in range(MOST_SHARDS):
        path = shard_path(rippl, shard)
        if not path.is_file():
            break
        found += shard_bookmarks(path.read_bytes(), shard)
    return found


def clear(rippl, bookmarks):
    for bookmark in bookmarks:
        shard, index = divmod(bookmark.slot, PER_SHARD)
        with open(shard_path(rippl, shard), "r+b") as file:
            file.seek(store.SECTOR_SIZE + index * RECORD_BYTES)
            file.write(encode_record(0, 0, 0, 0, 0))
            file.flush()
            os.fsync(file.fileno())


def book_path(path):
    parts = path.split("/")
    return "/".join(parts[:2]) if len(parts) > 2 else path


def spoken_items(model):
    books = [book_path(album.tracks[0].path) for album in model.albums
             if album.kind == library.AUDIOBOOK]
    return books + [track.path for track in model.tracks if track.kind == library.PODCAST]


def table_for(model, bookmarks):
    slots = {}
    for bookmark in bookmarks:
        slots.setdefault(bookmark.item, bookmark.slot)
    rows = [slots.get(path_id(path), NO_BOOKMARK) for path in spoken_items(model)]
    data = b""
    for start in range(0, len(rows), PER_TABLE_SECTOR):
        sector = rows[start:start + PER_TABLE_SECTOR]
        sector += [NO_BOOKMARK] * (PER_TABLE_SECTOR - len(sector))
        data += store.pack_crc_sector(struct.pack(f"<{PER_TABLE_SECTOR}I", *sector))
    return data, [bookmark for bookmark in bookmarks if bookmark.slot not in rows]


def spoken_paths(drive):
    roles = load_roles(drive)
    folders = [entry for entry in cards.top_folders(drive.root, drive.volume)
               if roles.of(entry.name) in (cards.AUDIOBOOKS, cards.PODCASTS)]
    while folders:
        folder = folders.pop()
        for entry in cards.listing(folder.path, drive.volume):
            path = folder.name + b"/" + entry.name
            yield path.decode("utf-8", "replace")
            if entry.directory:
                folders.append(entry._replace(name=path))


def paths_by_id(drive):
    paths = {}
    for path in spoken_paths(drive):
        for form in ("NFC", "NFD"):
            paths[path_id(unicodedata.normalize(form, path))] = path
        paths[path_id(path)] = path
    return paths


def clock(milliseconds):
    seconds = milliseconds // 1000
    return f"{seconds // 3600}:{seconds // 60 % 60:02d}:{seconds % 60:02d}"


def shown(bookmark, item, chapter_file):
    place = PurePosixPath(item or chapter_file or "")
    name = place.stem if item == chapter_file else place.name
    if chapter_file and chapter_file != item:
        chapter = PurePosixPath(chapter_file).stem
    else:
        chapter = str(bookmark.chapter + 1) if bookmark.chapter else ""
    return (name or "Not on this card", str(place.parent) if name else "", chapter,
            "finished" if bookmark.finished else clock(bookmark.position_ms))


@action("Bookmarks", "Audiobook and podcast bookmarks",
        "Where you are in each book and episode on the card.")
def bookmarks(job, card: Card(), finished: Tick("Finished only") = False):
    paths = paths_by_id(card)
    found = [(bookmark, paths.get(bookmark.item), paths.get(bookmark.chapter_file))
             for bookmark in read_bookmarks(card.rippl) if bookmark.finished or not finished]
    data = [{"path": item, "track": chapter_file, "position_ms": bookmark.position_ms,
             "chapter": bookmark.chapter, "finished": bookmark.finished}
            for bookmark, item, chapter_file in found]
    if finished:
        rows = [(item or chapter_file,) for _, item, chapter_file in found if item or chapter_file]
        return Result([], ("Finished",), rows, data)
    lines = [] if found else ["No bookmarks on this card yet."]
    return Result(lines, ("Title", "Folder", "Chapter", "Position"),
                  [shown(*entry) for entry in found], data)
