import zlib

WORD = 0xFFFFFFFF
FNV32_START = 2166136261
FNV32_PRIME = 16777619
FNV64_START = 14695981039346656037
FNV64_PRIME = 1099511628211
FNV64_MASK = (1 << 64) - 1


def crc32(data):
    return zlib.crc32(data) & WORD


def fnv32(data, value=FNV32_START):
    for byte in data:
        value = (value ^ byte) * FNV32_PRIME & WORD
    return value


def fnv64(data, value=FNV64_START):
    for byte in data:
        value = (value ^ byte) * FNV64_PRIME & FNV64_MASK
    return value


def path_id(path):
    data = path if isinstance(path, bytes) else path.encode("utf-8")
    return fnv64(data.lower())
