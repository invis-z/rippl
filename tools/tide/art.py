import base64
import binascii
import io
import posixpath
import struct
from dataclasses import dataclass

import numpy
from mutagen import File, MutagenError
from mutagen.apev2 import BINARY, APEv2
from mutagen.asf import ASFTags
from mutagen.flac import Picture
from mutagen.id3 import ID3
from mutagen.mp4 import MP4Tags
from mutagen.oggopus import OggOpus
from mutagen.oggvorbis import OggVorbis
from PIL import Image

from tide import card
from tide.hashes import WORD, fnv32

FULL_SIZE = 112
HALF_SIZE = 56
FRONT_COVER = 3
OTHER_PICTURE = 0
TRACKS_TRIED = 4
IN_A_TRACK = 1
A_FILE = 2
STAMP_NUMBERS = struct.Struct("<III")
ASF_PICTURE = struct.Struct("<BI")
APE_PREFIX = "cover art ("
APE_FRONT = "cover art (front)"
OGG_PICTURE = "metadata_block_picture"


@dataclass(frozen=True)
class Art:
    data: bytes
    stamp: int


def art_stamp(path, *numbers):
    return fnv32(STAMP_NUMBERS.pack(*(number & WORD for number in numbers)), fnv32(b"/" + path))


def mp4_pictures(tags):
    return [(FRONT_COVER, bytes(cover)) for cover in tags.get("covr", ())]


def ape_pictures(tags):
    for key, value in tags.items():
        if key.lower().startswith(APE_PREFIX) and value.kind == BINARY:
            _, named, data = value.value.partition(b"\0")
            if named:
                yield FRONT_COVER if key.lower() == APE_FRONT else OTHER_PICTURE, data


def after_utf16_text(data, offset):
    while data[offset:offset + 2] not in (b"\0\0", b""):
        offset += 2
    return offset + 2


def asf_pictures(tags):
    for value in (bytes(attribute.value) for attribute in tags.get("WM/Picture", ())):
        if len(value) < ASF_PICTURE.size:
            continue
        kind, length = ASF_PICTURE.unpack_from(value)
        start = after_utf16_text(value, after_utf16_text(value, ASF_PICTURE.size))
        if start + length <= len(value):
            yield kind, value[start:start + length]


def ogg_pictures(tags):
    for value in tags.get(OGG_PICTURE, ()):
        try:
            picture = Picture(base64.b64decode(value, validate=True))
        except (binascii.Error, struct.error, MutagenError, ValueError, TypeError):
            continue
        yield picture.type, picture.data


def pictures_in(path):
    try:
        audio = File(path)
    except (MutagenError, OSError):
        return []
    tags = getattr(audio, "tags", None)
    if isinstance(audio, (OggOpus, OggVorbis)):
        return list(ogg_pictures(tags))
    if isinstance(tags, ID3):
        return [(frame.type, frame.data) for frame in tags.getall("APIC")]
    for kind, pictures in ((MP4Tags, mp4_pictures), (APEv2, ape_pictures), (ASFTags, asf_pictures)):
        if isinstance(tags, kind):
            return list(pictures(tags))
    return [(picture.type, picture.data) for picture in getattr(audio, "pictures", ())]


def best_picture(pictures):
    front = [data for kind, data in pictures if kind == FRONT_COVER]
    return (front or [data for _, data in pictures] or [b""])[0]


def folder_art(folder, volume):
    images = sorted(entry for entry in card.listing(folder, volume)
                    if not entry.directory and card.is_art(entry.name))
    for stem in card.ART_STEMS:
        for image in images:
            if image.name.lower().startswith(stem + b"."):
                return image
    return None


def find(root, tracks, volume):
    for track in tracks[:TRACKS_TRIED]:
        path = root / track
        picture = best_picture(pictures_in(path))
        if picture:
            return Art(picture, art_stamp(track.encode("utf-8"), path.stat().st_size, len(picture),
                                          IN_A_TRACK))
    for folder in dict.fromkeys(posixpath.dirname(track) for track in tracks):
        image = folder_art(root / folder, volume)
        if image is not None:
            place = posixpath.join(folder.encode("utf-8"), image.name)
            with open(image.path, "rb") as file:
                return Art(file.read(), art_stamp(place, image.size, image.modified, A_FILE))
    return None


def open_image(data):
    with Image.open(io.BytesIO(data)) as image:
        return image.convert("RGB")


def square(image):
    side = min(image.size)
    left, top = (image.width - side) // 2, (image.height - side) // 2
    return image.crop((left, top, left + side, top + side))


def pixels(image, size):
    small = square(image).resize((size, size), Image.Resampling.LANCZOS)
    red, green, blue = numpy.moveaxis(numpy.asarray(small, dtype="<u2"), 2, 0)
    return (red >> 3 << 11 | green >> 2 << 5 | blue >> 3).astype("<u2").tobytes()


def cover(art):
    try:
        image = open_image(art.data)
    except Exception:
        return None
    return pixels(image, FULL_SIZE) + pixels(image, HALF_SIZE)
