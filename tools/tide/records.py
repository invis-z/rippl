import struct

HEADER = struct.Struct("<HBBIIIHBBBB")
MOST_BYTES = 4096
TRACK = 1
UNREADABLE = 2
ALBUM_ARTIST_GUESSED = 1
MOST_YEAR = 0xFFFF


def text(value):
    return value.encode("utf-8", "surrogateescape") + b"\0"


def encode_record(file, track):
    texts = file.relative + b"\0"
    if track is None:
        kind, flags, numbers = UNREADABLE, 0, (0, 0, 0, 0, 0, 0)
    else:
        texts += b"".join(map(text, (track.title, track.artist, track.album_artist, track.album,
                                     track.genre)))
        kind, flags = TRACK, ALBUM_ARTIST_GUESSED if track.album_artist_guessed else 0
        numbers = (track.duration_ms, min(track.year, MOST_YEAR), track.disc, track.number,
                   track.kind, track.chapters)
    length = HEADER.size + len(texts)
    if length > MOST_BYTES:
        return b""
    return HEADER.pack(length, kind, flags, file.size, file.modified, *numbers) + texts


def encode(files):
    return b"".join(encode_record(file, track) for file, track in files)
