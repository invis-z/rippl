from asyncio import Lock
from shutil import disk_usage

from rich.text import Text
from textual import on, work
from textual.app import App
from textual.binding import Binding
from textual.containers import Horizontal, Vertical, VerticalScroll
from textual.content import Content
from textual.theme import Theme
from textual.widgets import Button, DataTable, Footer, Label, OptionList, ProgressBar, Static
from textual.widgets.option_list import Option

from tide.actions import DONE, RUNNING, Cancelled, Job
from tide.catalogue import ACTIONS
from tide.command import quoted
from tide.drives import size_text
from tide.form_rows import FormRows
from tide.kinds import Problem, Tick
from tide.pickers import DrivePicker, PathPicker

INK = "#141210"
THEME = Theme(name="rippl", primary="#FF931E", secondary="#C46A10", accent="#FF931E",
              foreground="#E8E4DF", background=INK, surface="#1C1916", panel="#26221E",
              success="#8BC48A", warning="#F2C14E", error="#E5705F", dark=True)
STEP_LOOKS = {DONE: ("✓", "$success"), RUNNING: ("●", "$primary")}
WAITING_LOOK = ("○", "$foreground 45%")
UPDATE_SECONDS = 0.1
STEP_WIDTH = 24


class Tide(App):
    TITLE = "Tide"
    ENABLE_COMMAND_PALETTE = False
    BINDINGS = [Binding("ctrl+r", "run", "Run", priority=True),
                Binding("d", "drive", "Change drive"), Binding("q", "leave", "Quit")]
    CSS = """
    #top { height: 3; background: $panel; padding: 1 2; }
    #brand { width: 14; color: $primary; text-style: bold; }
    .drive { width: 1fr; height: 1; padding-right: 2; text-wrap: nowrap; text-overflow: ellipsis; }
    #nav { width: 20; height: 1fr; background: $surface; border: none; padding: 1 0; }
    #nav > .option-list--option { padding: 0 2; }
    #nav > .option-list--option-highlighted { background: $primary; color: #141210; text-style: bold; }
    #body { padding: 1 3; scrollbar-size-vertical: 1; }
    #fields { height: auto; margin-bottom: 1; }
    #command { height: 1; background: $panel; color: $foreground 70%; padding: 0 2; }
    .title { color: $primary; text-style: bold; margin-bottom: 1; }
    .about { margin-bottom: 1; }
    .hint { color: $foreground 55%; margin-top: 1; }
    .problem { color: $error; width: 100%; height: auto; margin-bottom: 1; }
    .said { color: $success; margin-bottom: 1; }
    #steps { margin-bottom: 1; }
    .notes { color: $warning; height: auto; margin-bottom: 1; }
    .buttons { height: auto; margin-bottom: 1; }
    Button { margin-right: 2; }
    DataTable { height: auto; max-height: 100%; background: transparent; margin-bottom: 1; }
    ProgressBar { margin-bottom: 1; }
    ModalScreen { align: center middle; background: $background 70%; }
    .dialog { width: 76; max-width: 95%; height: auto; max-height: 90%; background: $surface;
              border: round $primary; padding: 1 2; }
    .dialog OptionList { height: auto; max-height: 12; border: none; background: transparent; }
    .dialog DirectoryTree { height: 12; background: transparent; margin-top: 1; }
    """

    def __init__(self):
        super().__init__()
        self.shown = next(iter(ACTIONS.values()))
        self.drives = {}
        self.forms = {}
        self.job = None
        self.drawing = Lock()

    def compose(self):
        with Horizontal(id="top"):
            yield Label("≋ Tide", id="brand")
            for title in dict.fromkeys(self.drive_kind(action).title for action in ACTIONS.values()):
                yield Label("", id=self.label_id(title), classes="drive")
        with Horizontal():
            yield OptionList(*(Option(action.title, action.name) for action in ACTIONS.values()),
                             id="nav")
            yield VerticalScroll(id="body", can_focus=False)
        yield Static("", id="command", markup=False)
        yield Footer()

    async def on_mount(self):
        self.register_theme(THEME)
        self.theme = THEME.name
        self.show_drives()
        self.query_one("#nav").focus()
        self.set_interval(UPDATE_SECONDS, self.show_progress)
        self.action_drive()

    @staticmethod
    def drive_kind(action):
        return action.kinds[action.drive]

    @staticmethod
    def label_id(title):
        return title.lower().replace(" ", "-")

    @property
    def drive(self):
        return self.drives.get(self.drive_kind(self.shown).title)

    def show_drives(self):
        for action in ACTIONS.values():
            title = self.drive_kind(action).title
            drive = self.drives.get(title)
            text = Content.from_markup(
                "$title  [b]$root[/]  $size", title=title,
                root=str(drive.root) if drive else "not chosen",
                size=size_text(disk_usage(drive.root).total) if drive else "")
            self.query_one(f"#{self.label_id(title)}", Label).update(text)

    def values(self):
        values = {self.shown.drive: self.drive} if self.drive else {}
        for name, form in self.forms.items():
            values[name] = self.shown.kinds[name].from_form(form)
        return values

    def show_command(self):
        text = quoted(self.shown.words(self.values())) if self.drive else ""
        self.query_one("#command", Static).update(f"Same as:  {text}" if text else "")

    async def fill(self, *widgets):
        body = self.query_one("#body")
        await body.remove_children()
        await body.mount(*widgets)
        body.scroll_home(animate=False)

    async def show_page(self, said=(), problem=""):
        action, self.forms = self.shown, {}
        widgets = [Label(action.heading, classes="title"), Static(action.about, classes="about")]
        widgets += self.answer(said)
        if self.drive is None:
            kind = self.drive_kind(action)
            widgets.append(Button(f"Choose the {kind.title.lower()}", id="drive", variant="primary"))
        else:
            try:
                widgets += self.fields()
            except (Problem, OSError) as error:
                problem = str(error)
        if problem:
            widgets.append(Static(problem, classes="problem", markup=False))
        await self.fill(*widgets)
        self.show_command()
        if self.drive and not action.button:
            self.start({})

    def fields(self):
        action, widgets, buttons = self.shown, [], []
        for name, kind in action.fields.items():
            if isinstance(kind, Tick) and kind.button:
                buttons.append(Button(kind.label, name=name, classes="alternative"))
                continue
            self.forms[name] = form = kind.form(self.drive, action.defaults.get(name))
            widgets.append(FormRows(form))
            if form.add_row:
                buttons.append(Button(f"{form.add_title}...", name=name, classes="add"))
        if action.button:
            buttons.insert(0, Button(action.button, id="run", variant="primary"))
        widgets = [Vertical(*widgets, id="fields")] if widgets else []
        if buttons:
            widgets.append(Horizontal(*buttons, classes="buttons"))
        return widgets

    @on(OptionList.OptionHighlighted, "#nav")
    async def page_chosen(self, event):
        action = ACTIONS[event.option_id]
        if not self.job and (action is not self.shown or not self.query_one("#body").children):
            self.shown = action
            await self.show_page()

    @on(OptionList.OptionSelected, "#nav")
    def into_page(self):
        self.screen.focus_next("#body *")

    @on(FormRows.Changed)
    async def form_changed(self):
        self.show_command()
        if not self.shown.button and not self.job:
            await self.query("#body DataTable, #body .said").remove()
            self.start(self.values())

    @on(Button.Pressed, "#drive")
    def action_drive(self):
        if self.job:
            return
        kind = self.drive_kind(self.shown)

        async def chosen(drive):
            if drive:
                self.drives[kind.title] = drive
                self.show_drives()
                await self.show_page()
        self.push_screen(DrivePicker(kind), chosen)

    @on(Button.Pressed, ".add")
    def add_row(self, event):
        form = self.forms[event.button.name]
        rows = next(rows for rows in self.query(FormRows) if rows.form is form)
        self.push_screen(PathPicker(form.add_title, form.add_row),
                         lambda row: row and rows.add(row))

    @on(Button.Pressed, "#run")
    def action_run(self):
        if self.drive and not self.job and self.query("#run"):
            self.start(self.values())

    @on(Button.Pressed, ".alternative")
    def run_alternative(self, event):
        self.start(self.values() | {event.button.name: True})

    def start(self, values):
        self.job = Job()
        self.query_one("#nav").disabled = bool(self.shown.button)
        self.query("#body Button").set(disabled=True)
        self.work_on(self.shown, self.job, {self.shown.drive: self.drive} | values)

    @work(thread=True)
    def work_on(self, action, job, values):
        result, problem = None, ""
        try:
            result = action.run(job, values)
        except Cancelled:
            problem = "Stopped. The steps ticked above are done; the rest was left as it was."
        except Problem as error:
            problem = str(error)
        except Exception as error:
            problem = f"Something went wrong: {type(error).__name__}: {error}"
        self.call_from_thread(self.finished, action, job, result, problem)

    async def show_progress(self):
        async with self.drawing:
            await self.draw_progress()

    async def draw_progress(self):
        job = self.job
        if not job or not job.steps:
            return
        if not self.query("#steps"):
            await self.fill(Label(f"{self.shown.title}: {self.drive.root}", classes="title",
                                  markup=False),
                            Static(id="steps"), ProgressBar(show_eta=False),
                            Static(id="notes", classes="notes", markup=False),
                            Horizontal(Button("Cancel", id="cancel"), classes="buttons"))
            self.query_one("#cancel").focus()
        self.query_one("#steps", Static).update(self.step_lines(job))
        self.query_one("#notes", Static).update("\n".join(job.notes))
        self.query_one("#notes").display = bool(job.notes)
        running = next((step for step in job.steps if step.state == RUNNING and step.total), None)
        self.query_one(ProgressBar).display = running is not None
        if running:
            self.query_one(ProgressBar).update(total=running.total, progress=running.done)

    @staticmethod
    def step_lines(job):
        lines = []
        for step in job.steps:
            mark, color = STEP_LOOKS.get(step.state, WAITING_LOOK)
            detail = step.detail
            if step.state == RUNNING and step.total:
                detail = f"{step.done:,} of {step.total:,}   {detail}"
            lines.append(Content.from_markup(f"[{color}]{mark}[/] $name$detail",
                                             name=step.name.ljust(STEP_WIDTH), detail=detail))
        return Content("\n").join(lines)

    @on(Button.Pressed, "#cancel")
    def cancel(self, event):
        self.job.cancelled = True
        event.button.disabled = True

    @staticmethod
    def answer(lines):
        return [Static("\n".join(lines), classes="said", markup=False)] if lines else []

    @staticmethod
    def result_table(result):
        table = DataTable(cursor_type="row", zebra_stripes=True)
        table.add_columns(*result.columns)
        for row in result.rows:
            table.add_row(*map(Text, row))
        return table

    async def finished(self, action, job, result, problem):
        await self.show_progress()
        self.job = None
        self.query_one("#nav").disabled = False
        lines = result.lines if result else []
        if not action.button:
            await self.show_answer(result, lines, problem)
        elif job.steps:
            await self.show_answer(result, lines, problem)
            await self.query_one("#body").mount(Button("Back", id="back"))
            self.query_one("#back").focus()
        else:
            await self.show_page(lines, problem)
            self.query_one("#nav").focus()

    async def show_answer(self, result, lines, problem):
        await self.query("ProgressBar, .buttons").remove()
        widgets = self.answer(lines)
        if problem:
            widgets.append(Static(problem, classes="problem", markup=False))
        if result and result.rows:
            widgets.append(self.result_table(result))
        await self.query_one("#body").mount(*widgets)

    @on(Button.Pressed, "#back")
    async def back(self):
        await self.show_page()
        self.query_one("#nav").focus()

    def action_leave(self):
        if self.job:
            self.job.cancelled = True
        self.exit()
