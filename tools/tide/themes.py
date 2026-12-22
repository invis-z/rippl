import struct
from pathlib import Path

from tide import card as cards
from tide.actions import Result, action
from tide.drives import drive_root
from tide.hashes import crc32
from tide.kinds import YES, Change, Installed, InternalDrive, Problem, Row

FOLDER = "Themes"
SUFFIX = ".rippltheme"
MAGIC = b"RPTH"
VERSION = 1
HEADER = struct.Struct("<4sBBHII")
MOST_NAME_BYTES = 23
MOST_SHOWN = 8


def read_theme(path):
    name = path.stem
    if path.suffix.lower() != SUFFIX:
        raise Problem(f"{path.name} isn't a theme file. They end in {SUFFIX}.")
    if len(name.encode("utf-8")) > MOST_NAME_BYTES:
        raise Problem(f"{name}: the player shows names of up to {MOST_NAME_BYTES} bytes. "
                      "Rename the file.")
    data = path.read_bytes()
    if len(data) >= HEADER.size:
        magic, version, flags, _, checked, checksum = HEADER.unpack_from(data)
        if ((magic, version, flags) == (MAGIC, VERSION, 0) and checked <= len(data)
                and crc32(data[HEADER.size:checked]) == checksum):
            return data
    raise Problem(f"{path.name} is damaged, or made for another version of Rippl.")


def themes_on(drive):
    folder = drive.root / FOLDER
    if not folder.is_dir():
        return []
    return [Path(entry.path).stem for entry in sorted(cards.listing(folder, drive.volume))
            if not entry.directory and entry.name.lower().endswith(SUFFIX.encode())]


def theme_row(path):
    path = drive_root(path)
    read_theme(path)
    row = Row(str(path), path.stem, "to be added")
    row.chosen = YES
    return row


class ThemeFiles(Installed):
    example = "turntable.rippltheme"

    def installed(self, drive):
        return [Row(name, name, chosen=YES) for name in themes_on(drive)]

    def form(self, drive, value):
        form = super().form(drive, value)
        form.add_title, form.add_row = "Add a theme file", theme_row
        return form


@action("Themes", "Themes on the player",
        "Theme files on the player's internal drive. The player lists them after its own.", "Apply")
def themes(job, drive: InternalDrive(), change: ThemeFiles() = Change()):
    files = {path.name: read_theme(path) for path in map(drive_root, change.install)}
    there = {name.lower(): name for name in themes_on(drive)}
    gone = [name.removesuffix(SUFFIX) for name in change.remove]
    missing = [name for name in gone if name.lower() not in there]
    if missing:
        raise Problem(f"No theme called {', '.join(missing)} on {drive.root}.")
    folder = drive.root / FOLDER
    for name, data in files.items():
        folder.mkdir(exist_ok=True)
        (folder / name).write_bytes(data)
    for name in gone:
        (folder / (there[name.lower()] + SUFFIX)).unlink()
    present = themes_on(drive)
    lines = ["Done. Choose one under Settings, Display, Theme."] if files or gone else []
    if not present:
        lines.append("No theme files on this drive.")
    elif len(present) > MOST_SHOWN:
        lines.append(f"The player shows the first {MOST_SHOWN} only.")
    return Result(lines, ("Theme",), [(name,) for name in present])
