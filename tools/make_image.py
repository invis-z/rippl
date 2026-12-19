import argparse
import datetime
import re
import struct
import subprocess
import sys
import zlib
from dataclasses import dataclass
from pathlib import Path

POLYNOMIAL = 0x04C10DB7
HEADER_SIZE = 0x200
SECTOR_SIZE = 512
RBFW_MAGIC = b"RBFW"
RBFW_VERSION = 1
MODEL_ID = 1
HEADER = struct.Struct("<4sHHI16sIIIII")
BUILD_TAG_SIZE = 16
IMAGE_SIZE_OFFSET = 40
BODY_CRC_OFFSET = 44
SEGMENTS_OFFSET = 48
SEGMENT = struct.Struct("<4I")
BOOT_SIZE_OFFSET = 112
HEADER_CRC_OFFSET = 508
INFO_OFFSET = 0x037E00
INFO = struct.Struct("<4sIII")
INFO_MAGIC = b"RINF"
BOOT_LIMIT = INFO_OFFSET
UF2_MAGIC_START0 = 0x0A324655
UF2_MAGIC_START1 = 0x9E5D5157
UF2_MAGIC_END = 0x0AB16F30
UF2_FLAG_FAMILY_ID = 0x00002000
UF2_FAMILY_ID = 0xA7BA167B
UF2_BLOCK_SIZE = 512
UF2_PAYLOAD_SIZE = 256
UF2_HEADER = struct.Struct("<IIIIIIII")
UF2_END_OFFSET = 508
CODE_BASE = 0x03050000
CODE_OFFSET = HEADER_SIZE
OVERLAY_OFFSET = 0x041000
OVERLAY_BASE = 0x03080000
OVERLAY_CAPACITY = 0x14000
OVERLAY_HEADER_SIZE = 16
OVERLAY_MAGIC = b"ROVL"
USB_OVERLAY_OFFSET = 0x059000
USB_OVERLAY_CAPACITY = 0x10000
USB_OVERLAY_MAGIC = b"RUSB"
FIT_OVERLAY_OFFSET = 0x06B000
FIT_OVERLAY_CAPACITY = 0x8000
FIT_OVERLAY_MAGIC = b"REQF"
CORE1_FIT_OFFSET = 0x0F9000
CORE1_FIT_CAPACITY = 0x10000
CORE1_MP3_OFFSET = 0x075000
CORE1_FLAC_OFFSET = 0x096000
CORE1_AAC_OFFSET = 0x0B7000
CORE1_OPUS_OFFSET = 0x0D8000
RESIDENT_OFFSET = 0x038000
RESIDENT_BASE = 0x0304A000
RESIDENT_CAPACITY = 0x6000
RESIDENT_HEADER_SIZE = 16
RESIDENT_MAGIC = b"RRES"
ASSETS_OFFSET = 0x11A000
ASSETS_CAPACITY = 0x2000
ASSETS_HEADER_SIZE = 16
ASSETS_MAGIC = b"RAST"
CORE1_MODULE_CAPACITY = 0x20000
CORE1_MODULE_HEADER_SIZE = 512
CORE1_MODULE_MAGIC = b"RC1M"
GLYPH_TABLE_OFFSET = 0x11C000
GLYPH_TABLE_MAGIC = b"RGPT"
CORE1_AAC_CAPACITY = CORE1_MODULE_CAPACITY
GLYPH_TABLE_SIZE = 512
GLYPH_TABLE_HEADER = struct.Struct("<4sII")
GLYPH_TABLE_ENTRY = struct.Struct("<III")
GLYPH_TABLE_CRC_OFFSET = GLYPH_TABLE_SIZE - 4
GLYPH_FACE_LIMIT = (GLYPH_TABLE_CRC_OFFSET - GLYPH_TABLE_HEADER.size) // GLYPH_TABLE_ENTRY.size
IMAGE_LIMIT = 0x74C000


def glyph_regions(limit=IMAGE_LIMIT):
    return ((GLYPH_TABLE_OFFSET + GLYPH_TABLE_SIZE, limit),)


GLYPH_REGIONS = glyph_regions()
CODE_LIMIT = OVERLAY_BASE
DATA_BASE = 0x03004000
ENTRY_SP = DATA_BASE
LOADER_START = 0x0304A000
VECTOR_SIZE = 8
DEFAULT_VERSION = (0, 9, 0)
ELF_IDENT = b"\x7fELF\x01\x01"
ELF_HEADER = struct.Struct("<16sHHIIIIIHHHHHH")
ELF_SECTION = struct.Struct("<10I")
ELF_SYMBOL = struct.Struct("<IIIBBH")
STB_GLOBAL = 1
STB_WEAK = 2
STT_OBJECT = 1
STT_FUNC = 2
SHN_UNDEF = 0
SHN_ABS = 0xFFF1
SHF_ALLOC = 2
SHT_NOBITS = 8
FIRMWARE_SECTIONS = (".code", ".data", ".bss", ".resident")


class ImageError(Exception):
    pass


@dataclass(frozen=True)
class Firmware:
    code: bytes
    data: bytes
    bss_size: int
    resident: bytes = b""


def crc_table():
    table = []
    for index in range(256):
        value = index << 24
        for _ in range(8):
            value = (value << 1) ^ POLYNOMIAL if value & 0x80000000 else value << 1
            value &= 0xFFFFFFFF
        table.append(value)
    return table


CRC_TABLE = crc_table()
ZERO_RUN = re.compile(rb"\x00{256,}")


def crc_bytes(value, data):
    for byte in data:
        value = ((value << 8) & 0xFFFFFFFF) ^ CRC_TABLE[(value >> 24) ^ byte]
    return value


def apply_matrix(matrix, value):
    result = 0
    for column in matrix:
        if value & 1:
            result ^= column
        value >>= 1
    return result


def zero_powers(count):
    matrix = [crc_bytes(1 << bit, b"\x00") for bit in range(32)]
    powers = []
    for _ in range(count):
        powers.append(matrix)
        matrix = [apply_matrix(matrix, column) for column in matrix]
    return powers


ZERO_POWERS = zero_powers(32)


def crc_zeros(value, count):
    for matrix in ZERO_POWERS:
        if not count:
            break
        if count & 1:
            value = apply_matrix(matrix, value)
        count >>= 1
    return value


def crc32(data):
    data = memoryview(data).cast("B")
    value, position = 0, 0
    for run in ZERO_RUN.finditer(data):
        value = crc_bytes(value, data[position:run.start()])
        value = crc_zeros(value, run.end() - run.start())
        position = run.end()
    return crc_bytes(value, data[position:])


def word(data, offset):
    return struct.unpack_from("<I", data, offset)[0]


def round_up(value, unit):
    return (value + unit - 1) // unit * unit


def place_overlay(image, code_crc, overlay, offset, capacity, magic):
    if not overlay:
        return 0
    if len(overlay) > capacity or len(overlay) < OVERLAY_HEADER_SIZE:
        raise ImageError(f"the overlay must be {OVERLAY_HEADER_SIZE} to {capacity:#x} bytes")
    header = magic + struct.pack("<III", len(overlay), crc32(overlay[OVERLAY_HEADER_SIZE:]),
                                 code_crc)
    image[offset:offset + len(overlay)] = header + overlay[OVERLAY_HEADER_SIZE:]
    return offset + len(overlay)


def place_headed(image, code_crc, section):
    content, offset, capacity, magic, label = section
    if not content:
        return 0
    if len(content) > capacity or len(content) < RESIDENT_HEADER_SIZE:
        raise ImageError(f"the {label} must be {RESIDENT_HEADER_SIZE} to {capacity:#x} bytes")
    header = magic + struct.pack("<III", len(content), crc32(content[RESIDENT_HEADER_SIZE:]),
                                 code_crc)
    image[offset:offset + len(content)] = header + content[RESIDENT_HEADER_SIZE:]
    return offset + len(content)


def place_resident(image, code_crc, resident):
    return place_headed(image, code_crc, (resident, RESIDENT_OFFSET, RESIDENT_CAPACITY,
                                          RESIDENT_MAGIC, "resident tables"))


def place_assets(image, code_crc, assets):
    if not assets:
        return 0
    headed = bytes(ASSETS_HEADER_SIZE) + assets
    return place_headed(image, code_crc, (headed, ASSETS_OFFSET, ASSETS_CAPACITY,
                                          ASSETS_MAGIC, "built-in assets"))


def place_core1_module(image, code_crc, program, offset, capacity=CORE1_MODULE_CAPACITY):
    if not program:
        return 0
    if len(program) > capacity:
        raise ImageError(f"the core 1 program must fit {capacity:#x} bytes")
    header = CORE1_MODULE_MAGIC + struct.pack("<III", len(program), crc32(program), code_crc)
    start = offset + CORE1_MODULE_HEADER_SIZE
    image[offset:offset + len(header)] = header
    image[start:start + len(program)] = program
    return start + len(program)


def glyph_face_offsets(sizes, regions=GLYPH_REGIONS):
    """Image offsets for faces of these sizes: largest first, first fit, 512-byte aligned."""
    free = [list(region) for region in regions]
    offsets = [0] * len(sizes)
    for index in sorted(range(len(sizes)), key=lambda item: -sizes[item]):
        if sizes[index] == 0:
            continue
        for region in free:
            if region[1] - region[0] >= sizes[index]:
                offsets[index] = region[0]
                region[0] += (sizes[index] + 511) // 512 * 512
                break
        else:
            raise ImageError(f"glyph face {index + 1} ({sizes[index]:,} bytes) doesn't fit the image")
    return offsets


def place_glyph_faces(image, code_crc, faces, regions=GLYPH_REGIONS):
    if not faces:
        return 0
    if len(faces) > GLYPH_FACE_LIMIT:
        raise ImageError(f"the glyph table holds at most {GLYPH_FACE_LIMIT} faces")
    offsets = glyph_face_offsets([len(face) for face in faces], regions)
    table = bytearray(GLYPH_TABLE_SIZE)
    GLYPH_TABLE_HEADER.pack_into(table, 0, GLYPH_TABLE_MAGIC, len(faces), code_crc)
    end = GLYPH_TABLE_OFFSET + GLYPH_TABLE_SIZE
    for index, (face, offset) in enumerate(zip(faces, offsets)):
        GLYPH_TABLE_ENTRY.pack_into(table, GLYPH_TABLE_HEADER.size + GLYPH_TABLE_ENTRY.size * index,
                                    offset, len(face), crc32(face))
        image[offset:offset + len(face)] = face
        if face:
            end = max(end, offset + len(face))
    struct.pack_into("<I", table, GLYPH_TABLE_CRC_OFFSET, crc32(table[:GLYPH_TABLE_CRC_OFFSET]))
    image[GLYPH_TABLE_OFFSET:GLYPH_TABLE_OFFSET + GLYPH_TABLE_SIZE] = table
    return end


def glyph_faces_in(image):
    """The faces an image's glyph table lists, as bytes (empty for an empty face)."""
    if len(image) < GLYPH_TABLE_OFFSET + 8:
        return []
    magic, count, _ = GLYPH_TABLE_HEADER.unpack_from(image, GLYPH_TABLE_OFFSET)
    if magic != GLYPH_TABLE_MAGIC:
        return []
    entries = [GLYPH_TABLE_ENTRY.unpack_from(image, GLYPH_TABLE_OFFSET + GLYPH_TABLE_HEADER.size
                                             + GLYPH_TABLE_ENTRY.size * index)
               for index in range(count)]
    return [image[offset:offset + size] for offset, size, _ in entries]


def check_firmware(firmware):
    code, data = firmware.code, firmware.data
    if len(code) % 4 or len(data) % 4:
        raise ImageError("code and data must be multiples of 4 bytes")
    if len(code) < VECTOR_SIZE:
        raise ImageError("the code must start with an 8-byte vector table")
    if firmware.resident and (len(firmware.resident) % 4 or
                              len(firmware.resident) < RESIDENT_HEADER_SIZE):
        raise ImageError("the resident tables must start with a 16-byte header, in whole words")
    stack, reset = struct.unpack_from("<II", code)
    if stack != ENTRY_SP:
        raise ImageError(f"the entry stack must be {ENTRY_SP:#010x}")
    if not reset & 1:
        raise ImageError("the reset handler needs the Thumb bit")
    if not CODE_BASE <= reset & ~1 < CODE_BASE + len(code):
        raise ImageError("the reset handler must be inside the code block")
    if CODE_BASE + len(code) > CODE_LIMIT:
        raise ImageError(f"code is {len(code)} bytes and would reach {CODE_LIMIT:#010x}")
    if DATA_BASE + len(data) + firmware.bss_size > LOADER_START:
        raise ImageError(f".data and .bss would reach the boot loader at {LOADER_START:#010x}")


def text_field(text, name, size):
    try:
        encoded = text.encode("ascii")
    except UnicodeEncodeError:
        raise ImageError(f"the {name} must be ASCII") from None
    if len(encoded) >= size:
        raise ImageError(f"the {name} is longer than {size - 1} characters")
    return encoded.ljust(size, b"\x00")


def bcd_date(date):
    year, month, day = date
    return int(f"{month:02d}{day:02d}{year:04d}", 16)


def check_version(version):
    major, minor, patch = version
    if not (0 <= major <= 0xFF and 0 <= minor <= 0xFF and 0 <= patch <= 0xFFFF):
        raise ImageError("the version must be major.minor.patch with parts up to 255, 255, 65535")


def segments_for(firmware):
    code, data = firmware.code, firmware.data
    segments = [(CODE_OFFSET, CODE_BASE, len(code), len(code))]
    data_offset = round_up(CODE_OFFSET + len(code), 4)
    boot_size = CODE_OFFSET + len(code)
    if data:
        boot_size = data_offset + len(data)
    if len(data) + firmware.bss_size:
        segments.append((data_offset if data else 0, DATA_BASE, len(data),
                         len(data) + firmware.bss_size))
    if boot_size > BOOT_LIMIT:
        raise ImageError(f"code and data end at {boot_size:#x}, past the boot limit "
                         f"{BOOT_LIMIT:#x}")
    return segments, data_offset, boot_size


def write_header(image, firmware, build_tag, segments, boot_size, image_size):
    tag = text_field(build_tag, "build tag", BUILD_TAG_SIZE)
    entry_pc = word(firmware.code, 4)
    HEADER.pack_into(image, 0, RBFW_MAGIC, RBFW_VERSION, MODEL_ID, 0, tag, ENTRY_SP, entry_pc,
                     len(segments), image_size, zlib.crc32(image[HEADER_SIZE:image_size]))
    for index, segment in enumerate(segments):
        SEGMENT.pack_into(image, SEGMENTS_OFFSET + index * SEGMENT.size, *segment)
    struct.pack_into("<II", image, BOOT_SIZE_OFFSET, boot_size,
                     zlib.crc32(image[HEADER_SIZE:boot_size]))
    struct.pack_into("<I", image, HEADER_CRC_OFFSET, zlib.crc32(image[:HEADER_CRC_OFFSET]))


def build_image(firmware, build_tag, date, overlay=b"", core1_mp3=b"", core1_flac=b"",
                version=DEFAULT_VERSION, glyph_faces=(), core1_aac=b"", core1_opus=b"",
                usb_overlay=b"", fit_overlay=b"", core1_fit=b"", assets=b""):
    check_firmware(firmware)
    check_version(version)
    text_field(build_tag, "build tag", BUILD_TAG_SIZE)
    segments, data_offset, boot_size = segments_for(firmware)
    image = bytearray(IMAGE_LIMIT)
    image[CODE_OFFSET:CODE_OFFSET + len(firmware.code)] = firmware.code
    image[data_offset:data_offset + len(firmware.data)] = firmware.data
    major, minor, patch = version
    INFO.pack_into(image, INFO_OFFSET, INFO_MAGIC, bcd_date(date), major << 24 | minor << 16,
                   patch)
    code_crc = crc32(firmware.code)
    ends = [boot_size, INFO_OFFSET + INFO.size,
            place_resident(image, code_crc, firmware.resident),
            place_overlay(image, code_crc, overlay, OVERLAY_OFFSET, OVERLAY_CAPACITY,
                          OVERLAY_MAGIC),
            place_overlay(image, code_crc, usb_overlay, USB_OVERLAY_OFFSET,
                          USB_OVERLAY_CAPACITY, USB_OVERLAY_MAGIC),
            place_overlay(image, code_crc, fit_overlay, FIT_OVERLAY_OFFSET,
                          FIT_OVERLAY_CAPACITY, FIT_OVERLAY_MAGIC),
            place_core1_module(image, code_crc, core1_mp3, CORE1_MP3_OFFSET),
            place_core1_module(image, code_crc, core1_flac, CORE1_FLAC_OFFSET),
            place_core1_module(image, code_crc, core1_aac, CORE1_AAC_OFFSET, CORE1_AAC_CAPACITY),
            place_core1_module(image, code_crc, core1_opus, CORE1_OPUS_OFFSET),
            place_core1_module(image, code_crc, core1_fit, CORE1_FIT_OFFSET, CORE1_FIT_CAPACITY),
            place_assets(image, code_crc, assets),
            place_glyph_faces(image, code_crc, tuple(glyph_faces))]
    image_size = round_up(max(ends), SECTOR_SIZE)
    if image_size > IMAGE_LIMIT:
        raise ImageError(f"the image would be {image_size:#x} bytes, past {IMAGE_LIMIT:#x}")
    del image[image_size:]
    write_header(image, firmware, build_tag, segments, boot_size, image_size)
    return bytes(image)


def pack_uf2(image, family_id=UF2_FAMILY_ID):
    count = (len(image) + UF2_PAYLOAD_SIZE - 1) // UF2_PAYLOAD_SIZE
    blocks = bytearray(count * UF2_BLOCK_SIZE)
    for number in range(count):
        start = number * UF2_PAYLOAD_SIZE
        chunk = image[start:start + UF2_PAYLOAD_SIZE]
        block = number * UF2_BLOCK_SIZE
        UF2_HEADER.pack_into(blocks, block, UF2_MAGIC_START0, UF2_MAGIC_START1,
                             UF2_FLAG_FAMILY_ID, start, len(chunk), number, count, family_id)
        blocks[block + UF2_HEADER.size:block + UF2_HEADER.size + len(chunk)] = chunk
        struct.pack_into("<I", blocks, block + UF2_END_OFFSET, UF2_MAGIC_END)
    return bytes(blocks)


@dataclass(frozen=True)
class Section:
    kind: int
    flags: int
    address: int
    content: bytes
    size: int


def elf_sections(elf):
    if elf[:len(ELF_IDENT)] != ELF_IDENT or len(elf) < ELF_HEADER.size:
        raise ImageError("not a 32-bit little-endian ELF file")
    fields = ELF_HEADER.unpack_from(elf)
    table, count, names_index = fields[6], fields[12], fields[13]
    raw = [ELF_SECTION.unpack_from(elf, table + index * ELF_SECTION.size)
           for index in range(count)]
    names = raw[names_index]
    sections = {}
    for name, kind, flags, address, offset, size, *_ in raw:
        start = names[4] + name
        label = elf[start:elf.index(b"\x00", start)].decode("ascii")
        content = b"" if kind == SHT_NOBITS else elf[offset:offset + size]
        sections[label] = Section(kind, flags, address, content, size)
    return sections


def check_sections(sections):
    if ".code" not in sections or ".data" not in sections:
        raise ImageError("the ELF needs .code and .data sections")
    stray = [name for name, section in sections.items()
             if section.flags & SHF_ALLOC and section.size and section.kind != SHT_NOBITS
             and name not in FIRMWARE_SECTIONS]
    if stray:
        raise ImageError("loaded sections the image would drop: " + ", ".join(sorted(stray)))
    if sections[".code"].address != CODE_BASE or sections[".data"].address != DATA_BASE:
        raise ImageError(f".code must be at {CODE_BASE:#010x} and .data at {DATA_BASE:#010x}")
    resident = sections.get(".resident")
    if resident is not None and resident.size and resident.address != RESIDENT_BASE:
        raise ImageError(f".resident must be at {RESIDENT_BASE:#010x}")


def firmware_from_elf(elf):
    sections = elf_sections(elf)
    check_sections(sections)
    code, data = sections[".code"].content, sections[".data"].content
    bss = sections.get(".bss")
    if bss is not None and bss.size and bss.address != DATA_BASE + len(data):
        raise ImageError(".bss must directly follow .data")
    resident = sections.get(".resident")
    return Firmware(code=code, data=data, bss_size=bss.size if bss is not None else 0,
                    resident=resident.content if resident is not None else b"")


def overlay_from_elf(elf, zeroed=False):
    sections = elf_sections(elf)
    overlay = sections.get(".overlay")
    if overlay is None or overlay.address != OVERLAY_BASE:
        raise ImageError(f"the overlay ELF needs an .overlay section at {OVERLAY_BASE:#010x}")
    allowed = {".overlay", ".bss"} if zeroed else {".overlay"}
    stray = [name for name, section in sections.items()
             if section.flags & SHF_ALLOC and section.size and name not in allowed]
    if stray:
        raise ImageError("the overlay may only hold code and constants: " + ", ".join(sorted(stray)))
    bss = sections.get(".bss")
    if zeroed and bss is not None and bss.size:
        if bss.kind != SHT_NOBITS or bss.address < OVERLAY_BASE + overlay.size:
            raise ImageError("the overlay's .bss must be zeroed memory after its code")
        if bss.address + bss.size > OVERLAY_BASE + OVERLAY_CAPACITY:
            raise ImageError(f"the overlay and its .bss must fit {OVERLAY_CAPACITY:#x} bytes")
    return overlay.content


def elf_symbols(elf):
    """(name, binding, type, section index) for every entry of the ELF's .symtab."""
    sections = elf_sections(elf)
    symtab, strtab = sections.get(".symtab"), sections.get(".strtab")
    if symtab is None or strtab is None:
        return []
    names = strtab.content
    symbols = []
    for offset in range(0, len(symtab.content) - ELF_SYMBOL.size + 1, ELF_SYMBOL.size):
        name, _, _, info, _, index = ELF_SYMBOL.unpack_from(symtab.content, offset)
        label = names[name:names.index(b"\x00", name)].decode("ascii", "replace")
        symbols.append((label, info >> 4, info & 0xF, index))
    return symbols


def overlay_copies(main_elf, overlay_elf):
    """Functions and tables the overlay holds its own copy of although the main program has them.

    The overlay should call the main program's copy; its own would duplicate code, and for a
    module with state, the state.
    """
    main_names = {name.split(".")[0] for name, _, kind, index in elf_symbols(main_elf)
                  if kind in (STT_OBJECT, STT_FUNC) and index != SHN_UNDEF}
    return sorted(name for name, binding, kind, index in elf_symbols(overlay_elf)
                  if binding in (STB_GLOBAL, STB_WEAK) and kind in (STT_OBJECT, STT_FUNC)
                  and index not in (SHN_UNDEF, SHN_ABS) and name in main_names)


def check_overlay_copies(main_elf, overlay_elf, label):
    copies = overlay_copies(main_elf, overlay_elf)
    if copies:
        raise ImageError(f"the {label} has its own copy of what the main program has: "
                         + ", ".join(copies) + " (add them to RIPPL_OVERLAY_IMPORTS)")


def git_output(directory, *arguments):
    result = subprocess.run(["git", "-C", str(directory), *arguments],
                            capture_output=True, text=True, check=False)
    return result.stdout.strip() if result.returncode == 0 else None


def default_build_tag(directory):
    commit = git_output(directory, "rev-parse", "--short=7", "HEAD")
    if not commit:
        return "unknown"
    dirty = git_output(directory, "status", "--porcelain", "--untracked-files=no")
    return commit[:7] + ("+" if dirty else "")


def default_date():
    today = datetime.date.today()
    return today.year, today.month, today.day


def parse_date(text):
    try:
        year, month, day = (int(part) for part in text.split("-"))
    except ValueError:
        raise argparse.ArgumentTypeError("use YYYY-MM-DD") from None
    return year, month, day


def parse_version(text):
    try:
        major, minor, patch = (int(part) for part in text.split("."))
    except ValueError:
        raise argparse.ArgumentTypeError("use major.minor.patch") from None
    return major, minor, patch



def parse_arguments(argv):
    parser = argparse.ArgumentParser(description="Pack a device build into a rippl-boot image")
    parser.add_argument("--version", type=parse_version, default=DEFAULT_VERSION,
                        help="major.minor.patch written to the info block")
    parser.add_argument("--elf", type=Path, required=True,
                        help="device ELF with .code at 0x03050000 and .data at 0x03004000")
    parser.add_argument("--build-tag", help="defaults to the short git commit, + when dirty")
    parser.add_argument("--date", type=parse_date, help="YYYY-MM-DD; defaults to today")
    parser.add_argument("--overlay", type=Path, help="rescan overlay ELF linked at 0x03080000")
    parser.add_argument("--usb-overlay", type=Path,
                        help="USB and update overlay ELF linked at 0x03080000")
    parser.add_argument("--assets", type=Path, help="built-in UI assets binary for the RAST slot")
    parser.add_argument("--core1-mp3", type=Path, help="core 1 MP3 program, a raw binary")
    parser.add_argument("--core1-flac", type=Path, help="core 1 FLAC program, a raw binary")
    parser.add_argument("--fit-overlay", type=Path, help="equaliser fit overlay ELF")
    parser.add_argument("--core1-aac", type=Path, help="core 1 AAC program, a raw binary")
    parser.add_argument("--core1-fit", type=Path, help="core 1 equaliser fit program, a raw binary")
    parser.add_argument("--core1-opus", type=Path, help="core 1 Opus program, a raw binary")
    parser.add_argument("--glyph-face", type=Path, action="append", default=[],
                        help="glyph pack face, in face order; a missing file is an empty face")
    parser.add_argument("--output", type=Path, required=True, help="the raw RBFW image")
    parser.add_argument("--uf2", type=Path, help="also write the image as a UF2 file")
    return parser.parse_args(argv)


def write_file(path, content):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(content)


def main(argv=None):
    arguments = parse_arguments(argv)
    build_tag = arguments.build_tag or default_build_tag(Path(__file__).resolve().parents[1])
    date = arguments.date or default_date()
    try:
        main_elf = arguments.elf.read_bytes()
        firmware = firmware_from_elf(main_elf)
        overlay = usb_overlay = fit_overlay = b""
        if arguments.overlay:
            overlay_elf = arguments.overlay.read_bytes()
            check_overlay_copies(main_elf, overlay_elf, "rescan overlay")
            overlay = overlay_from_elf(overlay_elf)
        if arguments.usb_overlay:
            usb_overlay_elf = arguments.usb_overlay.read_bytes()
            check_overlay_copies(main_elf, usb_overlay_elf, "USB overlay")
            usb_overlay = overlay_from_elf(usb_overlay_elf, zeroed=True)
        if arguments.fit_overlay:
            fit_overlay_elf = arguments.fit_overlay.read_bytes()
            check_overlay_copies(main_elf, fit_overlay_elf, "equaliser fit overlay")
            fit_overlay = overlay_from_elf(fit_overlay_elf)
        assets = arguments.assets.read_bytes() if arguments.assets else b""
        core1_mp3 = arguments.core1_mp3.read_bytes() if arguments.core1_mp3 else b""
        core1_flac = arguments.core1_flac.read_bytes() if arguments.core1_flac else b""
        core1_aac = arguments.core1_aac.read_bytes() if arguments.core1_aac else b""
        core1_opus = arguments.core1_opus.read_bytes() if arguments.core1_opus else b""
        core1_fit = arguments.core1_fit.read_bytes() if arguments.core1_fit else b""
        glyph_faces = [path.read_bytes() if path.exists() else b""
                       for path in arguments.glyph_face]
        image = build_image(firmware, build_tag, date, overlay, core1_mp3, core1_flac,
                            arguments.version, glyph_faces, core1_aac, core1_opus, usb_overlay,
                            fit_overlay, core1_fit, assets)
    except ImageError as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    write_file(arguments.output, image)
    if arguments.uf2:
        write_file(arguments.uf2, pack_uf2(image))
    print(f"wrote {arguments.output} ({build_tag}): "
          f"code {len(firmware.code):,} bytes, "
          f"overlay {len(overlay):,} bytes, resident {len(firmware.resident):,} bytes, "
          f"assets {len(assets):,} bytes, "
          f"USB overlay {len(usb_overlay):,} bytes, "
          f"core 1 MP3 {len(core1_mp3):,} bytes, "
          f"core 1 FLAC {len(core1_flac):,} bytes, core 1 AAC {len(core1_aac):,} bytes, "
          f"core 1 Opus {len(core1_opus):,} bytes, "
          f"glyph faces {sum(len(face) for face in glyph_faces):,} bytes, "
          f".data {len(firmware.data)} bytes, .bss {firmware.bss_size:,} bytes, "
          f"image {word(image, IMAGE_SIZE_OFFSET):,} bytes, "
          f"boot {word(image, BOOT_SIZE_OFFSET):,} bytes, "
          f"body crc {word(image, BODY_CRC_OFFSET):#010x}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
