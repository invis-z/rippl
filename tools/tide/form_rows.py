from rich.cells import cell_len
from rich.text import Text
from textual import events
from textual.binding import Binding
from textual.geometry import Region
from textual.message import Message
from textual.widget import Widget

from tide.kinds import NO, YES, YES_NO

GAP = 3
TICK = "[✓] "
EMPTY = "[ ] "
NOTHING = "None yet."


class FormRows(Widget, can_focus=True):
    COMPONENT_CLASSES = {"rows--on", "rows--off", "rows--cursor", "rows--head", "rows--note"}
    DEFAULT_CSS = """
    FormRows { height: auto; }
    FormRows > .rows--on { color: $primary; text-style: bold; }
    FormRows > .rows--off { color: $foreground 55%; }
    FormRows > .rows--note { color: $foreground 55%; }
    FormRows > .rows--head { background: $panel; text-style: bold; }
    FormRows > .rows--cursor { background: #4A2F12; }
    """
    BINDINGS = [Binding("up", "move(-1)", show=False), Binding("down", "move(1)", show=False),
                Binding("left", "turn(-1)", show=False), Binding("right", "turn(1)", show=False),
                Binding("space", "next", "Change")]

    class Changed(Message):
        pass

    def __init__(self, form):
        super().__init__()
        self.form = form
        self.cursor = 0
        self.offsets = []

    @property
    def ticks(self):
        return self.form.options == YES_NO

    def measure(self):
        width = max([cell_len(row.label) for row in self.form.rows] + [cell_len("Folder")])
        width = min(width, max(12, self.size.width // 2)) + GAP
        self.offsets = []
        for option in self.form.options:
            self.offsets.append((width, width + len(option)))
            width += len(option) + GAP
        return self.offsets[0][0]

    def get_content_height(self, container, viewport, width):
        return max(1, len(self.form.rows) + (0 if self.ticks else 1))

    def style_of(self, name):
        return self.get_component_rich_style(f"rows--{name}", partial=True)

    def fitted(self, text, width):
        shown = Text(text)
        shown.truncate(width - GAP, overflow="ellipsis")
        shown.append(" " * (width - shown.cell_len))
        return shown

    def tick_line(self, row, width):
        line = Text()
        line.append(TICK if row.chosen else EMPTY, self.style_of("on" if row.chosen else "off"))
        line.append_text(self.fitted(row.label, width))
        line.append(row.note, self.style_of("note"))
        return line

    def option_line(self, row, width):
        line = self.fitted(row.label, width)
        for place, option in enumerate(self.form.options):
            mark = "●" if place == row.chosen else "·" if self.allows(row, place) else " "
            line.append(mark.center(len(option)), self.style_of(
                "on" if place == row.chosen else "off"))
            line.append(" " * GAP)
        return line

    def render(self):
        if not self.form.rows:
            return Text(NOTHING, self.style_of("note"))
        width = self.measure()
        lines = []
        if not self.ticks:
            head = Text(" " * width) + Text((" " * GAP).join(self.form.options))
            head.pad_right(max(0, self.size.width - head.cell_len))
            head.stylize(self.style_of("head"))
            lines.append(head)
        for place, row in enumerate(self.form.rows):
            line = self.tick_line(row, width) if self.ticks else self.option_line(row, width)
            line.pad_right(max(0, self.size.width - line.cell_len))
            if place == self.cursor and self.has_focus:
                line.stylize(self.style_of("cursor"))
            lines.append(line)
        return Text("\n").join(lines)

    @staticmethod
    def allows(row, choice):
        return not row.allowed or choice in row.allowed

    def add(self, row):
        self.form.rows.append(row)
        self.refresh(layout=True)
        self.post_message(self.Changed())

    def choose(self, choice):
        row = self.form.rows[self.cursor]
        if self.allows(row, choice) and choice != row.chosen:
            row.chosen = choice
            self.refresh()
            self.post_message(self.Changed())

    def action_move(self, by):
        place = self.cursor + by
        if not 0 <= place < len(self.form.rows):
            self.screen.focus_next() if by > 0 else self.screen.focus_previous()
            return
        self.cursor = place
        self.refresh()
        line = place + (0 if self.ticks else 1)
        self.parent.scroll_to_region(Region(0, self.virtual_region.y + line, 1, 1), animate=False)

    def action_turn(self, by):
        if not self.form.rows:
            return
        choice = self.form.rows[self.cursor].chosen + by
        while 0 <= choice < len(self.form.options):
            if self.allows(self.form.rows[self.cursor], choice):
                self.choose(choice)
                return
            choice += by

    def action_next(self):
        if not self.form.rows:
            return
        row, count = self.form.rows[self.cursor], len(self.form.options)
        self.choose(next(choice % count for choice in range(row.chosen + 1, row.chosen + count + 1)
                         if self.allows(row, choice % count)))

    def on_click(self, event: events.Click):
        place = event.y - (0 if self.ticks else 1)
        if not 0 <= place < len(self.form.rows):
            return
        self.cursor = place
        self.refresh()
        if self.ticks:
            self.choose(NO if self.form.rows[place].chosen else YES)
            return
        for choice, (start, end) in enumerate(self.offsets):
            if start - GAP // 2 <= event.x <= end + GAP // 2 - 1:
                self.choose(choice)
