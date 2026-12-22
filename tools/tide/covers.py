import struct
from collections import namedtuple
from dataclasses import dataclass, field

from tide import art, library, store

FAVOURITE = 0x80000000
SLOT_MASK = 0x7FFFFFFF
NO_COVER = SLOT_MASK
ROW = struct.Struct("<II")
ROWS_PER_SECTOR = 63

COVER_BYTES = (art.FULL_SIZE ** 2 + art.HALF_SIZE ** 2) * 2
SLOT_BYTES = COVER_BYTES + 384
SEGMENT_BYTES = store.POOL_SIZE[store.POOL_COVERS]
PER_SEGMENT = (SEGMENT_BYTES - store.SECTOR_SIZE) // SLOT_BYTES
STREAMS = (store.STREAM_COVERS_A, store.STREAM_COVERS_B)

Row = namedtuple("Row", "slot stamp favourite")
EMPTY = Row(NO_COVER, 0, False)


def slot_offset(slot):
    segment, within = divmod(slot, PER_SEGMENT)
    return segment * SEGMENT_BYTES + store.SECTOR_SIZE + within * SLOT_BYTES


def decode_table(data):
    rows = []
    for start in range(0, len(data), store.SECTOR_SIZE):
        body = store.unpack_crc_sector(data[start:start + store.SECTOR_SIZE])
        if body is None:
            rows += [EMPTY] * ROWS_PER_SECTOR
            continue
        for slot, stamp in ROW.iter_unpack(body[:ROWS_PER_SECTOR * ROW.size]):
            rows.append(Row(slot & SLOT_MASK, stamp, bool(slot & FAVOURITE)))
    return rows


def encode_table(rows):
    data = bytearray()
    for start in range(0, len(rows), ROWS_PER_SECTOR):
        sector = rows[start:start + ROWS_PER_SECTOR]
        sector += [EMPTY] * (ROWS_PER_SECTOR - len(sector))
        data += store.pack_crc_sector(b"".join(
            ROW.pack(row.slot | (FAVOURITE if row.favourite else 0), row.stamp) for row in sector))
    return bytes(data)


def album_keys(index):
    offset, count, size, *_ = library.SECTION.unpack_from(
        index, library.HEADER.size + library.ALBUM_KEYS_SECTION * library.SECTION.size)
    if index[:4] != library.MAGIC or size != library.KEY.size:
        return []
    return [key for key, _ in library.KEY.iter_unpack(index[offset:offset + count * size])]


class CoversOnCard:
    def __init__(self, card_store):
        self.store = card_store
        self.rows = {}
        self.stream = card_store.value(store.VALUE_COVERS)
        if self.stream not in STREAMS:
            self.stream = STREAMS[0]
            return
        try:
            keys = album_keys(card_store.read_region(store.REGION_INDEX))
            rows = decode_table(card_store.read_region(store.REGION_ALBUM_TABLE))
        except (store.StoreError, OSError, struct.error):
            return
        slots = card_store.value(store.VALUE_COVER_SLOTS)
        for key, row in zip(keys, rows):
            self.rows.setdefault(key, row if row.slot < slots else EMPTY._replace(
                favourite=row.favourite))

    def row(self, key):
        return self.rows.get(key, EMPTY)

    def cover(self, key):
        slot = self.row(key).slot
        if slot == NO_COVER:
            return None
        return self.store.read(self.stream, slot_offset(slot), COVER_BYTES)


@dataclass
class NewCovers:
    rows: list = field(default_factory=list)
    data: bytearray = field(default_factory=bytearray)
    slots: int = 0
    kept: int = 0
    without: int = 0

    def add(self, cover):
        slot, self.slots = self.slots, self.slots + 1
        if slot % PER_SEGMENT == 0:
            self.data += bytes(slot // PER_SEGMENT * SEGMENT_BYTES - len(self.data))
            self.data += store.stamp_cover_header(0)
        self.data += cover + bytes(SLOT_BYTES - len(cover))
        return slot


def find_art(root, album, volume):
    try:
        return art.find(root, [track.path for track in album.tracks], volume)
    except OSError:
        return None


def build(model, root, old, volume, find_new, progress):
    new, previous = NewCovers(), None
    for key, index in library.ranked_albums(model):
        album = model.albums[index]
        progress(album.title)
        if key == previous:
            new.rows.append(new.rows[-1])
            continue
        previous, before = key, old.row(key)
        found = find_art(root, album, volume) if find_new else None
        stamp = found.stamp if found else before.stamp
        cover = None
        if (found and stamp == before.stamp) or not find_new:
            cover = old.cover(key)
        new.kept += cover is not None
        if cover is None and found:
            cover = art.cover(found)
        if cover is None:
            new.without += 1
            new.rows.append(EMPTY._replace(favourite=before.favourite))
        else:
            new.rows.append(Row(new.add(cover), stamp, before.favourite))
    return new


def stage(card_store, old, new):
    stream = STREAMS[old.stream == STREAMS[0]]
    card_store.write(stream, store.POOL_COVERS, new.data)
    card_store.write(old.stream, store.POOL_COVERS, b"")
    card_store.write_region(store.REGION_ALBUM_TABLE, store.STREAM_ALBUM_TABLE,
                            encode_table(new.rows))
    card_store.set_value(store.VALUE_COVERS, stream)
    card_store.set_value(store.VALUE_COVER_SLOTS, new.slots)
