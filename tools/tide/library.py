import posixpath
import re
import struct
import unicodedata
from collections import Counter, defaultdict
from dataclasses import dataclass, field, replace
from functools import cache

from tide.hashes import crc32, fnv64, path_id

MUSIC = 0
AUDIOBOOK = 1
PODCAST = 2
KINDS = (MUSIC, AUDIOBOOK, PODCAST)

MAGIC = b"RPLB"
VERSION = 1
HEADER_SIZE = 512
ALIGNMENT = 4
KEY_SEPARATOR = b"\x1f"
MOST_YEAR = 0xFFFF
VARIOUS_ARTISTS = "Various Artists"

HEADER = struct.Struct("<4sBBH")
SECTION = struct.Struct("<IIHHIII")
TRACK = struct.Struct("<IIIIIIBBBB")
ALBUM = struct.Struct("<IIIIIHBB")
GROUP = struct.Struct("<III")
INDEX = struct.Struct("<I")
KEY = struct.Struct("<QI")
CHECKSUM = struct.Struct("<I")

TRACKS_SECTION = 0
ALBUMS_SECTION = 1
ARTISTS_SECTION = 2
ALBUM_ARTISTS_SECTION = 3
GENRES_SECTION = 4
TITLES_SECTION = 5
PLAYLISTS_SECTION = 6
LINKS_SECTION = 7
STRINGS_SECTION = 8
PATHS_SECTION = 9
ALBUM_KEYS_SECTION = 10
ALBUM_RANKS_SECTION = 11

LEADING_THE = re.compile(r"^the\s+(?=\S)")


@dataclass(frozen=True)
class Track:
    path: str
    title: str
    artist: str
    album_artist: str
    album: str
    genre: str
    year: int
    disc: int
    number: int
    duration_ms: int
    album_artist_guessed: bool = False
    chapters: int = 0
    kind: int = MUSIC


@dataclass(frozen=True)
class PlaylistFile:
    name: str
    folder: str
    entries: list


@dataclass
class Album:
    title: str
    artist: str
    genre: str
    year: int
    kind: int
    tracks: list
    first_track: int = 0


@dataclass
class Group:
    name: str
    kind: int = MUSIC
    members: list = field(default_factory=list)


@dataclass
class Playlist:
    name: str
    tracks: list
    missing: int


@dataclass
class Library:
    tracks: list
    albums: list
    artists: list
    album_artists: list
    genres: list
    titles: list
    playlists: list


@cache
def sort_key(text):
    plain = "".join(character for character in unicodedata.normalize("NFKD", text)
                    if not unicodedata.combining(character)).casefold().strip()
    return LEADING_THE.sub("", plain)


def with_shared_album_artists(tracks):
    shared = defaultdict(list)
    for index, track in enumerate(tracks):
        if track.album_artist_guessed:
            shared[posixpath.dirname(track.path), sort_key(track.album)].append(index)
    result = list(tracks)
    for members in shared.values():
        votes = Counter(sort_key(tracks[index].artist) for index in members)
        winner = min(votes, key=lambda key: (-votes[key], key))
        if sum(1 for key in votes if key) > 1 and votes[winner] * 2 <= len(members):
            artist = VARIOUS_ARTISTS
        else:
            artist = next(tracks[index].artist for index in members
                          if sort_key(tracks[index].artist) == winner)
        for index in members:
            result[index] = replace(tracks[index], album_artist=artist, album_artist_guessed=False)
    return result


class Names:
    def __init__(self, tracks, field_name):
        self.field_name = field_name
        shown = {}
        for track in tracks:
            name = getattr(track, field_name)
            shown.setdefault((track.kind, sort_key(name)), name)
        ordered = sorted(shown)
        self.groups = [Group(shown[key], key[0]) for key in ordered]
        self.places = {key: place for place, key in enumerate(ordered)}

    def place(self, kind, name):
        return self.places[kind, sort_key(name)]

    def fill(self, albums, order):
        for index, album in enumerate(albums):
            for place in {self.place(track.kind, getattr(track, self.field_name))
                          for track in album.tracks}:
                self.groups[place].members.append(index)
        for group in self.groups:
            group.members.sort(key=lambda index: order(albums[index]))
        return self.groups


def collect_albums(tracks):
    members = defaultdict(list)
    for track in tracks:
        members[track.kind, sort_key(track.album), sort_key(track.album_artist)].append(track)
    albums = []
    for key in sorted(members):
        found = members[key]
        albums.append(Album(
            title=found[0].album, artist=found[0].album_artist,
            genre=Counter(track.genre for track in found).most_common(1)[0][0],
            year=min((track.year for track in found if track.year), default=0), kind=key[0],
            tracks=sorted(found, key=lambda track: (track.disc, track.number,
                                                    sort_key(track.title)))))
    first = 0
    for album in albums:
        album.first_track = first
        first += len(album.tracks)
    return albums


def path_words(path):
    return [part.casefold() for part in path.split("/") if part not in ("", ".", "..")]


class PathFinder:
    def __init__(self, paths):
        self.whole = {path.casefold(): index for index, path in enumerate(paths)}
        self.by_name = defaultdict(list)
        for index, path in enumerate(paths):
            words = path_words(path)
            self.by_name[words[-1]].append((words, index))

    def find(self, entry, folder):
        if "://" in entry:
            return None
        entry = entry.replace("\\", "/")
        for path in (posixpath.join(folder, entry), entry):
            index = self.whole.get(posixpath.normpath(path).casefold())
            if index is not None:
                return index
        return self.find_by_ending(path_words(entry))

    def find_by_ending(self, words):
        best, found = 0, None
        for candidate, index in self.by_name.get(words[-1], ()) if words else ():
            shared = 0
            for mine, theirs in zip(reversed(words), reversed(candidate)):
                if mine != theirs:
                    break
                shared += 1
            if shared == best:
                found = None
            elif shared > best:
                best, found = shared, index
        return found


def resolve_playlists(files, tracks):
    finder = PathFinder([track.path for track in tracks])
    playlists = []
    for file in files:
        found = [finder.find(entry, file.folder) for entry in file.entries]
        known = [index for index in found if index is not None]
        playlists.append(Playlist(file.name, known, len(found) - len(known)))
    return sorted(playlists, key=lambda playlist: (sort_key(playlist.name), playlist.name))


def by_year(album):
    return album.year, sort_key(album.title)


def by_title(album):
    return sort_key(album.title)


def build(tracks, playlist_files=()):
    tracks = with_shared_album_artists(tracks)
    albums = collect_albums(tracks)
    ordered = [track for album in albums for track in album.tracks]
    return Library(
        tracks=ordered, albums=albums,
        artists=Names(tracks, "artist").fill(albums, by_year),
        album_artists=Names(tracks, "album_artist").fill(albums, by_year),
        genres=Names(tracks, "genre").fill(albums, by_title),
        titles=sorted(range(len(ordered)), key=lambda index: (
            ordered[index].kind, sort_key(ordered[index].title), sort_key(ordered[index].artist))),
        playlists=resolve_playlists(playlist_files, ordered))


def album_key(artist, title):
    return fnv64(title.encode("utf-8"), fnv64(KEY_SEPARATOR, fnv64(artist.encode("utf-8"))))


def shown_artists(library):
    places = {(group.kind, sort_key(group.name)): group.name for group in library.album_artists}
    return [places[album.kind, sort_key(album.artist)] for album in library.albums]


def ranked_albums(library):
    return sorted((album_key(artist, album.title), index) for index, (artist, album)
                  in enumerate(zip(shown_artists(library), library.albums)))


class Strings:
    def __init__(self):
        self.data = bytearray(b"\0")
        self.places = {"": 0}

    def add(self, text):
        if text not in self.places:
            self.places[text] = len(self.data)
            self.data += text.encode("utf-8") + b"\0"
        return self.places[text]


@dataclass(frozen=True)
class Section:
    data: bytes
    count: int
    size: int
    kinds: tuple = (0, 0, 0)


def table(record, rows, kinds=()):
    rows = list(rows)
    counted = Counter(kinds)
    return Section(b"".join(record.pack(*row) for row in rows), len(rows), record.size,
                   tuple(counted[kind] for kind in KINDS))


def group_table(groups, members, strings, links, kinds=()):
    rows = []
    for group, linked in zip(groups, members):
        rows.append((strings.add(group.name), len(links), len(linked)))
        links.extend(linked)
    return table(GROUP, rows, kinds)


def places_of(groups):
    return {(group.kind, sort_key(group.name)): place for place, group in enumerate(groups)}


def sections(library):
    strings, links = Strings(), []
    artists, genres = places_of(library.artists), places_of(library.genres)
    album_artists = places_of(library.album_artists)
    track_rows = [(strings.add(track.title), strings.add(track.path), index,
                   artists[track.kind, sort_key(track.artist)],
                   genres[track.kind, sort_key(track.genre)], track.duration_ms, track.disc,
                   track.number, track.kind, track.chapters)
                  for index, album in enumerate(library.albums) for track in album.tracks]
    track_kinds = [track.kind for track in library.tracks]
    album_rows = [(strings.add(album.title), album_artists[album.kind, sort_key(album.artist)],
                   genres[album.kind, sort_key(album.genre)], album.first_track,
                   len(album.tracks), min(album.year, MOST_YEAR), album.kind, 0)
                  for album in library.albums]
    result = [table(TRACK, track_rows, track_kinds),
              table(ALBUM, album_rows, [album.kind for album in library.albums])]
    for groups in (library.artists, library.album_artists, library.genres):
        result.append(group_table(groups, [group.members for group in groups], strings, links,
                                  [group.kind for group in groups]))
    result.append(table(INDEX, ((index,) for index in library.titles), track_kinds))
    result.append(group_table(library.playlists,
                              [playlist.tracks for playlist in library.playlists], strings, links))
    result.append(table(INDEX, ((index,) for index in links)))
    result.append(Section(bytes(strings.data), len(strings.data), 1))
    result.append(table(KEY, sorted((path_id(track.path), index)
                                    for index, track in enumerate(library.tracks))))
    ranked = ranked_albums(library)
    result.append(table(KEY, ranked))
    ranks = sorted((album, rank) for rank, (_, album) in enumerate(ranked))
    result.append(table(INDEX, ((rank,) for _, rank in ranks)))
    return result


def encode(library):
    parts = sections(library)
    header = bytearray(HEADER.pack(MAGIC, VERSION, 0, len(parts)))
    body = bytearray()
    for part in parts:
        body += bytes(-len(body) % ALIGNMENT)
        header += SECTION.pack(HEADER_SIZE + len(body), part.count, part.size, 0, *part.kinds)
        body += part.data
    header += bytes(HEADER_SIZE - CHECKSUM.size - len(header))
    return bytes(header + CHECKSUM.pack(crc32(header)) + body)
