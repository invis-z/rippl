import inspect
from contextlib import contextmanager
from dataclasses import dataclass, field

from tide.kinds import Drive, Kind, Problem, Tick

WAITING = "waiting"
RUNNING = "running"
DONE = "done"


def count(number, word):
    return f"{number:,} {word if number == 1 else word + 's'}"


class Cancelled(Exception):
    pass


@dataclass
class Step:
    name: str
    state: str = WAITING
    detail: str = ""
    done: int = 0
    total: int = 0


class Job:
    def __init__(self, changed=lambda job: None):
        self.steps = []
        self.notes = []
        self.cancelled = False
        self.changed = changed

    def plan(self, *names):
        self.steps = [Step(name) for name in names]
        self.changed(self)

    def check(self):
        if self.cancelled:
            raise Cancelled

    @contextmanager
    def step(self, name, total=0):
        self.check()
        step = next((step for step in self.steps if step.name == name), None)
        if step is None:
            step = Step(name)
            self.steps.append(step)
        step.state, step.total = RUNNING, total
        self.changed(self)
        yield step
        step.state = DONE
        self.changed(self)

    def advance(self, step, detail=""):
        self.check()
        step.done += 1
        step.detail = detail
        self.changed(self)

    def note(self, text):
        self.notes.append(text)
        self.changed(self)


@dataclass
class Result:
    lines: list = field(default_factory=list)
    columns: tuple = ()
    rows: list = field(default_factory=list)
    data: object = None
    ok: bool = True


@dataclass(frozen=True)
class Action:
    name: str
    title: str
    heading: str
    about: str
    button: str
    kinds: dict
    defaults: dict
    function: object

    @property
    def drive(self):
        return next(name for name, kind in self.kinds.items() if isinstance(kind, Drive))

    @property
    def fields(self):
        return {name: kind for name, kind in self.kinds.items() if name != self.drive}

    def run(self, job, values):
        try:
            result = self.function(job, **{**self.defaults, **values})
        except OSError as error:
            place = f"{error.filename}: " if error.filename else ""
            raise Problem(f"{place}{error.strerror or error}") from error
        return result

    def words(self, values):
        words = ["tide", self.name]
        for name, kind in self.kinds.items():
            if name in values:
                words += kind.words(name, values[name], self.defaults.get(name))
        return words


def action(title, heading, about, button=""):
    def register(function):
        job, *parameters = inspect.signature(function).parameters.values()
        kinds = {parameter.name: parameter.annotation for parameter in parameters}
        for name, kind in kinds.items():
            if not isinstance(kind, Kind):
                raise TypeError(f"{function.__name__}: {name} needs a kind from tide.kinds")
        if sum(isinstance(kind, Drive) for kind in kinds.values()) != 1:
            raise TypeError(f"{function.__name__} needs exactly one drive")
        defaults = {parameter.name: parameter.default for parameter in parameters
                    if parameter.default is not parameter.empty}
        if not button and not all(isinstance(kind, (Drive, Tick)) for kind in kinds.values()):
            raise TypeError(f"{function.__name__} changes something, so it needs a button")
        name = function.__name__
        function.action = Action(name, title, heading, about, button, kinds, defaults, function)
        return function
    return register
