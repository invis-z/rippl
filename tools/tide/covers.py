import struct
from dataclasses import dataclass, field

import cover_export
from tide import rippl_format, store

STREAM_INDEX = store.STREAM_INDEX
STREAM_TABLE = store.STREAM_ALBUM_TABLE
STREAM_COVERS = store.STREAM_COVERS_A
STREAM_OTHER_COVERS = store.STREAM_COVERS_B
REGION_INDEX = store.REGION_INDEX
REGION_TABLE = store.REGION_ALBUM_TABLE
VALUE_COVERS = store.VALUE_COVERS
VALUE_SLOTS = store.VALUE_COVER_SLOTS

FAV_BIT = 0x80000000
SLOT_MASK = 0x7FFFFFFF
NO_COVER = SLOT_MASK

COVER_HEADER_BYTES = store.SECTOR_SIZE
COVER_PAD_BYTES = 384
RAW_RECORD_BYTES = cover_export.RECORD_BYTES
RECORD_BYTES = RAW_RECORD_BYTES + COVER_PAD_BYTES
PER_SEGMENT = (store.POOL_SIZE[store.POOL_COVERS] - COVER_HEADER_BYTES) // RECORD_BYTES

ROW = struct.Struct("<II")
ROWS_PER_SECTOR = 63
ALBUM_KEYS_SECTION = 10


@dataclass
class CoverResult:
    table: bytes = b""
    records: bytes = b""
    slots: int = 0
    covers: int = 0
    reused: int = 0
    missing: list = field(default_factory=list)


def slot_offset(slot):
    return (slot // PER_SEGMENT * store.POOL_SIZE[store.POOL_COVERS] + COVER_HEADER_BYTES +
            slot % PER_SEGMENT * RECORD_BYTES)


def old_keys(library):
    if len(library) < rippl_format.HEADER_SIZE or library[:4] != rippl_format.MAGIC:
        return []
    offset, count, size, _, _, _, _ = rippl_format.SECTION_ENTRY.unpack_from(
        library, 8 + ALBUM_KEYS_SECTION * rippl_format.SECTION_ENTRY.size)
    if size != rippl_format.KEY_RECORD.size or offset + count * size > len(library):
        return []
    return [rippl_format.KEY_RECORD.unpack_from(library, offset + index * size)[0]
            for index in range(count)]


def unpack_album_table(data, count):
    rows = []
    sectors = len(data) // store.SECTOR_SIZE
    for sector_index in range(sectors):
        body = store.unpack_crc_sector(
            data[sector_index * store.SECTOR_SIZE:(sector_index + 1) * store.SECTOR_SIZE])
        for row_index in range(ROWS_PER_SECTOR):
            if len(rows) >= count:
                return rows
            if body is None:
                rows.append((NO_COVER, 0, False))
            else:
                slot_and_fav, stamp = ROW.unpack_from(body, row_index * ROW.size)
                rows.append((slot_and_fav & SLOT_MASK, stamp, bool(slot_and_fav & FAV_BIT)))
    return rows


def pack_album_table(rows):
    output = bytearray()
    for start in range(0, len(rows), ROWS_PER_SECTOR):
        chunk = rows[start:start + ROWS_PER_SECTOR]
        payload = bytearray()
        for slot, stamp, favorite in chunk:
            slot_and_fav = (slot & SLOT_MASK) | (FAV_BIT if favorite else 0)
            payload += ROW.pack(slot_and_fav, stamp)
        for _ in range(ROWS_PER_SECTOR - len(chunk)):
            payload += ROW.pack(NO_COVER, 0)
        output += store.pack_crc_sector(payload)
    return bytes(output)


class OldCovers:
    def __init__(self, card_store):
        self.store = card_store
        self.rows = {}
        self.stream = STREAM_COVERS
        try:
            self.load()
        except (store.StoreError, OSError, struct.error):
            self.rows = {}

    def load(self):
        library = self.store.region(REGION_INDEX)
        table = self.store.region(REGION_TABLE)
        stream = self.store.value(VALUE_COVERS)
        if not self.store.found or library.stream != STREAM_INDEX or table.stream != STREAM_TABLE:
            return
        if stream not in (STREAM_COVERS, STREAM_OTHER_COVERS):
            return
        self.stream = stream
        slots = self.store.value(VALUE_SLOTS)
        keys = old_keys(self.store.read(STREAM_INDEX, library.offset, library.length))
        data = self.store.read(STREAM_TABLE, table.offset, table.length)
        rows = unpack_album_table(data, len(keys))
        if len(rows) != len(keys):
            return
        for key, (slot, stamp, favorite) in zip(keys, rows):
            if key not in self.rows:
                valid_slot = slot if slot < slots else NO_COVER
                self.rows[key] = (valid_slot, stamp if valid_slot != NO_COVER else 0, favorite)

    def favorite(self, key):
        found = self.rows.get(key)
        return False if found is None else found[2]

    def record(self, key, stamp=None):
        found = self.rows.get(key)
        if found is None or found[0] == NO_COVER:
            return None
        if stamp is not None and (stamp == 0 or found[1] != stamp):
            return None
        return self.store.read(self.stream, slot_offset(found[0]), RAW_RECORD_BYTES)


def append_record(result, record):
    segment_size = store.POOL_SIZE[store.POOL_COVERS]
    segment_index = result.slots // PER_SEGMENT
    within = result.slots % PER_SEGMENT
    offset = slot_offset(result.slots)
    if within == 0:
        header_offset = segment_index * segment_size
        if header_offset > len(result.records):
            result.records += bytes(header_offset - len(result.records))
        result.records += store.stamp_cover_header(0)
    if offset > len(result.records):
        result.records += bytes(offset - len(result.records))
    padded = record if len(record) == RECORD_BYTES else record + bytes(RECORD_BYTES - len(record))
    result.records += padded
    result.slots += 1
    return result.slots - 1


def build(model, roots, old, describe=None, decode=True):
    result = CoverResult()
    sources = cover_export.album_sources(model)
    rows = []
    previous = None
    for key, album in rippl_format.ranked_keys(model):
        if previous is not None and key == previous[0]:
            rows.append(previous[1])
            continue
        fav = old.favorite(key)
        row = (NO_COVER, 0, fav)
        source = sources[album]
        if decode:
            art = cover_export.locate_art(roots, source.paths)
            stamp = 0 if art is None else cover_export.stamp_for(art, describe)
            kept = None if art is None else old.record(key, stamp)
            if kept is not None:
                result.reused += 1
                record = kept
            else:
                image = cover_export.converted(art, cover_export.unchanged)
                record = None if image is None else cover_export.cover_record(image)
            if record is not None:
                row = (append_record(result, record), stamp, fav)
        else:
            kept = old.record(key)
            if kept is not None:
                result.reused += 1
                row = (append_record(result, kept), old.rows[key][1], fav)
        if row[0] == NO_COVER:
            result.missing.append(f"{source.artist} - {source.title}")
        else:
            result.covers += 1
        rows.append(row)
        previous = (key, row)
    result.table = pack_album_table(rows)
    return result


def other_stream(stream):
    return STREAM_OTHER_COVERS if stream == STREAM_COVERS else STREAM_COVERS


def stage(card_store, old, result):
    target = other_stream(old.stream)
    card_store.write(target, store.POOL_COVERS, result.records)
    card_store.write(old.stream, store.POOL_COVERS, b"")
    card_store.write(STREAM_TABLE, store.POOL_LIBRARY, result.table)
    card_store.set_region(REGION_TABLE, STREAM_TABLE, 0, len(result.table))
    card_store.set_value(VALUE_COVERS, target)
    card_store.set_value(VALUE_SLOTS, result.slots)
