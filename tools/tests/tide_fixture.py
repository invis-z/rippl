import base64
import contextlib
import io
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from PIL import Image

from tide import command
from tide.card import Volume
from tide.kinds import DriveRoot

FIXTURES = Path(__file__).resolve().parents[2] / "tests" / "fixtures"
TAGS = FIXTURES / "tags"
RED, GREEN, BLUE = (255, 0, 0), (0, 255, 0), (0, 0, 255)
FAT32 = Volume("FAT32", "", "linux")
EXFAT = Volume("exFAT", "", "linux")


def silent_flac(path, seconds=1):
    path.parent.mkdir(parents=True, exist_ok=True)
    rate = 44100
    numbers = rate << 44 | 1 << 41 | 15 << 36 | rate * seconds
    info = struct.pack(">HH", 4096, 4096) + bytes(6) + numbers.to_bytes(8, "big") + bytes(16)
    path.write_bytes(b"fLaC\x80" + len(info).to_bytes(3, "big") + info)
    return path


def picture(color, size=(40, 40), kind="PNG"):
    data = io.BytesIO()
    Image.new("RGB", size, color).save(data, kind)
    return data.getvalue()


def flac_picture(data, kind=3):
    from mutagen.flac import Picture
    block = Picture()
    block.type, block.mime, block.data = kind, "image/png", data
    return block


def add_picture(path, data, kind=3):
    from mutagen.flac import FLAC
    audio = FLAC(path)
    audio.add_picture(flac_picture(data, kind))
    audio.save()


def ogg_picture(data, kind=3):
    return base64.b64encode(flac_picture(data, kind).write()).decode()


class CardTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name).resolve()
        self.rippl = self.root / ".rippl"
        self.drive = DriveRoot(self.root, FAT32)

    def tide(self, *words):
        shown, said = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(shown), contextlib.redirect_stderr(said):
            code = command.run([str(word) for word in words])
        return code, shown.getvalue(), said.getvalue()
