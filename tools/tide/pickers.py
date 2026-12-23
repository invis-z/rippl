from pathlib import Path

from textual import on
from textual.binding import Binding
from textual.containers import Vertical
from textual.screen import ModalScreen
from textual.widgets import DirectoryTree, Input, Label, OptionList
from textual.widgets.option_list import Option

from tide.kinds import Problem

OTHER = "other"


class PathPicker(ModalScreen):
    BINDINGS = [Binding("escape", "dismiss", "Cancel")]

    def __init__(self, title, accept, start=None):
        super().__init__()
        self.heading, self.accept, self.start = title, accept, start or Path.home()

    def compose(self):
        with Vertical(classes="dialog"):
            yield Label(self.heading, classes="title")
            yield Input(placeholder="Type or paste its path, drag it here, or pick it below")
            yield DirectoryTree(self.start)
            yield Label("", classes="problem", markup=False)
            yield Label("enter choose   esc cancel", classes="hint")

    def try_path(self, path):
        try:
            self.dismiss(self.accept(str(path)))
        except (Problem, OSError) as problem:
            self.query_one(".problem", Label).update(str(problem))

    @on(Input.Submitted)
    def typed(self, event):
        if event.value.strip():
            self.try_path(event.value)

    @on(DirectoryTree.FileSelected)
    def file_picked(self, event):
        self.query_one(Input).value = str(event.path)
        self.query_one(Input).focus()

    @on(DirectoryTree.DirectorySelected)
    def folder_picked(self, event):
        self.query_one(Input).value = str(event.path)


class DrivePicker(ModalScreen):
    BINDINGS = [Binding("escape", "dismiss", "Cancel"), Binding("r", "look", "Look again")]

    def __init__(self, kind):
        super().__init__()
        self.kind = kind

    def compose(self):
        with Vertical(classes="dialog"):
            yield Label(self.kind.question, classes="title")
            yield OptionList()
            yield Label("", classes="problem", markup=False)
            yield Label("↑↓ move   enter choose   r look again   esc cancel", classes="hint")

    def on_mount(self):
        self.action_look()

    def action_look(self):
        options = self.query_one(OptionList)
        options.clear_options()
        try:
            found, none = self.kind.choices(), self.kind.none
        except Problem as problem:
            found, none = [], str(problem)
        widths = [max(map(len, column)) for column in zip(*(choice.cells for choice in found))]
        for choice in found:
            text = "  ".join(cell.ljust(width) for cell, width in zip(choice.cells, widths))
            options.add_option(Option(text, choice.words, disabled=not choice.allowed))
        if not found:
            options.add_option(Option(none, disabled=True))
        if self.kind.folders:
            options.add_option(None)
            options.add_option(Option("Choose a folder...", OTHER))
        options.highlighted = next((index for index, option in enumerate(options.options)
                                    if not option.disabled), None)
        options.focus()

    @on(OptionList.OptionSelected)
    def picked(self, event):
        if event.option_id == OTHER:
            self.app.push_screen(PathPicker(self.kind.question, self.kind.from_words),
                                 lambda drive: drive and self.dismiss(drive))
            return
        try:
            self.dismiss(self.kind.from_words(event.option_id))
        except Problem as problem:
            self.query_one(".problem", Label).update(str(problem))
