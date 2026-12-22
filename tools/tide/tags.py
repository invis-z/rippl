import re
import struct
import unicodedata
from pathlib import PurePosixPath

from mutagen import File
from mutagen.apev2 import TEXT, APEv2
from mutagen.asf import ASFTags
from mutagen.id3 import ID3
from mutagen.mp4 import MP4Tags

from tide import library
from tide.skim import SkimmedFile

MOST_BYTE = 0xFF
MOST_WORD = 0xFFFFFFFF
UNKNOWN_ARTIST = "Unknown Artist"
UNKNOWN_ALBUM = "Unknown Album"
UNKNOWN_GENRE = "Unknown Genre"
QOA_HEADER = struct.Struct(">4sII")

NUMBERED_NAME = re.compile(r"^(?:(\d+)-(\d+)\s*-|(\d+)\s*[-.])\s*")
LEADING_NUMBER = re.compile(r"\s*(\d+)")
LEADING_YEAR = re.compile(r"\s*(\d{4})")

VERSION_TAG = "albumversion"
VORBIS = {name: name for name in ("title", "artist", "albumartist", "album", "genre", "date",
                                  "discnumber", "tracknumber", VERSION_TAG)}
ID3_FRAMES = {"title": "TIT2", "artist": "TPE1", "albumartist": "TPE2", "album": "TALB",
              "genre": "TCON", "date": "TDRC", "discnumber": "TPOS", "tracknumber": "TRCK"}
MP4_ATOMS = {"title": "\xa9nam", "artist": "\xa9ART", "albumartist": "aART", "album": "\xa9alb",
             "genre": "\xa9gen", "date": "\xa9day", "discnumber": "disk", "tracknumber": "trkn"}
APE_ITEMS = {"title": "title", "artist": "artist", "albumartist": "album artist",
             "album": "album", "genre": "genre", "date": "year", "discnumber": "disc",
             "tracknumber": "track", VERSION_TAG: VERSION_TAG}
ASF_NAMES = {"title": "Title", "artist": "Author", "albumartist": "WM/AlbumArtist",
             "album": "WM/AlbumTitle", "genre": "WM/Genre", "date": "WM/Year",
             "discnumber": "WM/PartOfSet", "tracknumber": "WM/TrackNumber"}

DROPPED = [*range(0x09), *range(0x0E, 0x1C), 0x7F, *range(0x200B, 0x2010), 0x2060, 0xFEFF,
           0xFFFE, 0xFFFF]
SPACES = [*range(0x2000, 0x200B), 0x2028, 0x2029, 0x202F, 0x205F]
REPAIRS = {code: bytes([code]).decode("cp1252", "ignore") for code in range(0x80, 0xA0)}
REPAIRS |= dict.fromkeys(DROPPED) | dict.fromkeys(SPACES, " ")


def composed(text):
    return unicodedata.normalize("NFC", text)


def clean(text):
    return composed(str(text).translate(REPAIRS)).strip()


def id3_values(tags, name):
    if name == VERSION_TAG:
        return [text for frame in tags.getall("TXXX") if frame.desc.lower() == VERSION_TAG
                for text in frame.text]
    frame = tags.get(ID3_FRAMES[name])
    if frame is None:
        return []
    return frame.genres if name == "genre" else frame.text


def mp4_values(tags, name):
    if name == VERSION_TAG:
        return [bytes(value).decode("utf-8", "replace") for key, values in tags.items()
                if key.startswith("----:") and key.split(":", 2)[-1].lower() == VERSION_TAG
                for value in values]
    return [value[0] if isinstance(value, tuple) else value
            for value in tags.get(MP4_ATOMS[name], ())]


def ape_values(tags, name):
    value = tags.get(APE_ITEMS[name])
    return list(value) if value is not None and value.kind == TEXT else []


def asf_values(tags, name):
    return tags.get(ASF_NAMES.get(name), ())


def vorbis_values(tags, name):
    return [value for key, value in tags if key.lower() == VORBIS[name]]


READERS = ((ID3, id3_values), (MP4Tags, mp4_values), (APEv2, ape_values), (ASFTags, asf_values),
           (object, vorbis_values))


def tag_fields(tags):
    if tags is None:
        return {}
    values = next(reader for kind, reader in READERS if isinstance(tags, kind))
    fields = {}
    for name in VORBIS:
        fields[name] = next(filter(None, map(clean, values(tags, name))), "")
    return fields


def leading(pattern, text):
    match = pattern.match(text)
    return int(match.group(1)) if match else 0


def name_parts(stem):
    match = NUMBERED_NAME.match(stem)
    if match is None:
        return 0, 0, stem
    disc, number, only = match.groups()
    return int(disc or 0), int(number or only), stem[match.end():]


def album_name(path, kind, fields, title, artist):
    album = fields.get("album", "")
    if album:
        version = fields.get(VERSION_TAG, "")
        return f"{album} ({version})" if version and kind == library.MUSIC else album
    if kind != library.MUSIC and len(path.parts) > 2:
        return path.parts[1]
    if kind == library.AUDIOBOOK:
        return title
    if kind == library.PODCAST and artist:
        return artist
    return path.parent.name or UNKNOWN_ALBUM


def track_from(relative, fields, seconds, chapters=0, kind=library.MUSIC):
    path = PurePosixPath(relative)
    name_disc, name_number, name_title = name_parts(path.stem)
    title = fields.get("title") or name_title
    artist, album_artist = fields.get("artist", ""), fields.get("albumartist", "")
    disc = leading(LEADING_NUMBER, fields.get("discnumber", "")) or name_disc or 1
    number = leading(LEADING_NUMBER, fields.get("tracknumber", "")) or name_number
    return library.Track(
        path=relative, title=title,
        artist=artist or album_artist or UNKNOWN_ARTIST,
        album_artist=album_artist or artist or UNKNOWN_ARTIST,
        album=album_name(path, kind, fields, title, artist),
        genre=fields.get("genre") or UNKNOWN_GENRE,
        year=leading(LEADING_YEAR, fields.get("date", "")),
        disc=min(disc, MOST_BYTE), number=min(number, MOST_BYTE),
        duration_ms=min(round(seconds * 1000), MOST_WORD),
        album_artist_guessed=not album_artist, chapters=chapters, kind=kind)


def qoa_seconds(path):
    with open(path, "rb") as file:
        data = file.read(QOA_HEADER.size)
    if len(data) < QOA_HEADER.size:
        raise ValueError("not a QOA file")
    magic, samples, frame = QOA_HEADER.unpack(data)
    channels, rate = frame >> 24, frame & 0xFFFFFF
    if magic != b"qoaf" or not (samples and channels and rate):
        raise ValueError("not a QOA file")
    return samples / rate


def chapter_count(audio):
    starts = [chapter.start for chapter in getattr(audio, "chapters", None) or ()]
    return min(len(starts), MOST_BYTE) if starts == sorted(starts) else 0


def read_track(path, relative, kind=library.MUSIC):
    relative = composed(relative)
    if path.suffix.lower() == ".qoa":
        return track_from(relative, {}, qoa_seconds(path), kind=kind)
    with SkimmedFile(path) as file:
        audio = File(file)
    if audio is None:
        return track_from(relative, {}, 0, kind=kind)
    return track_from(relative, tag_fields(audio.tags), audio.info.length, chapter_count(audio),
                      kind)


def read_playlist(path, relative):
    data = path.read_bytes()
    try:
        text = data.decode("utf-8-sig")
    except UnicodeDecodeError:
        text = data.decode("cp1252", "replace")
    place = PurePosixPath(composed(relative))
    lines = [composed(line.strip()) for line in text.splitlines()]
    folder = "" if place.parent == PurePosixPath(".") else str(place.parent)
    return library.PlaylistFile(place.stem, folder,
                                [line for line in lines if line and not line.startswith("#")])
