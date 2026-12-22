import struct

from tide import eq_fit, eq_text
from tide.hashes import WORD, crc32, fnv32

MAGIC = b"RPEF"
MAP_MAGIC = b"RPEM"
VERSION = 1
FIT_METHOD = 2
HEADER_BYTES = 16
STAGE_BYTES = 17
ENTRY_BYTES = 8 + STAGE_BYTES * eq_text.MAX_BANDS
CHECKSUM_BYTES = 4
SLOT_BYTES = 4096
SLOTS = 100
FINE_FLAG = 0x80
MAP_SIZE = 512
MAP_HEADER_BYTES = 8
MAP_CRC_OFFSET = MAP_HEADER_BYTES + SLOTS * 4


def curve_key(curve):
    key = fnv32(struct.pack("<II", FIT_METHOD, curve.target()))
    for index, band in enumerate(curve.bands[:eq_text.MAX_BANDS]):
        key = fnv32(struct.pack("<HHHBB", band.frequency_hz & 0xFFFF, band.gain_tenths & 0xFFFF,
                              band.q_hundredths & 0xFFFF, band.filter, index), key)
    return key


def fittable(curve):
    target = curve.target()
    return any(band.gain_tenths != 0 and band.frequency_hz > 0 and band.q_hundredths > 0
               and band.filter <= eq_text.HIGH_SHELF and band.frequency_hz * 20 < target * 9
               for band in curve.bands[:eq_text.MAX_BANDS])


def _entry(fit):
    data = bytearray(ENTRY_BYTES)
    struct.pack_into("<IHB", data, 0, fit.rate, fit.worst_hundredths & 0xFFFF, len(fit.stages))
    for index, stage in enumerate(fit.stages[:eq_text.MAX_BANDS]):
        struct.pack_into("<IIIIB", data, 8 + index * STAGE_BYTES, stage.g & WORD,
                         stage.a1 & WORD, stage.m1 & WORD, stage.m2 & WORD,
                         stage.band | (FINE_FLAG if stage.fine else 0))
    return bytes(data)


def fit_file(key, target_rate, fits):
    header = bytearray(HEADER_BYTES)
    header[0:4] = MAGIC
    header[4] = VERSION
    header[5] = 0
    struct.pack_into("<HII", header, 6, len(fits), key, target_rate)
    body = bytes(header) + b"".join(_entry(fit) for fit in fits)
    data = body + struct.pack("<I", crc32(body))
    return data + bytes(SLOT_BYTES - len(data))


def read_header(data):
    if (len(data) < HEADER_BYTES + CHECKSUM_BYTES or data[0:4] != MAGIC
            or data[4] != VERSION or data[5] != 0):
        return None
    entries = struct.unpack_from("<H", data, 6)[0]
    if entries > len(eq_fit.RATES):
        return None
    size = HEADER_BYTES + entries * ENTRY_BYTES
    if len(data) < size + CHECKSUM_BYTES:
        return None
    if struct.unpack_from("<I", data, size)[0] != crc32(data[:size]):
        return None
    key, target = struct.unpack_from("<II", data, 8)
    return key, target, entries


def slot_name(slot):
    return f"E{slot:02d}.BIN"


def slot_of(name):
    upper = name.upper()
    if len(upper) == 7 and upper[0] == "E" and upper[1:3].isdigit() and upper[3:] == ".BIN":
        return int(upper[1:3])
    return None


def key_map(keys):
    data = bytearray(MAP_SIZE)
    struct.pack_into("<4sBBH", data, 0, MAP_MAGIC, VERSION, 0, SLOTS)
    for slot, key in keys.items():
        struct.pack_into("<I", data, MAP_HEADER_BYTES + 4 * slot, key)
    struct.pack_into("<I", data, MAP_CRC_OFFSET, crc32(data[:MAP_CRC_OFFSET]))
    return bytes(data)
