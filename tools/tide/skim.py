import io
import os

FLAC_PADDING = 1
FLAC_PICTURE = 6
FLAC_PICTURE_NUMBERS = 16
ID3_HEADER = 10
ID3_FRAME_HEADER = 10
ID3_WHOLE_TAG_FLAGS = 0xC0
OPEN_FLAGS = getattr(os, "O_RANDOM", 0)


def number(data):
    return int.from_bytes(data, "big")


def seven_bit_number(data):
    value = 0
    for byte in data:
        value = value << 7 | byte
    return value


def read_at(file, offset, length):
    file.seek(offset)
    return file.read(length)


def flac_picture(file, start, end):
    description = start + 8 + number(read_at(file, start + 4, 4))
    length_at = description + 4 + number(read_at(file, description, 4)) + FLAC_PICTURE_NUMBERS
    image = length_at + 4
    return image, min(image + number(read_at(file, length_at, 4)), end)


def flac_holes(file):
    offset, last = 4, False
    while not last:
        header = read_at(file, offset, 4)
        if len(header) < 4:
            return
        last, kind = bool(header[0] & 0x80), header[0] & 0x7F
        start, end = offset + 4, offset + 4 + number(header[1:])
        if kind == FLAC_PADDING:
            yield start, end
        elif kind == FLAC_PICTURE:
            yield flac_picture(file, start, end)
        offset = end


def id3_holes(file):
    header = read_at(file, 0, ID3_HEADER)
    if len(header) < ID3_HEADER or header[3] not in (3, 4) or header[5] & ID3_WHOLE_TAG_FLAGS:
        return
    length_of = seven_bit_number if header[3] == 4 else number
    offset, end = ID3_HEADER, ID3_HEADER + seven_bit_number(header[6:])
    while offset + ID3_FRAME_HEADER <= end:
        frame = read_at(file, offset, ID3_FRAME_HEADER)
        if len(frame) < ID3_FRAME_HEADER or frame[0] == 0:
            return
        start = offset + ID3_FRAME_HEADER
        offset = start + length_of(frame[4:8])
        if frame[:4] == b"APIC" and frame[8:] == b"\0\0":
            yield start, min(offset, end)


def picture_holes(file):
    magic = read_at(file, 0, 4)
    found = flac_holes(file) if magic == b"fLaC" else id3_holes(file) if magic[:3] == b"ID3" else ()
    return [(start, end) for start, end in found if start < end]


class SkimmedFile(io.RawIOBase):
    def __init__(self, path):
        super().__init__()
        self.name = str(path)
        self.file = open(path, "rb", buffering=0,
                         opener=lambda name, flags: os.open(name, flags | OPEN_FLAGS))
        self.size = os.fstat(self.file.fileno()).st_size
        self.holes = picture_holes(self.file)
        self.position = 0
        self.bytes_read = 0

    def readable(self):
        return True

    def seekable(self):
        return True

    def tell(self):
        return self.position

    def seek(self, offset, whence=os.SEEK_SET):
        start = {os.SEEK_SET: 0, os.SEEK_CUR: self.position, os.SEEK_END: self.size}[whence]
        self.position = max(0, start + offset)
        return self.position

    def solid_parts(self, start, end):
        for hole_start, hole_end in self.holes:
            if hole_end <= start or hole_start >= end:
                continue
            if start < hole_start:
                yield start, hole_start
            start = hole_end
        if start < end:
            yield start, end

    def readinto(self, buffer):
        start, end = self.position, min(self.position + len(buffer), self.size)
        if start >= end:
            return 0
        view = memoryview(buffer).cast("B")
        view[:end - start] = bytes(end - start)
        for part_start, part_end in self.solid_parts(start, end):
            data = read_at(self.file, part_start, part_end - part_start)
            view[part_start - start:part_start - start + len(data)] = data
            self.bytes_read += len(data)
        self.position = end
        return end - start

    def close(self):
        self.file.close()
        super().close()
