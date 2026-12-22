import os
from abc import ABC, abstractmethod
from dataclasses import dataclass, field
from pathlib import Path

from tide.card import RIPPL_FOLDER, Volume
from tide.drives import drive_root, volume_of

NO, YES = 0, 1
YES_NO = ("no", "yes")


class Problem(Exception):
    pass


@dataclass(frozen=True)
class DriveRoot:
    root: Path
    volume: Volume

    @property
    def rippl(self):
        return self.root / RIPPL_FOLDER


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
    def check(self, drive):
        ...

    def add_argument(self, parser, name, default):
        parser.add_argument(name, help=f"the {self.title.lower()}, for example E: or /Volumes/CARD")

    def from_words(self, words):
        drive = DriveRoot(drive_root(words), volume_of(drive_root(words)))
        if not drive.root.is_dir():
            raise Problem(f"{drive.root} isn't a drive or folder.")
        self.check(drive)
        return drive

    def words(self, name, value, default):
        return [str(value.root).removesuffix("\\")]


class Card(Drive):
    title = "Card"
    question = "Which drive is your music card?"

    def check(self, drive):
        if drive.rippl.is_dir():
            return
        if not os.path.ismount(drive.root):
            raise Problem(f"{drive.root} isn't the top of a card. The player reads the whole "
                             "card, so give its drive.")
        if not drive.volume.readable:
            raise Problem(f"{drive.root} isn't a FAT32 or exFAT card.")


class InternalDrive(Drive):
    title = "Internal drive"
    question = "Which drive is the player's internal storage?"

    def check(self, drive):
        if drive.rippl.is_dir():
            raise Problem(f"{drive.root} is a music card. Give the player's internal drive.")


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
