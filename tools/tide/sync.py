from pathlib import Path

from tide import bookmarks, card, covers, library, log, records, store, tags
from tide.actions import Result, action, count
from tide.eq import STEP as FIT
from tide.eq import fit_presets
from tide.folders import load_roles
from tide.kinds import Card, Problem, Tick

READ = "Read the music"
COVERS = "Find the covers"
CHECK = "Check the music again"
WRITE = "Write to the card"


def stored_fingerprint(card_store):
    numbers = card.Fingerprint(*map(card_store.value, (
        store.VALUE_FINGERPRINT_A, store.VALUE_FINGERPRINT_B, store.VALUE_FINGERPRINT_ENTRIES)))
    return numbers if any(numbers) else None


def compare(drive, roles):
    here = card.fingerprint(drive.root, drive.volume, roles)
    there = stored_fingerprint(store.Store(drive.rippl))
    if there is None:
        return Result(["The card has no record of its music yet, so the player will scan it."],
                      ok=False)
    if here == there:
        return Result([f"They match: {here.entries:,} files and folders. The player won't "
                       "scan this card."])
    return Result(["They differ, so the player will scan this card. Either the music changed "
                   "since the last scan, or this computer reads the file times differently."],
                  ok=False)


def read_tracks(job, drive, roles):
    files = list(card.music_files(drive.root, drive.volume, roles, card.AUDIO_SUFFIXES))
    read = []
    with job.step(READ, len(files)) as step:
        for file in files:
            relative = file.relative.decode("utf-8", "replace")
            job.advance(step, relative)
            try:
                track = tags.read_track(Path(file.path), relative, file.kind)
            except Exception as error:
                job.note(f"Skipped {relative}: {error}")
                track = None
            read.append((file, track))
        playlists = [tags.read_playlist(Path(file.path), file.relative.decode("utf-8", "replace"))
                     for file in card.music_files(drive.root, drive.volume, roles,
                                                  card.PLAYLIST_SUFFIXES)]
        model = library.build([track for _, track in read if track], playlists)
        step.detail = ", ".join((count(len(model.tracks), "track"), count(len(model.albums), "album"),
                                 count(len(model.playlists), "playlist")))
    for playlist in model.playlists:
        if playlist.missing:
            job.note(f"Playlist {playlist.name}: {playlist.missing} not found")
    return read, model


def find_covers(job, drive, model, old, find_new):
    with job.step(COVERS, len(model.albums)) as step:
        new = covers.build(model, drive.root, old, drive.volume, find_new,
                           lambda title: job.advance(step, title))
        step.detail = (f"{count(new.slots, 'cover')} ({new.kept:,} kept), "
                       f"{new.without:,} without a picture")
    return new


def check_again(job, drive, roles, before):
    with job.step(CHECK) as step:
        after = card.fingerprint(drive.root, drive.volume, roles)
        if after is None:
            step.detail = "some folders are too deep or paths too long to compare"
        elif after != before:
            step.detail = "the music changed meanwhile"
        else:
            step.detail = "unchanged"
            return after
    return None


def stage(card_store, model, read, bookmark_table, fingerprint, found_covers):
    caches = (store.STREAM_SCAN_CACHE_A, store.STREAM_SCAN_CACHE_B)
    old_cache = card_store.value(store.VALUE_SCAN_CACHE)
    new_cache = caches[old_cache == caches[0]]
    card_store.write_region(store.REGION_INDEX, store.STREAM_INDEX, library.encode(model))
    card_store.write_region(store.REGION_BOOKMARK_TABLE, store.STREAM_BOOKMARK_TABLE,
                            bookmark_table)
    card_store.write(new_cache, store.POOL_LIBRARY, records.encode(read))
    card_store.write(caches[new_cache == caches[0]], store.POOL_LIBRARY, b"")
    card_store.set_value(store.VALUE_SCAN_CACHE, new_cache)
    done = store.FLAG_SCAN_INCOMPLETE | (store.FLAG_COVERS_INCOMPLETE if found_covers else 0)
    card_store.set_value(store.VALUE_FLAGS, card_store.value(store.VALUE_FLAGS) & ~done)
    for value, number in zip((store.VALUE_FINGERPRINT_A, store.VALUE_FINGERPRINT_B,
                              store.VALUE_FINGERPRINT_ENTRIES), fingerprint or (0, 0, 0)):
        card_store.set_value(value, number)


def build(job, drive, roles, find_covers_too, keep_fingerprint, dry_run):
    try:
        card_store = store.Store(drive.rippl)
        old = covers.CoversOnCard(card_store)
        before = card.fingerprint(drive.root, drive.volume, roles)
        read, model = read_tracks(job, drive, roles)
        new = find_covers(job, drive, model, old, find_covers_too)
        marks = bookmarks.read_bookmarks(drive.rippl)
        table, orphans = bookmarks.table_for(model, marks)
        after = check_again(job, drive, roles, before) if keep_fingerprint else None
        stage(card_store, model, read, table, after, find_covers_too)
        covers.stage(card_store, old, new)
        if not dry_run:
            with job.step(WRITE):
                card_store.commit()
                bookmarks.clear(drive.rippl, orphans)
    except store.StoreError as error:
        raise Problem(f"The card's library can't be written: {error}.") from error
    return after is not None


def outcome(drive, recorded, keep_fingerprint, covers_too, dry_run):
    if dry_run:
        return Result(["Nothing was written."])
    lines = ["Done. Eject the card, then put it back in the player."]
    if recorded:
        lines.append("The player will use this library without scanning.")
        if drive.volume.caveat:
            lines.append(drive.volume.caveat)
    elif keep_fingerprint:
        lines.append("The player will scan the card once more.")
    if not covers_too:
        lines.append("New albums have no cover until the next sync or rescan with covers.")
    return Result(lines)


@action("Sync", "Build the library and covers",
        "Reads the music on the card and writes the player's library, so the player doesn't have "
        "to scan it.", "Sync")
def sync(job, card: Card(),
         covers: Tick("Find covers for new albums") = True,
         eq: Tick("Fit EQ presets") = True,
         fingerprint: Tick("Let the player skip its own scan") = True,
         dry_run: Tick("Only show what would change") = False,
         check: Tick("Check only", button=True) = False):
    roles = load_roles(card)
    if check:
        return compare(card, roles)
    warnings = log.read_card_banner(card.root)
    for label in warnings.labels() if warnings else ():
        job.note(f"The player's log says: {label}")
    job.plan(READ, COVERS, *([CHECK] if fingerprint else []), *([] if dry_run else [WRITE]),
             *([FIT] if eq else []))
    recorded = build(job, card, roles, covers, fingerprint, dry_run)
    if eq:
        fit_presets(job, card, dry_run)
    return outcome(card, recorded, fingerprint, covers, dry_run)
