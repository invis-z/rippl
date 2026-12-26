import io
import tarfile

from tide import theme_names
from tide.kinds import Problem
from tide.player import BLOCK, CHUNK, TRIM_BLOCKS

MOST_NAME_BYTES = 99


class Volume(io.RawIOBase):
    def __init__(self, player):
        self.player, self.at = player, 0

    def readable(self):
        return True

    def seekable(self):
        return True

    def tell(self):
        return self.at

    def seek(self, offset, whence=io.SEEK_SET):
        self.at = {io.SEEK_SET: 0, io.SEEK_CUR: self.at,
                   io.SEEK_END: self.player.blocks * BLOCK}[whence] + offset
        return self.at

    def readinto(self, buffer):
        first = self.at // CHUNK * CHUNK
        end = min(-(-(self.at + len(buffer)) // CHUNK) * CHUNK,
                  self.player.blocks * BLOCK // CHUNK * CHUNK)
        if end <= first:
            return 0
        data = self.player.read(first // BLOCK, end - first)[self.at - first:][:len(buffer)]
        buffer[:len(data)] = data
        self.at += len(data)
        return len(data)


def opened(player):
    try:
        return tarfile.open(fileobj=io.BufferedReader(Volume(player), CHUNK), mode="r:")
    except tarfile.ReadError:
        return None


def members_of(files, size):
    found = []
    try:
        found.extend(files)
    except tarfile.ReadError:
        pass
    return [member for member in found if member.offset_data + member.size <= size]


def names(player):
    files = opened(player)
    members = members_of(files, player.blocks * BLOCK) if files else []
    return [member.name for member in members if member.isreg()]


def titles(player):
    """The English names of the themes on the player, by their files."""
    files = opened(player)
    members = members_of(files, player.blocks * BLOCK) if files else []
    folder = f"{theme_names.FOLDER}en/"
    return {member.linkname: member.name.removeprefix(folder).removesuffix(theme_names.SUFFIX)
            for member in members if member.islnk() and member.name.startswith(folder)}


def read(player):
    files = opened(player)
    members = members_of(files, player.blocks * BLOCK) if files else []
    if not members:
        return {}, None
    found = {member.name: files.extractfile(member).read() for member in members if member.isreg()}
    return found, members[-1].offset_data + members[-1].size


def packed(files):
    data = io.BytesIO()
    with tarfile.open(fileobj=data, mode="w", format=tarfile.USTAR_FORMAT) as tar:
        for name in sorted(files):
            member = tarfile.TarInfo(name)
            member.size = len(files[name])
            tar.addfile(member, io.BytesIO(files[name]))
        for name, target in theme_names.links(files):
            link = tarfile.TarInfo(name)
            link.type, link.linkname = tarfile.LNKTYPE, target
            tar.addfile(link)
    return data.getvalue()


def write(player, files, old_end, job):
    data = packed(files)
    if len(data) > player.blocks * BLOCK:
        raise Problem("There's no room for that on the player.")
    with job.step("Write the files", len(data) // CHUNK) as step:
        def moved(size):
            step.done += size // CHUNK
            job.changed(job)
        player.write(0, bytes(CHUNK))
        player.write(CHUNK // BLOCK, data[CHUNK:], moved)
        player.write(0, data[:CHUNK], moved)
        player.reload()
    first = len(data) // BLOCK
    last = player.blocks if old_end is None else min(-(-old_end // BLOCK), player.blocks)
    if first < last:
        pieces = range(first, last, TRIM_BLOCKS)
        with job.step("Free the rest", len(pieces)) as step:
            for piece in pieces:
                player.trim(piece, min(TRIM_BLOCKS, last - piece))
                job.advance(step)


def change(target, new, gone, job):
    with target.open() as player:
        files, old_end = read(player)
        kept = {name: data for name, data in files.items() if name not in gone}
        write(player, kept | new, old_end, job)
