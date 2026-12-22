import argparse
import sys
from pathlib import Path

from tide import card, tags
from tide.library import PlaylistFile, Track, build, encode

FIXTURE_DURATION_MS = 60000


def make_track(path, title, artist, album_artist, album, genre, year, disc, number):
    return Track(path=path, title=title, artist=artist, album_artist=album_artist,
                     album=album, genre=genre, year=year, disc=disc, number=number,
                     duration_ms=FIXTURE_DURATION_MS)


FIXTURE_TRACKS = [
    make_track("AC DC/Back In Black/1-02 - Shoot to Thrill.flac", "Shoot to Thrill", "AC/DC",
               "AC/DC", "Back In Black", "Metal", 1980, 1, 2),
    make_track("AC DC/Back In Black/1-01 - Hells Bells.flac", "Hells Bells", "AC/DC", "AC/DC",
               "Back In Black", "Metal", 1980, 1, 1),
    make_track("AC DC/High Voltage/1-01 - Long Way.flac", "It's a Long Way to the Top", "AC/DC",
               "AC/DC", "High Voltage", "Metal", 1976, 1, 1),
    make_track("Björk/Homogenic/02 - Jóga.flac", "Jóga", "Björk", "Björk", "Homogenic",
               "Electronic", 1997, 1, 2),
    make_track("Björk/Homogenic/01 - Hunter.flac", "Hunter", "Björk", "Björk", "Homogenic",
               "Electronic", 1997, 1, 1),
    make_track("Various Artists/The Best of Something/01 - Help!.flac", "Help!", "The Beatles",
               "Various Artists", "The Best of Something", "Pop", 2001, 1, 1),
    make_track("Various Artists/The Best of Something/02 - Army of Me.flac", "Army of Me",
               "Björk", "Various Artists", "The Best of Something", "Pop", 2001, 1, 2),
    make_track("acloudyskye/This Won't Be The Last Time/01 - Shoots.flac", "Shoots",
               "acloudyskye", "acloudyskye", "This Won't Be The Last Time", "Unknown Genre",
               2025, 1, 1),
]


FIXTURE_PLAYLISTS = [
    PlaylistFile("Road Trip", "Playlists", [
        "../acloudyskye/This Won't Be The Last Time/01 - Shoots.flac",
        "../AC DC/Back In Black/1-01 - Hells Bells.flac",
        "../Missing/Gone.flac",
        "../Björk/Homogenic/02 - Jóga.flac",
    ]),
    PlaylistFile("Weekend", "Playlists", [
        "../AC DC/Back In Black/1-01 - Hells Bells.flac",
        "../AC DC/Back In Black/1-02 - Shoot to Thrill.flac",
        "../Björk/Homogenic/01 - Hunter.flac",
        "../Björk/Homogenic/02 - Jóga.flac",
        "../AC DC/Back In Black/1-02 - Shoot to Thrill.flac",
    ]),
]


def fixture_bytes():
    return encode(build(FIXTURE_TRACKS, FIXTURE_PLAYLISTS))


def tracks_only_bytes():
    return encode(build(FIXTURE_TRACKS))


def folder_bytes(folder):
    volume, roles = card.Volume(), card.roles_at_first(folder, card.Volume())
    tracks, playlists = [], []
    for file in card.music_files(folder, volume, roles, card.AUDIO_SUFFIXES):
        try:
            tracks.append(tags.read_track(Path(file.path), file.relative.decode(), file.kind))
        except Exception as error:
            print(f"skipped {file.relative.decode()}: {error}", file=sys.stderr)
    for file in card.music_files(folder, volume, roles, card.PLAYLIST_SUFFIXES):
        playlists.append(tags.read_playlist(Path(file.path), file.relative.decode()))
    return encode(build(tracks, playlists))


def main():
    parser = argparse.ArgumentParser(description="Write the libraries used by the C tests")
    parser.add_argument("--fixtures", type=Path, required=True)
    parser.add_argument("--check", action="store_true",
                        help="fail if a committed library differs from a fresh build")
    arguments = parser.parse_args()
    folder = arguments.fixtures
    outputs = {"small_library.db": fixture_bytes(), "small_library_tracks.db": tracks_only_bytes(),
               "tags_library.db": folder_bytes(folder / "tags"),
               "scan_music.db": folder_bytes(folder / "scan_music")}
    stale = [name for name, data in outputs.items()
             if not (folder / name).exists() or (folder / name).read_bytes() != data]
    for name in stale:
        if not arguments.check:
            (folder / name).write_bytes(outputs[name])
        print(f"{'out of date' if arguments.check else 'wrote'}: {name}")
    return 1 if stale and arguments.check else 0


if __name__ == "__main__":
    sys.exit(main())
