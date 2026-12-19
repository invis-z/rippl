import datetime
import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

TOOLS_DIRECTORY = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS_DIRECTORY))

import make_image

RESET = 0x03050101
CODE_OFFSET = 0x200
INFO_OFFSET = 0x037E00


def word(data, offset):
    return struct.unpack_from("<I", data, offset)[0]


def segment(data, index):
    return struct.unpack_from("<4I", data, 48 + 16 * index)


def boot_fields(image):
    return image[48:120]


def vector_table(stack=0x03004000, reset=RESET, size=256):
    return struct.pack("<II", stack, reset) + bytes(size - 8)


def firmware(code_tail=b"\xAA" * 64, data=b"\x55" * 8, bss_size=0x100, stack=0x03004000,
             reset=RESET, resident=b""):
    return make_image.Firmware(code=vector_table(stack, reset) + code_tail, data=data,
                               bss_size=bss_size, resident=resident)


def build(firmware_parts=None, **options):
    settings = {"build_tag": "abc1234", "date": (2026, 10, 14)}
    settings.update(options)
    return make_image.build_image(firmware_parts or firmware(), **settings)


SHF_ALLOC = 2
SHT_PROGBITS = 1
SHT_STRTAB = 3
SHT_NOBITS = 8


def elf_file(sections):
    sections = [("", 0, 0, 0, b"", 0), *sections]
    names = b"\x00"
    name_offsets = []
    for section in sections[1:]:
        name_offsets.append(len(names))
        names += section[0].encode() + b"\x00"
    name_offsets.append(len(names))
    names += b".shstrtab\x00"
    sections.append((".shstrtab", SHT_STRTAB, 0, 0, names, len(names)))
    body = bytearray(52)
    file_offsets = []
    for _, kind, _, _, content, _ in sections:
        file_offsets.append(len(body))
        body += b"" if kind == SHT_NOBITS else content
        body += bytes(-len(body) % 4)
    headers_offset = len(body)
    for index, (_, kind, flags, address, _, size) in enumerate(sections):
        name = 0 if index == 0 else name_offsets[index - 1]
        body += struct.pack("<10I", name, kind, flags, address, file_offsets[index], size,
                            0, 0, 4, 0)
    body[:52] = b"\x7fELF\x01\x01\x01" + bytes(9) + struct.pack(
        "<HHIIIIIHHHHHH", 2, 40, 1, RESET, 0, headers_offset, 0, 52, 0, 0, 40,
        len(sections), len(sections) - 1)
    return bytes(body)


def firmware_elf(parts, extra=()):
    sections = [
        (".code", SHT_PROGBITS, SHF_ALLOC, 0x03050000, parts.code, len(parts.code)),
        (".data", SHT_PROGBITS, SHF_ALLOC | 1, 0x03004000, parts.data, len(parts.data)),
        (".bss", SHT_NOBITS, SHF_ALLOC | 1, 0x03004000 + len(parts.data), b"", parts.bss_size),
        *extra,
    ]
    return elf_file(sections)



class CrcTest(unittest.TestCase):
    def test_the_empty_crc_is_zero(self):
        self.assertEqual(0, make_image.crc32(b""))

    def test_appending_the_crc_big_endian_leaves_a_zero_residue(self):
        data = b"Echo Mini"
        self.assertEqual(0, make_image.crc32(data + make_image.crc32(data).to_bytes(4, "big")))

    def test_skipping_zero_runs_matches_the_byte_by_byte_crc(self):
        for zeros in (255, 256, 257, 4096, 100003):
            data = b"\x12\x34" + bytes(zeros) + b"\x56" + bytes(zeros)
            self.assertEqual(make_image.crc_bytes(0, data), make_image.crc32(data), zeros)

    def test_the_polynomial_is_not_the_standard_one(self):
        self.assertEqual(0x04C10DB7, make_image.crc32(b"\x01"))


class HeaderTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.parts = firmware()
        cls.image = build(cls.parts, build_tag="abc1234+")

    def test_the_header_starts_with_the_magic_version_model_and_flags(self):
        self.assertEqual(b"RBFW", self.image[:4])
        self.assertEqual(0x57464252, word(self.image, 0))
        self.assertEqual((1, 1), struct.unpack_from("<HH", self.image, 4))
        self.assertEqual(0, word(self.image, 8))

    def test_the_build_tag_is_nul_padded_ascii(self):
        self.assertEqual(b"abc1234+" + bytes(8), self.image[12:28])

    def test_the_entry_is_the_stack_and_the_code_reset_handler(self):
        self.assertEqual(0x03004000, word(self.image, 28))
        self.assertEqual(RESET, word(self.image, 32))

    def test_the_header_crc_covers_the_first_508_bytes(self):
        self.assertEqual(zlib.crc32(self.image[:508]), word(self.image, 508))

    def test_every_other_header_byte_is_zero(self):
        self.assertFalse(any(self.image[48 + 2 * 16:112]))
        self.assertFalse(any(self.image[120:508]))

    def test_the_image_size_is_the_file_size_in_whole_sectors(self):
        self.assertEqual(len(self.image), word(self.image, 40))
        self.assertEqual(0, len(self.image) % 512)

    def test_the_body_crc_covers_everything_after_the_header(self):
        self.assertEqual(zlib.crc32(self.image[512:]), word(self.image, 44))

    def test_the_header_names_the_command_line_constants(self):
        self.assertEqual((0x200, 0x037E00, 0xA7BA167B, 0x74C000),
                         (make_image.HEADER_SIZE, make_image.INFO_OFFSET,
                          make_image.UF2_FAMILY_ID, make_image.IMAGE_LIMIT))

    def test_a_build_tag_of_16_characters_is_refused(self):
        build(build_tag="x" * 15)
        with self.assertRaises(make_image.ImageError):
            build(build_tag="x" * 16)

    def test_a_non_ascii_build_tag_is_refused(self):
        with self.assertRaises(make_image.ImageError):
            build(build_tag="é")


class SegmentTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.parts = firmware(data=b"\x55" * 12, bss_size=0x100)
        cls.image = build(cls.parts)
        cls.code_size = len(cls.parts.code)

    def test_there_are_two_segments(self):
        self.assertEqual(2, word(self.image, 36))

    def test_segment_0_loads_the_code_from_the_sector_after_the_header(self):
        self.assertEqual((0x200, 0x03050000, self.code_size, self.code_size),
                         segment(self.image, 0))
        self.assertEqual(self.parts.code, self.image[0x200:0x200 + self.code_size])

    def test_segment_1_loads_the_data_after_the_code_and_zeroes_the_bss(self):
        offset = 0x200 + self.code_size
        self.assertEqual((offset, 0x03004000, 12, 12 + 0x100), segment(self.image, 1))
        self.assertEqual(self.parts.data, self.image[offset:offset + 12])

    def test_the_boot_range_ends_with_the_data_and_has_its_own_crc(self):
        end = 0x200 + self.code_size + 12
        self.assertEqual(end, word(self.image, 112))
        self.assertEqual(zlib.crc32(self.image[512:end]), word(self.image, 116))

    def test_bss_without_data_has_no_file_bytes(self):
        parts = firmware(data=b"", bss_size=0x40)
        image = build(parts)
        self.assertEqual((0, 0x03004000, 0, 0x40), segment(image, 1))
        self.assertEqual(0x200 + len(parts.code), word(image, 112))

    def test_no_data_and_no_bss_means_one_segment(self):
        parts = firmware(data=b"", bss_size=0)
        image = build(parts)
        self.assertEqual(1, word(image, 36))
        self.assertEqual((0, 0, 0, 0), segment(image, 1))
        self.assertEqual(0x200 + len(parts.code), word(image, 112))

    def test_a_boot_range_that_reaches_the_info_block_is_refused(self):
        code_tail = bytes(0x30000 - 256)
        data = 0x037E00 - 0x200 - 0x30000
        self.assertEqual(0x037E00, word(build(firmware(code_tail, b"\x01" * data)), 112))
        with self.assertRaises(make_image.ImageError):
            build(firmware(code_tail, b"\x01" * (data + 4)))


class InfoBlockTest(unittest.TestCase):
    def test_the_info_block_holds_the_date_and_version(self):
        image = build(date=(2026, 10, 22), version=(1, 2, 300))
        self.assertEqual((b"RINF", 0x10222026, 0x01020000, 300),
                         struct.unpack_from("<4sIII", image, INFO_OFFSET))

    def test_the_info_block_lies_outside_the_boot_range(self):
        image = build()
        self.assertLessEqual(word(image, 112), INFO_OFFSET)
        self.assertFalse(any(image[word(image, 112):INFO_OFFSET]))

    def test_a_version_part_out_of_range_is_refused(self):
        for version in ((256, 0, 0), (0, 256, 0), (0, 0, 0x10000), (-1, 0, 0)):
            with self.assertRaises(make_image.ImageError, msg=str(version)):
                build(version=version)


class ImageSizeTest(unittest.TestCase):
    def test_a_bare_image_ends_after_the_info_block(self):
        self.assertEqual(0x038000, len(build()))

    def test_the_image_ends_at_the_last_part_rounded_up_to_a_sector(self):
        image = build(core1_mp3=b"\x01" * 3)
        end = make_image.CORE1_MP3_OFFSET + 512 + 3
        self.assertEqual((end + 511) // 512 * 512, len(image))
        self.assertEqual(len(image), word(image, 40))

    def test_a_part_ending_on_a_sector_boundary_adds_nothing(self):
        image = build(core1_mp3=b"\x01" * 1024)
        self.assertEqual(make_image.CORE1_MP3_OFFSET + 512 + 1024, len(image))

    def test_the_body_crc_covers_the_parts(self):
        image = build(assets=b"\x5A" * 100, glyph_faces=[b"\x01" * 700])
        self.assertEqual(zlib.crc32(image[512:]), word(image, 44))
        self.assertEqual(zlib.crc32(image[:508]), word(image, 508))


class FirmwareRulesTest(unittest.TestCase):
    def assert_refused(self, parts):
        with self.assertRaises(make_image.ImageError):
            build(parts)

    def test_code_shorter_than_a_vector_table_is_refused(self):
        self.assert_refused(make_image.Firmware(code=b"\x00" * 4, data=b"", bss_size=0))

    def test_data_need_not_start_with_a_vector_table(self):
        image = build(firmware(data=b"\x01\x02\x03\x04"))
        self.assertEqual(RESET, word(image, 32))

    def test_an_entry_stack_other_than_0x03004000_is_refused(self):
        self.assert_refused(firmware(stack=0x03003000))

    def test_a_reset_handler_without_the_thumb_bit_is_refused(self):
        self.assert_refused(firmware(reset=0x03050100))

    def test_a_reset_handler_outside_the_code_block_is_refused(self):
        self.assert_refused(firmware(reset=0x03004001))
        self.assert_refused(firmware(reset=0x03050000 + 256 + 64 + 1))

    def test_a_reset_handler_on_the_last_code_halfword_is_accepted(self):
        reset = 0x03050000 + 256 + 64 - 2 + 1
        self.assertEqual(reset, word(build(firmware(reset=reset)), 32))

    def test_code_past_high_ram_is_refused(self):
        limit = make_image.CODE_LIMIT - make_image.CODE_BASE - 256
        self.assert_refused(firmware(code_tail=b"\x00" * (limit + 4)))

    def test_data_and_bss_reaching_the_boot_loader_are_refused(self):
        self.assert_refused(firmware(bss_size=0x46000 - 8 + 4))

    def test_data_and_bss_ending_at_the_boot_loader_are_accepted(self):
        build(firmware(bss_size=0x46000 - 8))

    def test_unaligned_code_is_refused(self):
        self.assert_refused(firmware(code_tail=b"\x00" * 3))

    def test_unaligned_data_is_refused(self):
        self.assert_refused(firmware(data=b"\x00" * 2))


class Uf2Test(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.image = bytes(range(256)) * 4 + b"\xEE" * 100
        cls.uf2 = make_image.pack_uf2(cls.image)

    def block(self, number):
        return self.uf2[512 * number:512 * (number + 1)]

    def test_every_256_bytes_take_one_512_byte_block(self):
        self.assertEqual(5 * 512, len(self.uf2))

    def test_each_block_has_the_magics_flags_address_size_numbers_and_family(self):
        for number in range(5):
            block = self.block(number)
            size = 100 if number == 4 else 256
            self.assertEqual((0x0A324655, 0x9E5D5157, 0x2000, number * 256, size, number, 5,
                              0xA7BA167B), struct.unpack_from("<8I", block), number)
            self.assertEqual(0x0AB16F30, word(block, 508))

    def test_the_last_block_is_short_and_zero_padded(self):
        block = self.block(4)
        self.assertEqual(b"\xEE" * 100, block[32:132])
        self.assertFalse(any(block[132:508]))

    def test_the_payloads_join_back_into_the_image(self):
        payloads = [self.block(number)[32:32 + word(self.block(number), 16)]
                    for number in range(5)]
        self.assertEqual(self.image, b"".join(payloads))

    def test_another_family_can_be_named(self):
        self.assertEqual(0x12345678, word(make_image.pack_uf2(b"\x01", 0x12345678), 28))

    def test_a_built_image_round_trips_through_uf2(self):
        image = build(core1_mp3=b"\x07" * 1000)
        uf2 = make_image.pack_uf2(image)
        self.assertEqual(len(image) // 256, word(uf2, 24))
        joined = b"".join(uf2[offset + 32:offset + 32 + word(uf2, offset + 16)]
                          for offset in range(0, len(uf2), 512))
        self.assertEqual(image, joined)


class CommandTest(unittest.TestCase):
    def test_the_stock_format_options_are_gone(self):
        arguments = vars(make_image.parse_arguments(["--elf", "a", "--output", "b"]))
        for name in ("brand", "nm", "image_mib"):
            self.assertNotIn(name, arguments)
        self.assertIsNone(arguments["uf2"])

    def test_the_command_writes_the_image_and_its_uf2(self):
        with tempfile.TemporaryDirectory() as directory:
            elf = Path(directory) / "firmware.elf"
            elf.write_bytes(firmware_elf(firmware()))
            output = Path(directory) / "RIPPL.BIN"
            uf2 = Path(directory) / "out" / "RIPPL.UF2"
            status = make_image.main(["--elf", str(elf), "--output", str(output),
                                      "--uf2", str(uf2), "--build-tag", "abc1234",
                                      "--date", "2026-10-22", "--version", "0.1.2"])
            self.assertEqual(0, status)
            image = output.read_bytes()
            self.assertEqual(b"RBFW", image[:4])
            self.assertEqual(b"abc1234\x00", image[12:20])
            self.assertEqual((0x10222026, 0x00010000, 2),
                             struct.unpack_from("<III", image, INFO_OFFSET + 4))
            self.assertEqual(make_image.pack_uf2(image), uf2.read_bytes())

    def test_the_command_writes_no_uf2_unless_asked(self):
        with tempfile.TemporaryDirectory() as directory:
            elf = Path(directory) / "firmware.elf"
            elf.write_bytes(firmware_elf(firmware()))
            status = make_image.main(["--elf", str(elf), "--output",
                                      str(Path(directory) / "RIPPL.BIN"), "--build-tag", "x"])
            self.assertEqual(0, status)
            self.assertEqual(["RIPPL.BIN", "firmware.elf"],
                             sorted(path.name for path in Path(directory).iterdir()))


class ElfTest(unittest.TestCase):
    def test_the_code_data_and_bss_sections_become_the_firmware_parts(self):
        parts = firmware(data=b"\x01\x02\x03\x04", bss_size=0x400)
        self.assertEqual(parts, make_image.firmware_from_elf(firmware_elf(parts)))

    def test_a_missing_bss_section_means_no_bss(self):
        parts = firmware(bss_size=0)
        elf = elf_file([
            (".code", SHT_PROGBITS, SHF_ALLOC, 0x03050000, parts.code, len(parts.code)),
            (".data", SHT_PROGBITS, SHF_ALLOC | 1, 0x03004000, parts.data, len(parts.data)),
        ])
        self.assertEqual(parts, make_image.firmware_from_elf(elf))

    def test_code_linked_at_another_address_is_refused(self):
        parts = firmware()
        elf = elf_file([
            (".code", SHT_PROGBITS, SHF_ALLOC, 0x03060000, parts.code, len(parts.code)),
            (".data", SHT_PROGBITS, SHF_ALLOC | 1, 0x03004000, parts.data, len(parts.data)),
        ])
        with self.assertRaises(make_image.ImageError):
            make_image.firmware_from_elf(elf)

    def test_bss_that_does_not_follow_the_data_is_refused(self):
        parts = firmware()
        elf = elf_file([
            (".code", SHT_PROGBITS, SHF_ALLOC, 0x03050000, parts.code, len(parts.code)),
            (".data", SHT_PROGBITS, SHF_ALLOC | 1, 0x03004000, parts.data, len(parts.data)),
            (".bss", SHT_NOBITS, SHF_ALLOC | 1, 0x03008000, b"", 16),
        ])
        with self.assertRaises(make_image.ImageError):
            make_image.firmware_from_elf(elf)

    def test_any_other_loaded_section_is_refused(self):
        parts = firmware()
        extra = [(".stray", SHT_PROGBITS, SHF_ALLOC, 0x03070000, b"\x00" * 4, 4)]
        with self.assertRaises(make_image.ImageError):
            make_image.firmware_from_elf(firmware_elf(parts, extra))

    def test_sections_that_are_not_loaded_are_ignored(self):
        parts = firmware()
        extra = [(".comment", SHT_PROGBITS, 0, 0, b"GCC\x00", 4)]
        self.assertEqual(parts, make_image.firmware_from_elf(firmware_elf(parts, extra)))

    def test_a_file_that_is_not_a_32_bit_little_endian_elf_is_refused(self):
        with self.assertRaises(make_image.ImageError):
            make_image.firmware_from_elf(b"\x7fELF\x02\x01" + bytes(60))


class DefaultsTest(unittest.TestCase):
    def test_the_default_build_tag_is_the_short_commit_with_a_plus_when_dirty(self):
        tag = make_image.default_build_tag(TOOLS_DIRECTORY.parent)
        self.assertRegex(tag, r"^[0-9a-f]{7}\+?$")

    def test_a_directory_outside_git_gets_an_unknown_tag(self):
        with tempfile.TemporaryDirectory() as directory:
            self.assertEqual("unknown", make_image.default_build_tag(Path(directory)))

    def test_the_default_date_is_today(self):
        today = datetime.date.today()
        self.assertEqual((today.year, today.month, today.day), make_image.default_date())


class SectionCheckTest(unittest.TestCase):
    def sections_with(self, name, kind):
        code = make_image.Section(1, make_image.SHF_ALLOC, 0x03050000, b"\0" * 4, 4)
        data = make_image.Section(1, make_image.SHF_ALLOC, 0x03004000, b"\0" * 8, 8)
        content = b"" if kind == make_image.SHT_NOBITS else b"\0" * 32
        extra = make_image.Section(kind, make_image.SHF_ALLOC, 0x03044000, content, 32)
        return {".code": code, ".data": data, name: extra}

    def test_an_uninitialised_section_outside_the_image_is_allowed(self):
        make_image.check_sections(self.sections_with(".noinit", make_image.SHT_NOBITS))

    def test_a_loaded_section_outside_the_image_is_refused(self):
        with self.assertRaises(make_image.ImageError):
            make_image.check_sections(self.sections_with(".stray", 1))



class OverlayTest(unittest.TestCase):
    def overlay(self, body=b"\x5A" * 100):
        return bytes(16) + body

    def test_the_overlay_lands_at_its_offset_with_size_and_crc(self):
        overlay = self.overlay()
        image = build(overlay=overlay)
        offset = make_image.OVERLAY_OFFSET
        self.assertEqual(b"ROVL", image[offset:offset + 4])
        self.assertEqual(len(overlay), word(image, offset + 4))
        self.assertEqual(make_image.crc32(overlay[16:]), word(image, offset + 8))
        self.assertEqual(overlay[16:], image[offset + 16:offset + len(overlay)])

    def test_the_overlay_header_names_the_code_it_was_linked_against(self):
        parts = firmware(code_tail=b"\x11\x22\x33\x44" * 16)
        image = build(parts, overlay=self.overlay())
        offset = make_image.OVERLAY_OFFSET
        self.assertEqual(make_image.crc32(parts.code), word(image, offset + 12))
        self.assertEqual(parts.code, image[CODE_OFFSET:CODE_OFFSET + len(parts.code)])
        self.assertNotEqual(word(image, offset + 12),
                            word(build(overlay=self.overlay()), offset + 12))

    def test_the_boot_range_ignores_the_overlay(self):
        self.assertEqual(boot_fields(build()), boot_fields(build(overlay=self.overlay())))

    def test_an_overlay_bigger_than_high_ram_is_refused(self):
        with self.assertRaises(make_image.ImageError):
            build(overlay=self.overlay(bytes(make_image.OVERLAY_CAPACITY)))

    def test_the_overlay_comes_from_its_elf_section(self):
        content = self.overlay(b"\x01\x02\x03\x04")
        elf = elf_file([(".overlay", SHT_PROGBITS, SHF_ALLOC, 0x03080000, content, len(content))])
        self.assertEqual(content, make_image.overlay_from_elf(elf))

    def test_an_overlay_elf_with_writable_data_is_refused(self):
        content = self.overlay()
        elf = elf_file([(".overlay", SHT_PROGBITS, SHF_ALLOC, 0x03080000, content, len(content)),
                        (".data", SHT_PROGBITS, SHF_ALLOC | 1, 0x0307B000, b"\x01", 1)])
        with self.assertRaises(make_image.ImageError):
            make_image.overlay_from_elf(elf)

    def test_the_usb_overlay_lands_at_its_own_offset_with_its_own_magic(self):
        parts = firmware(code_tail=b"Uf" * 32)
        overlay = self.overlay(b"w" * 300)
        image = build(parts, overlay=self.overlay(), usb_overlay=overlay)
        offset = make_image.USB_OVERLAY_OFFSET
        self.assertEqual(b"RUSB", image[offset:offset + 4])
        self.assertEqual(len(overlay), word(image, offset + 4))
        self.assertEqual(make_image.crc32(overlay[16:]), word(image, offset + 8))
        self.assertEqual(make_image.crc32(parts.code), word(image, offset + 12))
        self.assertEqual(overlay[16:], image[offset + 16:offset + len(overlay)])
        self.assertEqual(b"ROVL", image[make_image.OVERLAY_OFFSET:make_image.OVERLAY_OFFSET + 4])

    def test_the_usb_overlay_sits_between_the_rescan_and_fit_overlays(self):
        self.assertEqual(0, make_image.USB_OVERLAY_OFFSET % 512)
        self.assertLessEqual(make_image.OVERLAY_OFFSET + make_image.OVERLAY_CAPACITY,
                             make_image.USB_OVERLAY_OFFSET)
        self.assertLessEqual(make_image.USB_OVERLAY_OFFSET + make_image.USB_OVERLAY_CAPACITY,
                             make_image.FIT_OVERLAY_OFFSET)

    def test_a_usb_overlay_bigger_than_its_space_is_refused(self):
        with self.assertRaises(make_image.ImageError):
            build(usb_overlay=self.overlay(bytes(make_image.USB_OVERLAY_CAPACITY)))

    def test_a_usb_overlay_elf_may_have_zeroed_memory_after_its_code(self):
        content = self.overlay(b"")
        bss = (".bss", SHT_NOBITS, SHF_ALLOC | 1, 0x03080000 + len(content), b"", 0x8000)
        elf = elf_file([(".overlay", SHT_PROGBITS, SHF_ALLOC, 0x03080000, content, len(content)),
                        bss])
        self.assertEqual(content, make_image.overlay_from_elf(elf, zeroed=True))
        with self.assertRaises(make_image.ImageError):
            make_image.overlay_from_elf(elf)

    def test_zeroed_memory_past_the_window_is_refused(self):
        content = self.overlay()
        size = make_image.OVERLAY_CAPACITY - len(content) + 4
        elf = elf_file([(".overlay", SHT_PROGBITS, SHF_ALLOC, 0x03080000, content, len(content)),
                        (".bss", SHT_NOBITS, SHF_ALLOC | 1, 0x03080000 + len(content), b"",
                         size)])
        with self.assertRaises(make_image.ImageError):
            make_image.overlay_from_elf(elf, zeroed=True)

    def test_zeroed_memory_over_the_code_is_refused(self):
        content = self.overlay()
        elf = elf_file([(".overlay", SHT_PROGBITS, SHF_ALLOC, 0x03080000, content, len(content)),
                        (".bss", SHT_NOBITS, SHF_ALLOC | 1, 0x03080000, b"", 64)])
        with self.assertRaises(make_image.ImageError):
            make_image.overlay_from_elf(elf, zeroed=True)


def symbol_elf(symbols):
    names = bytearray(1)
    table = bytes(16)
    for name, binding, kind, index in symbols:
        table += struct.pack("<IIIBBH", len(names), 0x03080000, 4, binding << 4 | kind, 0, index)
        names += name.encode() + bytes(1)
    return elf_file([(".symtab", 2, 0, 0, table, len(table)),
                     (".strtab", SHT_STRTAB, 0, 0, bytes(names), len(names))])


class OverlayCopiesTest(unittest.TestCase):
    MAIN = [("hash_update", 0, 2, 1), ("i18n_text.isra.0", 0, 2, 1), ("app_step", 1, 2, 1)]

    def test_an_overlay_copy_of_a_main_function_is_found_even_when_lto_renamed_it(self):
        overlay = [("hash_update", 1, 2, 1), ("i18n_text", 1, 2, 1), ("msc_init", 1, 2, 1)]
        copies = make_image.overlay_copies(symbol_elf(self.MAIN), symbol_elf(overlay))
        self.assertEqual(["hash_update", "i18n_text"], copies)

    def test_symbols_taken_from_the_main_program_and_local_names_are_not_copies(self):
        overlay = [("app_step", 1, 2, 0xFFF1), ("hash_update", 0, 2, 1), ("app_step", 1, 2, 0)]
        self.assertEqual([], make_image.overlay_copies(symbol_elf(self.MAIN), symbol_elf(overlay)))

    def test_a_copy_stops_the_image(self):
        overlay = symbol_elf([("hash_update", 1, 2, 1)])
        with self.assertRaises(make_image.ImageError):
            make_image.check_overlay_copies(symbol_elf(self.MAIN), overlay, "rescan overlay")


class ResidentTablesTest(unittest.TestCase):
    def resident(self, body=b"\x3C" * 100):
        return bytes(16) + body

    def test_the_tables_land_at_their_offset_with_size_and_crc(self):
        resident = self.resident()
        image = build(firmware(resident=resident))
        offset = make_image.RESIDENT_OFFSET
        self.assertEqual(b"RRES", image[offset:offset + 4])
        self.assertEqual(len(resident), word(image, offset + 4))
        self.assertEqual(make_image.crc32(resident[16:]), word(image, offset + 8))
        self.assertEqual(resident[16:], image[offset + 16:offset + len(resident)])

    def test_the_tables_header_names_the_code_they_belong_to(self):
        parts = firmware(code_tail=b"!C" * 40, resident=self.resident())
        image = build(parts)
        self.assertEqual(make_image.crc32(parts.code), word(image, make_image.RESIDENT_OFFSET + 12))

    def test_the_slots_follow_each_other_before_the_glyph_table(self):
        slots = [(make_image.RESIDENT_OFFSET, make_image.RESIDENT_CAPACITY),
                 (make_image.OVERLAY_OFFSET, make_image.OVERLAY_CAPACITY),
                 (make_image.USB_OVERLAY_OFFSET, make_image.USB_OVERLAY_CAPACITY),
                 (make_image.FIT_OVERLAY_OFFSET, make_image.FIT_OVERLAY_CAPACITY),
                 (make_image.CORE1_MP3_OFFSET, 512 + make_image.CORE1_MODULE_CAPACITY),
                 (make_image.CORE1_FLAC_OFFSET, 512 + make_image.CORE1_MODULE_CAPACITY),
                 (make_image.CORE1_AAC_OFFSET, 512 + make_image.CORE1_AAC_CAPACITY),
                 (make_image.CORE1_OPUS_OFFSET, 512 + make_image.CORE1_MODULE_CAPACITY),
                 (make_image.CORE1_FIT_OFFSET, 512 + make_image.CORE1_FIT_CAPACITY),
                 (make_image.ASSETS_OFFSET, make_image.ASSETS_CAPACITY),
                 (make_image.GLYPH_TABLE_OFFSET, make_image.GLYPH_TABLE_SIZE)]
        self.assertLessEqual(make_image.INFO_OFFSET + 16, slots[0][0])
        for (offset, capacity), (following, _) in zip(slots, slots[1:]):
            self.assertEqual(0, offset % 512)
            self.assertLessEqual(offset + capacity, following)
        self.assertEqual(((make_image.GLYPH_TABLE_OFFSET + make_image.GLYPH_TABLE_SIZE,
                           make_image.IMAGE_LIMIT),), make_image.GLYPH_REGIONS)

    def test_the_tables_are_not_loaded_at_start(self):
        with_tables = build(firmware(resident=self.resident()))
        self.assertEqual(boot_fields(build()), boot_fields(with_tables))

    def test_tables_bigger_than_their_ram_are_refused(self):
        with self.assertRaises(make_image.ImageError):
            build(firmware(resident=self.resident(bytes(make_image.RESIDENT_CAPACITY))))

    def test_tables_without_a_header_or_in_odd_bytes_are_refused(self):
        with self.assertRaises(make_image.ImageError):
            build(firmware(resident=b"\x01" * 8))
        with self.assertRaises(make_image.ImageError):
            build(firmware(resident=self.resident(b"\x01" * 7)))

    def test_the_tables_come_from_the_elf_resident_section(self):
        parts = firmware(resident=self.resident(b"\x01\x02\x03\x04"))
        section = (".resident", SHT_PROGBITS, SHF_ALLOC, 0x0304A000, parts.resident,
                   len(parts.resident))
        self.assertEqual(parts, make_image.firmware_from_elf(firmware_elf(parts, [section])))

    def test_a_resident_section_elsewhere_is_refused(self):
        parts = firmware(resident=self.resident())
        section = (".resident", SHT_PROGBITS, SHF_ALLOC, 0x03092000, parts.resident,
                   len(parts.resident))
        with self.assertRaises(make_image.ImageError):
            make_image.firmware_from_elf(firmware_elf(parts, [section]))


class BuiltinAssetsTest(unittest.TestCase):
    def test_the_assets_land_at_their_offset_with_size_and_both_crcs(self):
        payload = b"\x5A" * 100
        parts = firmware(code_tail=b"!C" * 40)
        image = build(parts, assets=payload)
        offset = make_image.ASSETS_OFFSET
        self.assertEqual(0x11A000, offset)
        self.assertEqual(b"RAST", image[offset:offset + 4])
        self.assertEqual(16 + len(payload), word(image, offset + 4))
        self.assertEqual(make_image.crc32(payload), word(image, offset + 8))
        self.assertEqual(make_image.crc32(parts.code), word(image, offset + 12))
        self.assertEqual(payload, image[offset + 16:offset + 16 + len(payload)])

    def test_assets_bigger_than_their_slot_are_refused(self):
        with self.assertRaises(make_image.ImageError):
            build(assets=bytes(make_image.ASSETS_CAPACITY))


class Core1ModuleTest(unittest.TestCase):
    def test_the_mp3_program_follows_its_header_sector(self):
        program = bytes(range(256)) * 3
        image = build(core1_mp3=program)
        offset = make_image.CORE1_MP3_OFFSET
        self.assertEqual(b"RC1M", image[offset:offset + 4])
        self.assertEqual(len(program), word(image, offset + 4))
        self.assertEqual(make_image.crc32(program), word(image, offset + 8))
        self.assertEqual(make_image.crc32(firmware().code), word(image, offset + 12))
        start = offset + make_image.CORE1_MODULE_HEADER_SIZE
        self.assertEqual(program, image[start:start + len(program)])

    def test_the_mp3_program_sits_after_the_overlay_space(self):
        self.assertGreaterEqual(make_image.CORE1_MP3_OFFSET,
                                make_image.OVERLAY_OFFSET + make_image.OVERLAY_CAPACITY)
        self.assertEqual(0, make_image.CORE1_MP3_OFFSET % 512)

    def test_a_program_bigger_than_core_1_code_ram_is_refused(self):
        with self.assertRaises(make_image.ImageError):
            build(core1_mp3=bytes(make_image.CORE1_MODULE_CAPACITY + 1))

    def test_the_flac_program_has_its_own_slot_after_the_mp3_one(self):
        program = bytes(range(200)) * 5
        image = build(core1_flac=program, core1_mp3=b"\x11" * 300)
        offset = make_image.CORE1_FLAC_OFFSET
        self.assertGreaterEqual(offset, make_image.CORE1_MP3_OFFSET +
                                make_image.CORE1_MODULE_HEADER_SIZE +
                                make_image.CORE1_MODULE_CAPACITY)
        self.assertEqual(b"RC1M", image[offset:offset + 4])
        self.assertEqual(len(program), word(image, offset + 4))
        start = offset + make_image.CORE1_MODULE_HEADER_SIZE
        self.assertEqual(program, image[start:start + len(program)])

    def test_the_aac_program_sits_between_the_flac_and_opus_slots(self):
        program = bytes(range(250)) * 7
        image = build(core1_aac=program, core1_flac=b"3" * 300)
        offset = make_image.CORE1_AAC_OFFSET
        self.assertGreaterEqual(offset, make_image.CORE1_FLAC_OFFSET +
                                make_image.CORE1_MODULE_HEADER_SIZE +
                                make_image.CORE1_MODULE_CAPACITY)
        self.assertEqual(0, offset % 512)
        self.assertLessEqual(offset + make_image.CORE1_MODULE_HEADER_SIZE + make_image.CORE1_AAC_CAPACITY,
                             make_image.CORE1_OPUS_OFFSET)
        self.assertEqual(b"RC1M", image[offset:offset + 4])
        self.assertEqual(len(program), word(image, offset + 4))
        self.assertEqual(make_image.crc32(program), word(image, offset + 8))
        start = offset + make_image.CORE1_MODULE_HEADER_SIZE
        self.assertEqual(program, image[start:start + len(program)])

    def test_an_aac_program_that_reaches_the_glyph_table_is_refused(self):
        with self.assertRaises(make_image.ImageError):
            build(core1_aac=bytes(make_image.CORE1_AAC_CAPACITY + 1))

    def test_the_opus_program_sits_between_the_aac_and_fit_slots(self):
        program = bytes(range(240)) * 9
        image = build(core1_opus=program, core1_mp3=bytes(300))
        offset = make_image.CORE1_OPUS_OFFSET
        self.assertGreaterEqual(offset, make_image.CORE1_AAC_OFFSET + make_image.CORE1_MODULE_HEADER_SIZE +
                                make_image.CORE1_AAC_CAPACITY)
        self.assertLessEqual(offset + make_image.CORE1_MODULE_HEADER_SIZE +
                             make_image.CORE1_MODULE_CAPACITY, make_image.CORE1_FIT_OFFSET)
        self.assertEqual(0, offset % 512)
        self.assertEqual(b"RC1M", image[offset:offset + 4])
        self.assertEqual(len(program), word(image, offset + 4))
        start = offset + make_image.CORE1_MODULE_HEADER_SIZE
        self.assertEqual(program, image[start:start + len(program)])

    def test_no_program_leaves_the_space_empty(self):
        self.assertLessEqual(len(build()), make_image.CORE1_MP3_OFFSET)
        offset = make_image.CORE1_MP3_OFFSET
        self.assertEqual(bytes(16), build(core1_flac=b"\x01")[offset:offset + 16])


class GlyphFaceTest(unittest.TestCase):
    def test_faces_land_where_the_table_says(self):
        faces = [b"\x01" * 700, b"", b"\x02" * 513, b"\x03" * 10]
        image = build(glyph_faces=faces)
        offset = make_image.GLYPH_TABLE_OFFSET
        self.assertEqual(b"RGPT", image[offset:offset + 4])
        self.assertEqual(4, word(image, offset + 4))
        self.assertEqual(faces, make_image.glyph_faces_in(image))

    def test_faces_start_on_sector_boundaries(self):
        image = build(glyph_faces=[b"\x01" * 700, b"\x02" * 300, b"\x03" * 5])
        table = make_image.GLYPH_TABLE_OFFSET
        for index in range(3):
            self.assertEqual(0, word(image, table + 12 + 12 * index) % 512)

    def test_an_empty_face_has_no_place(self):
        image = build(glyph_faces=[b"", b"\x05" * 8])
        table = make_image.GLYPH_TABLE_OFFSET
        self.assertEqual((0, 0), (word(image, table + 12), word(image, table + 16)))

    def test_the_table_names_the_code_and_each_face_crc_and_seals_itself(self):
        faces = [b"\x01" * 700, b"\x02" * 9]
        parts = firmware()
        image = build(parts, glyph_faces=faces)
        table = make_image.GLYPH_TABLE_OFFSET
        self.assertEqual(make_image.crc32(parts.code), word(image, table + 8))
        for index, face in enumerate(faces):
            self.assertEqual(make_image.crc32(face), word(image, table + 20 + 12 * index))
        self.assertEqual(make_image.crc32(image[table:table + 508]), word(image, table + 508))

    def test_the_table_holds_41_faces(self):
        self.assertEqual(41, make_image.GLYPH_FACE_LIMIT)

    def test_faces_stay_clear_of_everything_else(self):
        sizes = [1_720_000, 1_060_000, 35_000, 51_000, 53_000]
        offsets = make_image.glyph_face_offsets(sizes)
        taken = [(0, make_image.GLYPH_TABLE_OFFSET + make_image.GLYPH_TABLE_SIZE),
                 (make_image.IMAGE_LIMIT, 0x800000)]
        placed = sorted(zip(offsets, sizes))
        for (start, size), (next_start, _) in zip(placed, placed[1:]):
            self.assertLessEqual(start + size, next_start)
        for start, size in placed:
            for low, high in taken:
                self.assertTrue(start + size <= low or start >= high, (start, size, low, high))

    def test_faces_too_big_for_the_image_are_refused(self):
        with self.assertRaises(make_image.ImageError):
            make_image.glyph_face_offsets([4_000_000, 4_000_000])

    def test_no_faces_leave_the_table_empty(self):
        offset = make_image.GLYPH_TABLE_OFFSET
        self.assertLessEqual(len(build()), offset)
        self.assertEqual([], make_image.glyph_faces_in(build()))
        self.assertEqual([], make_image.glyph_faces_in(build(glyph_faces=[])))

    def test_the_boot_range_ignores_the_faces(self):
        self.assertEqual(boot_fields(build()), boot_fields(build(glyph_faces=[b"\x01" * 100])))


if __name__ == "__main__":
    unittest.main()
