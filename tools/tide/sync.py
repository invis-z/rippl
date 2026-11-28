import argparse
import importlib.util
import os
import re
import string
import struct
import subprocess
import sys
import time
from dataclasses import dataclass
from datetime import datetime, timedelta
from pathlib import Path

import cover_export
import library_index
from tide import bookmarks as tide_bookmarks
from tide import covers as tide_covers
from tide import log as tide_log, records, rippl_format, settings as tide_settings, store

RIPPL_FOLDER = ".rippl"
MEBIBYTE = 1024 * 1024
WORD_MASK = 0xFFFFFFFF
SECOND_SEED = cover_export.FNV_OFFSET ^ 0x5BD1E995
PATH_CAPACITY = 1024
MAX_DEPTH = 32
EXFAT_SIZE_LIMIT = 1 << 32
COUNTED_SUFFIXES = tuple(sorted(suffix.encode("ascii") for suffix in
                                library_index.AUDIO_SUFFIXES | library_index.PLAYLIST_SUFFIXES))
ART_NAMES = frozenset(f"{stem}{suffix}".encode("ascii")
                      for stem in cover_export.FOLDER_IMAGE_STEMS
                      for suffix in cover_export.FOLDER_IMAGE_SUFFIXES)
SYSTEM_FOLDER = b"system volume information"
UNIX_EPOCH = datetime(1970, 1, 1)
DOS_FIRST_YEAR = 1980
DOS_LAST_YEAR = 2107
NANOSECONDS = 1_000_000_000
FAT_NAMES = {"fat", "fat12", "fat16", "fat32", "vfat", "msdos"}
EXFAT_NAMES = {"exfat"}
DRIVE_LETTER = re.compile(r"^[A-Za-z]:$")
SEM_FAILCRITICALERRORS = 0x0001
MAC_MOUNT_LINE = re.compile(r"^.* on (.+) \(([^,)]+)(?:, ([^)]*))?\)$")
MOUNT_ESCAPE = re.compile(r"\\([0-7]{3})")
REQUIREMENTS = Path(__file__).resolve().with_name("requirements.txt")
MAC_CAVEAT = ("on a Mac the player's file times are a best guess; after the player has scanned "
              "the card, --check shows whether they match")
LINUX_CAVEAT = ("on Linux the card's file times are read as UTC (or the mount's time_offset); "
                "after the player has scanned the card, --check shows whether they match")
OTHER_CAVEAT = "this isn't a FAT32 or exFAT card, so the file times may not match the player's"


@dataclass(frozen=True)
class CardEntry:
    name: bytes
    directory: bool
    size: int
    modified: int
    location: object = None


@dataclass(frozen=True)
class Fingerprint:
    complete: bool
    first: int
    second: int
    entries: int


@dataclass(frozen=True)
class CardVolume:
    file_system: str
    supported: bool
    exfat: bool
    fixed_offset: int
    caveat: str


STREAM_INDEX = store.STREAM_INDEX
STREAM_BOOKMARK_TABLE = store.STREAM_BOOKMARK_TABLE
STREAM_RECORDS = store.STREAM_SCAN_CACHE_A
STREAM_OTHER_RECORDS = store.STREAM_SCAN_CACHE_B
REGION_INDEX = store.REGION_INDEX
REGION_BOOKMARK_TABLE = store.REGION_BOOKMARK_TABLE
VALUE_RECORDS = store.VALUE_SCAN_CACHE
VALUE_FINGERPRINT_A = store.VALUE_FINGERPRINT_A
VALUE_FINGERPRINT_B = store.VALUE_FINGERPRINT_B
VALUE_FINGERPRINT_ENTRIES = store.VALUE_FINGERPRINT_ENTRIES


@dataclass
class SyncOptions:
    covers: bool = True
    fingerprint: bool = True
    equaliser: bool = True
    dry_run: bool = False
    verbose: bool = False


class SyncError(Exception):
    pass


class FingerprintHash:
    def __init__(self):
        self.first = cover_export.FNV_OFFSET
        self.second = SECOND_SEED
        self.entries = 0

    def mix(self, data):
        self.first = cover_export.fnv1a(data, self.first)
        self.second = cover_export.fnv1a(data, self.second)

    def mix_word(self, value):
        self.mix(struct.pack("<I", value & WORD_MASK))

    def mix_entry(self, folder, entry):
        self.mix(folder + b"/" + entry.name + struct.pack(
            "<III", 1 if entry.directory else 0, entry.size & WORD_MASK,
            entry.modified & WORD_MASK))
        self.entries += 1


def fingerprint_counts(name, directory):
    folded = name.lower()
    if directory:
        return folded != SYSTEM_FOLDER
    return folded in ART_NAMES or any(
        len(folded) > len(suffix) and folded.endswith(suffix) for suffix in COUNTED_SUFFIXES)


def child_path(folder, name):
    return (b"" if folder == b"/" else folder) + b"/" + name


def walk_folder(state, list_folder, folder, entries, depth, roles):
    for entry in entries:
        if entry.name.startswith(b".") or not fingerprint_counts(entry.name, entry.directory):
            continue
        if depth == 0:
            if entry.directory:
                role = roles.role_for(entry.name)
                if role == library_index.FOLDER_ROLE_OFF:
                    continue
                state.mix_word(role)
            elif not roles.music_all_other:
                continue
        state.mix_entry(folder, entry)
        if not entry.directory:
            continue
        path = child_path(folder, entry.name)
        if depth + 1 >= MAX_DEPTH or len(path) + 1 > PATH_CAPACITY:
            return False
        listing = list_folder(entry.location)
        if listing is not None and not walk_folder(state, list_folder, path, listing, depth + 1,
                                                   roles):
            return False
    return True


def music_fingerprint(list_folder, root_location, roles=None):
    active = library_index.default_folder_roles() if roles is None else roles
    state = FingerprintHash()
    listing = list_folder(root_location)
    complete = listing is not None and walk_folder(state, list_folder, b"/", listing, 0, active)
    return Fingerprint(complete, state.first, state.second, state.entries)


def dos_stamp(local_seconds):
    moment = UNIX_EPOCH + timedelta(seconds=local_seconds)
    if not DOS_FIRST_YEAR <= moment.year <= DOS_LAST_YEAR:
        return 0
    date = (moment.year - DOS_FIRST_YEAR) << 9 | moment.month << 5 | moment.day
    clock = moment.hour << 11 | moment.minute << 5 | moment.second // 2
    return date << 16 | clock


def current_offset():
    return time.localtime().tm_gmtoff


def card_name(name, platform=sys.platform):
    return library_index.name_bytes(name, platform)


def card_stamp(stat, volume):
    seconds = stat.st_mtime_ns // NANOSECONDS
    if volume.exfat:
        return seconds // 2 & WORD_MASK
    return dos_stamp(seconds + volume.fixed_offset)


def host_entry(entry, volume):
    stat = entry.stat(follow_symlinks=False)
    directory = entry.is_dir(follow_symlinks=False)
    if volume.exfat and not directory and stat.st_size >= EXFAT_SIZE_LIMIT:
        return None
    return CardEntry(card_name(entry.name), directory, 0 if directory else stat.st_size,
                     card_stamp(stat, volume), entry.path)


def host_lister(volume):
    def list_folder(location):
        try:
            with os.scandir(location) as listing:
                found = [entry for entry in listing if not entry.name.startswith(".")]
        except OSError:
            return None
        entries = (host_entry(entry, volume) for entry in found)
        return [entry for entry in entries if entry is not None]
    return list_folder


def card_fingerprint(card, volume, roles=None):
    return music_fingerprint(host_lister(volume), str(card), roles)


def stored_fingerprint(card_store):
    if not card_store.found:
        return None
    first = card_store.value(VALUE_FINGERPRINT_A)
    second = card_store.value(VALUE_FINGERPRINT_B)
    entries = card_store.value(VALUE_FINGERPRINT_ENTRIES)
    if first == 0 and second == 0 and entries == 0:
        return None
    return Fingerprint(True, first, second, entries)


def file_system_name(card):
    if sys.platform == "win32":
        return windows_file_system(card)
    mounts = linux_mounts() if sys.platform.startswith("linux") else mac_mounts()
    mount = mount_for(card, mounts)
    return (mount[1], mount[2]) if mount else (None, "")


def windows_file_system(card):
    import ctypes
    name = ctypes.create_unicode_buffer(64)
    found = ctypes.windll.kernel32.GetVolumeInformationW(
        ctypes.c_wchar_p(card.anchor), None, 0, None, None, None, name, len(name))
    return (name.value if found else None), ""


def linux_mounts():
    try:
        lines = Path("/proc/self/mounts").read_text(encoding="utf-8",
                                                    errors="surrogateescape").splitlines()
    except OSError:
        return []
    mounts = []
    for line in lines:
        fields = line.split()
        if len(fields) >= 4:
            point = MOUNT_ESCAPE.sub(lambda match: chr(int(match.group(1), 8)), fields[1])
            mounts.append((point, fields[2], fields[3]))
    return mounts


def mac_mounts():
    try:
        output = subprocess.run(["mount"], capture_output=True, text=True, check=False).stdout
    except OSError:
        return []
    mounts = []
    for line in output.splitlines():
        match = MAC_MOUNT_LINE.match(line)
        if match:
            mounts.append((match.group(1), match.group(2), match.group(3) or ""))
    return mounts


def mount_for(card, mounts):
    target = os.path.realpath(card)
    best = None
    for point, kind, options in mounts:
        inside = target == point or target.startswith(point.rstrip("/") + "/")
        if inside and (best is None or len(point) > len(best[0])):
            best = (point, kind, options)
    return best


def mount_option_offset(options):
    for option in options.split(","):
        if option == "tz=UTC":
            return 0
        if option.startswith("time_offset="):
            return int(option.split("=", 1)[1]) * 60
    return 0


def card_volume(name, options="", platform=sys.platform):
    kind = (name or "").lower()
    exfat = kind in EXFAT_NAMES
    if kind not in FAT_NAMES and not exfat:
        return CardVolume(name or "unknown", False, False, current_offset(), OTHER_CAVEAT)
    label = "exFAT" if exfat else "FAT32" if kind == "fat32" else "FAT"
    if exfat:
        return CardVolume(label, True, True, 0, "")
    if platform.startswith("linux"):
        return CardVolume(label, True, False, mount_option_offset(options), LINUX_CAVEAT)
    if platform == "win32":
        return CardVolume(label, True, False, current_offset(), "")
    return CardVolume(label, True, False, current_offset(), MAC_CAVEAT)


def detect_volume(card):
    name, options = file_system_name(card)
    return card_volume(name, options)


def card_root(text):
    if DRIVE_LETTER.match(text):
        text += os.sep
    return Path(text).expanduser().resolve()


def windows_drive_roots():
    import ctypes
    kernel32 = ctypes.windll.kernel32
    kernel32.SetErrorMode(SEM_FAILCRITICALERRORS)
    mask = kernel32.GetLogicalDrives()
    return [Path(f"{letter}:\\") for index, letter in enumerate(string.ascii_uppercase)
            if mask >> index & 1]


def mounted_roots(platform=sys.platform):
    if platform == "win32":
        return windows_drive_roots()
    if platform == "darwin":
        return sorted(Path("/Volumes").glob("*"))
    user = os.environ.get("USER", "")
    return sorted([*Path("/media", user).glob("*"), *Path("/run/media", user).glob("*")])


def player_cards(roots):
    cards = []
    for root in roots:
        try:
            if (root / RIPPL_FOLDER).is_dir():
                cards.append(root)
        except OSError:
            continue
    return cards


def typed_path(text, platform=sys.platform):
    text = text.strip()
    if len(text) >= 2 and text[0] == text[-1] and text[0] in "\"'":
        return text[1:-1]
    if platform != "win32":
        return text.replace("\\ ", " ")
    return text


def ask_for_card(cards, read=input):
    if len(cards) == 1:
        answer = typed_path(read(f"Card to sync [{cards[0]}]: "))
        return answer or str(cards[0])
    if cards:
        print("Cards that have been in a Rippl player: " +
              ", ".join(str(card) for card in cards))
    answer = typed_path(read("Card drive or folder (for example E: or /Volumes/CARD; you can "
                             "drag it here): "))
    if not answer:
        raise SyncError("No card given. Nothing was written.")
    return answer


def check_target(card, volume, rippl_exists):
    if not card.is_dir():
        raise SyncError(f"{card} isn't a folder or drive. Give the card's drive, for example E:\\")
    if rippl_exists:
        return
    if not os.path.ismount(card):
        raise SyncError(f"{card} isn't the top of a memory card. The player reads music from the "
                        "whole card, so give the card's drive (for example E:\\ on Windows or "
                        "/Volumes/CARD on a Mac).")
    if not volume.supported:
        raise SyncError(f"{card} is {volume.file_system}, not a FAT32 or exFAT memory card.")


def ensure_rippl_folder(rippl, options, assume_yes):
    if rippl.is_dir():
        return
    if options.dry_run:
        print(f"Would create {rippl}")
        return
    if not assume_yes:
        if not sys.stdin.isatty():
            raise SyncError(f"{rippl} doesn't exist yet. Run again with --yes to create it.")
        answer = input(f"{rippl} doesn't exist yet (the player hasn't used this card). "
                       "Create it? [y/N] ")
        if answer.strip().lower() not in ("y", "yes"):
            raise SyncError("Nothing was written.")
    rippl.mkdir()


def require_dependencies():
    packages = {"mutagen": "mutagen", "PIL": "Pillow"}
    missing = [package for module, package in packages.items()
               if importlib.util.find_spec(module) is None]
    if missing:
        raise SyncError(f"{', '.join(missing)} missing. Install the tools' requirements with: "
                        f'"{sys.executable}" -m pip install -r "{REQUIREMENTS}"')


def step(text):
    print(f"{text:<28}", end="", flush=True)


def human_size(size):
    if size >= MEBIBYTE:
        return f"{size / MEBIBYTE:.1f} MB"
    return f"{max(1, round(size / 1024))} KB"


def plural(count, word, words=None):
    return f"{count:,} {word if count == 1 else words or word + 's'}"


def card_path(relative):
    parts = relative.as_posix().split("/")
    return b"/".join(card_name(part) for part in parts)


def read_music(card, volume, roles=None):
    step("Reading the music...")
    roots = library_index.MusicRoots(card, roles)
    tracks, files, failures = [], [], []
    for base, path, media_type in roots.files(library_index.AUDIO_SUFFIXES):
        relative = path.relative_to(base)
        try:
            stat = path.stat()
        except OSError as error:
            failures.append(f"{relative.as_posix()}: {error}")
            continue
        try:
            track = library_index.read_track(base, path, media_type)
            tracks.append(track)
        except Exception as error:
            failures.append(f"{relative.as_posix()}: {error}")
            track = None
        files.append((card_path(relative), stat.st_size & WORD_MASK,
                      card_stamp(stat, volume), track))
    playlists = [library_index.read_playlist(base, path)
                 for base, path, _ in roots.files(library_index.PLAYLIST_SUFFIXES)]
    model = library_index.build_library(tracks, playlists)
    print(f"{plural(len(model.tracks), 'track')}, {plural(len(model.albums), 'album')}, "
          f"{plural(len(model.playlists), 'playlist')}")
    for failure in failures:
        print(f"  skipped (tags unreadable) {failure}")
    for playlist in model.playlists:
        if playlist.unresolved:
            missing = plural(playlist.unresolved, "entry", "entries")
            print(f"  playlist {playlist.name}: {missing} not found")
    return model, roots, files


def art_describer(volume):
    if not volume.supported:
        return None

    def describe(path):
        return card_name(path.name), card_stamp(path.stat(), volume)
    return describe


def build_covers(model, roots, old, volume, options):
    step("Finding album covers..." if options.covers else "Keeping the album covers...")
    result = tide_covers.build(model, roots, old, art_describer(volume), decode=options.covers)
    print(f"{plural(result.covers, 'cover')} ({result.reused:,} kept), "
          f"{len(result.missing):,} without art")
    for album in result.missing if options.verbose else ():
        print(f"  no cover: {album}")
    return result


def stage_library(card_store, model, files, bookmark_table, fingerprint):
    previous = card_store.value(VALUE_RECORDS)
    previous = previous if previous in (STREAM_RECORDS, STREAM_OTHER_RECORDS) else STREAM_RECORDS
    following = STREAM_OTHER_RECORDS if previous == STREAM_RECORDS else STREAM_RECORDS
    library = rippl_format.encode_library(model)
    card_store.write(STREAM_INDEX, store.POOL_LIBRARY, library)
    card_store.write(STREAM_BOOKMARK_TABLE, store.POOL_LIBRARY, bookmark_table)
    card_store.write(following, store.POOL_LIBRARY, records.encode_records(files))
    card_store.write(previous, store.POOL_LIBRARY, b"")
    card_store.set_region(REGION_INDEX, STREAM_INDEX, 0, len(library))
    card_store.set_region(REGION_BOOKMARK_TABLE, STREAM_BOOKMARK_TABLE, 0, len(bookmark_table))
    card_store.set_value(VALUE_RECORDS, following)
    if fingerprint is not None and fingerprint.complete:
        card_store.set_value(VALUE_FINGERPRINT_A, fingerprint.first)
        card_store.set_value(VALUE_FINGERPRINT_B, fingerprint.second)
        card_store.set_value(VALUE_FINGERPRINT_ENTRIES, fingerprint.entries)
    else:
        card_store.set_value(VALUE_FINGERPRINT_A, 0)
        card_store.set_value(VALUE_FINGERPRINT_B, 0)
        card_store.set_value(VALUE_FINGERPRINT_ENTRIES, 0)
    return library


def take_fingerprint(card, volume, roles=None):
    try:
        return card_fingerprint(card, volume, roles)
    except OSError as error:
        print(f"  couldn't read {error.filename}: {error.strerror}")
        return Fingerprint(False, 0, 0, 0)


def commit_store(card_store, library, covers, options):
    try:
        added = card_store.new_bytes()
        if options.dry_run:
            print(f"  would write the library ({human_size(len(library))}) and "
                  f"{plural(covers.slots, 'cover')} into {store.MANIFEST_NAME}, adding "
                  f"{human_size(added)} of segment files")
            return
        card_store.commit()
    except (OSError, store.StoreError) as error:
        raise SyncError(f"couldn't write the library: {error}") from error
    print(f"  library     {human_size(len(library))}, {plural(covers.slots, 'cover')}"
          f" ({human_size(added)} of new segment files)")


def verify_fingerprint(card, volume, before, roles):
    step("Checking the music again...")
    after = take_fingerprint(card, volume, roles)
    if not (before.complete and after.complete):
        print("incomplete")
        print("  The music couldn't be fingerprinted completely (folders more than 31 levels "
              "deep, paths over 1,023 bytes or an unreadable file), so the player will rescan.")
        return None
    if before != after:
        print("changed")
        print("  The music changed while this ran. The player will rescan it.")
        return None
    print(f"{after.entries:,} files and folders, unchanged")
    return after


def sync(card, volume, options, roles=None):
    rippl = card / RIPPL_FOLDER
    active_roles = tide_settings.load_folder_roles(rippl, card) if roles is None else roles
    before = None
    if options.fingerprint:
        step("Fingerprinting the music...")
        before = take_fingerprint(card, volume, active_roles)
        print(f"{before.entries:,} files and folders" if before.complete else "incomplete")
    try:
        card_store = store.Store(rippl, options.dry_run)
        old = tide_covers.OldCovers(card_store)
    except store.StoreError as error:
        raise SyncError(f"the card's library can't be read: {error}") from error
    model, roots, files = read_music(card, volume, active_roles)
    covers = build_covers(model, roots, old, volume, options)
    bookmark_table = tide_bookmarks.rebuild_table(rippl, model, dry_run=options.dry_run)
    verified = None
    if before is not None:
        verified = verify_fingerprint(card, volume, before, active_roles)
    print(f"{'Planned for' if options.dry_run else 'Writing'} {rippl}")
    library = stage_library(card_store, model, files, bookmark_table, verified)
    tide_covers.stage(card_store, old, covers)
    commit_store(card_store, library, covers, options)
    if options.equaliser:
        fit_presets(card, rippl, options)
    return verified is not None


def fit_presets(card, rippl, options):
    if importlib.util.find_spec("numpy") is None:
        print("EQ presets: numpy is missing, so the player fits them itself.")
        return None
    from tide import eq_files

    def progress(number, total, name):
        print(f"Fitting EQ preset {number} of {total}: {name}", flush=True)

    report = eq_files.refresh(card, rippl, options.dry_run, progress=progress)
    if report.presets:
        print(f"EQ presets: {report.fitted} fitted, {report.kept} kept, {report.deleted} removed")
    return report


def print_next_steps(options, recorded, volume, seconds):
    print(f"Done in {seconds:.0f} s.")
    if options.dry_run:
        print("Nothing was written (--dry-run).")
        return
    print("Next: eject the card safely, then put it back in the player.")
    if recorded:
        print("The player will use this library without scanning the card again.")
        if volume.caveat:
            print(f"(Note: {volume.caveat}.)")
    elif options.fingerprint:
        print("The player will scan the card once more when it starts or after USB.")
    else:
        print("After USB the player compares the music with its own last scan, as usual.")
    if not options.covers:
        print("Covers were kept as they were: new albums show without a cover until the next "
              "rescan on the player (Settings, Rescan library).")


def run_check(card, volume, roles=None):
    print(f"Checking {card} ({volume.file_system})")
    rippl = card / RIPPL_FOLDER
    active_roles = tide_settings.load_folder_roles(rippl, card) if roles is None else roles
    computed = take_fingerprint(card, volume, active_roles)
    card_store = store.Store(rippl, dry_run=True)
    stored = stored_fingerprint(card_store)
    print(f"  this computer: {describe(computed)}")
    print(f"  the player's record: {describe(stored)}")
    if stored is not None and computed.complete and computed == stored:
        print("They match: the player won't rescan this card.")
        return 0
    if stored is None:
        print("The card has no fingerprint yet, so the player will rescan it after USB.")
        return 1
    print("They differ: either the music changed since the player's last scan, or this computer "
          "reads the file times differently from the player (see docs/user/tide.md).")
    return 1


def describe(fingerprint):
    if fingerprint is None:
        return "none"
    if not fingerprint.complete:
        return "incomplete"
    return (f"{fingerprint.first:08x} {fingerprint.second:08x}, "
            f"{fingerprint.entries:,} files and folders")


def options_from(arguments):
    return SyncOptions(covers=not arguments.no_covers,
                       fingerprint=not arguments.no_fingerprint,
                       equaliser=not arguments.no_eq,
                       dry_run=arguments.dry_run, verbose=arguments.verbose)


def parse_arguments(argv):
    parser = argparse.ArgumentParser(
        prog="tide sync",
        description="Build the Rippl library and album covers for a memory card on this "
                    "computer, so the player doesn't have to scan it.")
    parser.add_argument("card", nargs="?",
                        help="the card's drive or mount point, for example E:\\ or "
                             "/Volumes/CARD; without it, the tool asks")
    parser.add_argument("--no-covers", action="store_true",
                        help="build the library and keep the covers the card already has, "
                             "without finding new ones")
    parser.add_argument("--no-fingerprint", action="store_true",
                        help="don't store the music fingerprint in manifest.bin, so the player "
                             "rescans after USB")
    parser.add_argument("--no-eq", action="store_true",
                        help="don't fit the EQ presets, so the player fits them itself")
    parser.add_argument("--check", action="store_true",
                        help="only compare this computer's music fingerprint with the player's")
    parser.add_argument("--dry-run", action="store_true",
                        help="do everything except writing to the card")
    parser.add_argument("--yes", action="store_true",
                        help="create the card's .rippl folder without asking")
    parser.add_argument("--verbose", action="store_true", help="list the albums without art")
    return parser.parse_args(argv)


def card_argument(arguments):
    if arguments.card is not None:
        return arguments.card
    if not sys.stdin.isatty():
        raise SyncError("Give the card's drive or mount point, for example E: or /Volumes/CARD.")
    return ask_for_card(player_cards(mounted_roots()))


def wait_before_closing():
    try:
        input("Press Enter to close.")
    except (EOFError, KeyboardInterrupt):
        pass


def main(argv=None):
    arguments = parse_arguments(argv)
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(errors="replace")
    try:
        return run(arguments)
    except (EOFError, KeyboardInterrupt):
        print("\nStopped. Nothing more was written.", file=sys.stderr)
        return 1
    finally:
        if arguments.card is None and sys.stdin.isatty():
            wait_before_closing()


def run(arguments):
    started = time.monotonic()
    try:
        card = card_root(card_argument(arguments))
        volume = detect_volume(card)
        rippl = card / RIPPL_FOLDER
        check_target(card, volume, rippl.is_dir())
        roles = tide_settings.load_folder_roles(rippl, card)
        if arguments.check:
            return run_check(card, volume, roles)
        require_dependencies()
        options = options_from(arguments)
        print(f"Tide sync: {card} ({volume.file_system})")
        banner = tide_log.read_card_banner(card)
        if banner and banner.flags:
            print("  player log: " + ", ".join(banner.labels()))
        ensure_rippl_folder(rippl, options, arguments.yes)
        if (not options.dry_run and not arguments.yes and sys.stdin.isatty() and
                not tide_settings.has_saved_settings(rippl)):
            roles = tide_settings.prompt_folder_roles(card, roles)
            tide_settings.save_folder_roles(rippl, roles)
        recorded = sync(card, volume, options, roles)
    except SyncError as error:
        print(f"tide sync: {error}", file=sys.stderr)
        return 2
    print_next_steps(options, recorded, volume, time.monotonic() - started)
    return 0
