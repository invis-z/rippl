import argparse
import os
import posixpath
import re
import stat
import struct
import sys
import unicodedata
import zlib
from collections import Counter
from dataclasses import dataclass, field, replace
from pathlib import Path, PurePosixPath

MAGIC = b"RPLB"
VERSION = 1
HEADER_SIZE = 512
SECTION_ALIGNMENT = 4
NONE = 0xFFFFFFFF
MAX_U8 = 0xFF
MAX_U16 = 0xFFFF
MAX_U32 = 0xFFFFFFFF
MAX_CHAPTERS = 255
UNKNOWN_ARTIST = "Unknown Artist"
UNKNOWN_ALBUM = "Unknown Album"
UNKNOWN_GENRE = "Unknown Genre"
AUDIO_SUFFIXES = {".flac", ".ogg", ".opus", ".mp3", ".m4a", ".m4b", ".wav", ".wma", ".ape", ".dsf",
                  ".dff", ".qoa"}
PLAYLIST_SUFFIXES = {".m3u", ".m3u8"}
URL_MARKER = "://"
AUDIOBOOK_DEFAULTS = frozenset({b"audiobooks", b"audiobook"})
PODCAST_DEFAULTS = frozenset({b"podcasts", b"podcast"})
SYSTEM_FOLDER = b"system volume information"

MEDIA_MUSIC = 0
MEDIA_AUDIOBOOK = 1
MEDIA_PODCAST = 2
MEDIA_TYPE_COUNT = 3

FOLDER_ROLE_OFF = 0
FOLDER_ROLE_MUSIC = 1
FOLDER_ROLE_AUDIOBOOKS = 2
FOLDER_ROLE_PODCASTS = 3
FOLDER_ROLE_COUNT = 4
FOLDER_ROLES_MAX = 32

KEY_SEPARATOR = b"\x1f"
FNV64_OFFSET = 14695981039346656037
FNV64_PRIME = 1099511628211
MASK64 = (1 << 64) - 1

HEADER_PREFIX = struct.Struct("<4sBBH")
SECTION_ENTRY = struct.Struct("<IIHHIII")
TRACK_RECORD = struct.Struct("<IIIIIIBBBB")
ALBUM_RECORD = struct.Struct("<IIIIIHBB")
GROUP_RECORD = struct.Struct("<III")
INDEX_RECORD = struct.Struct("<I")
KEY_RECORD = struct.Struct("<QI")

LEADING_ARTICLE = re.compile(r"^the\s+(?=\S)")
DISC_TRACK_PREFIX = re.compile(r"^(\d+)-(\d+)\s*-\s*")
TRACK_PREFIX = re.compile(r"^(\d+)\s*[-.]\s*")
LEADING_NUMBER = re.compile(r"\s*(\d+)")
LEADING_YEAR = re.compile(r"\s*(\d{4})")


def crc32_ieee(data):
    return zlib.crc32(data) & MAX_U32


def fnv1a64(data, value=FNV64_OFFSET):
    for byte in data:
        value = ((value ^ byte) * FNV64_PRIME) & MASK64
    return value


def folded(text):
    raw = text if isinstance(text, (bytes, bytearray)) else text.encode("utf-8")
    return bytes(byte + 32 if 65 <= byte <= 90 else byte for byte in raw)


def path_id(path):
    return fnv1a64(folded(path))


def folder_key(name):
    return fnv1a64(folded(name))


def role_media_type(role):
    if role == FOLDER_ROLE_AUDIOBOOKS:
        return MEDIA_AUDIOBOOK
    if role == FOLDER_ROLE_PODCASTS:
        return MEDIA_PODCAST
    return MEDIA_MUSIC


@dataclass
class FolderRoles:
    music_all_other: bool = True
    entries: dict = field(default_factory=dict)

    def role_for(self, name):
        key = folder_key(name)
        if key in self.entries:
            return self.entries[key]
        return FOLDER_ROLE_MUSIC if self.music_all_other else FOLDER_ROLE_OFF

    def media_type_for_path(self, relative):
        parts = PurePosixPath(relative).parts
        if len(parts) <= 1:
            return MEDIA_MUSIC if self.music_all_other else None
        role = self.role_for(parts[0])
        if role == FOLDER_ROLE_OFF:
            return None
        return role_media_type(role)


def default_folder_roles():
    return FolderRoles(music_all_other=True, entries={})


def seed_folder_roles(root):
    roles = default_folder_roles()
    if root is None or not Path(root).is_dir():
        return roles
    for child in sorted(Path(root).iterdir(), key=lambda item: item.name):
        if not child.is_dir() or child.name.startswith(".") or is_hidden_path(child):
            continue
        low = child.name.encode("utf-8", "surrogateescape").lower()
        if low in AUDIOBOOK_DEFAULTS:
            roles.entries[folder_key(low)] = FOLDER_ROLE_AUDIOBOOKS
        elif low in PODCAST_DEFAULTS:
            roles.entries[folder_key(low)] = FOLDER_ROLE_PODCASTS
    return roles


@dataclass
class TrackInfo:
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
    media_type: int = MEDIA_MUSIC


@dataclass
class Album:
    title: str
    album_artist: int
    genre: int
    year: int
    first_track: int = 0
    track_count: int = 0
    media_type: int = MEDIA_MUSIC


@dataclass
class Group:
    name: str
    albums: list = field(default_factory=list)


@dataclass
class RawPlaylist:
    name: str
    folder: str
    entries: list


@dataclass
class Playlist:
    name: str
    tracks: list = field(default_factory=list)
    unresolved: int = 0


@dataclass
class LibraryModel:
    tracks: list
    track_albums: list
    track_artists: list
    track_genres: list
    albums: list
    artists: list
    album_artists: list
    genres: list
    title_order: list
    playlists: list = field(default_factory=list)
    track_counts: tuple = (0, 0, 0)
    album_counts: tuple = (0, 0, 0)
    artist_counts: tuple = (0, 0, 0)
    album_artist_counts: tuple = (0, 0, 0)
    genre_counts: tuple = (0, 0, 0)

    @property
    def music_tracks(self):
        return self.track_counts[MEDIA_MUSIC]

    @property
    def music_albums(self):
        return self.album_counts[MEDIA_MUSIC]

    @property
    def music_artists(self):
        return self.artist_counts[MEDIA_MUSIC]

    @property
    def music_album_artists(self):
        return self.album_artist_counts[MEDIA_MUSIC]

    @property
    def music_genres(self):
        return self.genre_counts[MEDIA_MUSIC]


def sort_key(text):
    decomposed = unicodedata.normalize("NFKD", text)
    stripped = "".join(character for character in decomposed if not unicodedata.combining(character))
    return LEADING_ARTICLE.sub("", stripped.casefold().strip())


def parse_number(text):
    match = LEADING_NUMBER.match(text)
    return int(match.group(1)) if match else 0


def parse_year(text):
    match = LEADING_YEAR.match(text)
    return int(match.group(1)) if match else 0


def numbers_from_filename(stem):
    disc_track = DISC_TRACK_PREFIX.match(stem)
    if disc_track:
        return int(disc_track.group(1)), int(disc_track.group(2))
    track = TRACK_PREFIX.match(stem)
    return (0, int(track.group(1))) if track else (0, 0)


def title_from_filename(stem):
    for pattern in (DISC_TRACK_PREFIX, TRACK_PREFIX):
        match = pattern.match(stem)
        if match:
            return stem[match.end():]
    return stem


def first_tag(tags, key):
    for value in tags.get(key, []):
        if str(value).strip():
            return str(value).strip()
    return ""


def chapter_count(audio):
    chapters = getattr(audio, "chapters", None)
    if not chapters:
        return 0
    starts = [chapter.start for chapter in chapters]
    if any(later < earlier for earlier, later in zip(starts, starts[1:])):
        return 0
    return min(len(chapters), MAX_CHAPTERS)


def resolved_album_name(path, media_type, album, version, title_tag, fallback_title, artist):
    parts = path.parts
    if media_type == MEDIA_AUDIOBOOK:
        if len(parts) >= 3:
            return album or parts[1]
        return album or title_tag or fallback_title
    if media_type == MEDIA_PODCAST:
        if len(parts) >= 3:
            return album or parts[1]
        return album or artist or path.parent.name or UNKNOWN_ALBUM
    if album and version:
        return f"{album} ({version})"
    return album or path.parent.name or UNKNOWN_ALBUM


def track_from_tags(relative_path, tags, duration_seconds, chapters=0, media_type=MEDIA_MUSIC):
    path = PurePosixPath(relative_path)
    file_disc, file_number = numbers_from_filename(path.stem)
    title_tag = first_tag(tags, "title")
    fallback_title = title_from_filename(path.stem)
    artist = first_tag(tags, "artist")
    album_artist = first_tag(tags, "albumartist")
    album = first_tag(tags, "album")
    version = first_tag(tags, "albumversion")
    return TrackInfo(
        path=relative_path,
        title=title_tag or fallback_title,
        artist=artist or album_artist or UNKNOWN_ARTIST,
        album_artist=album_artist or artist or UNKNOWN_ARTIST,
        album=resolved_album_name(path, media_type, album, version, title_tag, fallback_title,
                                  artist),
        genre=first_tag(tags, "genre") or UNKNOWN_GENRE,
        year=parse_year(first_tag(tags, "date")),
        disc=min(parse_number(first_tag(tags, "discnumber")) or file_disc or 1, MAX_U8),
        number=min(parse_number(first_tag(tags, "tracknumber")) or file_number, MAX_U8),
        duration_ms=min(round(duration_seconds * 1000), MAX_U32),
        album_artist_guessed=not album_artist,
        chapters=chapters,
        media_type=media_type,
    )


def nfc(text):
    return unicodedata.normalize("NFC", text)


HIDDEN_CONTROLS = [code for code in range(0x20) if code not in range(0x09, 0x0E) and code < 0x1C]
HIDDEN_MARKS = [0x7F, 0xFEFF, 0x2060, 0xFFFE, 0xFFFF, *range(0x200B, 0x2010)]
ODD_SPACES = [*range(0x2000, 0x200B), 0x2028, 0x2029, 0x202F, 0x205F]
TAG_TEXT_FIXES = {
    **{code: bytes([code]).decode("cp1252", "ignore") for code in range(0x80, 0xA0)},
    **{code: None for code in HIDDEN_CONTROLS + HIDDEN_MARKS},
    **{code: " " for code in ODD_SPACES},
}


def tag_text(text):
    return nfc(text.translate(TAG_TEXT_FIXES))


FIELDS = ("title", "artist", "albumartist", "album", "genre", "date", "discnumber", "tracknumber")
ID3_FRAMES = ("TIT2", "TPE1", "TPE2", "TALB", "TCON", "TDRC", "TPOS", "TRCK")
MP4_ATOMS = ("\xa9nam", "\xa9ART", "aART", "\xa9alb", "\xa9gen", "\xa9day", "disk", "trkn")
APE_KEYS = ("title", "artist", "album artist", "album", "genre", "year", "disc", "track")
VERSION_KEY = "albumversion"
ASF_KEYS = ("Title", "Author", "WM/AlbumArtist", "WM/AlbumTitle", "WM/Genre", "WM/Year",
            "WM/PartOfSet", "WM/TrackNumber")


def id3_values(tags):
    values = {}
    for field_name, frame_id in zip(FIELDS, ID3_FRAMES):
        frame = tags.get(frame_id)
        if frame is not None:
            values[field_name] = frame.genres if frame_id == "TCON" else [str(text) for text in frame.text]
    for frame in tags.getall("TXXX"):
        if frame.desc.lower() == VERSION_KEY:
            values.setdefault(VERSION_KEY, []).extend(str(text) for text in frame.text)
    return values


def mp4_text(value):
    return str(value[0]) if isinstance(value, tuple) else str(value)


def mp4_values(tags):
    values = {}
    for field_name, atom in zip(FIELDS, MP4_ATOMS):
        if atom in tags:
            values[field_name] = [mp4_text(value) for value in tags[atom]]
    for key, value in tags.items():
        if key.startswith("----:") and key.split(":", 2)[-1].lower() == VERSION_KEY:
            values.setdefault(VERSION_KEY, []).extend(bytes(text).decode("utf-8", "replace")
                                                      for text in value)
    return values


def ape_values(tags):
    by_key = {key.lower(): value for key, value in tags.items()}
    values = {}
    for field_name, key in zip((*FIELDS, VERSION_KEY), (*APE_KEYS, VERSION_KEY)):
        value = by_key.get(key)
        if value is not None and value.kind == 0:
            values[field_name] = list(value)
    return values


def asf_values(tags):
    values = {}
    for field_name, key in zip(FIELDS, ASF_KEYS):
        if key in tags:
            values[field_name] = [str(value) for value in tags[key]]
    return values


def vorbis_values(tags):
    values = {}
    for key, value in tags:
        values.setdefault(key.lower(), []).append(value)
    return {field_name: values[field_name] for field_name in (*FIELDS, VERSION_KEY) if field_name in values}


def raw_tag_values(tags):
    from mutagen.apev2 import APEv2
    from mutagen.asf import ASFTags
    from mutagen.id3 import ID3
    from mutagen.mp4 import MP4Tags
    if isinstance(tags, ID3):
        return id3_values(tags)
    if isinstance(tags, MP4Tags):
        return mp4_values(tags)
    if isinstance(tags, APEv2):
        return ape_values(tags)
    if isinstance(tags, ASFTags):
        return asf_values(tags)
    return vorbis_values(tags)


def normalized_tags(audio):
    if audio is None or audio.tags is None:
        return {}
    return {key: [tag_text(value) for value in values] for key, values in raw_tag_values(audio.tags).items()}


def music_path(prefix, relative):
    text = relative.as_posix()
    if not prefix:
        return text
    return prefix if text == "." else f"{prefix}/{text}"


def qoa_duration(path):
    with open(path, "rb") as handle:
        data = handle.read(16)
    if len(data) < 16 or data[:4] != b"qoaf":
        raise ValueError("not a QOA file")
    samples = struct.unpack(">I", data[4:8])[0]
    rate = int.from_bytes(data[9:12], "big")
    if samples == 0 or data[8] == 0 or rate == 0:
        raise ValueError("invalid QOA header")
    return samples / rate


def read_track(root, path, media_type=MEDIA_MUSIC):
    relative = path.relative_to(root).as_posix()
    if path.suffix.casefold() == ".qoa":
        return track_from_tags(nfc(relative), {}, qoa_duration(path), 0, media_type)
    from mutagen import File
    from tag_skim import open_skimming
    with open_skimming(path) as handle:
        audio = File(handle)
    duration = audio.info.length if audio is not None else 0.0
    return track_from_tags(nfc(relative), normalized_tags(audio), duration, chapter_count(audio),
                           media_type)


def parse_m3u(text):
    lines = (line.strip() for line in text.splitlines())
    return [line for line in lines if line and not line.startswith("#")]


def decode_playlist(data):
    try:
        return data.decode("utf-8-sig")
    except UnicodeDecodeError:
        return data.decode("cp1252", errors="replace")


def path_parts(path):
    return [part.casefold() for part in path.split("/") if part not in ("", ".", "..")]


def common_suffix_length(first, second):
    length = 0
    while length < min(len(first), len(second)) and first[-1 - length] == second[-1 - length]:
        length += 1
    return length


class PathIndex:
    def __init__(self, paths):
        self.exact = {path.casefold(): index for index, path in enumerate(paths)}
        self.by_name = {}
        for index, path in enumerate(paths):
            parts = path_parts(path)
            self.by_name.setdefault(parts[-1], []).append((parts, index))

    def resolve(self, entry, playlist_folder):
        if URL_MARKER in entry:
            return None
        normalized = entry.replace("\\", "/")
        for candidate in (posixpath.join(playlist_folder, normalized), normalized):
            index = self.exact.get(posixpath.normpath(candidate).casefold())
            if index is not None:
                return index
        return self.resolve_by_suffix(path_parts(normalized))

    def resolve_by_suffix(self, parts):
        if not parts:
            return None
        scored = sorted(((common_suffix_length(parts, candidate), index)
                         for candidate, index in self.by_name.get(parts[-1], [])), reverse=True)
        if not scored or (len(scored) > 1 and scored[0][0] == scored[1][0]):
            return None
        return scored[0][1]


def resolve_playlists(raw_playlists, tracks):
    paths = PathIndex([track.path for track in tracks])
    playlists = []
    for raw in raw_playlists:
        playlist = Playlist(raw.name)
        for entry in raw.entries:
            index = paths.resolve(entry, raw.folder)
            if index is None:
                playlist.unresolved += 1
            else:
                playlist.tracks.append(index)
        playlists.append(playlist)
    return sorted(playlists, key=lambda playlist: (sort_key(playlist.name), playlist.name))


class NameIndex:
    def __init__(self, entries):
        displays = {}
        for media_type, name in entries:
            displays.setdefault((media_type, sort_key(name)), name)
        ordered = sorted(displays.items(), key=lambda item: (item[0], item[1]))
        self.names = [display for _, display in ordered]
        self.positions = {key: position for position, (key, _) in enumerate(ordered)}
        self.counts = tuple(
            sum(1 for (media_type, _), _ in ordered if media_type == kind)
            for kind in range(MEDIA_TYPE_COUNT))

    def index_of(self, media_type, name):
        return self.positions[(media_type, sort_key(name))]


def album_key_tuple(track):
    return track.media_type, sort_key(track.album_artist), sort_key(track.album)


def track_order_key(track):
    return track.disc, track.number, sort_key(track.title)


def build_albums(tracks, album_artists, genres):
    grouped = {}
    for track in tracks:
        grouped.setdefault(album_key_tuple(track), []).append(track)
    albums = []
    for members in grouped.values():
        years = [track.year for track in members if track.year]
        genre = Counter(track.genre for track in members).most_common(1)[0][0]
        media_type = members[0].media_type
        albums.append((Album(members[0].album,
                             album_artists.index_of(media_type, members[0].album_artist),
                             genres.index_of(media_type, genre), min(years) if years else 0,
                             media_type=media_type),
                       sorted(members, key=track_order_key)))
    albums.sort(key=lambda pair: (pair[0].media_type, sort_key(pair[0].title),
                                  sort_key(album_artists.names[pair[0].album_artist])))
    return albums


def chronological(albums, indices):
    return sorted(indices, key=lambda index: (albums[index].year, sort_key(albums[index].title)))


def build_groups(index, albums, album_tracks, membership, order):
    groups = [Group(name) for name in index.names]
    for album_position, tracks in enumerate(album_tracks):
        for group_position in sorted({index.index_of(track.media_type, membership(track))
                                      for track in tracks}):
            groups[group_position].albums.append(album_position)
    for group in groups:
        group.albums = order(albums, group.albums)
    return groups


def alphabetical(albums, indices):
    return sorted(indices, key=lambda index: sort_key(albums[index].title))


def order_tracks(album_pairs):
    tracks, track_albums = [], []
    for position, (album, members) in enumerate(album_pairs):
        album.first_track, album.track_count = len(tracks), len(members)
        tracks.extend(members)
        track_albums.extend([position] * len(members))
    return tracks, track_albums


def title_order(tracks):
    return sorted(range(len(tracks)), key=lambda index: (
        tracks[index].media_type, sort_key(tracks[index].title), sort_key(tracks[index].artist),
        index))


def name_index(track_infos, name_of):
    return NameIndex((track.media_type, name_of(track)) for track in track_infos)


def guess_album_artists(track_infos):
    groups = {}
    for index, track in enumerate(track_infos):
        if track.album_artist_guessed:
            folder = str(PurePosixPath(track.path).parent)
            groups.setdefault((folder, sort_key(track.album)), []).append(index)
    guessed = list(track_infos)
    for members in groups.values():
        votes = Counter(sort_key(track_infos[index].artist) for index in members)
        best = min(votes, key=lambda key: (-votes[key], key))
        distinct_artists = sum(1 for key in votes if key)
        if distinct_artists >= 2 and votes[best] * 2 <= len(members):
            chosen = "Various Artists"
        else:
            first = next(index for index in members if sort_key(track_infos[index].artist) == best)
            chosen = track_infos[first].artist
        for index in members:
            guessed[index] = replace(track_infos[index], album_artist=chosen,
                                     album_artist_guessed=False)
    return guessed


def type_counts(items, type_of):
    return tuple(sum(1 for item in items if type_of(item) == kind)
                 for kind in range(MEDIA_TYPE_COUNT))


def build_library(track_infos, raw_playlists=()):
    track_infos = guess_album_artists(track_infos)
    album_artists = name_index(track_infos, lambda track: track.album_artist)
    artists = name_index(track_infos, lambda track: track.artist)
    genres = name_index(track_infos, lambda track: track.genre)
    album_pairs = build_albums(track_infos, album_artists, genres)
    albums = [album for album, _ in album_pairs]
    album_tracks = [members for _, members in album_pairs]
    tracks, track_albums = order_tracks(album_pairs)
    return LibraryModel(
        tracks=tracks,
        track_albums=track_albums,
        track_artists=[artists.index_of(track.media_type, track.artist) for track in tracks],
        track_genres=[genres.index_of(track.media_type, track.genre) for track in tracks],
        albums=albums,
        artists=build_groups(artists, albums, album_tracks, lambda t: t.artist, chronological),
        album_artists=build_groups(album_artists, albums, album_tracks,
                                   lambda t: t.album_artist, chronological),
        genres=build_groups(genres, albums, album_tracks, lambda t: t.genre, alphabetical),
        title_order=title_order(tracks),
        playlists=resolve_playlists(raw_playlists, tracks),
        track_counts=type_counts(tracks, lambda track: track.media_type),
        album_counts=type_counts(albums, lambda album: album.media_type),
        artist_counts=artists.counts,
        album_artist_counts=album_artists.counts,
        genre_counts=genres.counts,
    )


class StringTable:
    def __init__(self):
        self.blob = bytearray(b"\0")
        self.offsets = {"": 0}

    def add(self, text):
        if text not in self.offsets:
            self.offsets[text] = len(self.blob)
            self.blob += text.encode("utf-8") + b"\0"
        return self.offsets[text]


def album_key(album_artist, title):
    return fnv1a64(title.encode("utf-8"),
                   fnv1a64(KEY_SEPARATOR, fnv1a64(album_artist.encode("utf-8"))))


def album_keys(model):
    return [album_key(model.album_artists[album.album_artist].name, album.title)
            for album in model.albums]


def ranked_keys(model):
    return sorted((key, album) for album, key in enumerate(album_keys(model)))


def encode_tracks(model, strings):
    return b"".join(
        TRACK_RECORD.pack(strings.add(track.title), strings.add(track.path),
                          model.track_albums[position], model.track_artists[position],
                          model.track_genres[position], track.duration_ms, track.disc,
                          track.number, track.media_type, track.chapters)
        for position, track in enumerate(model.tracks))


def encode_albums(model, strings):
    return b"".join(
        ALBUM_RECORD.pack(strings.add(album.title), album.album_artist, album.genre,
                          album.first_track, album.track_count, min(album.year, MAX_U16),
                          album.media_type, 0)
        for album in model.albums)


def encode_groups(groups, strings, links):
    data = bytearray()
    for group in groups:
        data += GROUP_RECORD.pack(strings.add(group.name), len(links), len(group.albums))
        links.extend(group.albums)
    return bytes(data)


def encode_playlists(playlists, strings, links):
    data = bytearray()
    for playlist in playlists:
        data += GROUP_RECORD.pack(strings.add(playlist.name), len(links), len(playlist.tracks))
        links.extend(playlist.tracks)
    return bytes(data)


def encode_indices(values):
    return b"".join(INDEX_RECORD.pack(value) for value in values)


def encode_sections(model):
    strings = StringTable()
    links = []
    zero_counts = (0, 0, 0)
    sections = [
        (encode_tracks(model, strings), len(model.tracks), TRACK_RECORD.size, model.track_counts),
        (encode_albums(model, strings), len(model.albums), ALBUM_RECORD.size, model.album_counts),
        (encode_groups(model.artists, strings, links), len(model.artists), GROUP_RECORD.size,
         model.artist_counts),
        (encode_groups(model.album_artists, strings, links), len(model.album_artists),
         GROUP_RECORD.size, model.album_artist_counts),
        (encode_groups(model.genres, strings, links), len(model.genres), GROUP_RECORD.size,
         model.genre_counts),
        (encode_indices(model.title_order), len(model.title_order), INDEX_RECORD.size,
         model.track_counts),
        (encode_playlists(model.playlists, strings, links), len(model.playlists),
         GROUP_RECORD.size, zero_counts),
    ]
    sections.append((encode_indices(links), len(links), INDEX_RECORD.size, zero_counts))
    sections.append((bytes(strings.blob), len(strings.blob), 1, zero_counts))
    ids = sorted((path_id(track.path), position) for position, track in enumerate(model.tracks))
    sections.append((b"".join(KEY_RECORD.pack(*row) for row in ids), len(ids), KEY_RECORD.size,
                     zero_counts))
    keys = ranked_keys(model)
    sections.append((b"".join(KEY_RECORD.pack(*row) for row in keys), len(keys), KEY_RECORD.size,
                     zero_counts))
    ranks = [0] * len(keys)
    for rank, (_, album) in enumerate(keys):
        ranks[album] = rank
    sections.append((encode_indices(ranks), len(ranks), INDEX_RECORD.size, zero_counts))
    return sections


def encode_library(model):
    sections = encode_sections(model)
    header = bytearray(HEADER_PREFIX.pack(MAGIC, VERSION, 0, len(sections)))
    body = bytearray()
    for data, count, record_size, counts in sections:
        body += bytes(-len(body) % SECTION_ALIGNMENT)
        header += SECTION_ENTRY.pack(HEADER_SIZE + len(body), count, record_size, 0,
                                     counts[MEDIA_MUSIC], counts[MEDIA_AUDIOBOOK],
                                     counts[MEDIA_PODCAST])
        body += data
    header += bytes(HEADER_SIZE - 4 - len(header))
    header += struct.pack("<I", crc32_ieee(header))
    return bytes(header) + bytes(body)


def name_bytes(name, platform=sys.platform):
    if platform == "win32":
        return name.encode("utf-8", "surrogatepass")
    if platform == "darwin":
        name = unicodedata.normalize("NFC", name)
    return name.encode("utf-8", "surrogateescape")


def is_hidden_stat(info):
    attrs = getattr(info, "st_file_attributes", 0)
    hidden_attr = getattr(stat, "FILE_ATTRIBUTE_HIDDEN", 0x2)
    flags = getattr(info, "st_flags", 0)
    hidden_flag = getattr(stat, "UF_HIDDEN", 0x8000)
    return bool((attrs & hidden_attr) or (flags & hidden_flag))


def is_hidden_path(path):
    try:
        return is_hidden_stat(path.lstat())
    except OSError:
        return False


def visible_files(root, suffixes):
    def walk(folder, depth):
        try:
            entries = sorted(os.scandir(folder), key=lambda entry: entry.name)
        except OSError:
            return
        for entry in entries:
            name = entry.name
            if name.startswith("."):
                continue
            try:
                info = entry.stat(follow_symlinks=False)
            except OSError:
                continue
            if is_hidden_stat(info):
                continue
            is_dir = stat.S_ISDIR(info.st_mode)
            if depth == 0 and is_dir and name.encode("utf-8", "surrogateescape").lower() == SYSTEM_FOLDER:
                continue
            if is_dir:
                yield from walk(entry.path, depth + 1)
            elif stat.S_ISREG(info.st_mode) and Path(name).suffix.lower() in suffixes:
                yield Path(entry.path)

    yield from walk(root, 0)


def read_playlist(root, path):
    folder = nfc(path.parent.relative_to(root).as_posix())
    entries = [nfc(entry) for entry in parse_m3u(decode_playlist(path.read_bytes()))]
    return RawPlaylist(nfc(path.stem), "" if folder == "." else folder, entries)


class MusicRoots:
    def __init__(self, card, roles=None):
        self.card = Path(card)
        self.roles = default_folder_roles() if roles is None else roles

    def media_type_of(self, path):
        relative = path.relative_to(self.card)
        return self.roles.media_type_for_path(relative)

    def __truediv__(self, relative):
        return self.card / str(relative)

    def files(self, suffixes):
        found = []
        for path in visible_files(self.card, suffixes):
            media_type = self.media_type_of(path)
            if media_type is not None:
                found.append((self.card, path, media_type))
        return found


def scan(root, roles=None):
    roots = MusicRoots(root, roles)
    tracks, failures = [], []
    for base, path, media_type in roots.files(AUDIO_SUFFIXES):
        try:
            tracks.append(read_track(base, path, media_type))
        except Exception as error:
            failures.append(f"{path.relative_to(base).as_posix()}: {error}")
    playlists = [read_playlist(base, path)
                 for base, path, _ in roots.files(PLAYLIST_SUFFIXES)]
    return tracks, playlists, failures


def parse_arguments():
    parser = argparse.ArgumentParser(description="Index a music folder into a Rippl library")
    parser.add_argument("--music", type=Path, required=True, help="music root (read only)")
    parser.add_argument("--output", type=Path, required=True, help="library.db to write")
    return parser.parse_args()


def main():
    arguments = parse_arguments()
    tracks, playlists, failures = scan(arguments.music.resolve())
    for failure in failures:
        print(f"skipped {failure}", file=sys.stderr)
    model = build_library(tracks, playlists)
    data = encode_library(model)
    arguments.output.parent.mkdir(parents=True, exist_ok=True)
    arguments.output.write_bytes(data)
    print(f"indexed {len(model.tracks)} tracks, {len(model.albums)} albums, "
          f"{len(model.artists)} artists, {len(model.playlists)} playlists "
          f"-> {arguments.output} ({len(data)} bytes)")


if __name__ == "__main__":
    main()
