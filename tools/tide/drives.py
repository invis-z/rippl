import os
import shutil
import sys
from dataclasses import dataclass
from pathlib import Path

import psutil

from tide.card import RIPPL_FOLDER, Volume

MOUNT_FOLDERS = ("/Volumes/", "/media/", "/run/media/", "/mnt/")
INTERNAL_FOLDERS = ("Themes", "Languages")


@dataclass(frozen=True)
class FoundDrive:
    root: Path
    size: int
    volume: Volume
    label: str = ""

    @property
    def hint(self):
        if not self.volume.readable:
            return "not a FAT32 or exFAT drive"
        if (self.root / RIPPL_FOLDER).is_dir():
            return "used by the player"
        if any((self.root / folder).is_dir() for folder in INTERNAL_FOLDERS):
            return "the player's internal drive?"
        return ""


def size_text(size):
    for unit in ("KB", "MB", "GB"):
        size /= 1024
        if size < 999.5:
            return f"{size:.0f} {unit}" if size >= 9.95 else f"{size:.1f} {unit}"
    return f"{size / 1024:.1f} TB"


def windows_label(root):
    import ctypes
    label = ctypes.create_unicode_buffer(261)
    ctypes.windll.kernel32.GetVolumeInformationW(str(root), label, len(label), None, None, None,
                                                 None, 0)
    return label.value


def label_of(root):
    return windows_label(root) if sys.platform == "win32" else root.name


def drives():
    found = []
    for partition in psutil.disk_partitions():
        root = Path(partition.mountpoint)
        if sys.platform != "win32" and not partition.mountpoint.startswith(MOUNT_FOLDERS):
            continue
        try:
            size = shutil.disk_usage(root).total
        except OSError:
            continue
        found.append(FoundDrive(root, size, Volume(partition.fstype, partition.opts),
                                label_of(root)))
    return found


def drive_root(text):
    text = text.strip()
    if len(text) > 1 and text[0] == text[-1] and text[0] in "\"'":
        text = text[1:-1]
    if sys.platform == "win32" and text.endswith(":"):
        text += os.sep
    return Path(text).expanduser().resolve()


def volume_of(root):
    holding = [partition for partition in psutil.disk_partitions(all=True)
               if root.is_relative_to(partition.mountpoint)]
    if not holding:
        return Volume()
    partition = max(holding, key=lambda partition: len(partition.mountpoint))
    return Volume(partition.fstype, partition.opts)
