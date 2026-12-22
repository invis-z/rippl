import struct
from dataclasses import dataclass
from pathlib import Path

from tide.hashes import crc32

LOG_PATH = Path(".rippl") / "rippl.log"
BANNER_BYTES = 512

FLAG_CARD_FULL = 1 << 0
FLAG_SAVE_BOOKMARK = 1 << 1
FLAG_SAVE_SETTINGS = 1 << 2
FLAG_SAVE_LIBRARY = 1 << 3
FLAG_SAVE_LOG = 1 << 4
FLAG_UPDATE_FAILED = 1 << 5

FLAG_LABELS = (
    (FLAG_CARD_FULL, "card full"),
    (FLAG_SAVE_BOOKMARK, "couldn't save bookmark"),
    (FLAG_SAVE_SETTINGS, "couldn't save settings"),
    (FLAG_SAVE_LIBRARY, "couldn't save library"),
    (FLAG_SAVE_LOG, "couldn't save log"),
    (FLAG_UPDATE_FAILED, "last update failed"),
)


@dataclass(frozen=True)
class LogBanner:
    flags: int
    session: int

    def labels(self):
        return [label for bit, label in FLAG_LABELS if self.flags & bit]


def banner_crc(flags, session):
    return crc32(struct.pack("<II", flags, session))


def parse_banner(data):
    if len(data) < BANNER_BYTES:
        return None
    if data[0:4] != b"### " or data[12:13] != b" " or data[21:22] != b" " or data[30:32] != b" #":
        return None
    if data[63:64] != b"\n" or data[BANNER_BYTES - 1:BANNER_BYTES] != b"\n":
        return None
    try:
        flags = int(data[4:12].decode("ascii"), 16)
        session = int(data[13:21].decode("ascii"), 16)
        stored_crc = int(data[22:30].decode("ascii"), 16)
    except (UnicodeDecodeError, ValueError):
        return None
    if stored_crc != banner_crc(flags, session):
        return None
    return LogBanner(flags=flags, session=session)


def read_card_banner(card_root):
    path = Path(card_root) / LOG_PATH
    if not path.is_file():
        return None
    with path.open("rb") as handle:
        head = handle.read(BANNER_BYTES)
    return parse_banner(head)
