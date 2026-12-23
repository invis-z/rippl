import os
import shutil
from abc import ABC, abstractmethod
from dataclasses import dataclass, field
from pathlib import Path

from tide.card import RIPPL_FOLDER, Volume
from tide.drives import drive_root, drives, size_text, volume_of

NO, YES = 0, 1
YES_NO = ("no", "yes")
AS_IT_IS = "as it is"


class Problem(Exception):
    pass


@dataclass(frozen=True)
class DriveRoot:
    root: Path
    volume: Volume

    @property
    def rippl(self):
        return self.root / RIPPL_FOLDER

    @property
    def shown(self):
        return str(self.root)

    @property
    def detail(self):
        return size_text(shutil.disk_usage(self.root).total)


@dataclass(frozen=True)
class ConnectedPlayer:
    serial: str
    version: str

    @property
    def shown(self):
        return f"Rippl {self.version}"

    @property
    def detail(self):
        return self.serial

    def open(self):
        from tide.player import player
        return player(self.serial)


@dataclass(frozen=True)
class Choice:
    words: str
    cells: tuple
    allowed: bool = True


@dataclass
class Row:
    key: str
    label: str
    note: str = ""
    chosen: int = NO
    allowed: tuple = ()
    before: int = field(init=False)

    def __post_init__(self):
        self.before = self.chosen


@dataclass
class Form:
    rows: list
    options: tuple = YES_NO
    add_title: str = ""
    add_row: object = None

    def changed(self):
        return [row for row in self.rows if row.chosen != row.before]


class Kind(ABC):
    @abstractmethod
    def add_argument(self, parser, name, default):
        ...

    @abstractmethod
    def from_words(self, words):
        ...

    @abstractmethod
    def words(self, name, value, default):
        ...


class Field(Kind):
    @abstractmethod
    def form(self, drive, value):
        ...

    @abstractmethod
    def from_form(self, form):
        ...


class Drive(Kind):
    @property
    @abstractmethod
    def title(self):
        ...

    @property
    @abstractmethod
    def question(self):
        ...

    @abstractmethod
    def choices(self):
        ...


class Card(Drive):
    title = "Card"
    question = "Which drive is your music card?"
    none = "No drives found. Connect one, then press r."
    folders = True

    def choices(self):
        return [Choice(str(drive.root), (str(drive.root), drive.label, size_text(drive.size),
                                         drive.volume.file_system, drive.hint),
                       drive.volume.readable) for drive in drives()]

    def add_argument(self, parser, name, default):
        parser.add_argument(name, help="the card, for example E: or /Volumes/CARD")

    def from_words(self, words):
        drive = DriveRoot(drive_root(words), volume_of(drive_root(words)))
        if not drive.root.is_dir():
            raise Problem(f"{drive.root} isn't a drive or folder.")
        self.check(drive)
        return drive

    def words(self, name, value, default):
        return [str(value.root).removesuffix("\\")]

    def check(self, drive):
        if drive.rippl.is_dir():
            return
        if not os.path.ismount(drive.root):
            raise Problem(f"{drive.root} isn't the top of a card. The player reads the whole "
                             "card, so give its drive.")
        if not drive.volume.readable:
            raise Problem(f"{drive.root} isn't a FAT32 or exFAT card.")


class PlayerKind(Drive):
    title = "Player"
    question = "Which player?"
    none = "No player found. Connect one and turn it on, then press r."
    folders = False

    def choices(self):
        from tide.player import players
        found = []
        for each in players():
            with each:
                found.append(Choice(each.serial, (f"Rippl {each.version}", each.serial)))
        return found

    def add_argument(self, parser, name, default):
        parser.add_argument(f"--{name}", metavar="SERIAL",
                            help="which player, if several are connected")

    def from_words(self, words):
        from tide.player import player
        with player(words) as found:
            return ConnectedPlayer(found.serial, found.version)

    def words(self, name, value, default):
        return []


@dataclass(frozen=True)
class Tick(Field):
    label: str
    button: bool = False

    def add_argument(self, parser, name, default):
        parser.add_argument(self.flag(name, default), dest=name, 
                            help=f"turn off: {self.label}" if default else self.label,
                            action="store_false" if default else "store_true")

    def flag(self, name, default):
        return f"--{'no-' if default else ''}{name.replace('_', '-')}"

    def from_words(self, words):
        return words

    def words(self, name, value, default):
        return [] if value == default else [self.flag(name, default)]

    def form(self, drive, value):
        return Form([Row("", self.label, chosen=int(value))])

    def from_form(self, form):
        return bool(form.rows[0].chosen)


@dataclass(frozen=True)
class Pick(Field):
    label: str
    names: tuple

    def add_argument(self, parser, name, default):
        parser.add_argument(f"--{name}", choices=self.names, help=self.label.lower())

    def from_words(self, words):
        return words

    def words(self, name, value, default):
        return [] if value is None else [f"--{name}", value]

    def form(self, drive, value):
        return Form([Row("", self.label)], (AS_IT_IS, *self.names))

    def from_form(self, form):
        return None if form.rows[0].chosen == 0 else self.names[form.rows[0].chosen - 1]


class FirmwareFile(Field):
    def add_argument(self, parser, name, default):
        parser.add_argument(name, nargs="?", help="RIPPL.UF2")

    def from_words(self, words):
        return drive_root(words) if words else None

    def words(self, name, value, default):
        return [str(value)] if value else []

    def form(self, drive, value):
        return Form([], add_title="Choose the file", add_row=lambda path: Row(
            str(drive_root(path)), drive_root(path).name, chosen=YES))

    def from_form(self, form):
        chosen = [row.key for row in form.rows if row.chosen == YES]
        return self.from_words(chosen[-1] if chosen else None)


@dataclass(frozen=True)
class Change:
    install: tuple = ()
    remove: tuple = ()


class Installed(Field):
    @property
    @abstractmethod
    def example(self):
        ...

    @abstractmethod
    def installed(self, drive):
        ...

    def add_argument(self, parser, name, default):
        parser.add_argument(name, nargs="*", metavar="install|remove|list ...",
                            help=f"for example: install {self.example}")

    def from_words(self, words):
        lists = {"install": [], "remove": [], "list": []}
        target = None
        for word in words:
            if word in lists:
                target = lists[word]
            elif target is None or target is lists["list"]:
                raise Problem(f"Say install or remove first, for example: install {self.example}")
            else:
                target.append(word)
        if target is not None and not target and target is not lists["list"]:
            raise Problem(f"Say what to install or remove, for example: {self.example}")
        return Change(tuple(lists["install"]), tuple(lists["remove"]))

    def words(self, name, value, default):
        return [word for verb, names in (("install", value.install), ("remove", value.remove))
                if names for word in (verb, *names)]

    def form(self, drive, value):
        return Form(self.installed(drive))

    def from_form(self, form):
        return Change(tuple(row.key for row in form.changed() if row.chosen == YES),
                      tuple(row.key for row in form.changed() if row.chosen == NO))
