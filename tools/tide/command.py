import argparse
import json
import shlex
import subprocess
import sys
import unicodedata

from tide.actions import DONE, Cancelled, Job
from tide.catalogue import ACTIONS
from tide.kinds import Problem


def quoted(words):
    return subprocess.list2cmdline(words) if sys.platform == "win32" else shlex.join(words)


def parser():
    root = argparse.ArgumentParser(
        prog="tide", description="Prepare a memory card and the player's internal drive for Rippl. "
                                 "Without an action, tide opens its screens.")
    actions = root.add_subparsers(dest="action", metavar="action", required=True)
    for action in ACTIONS.values():
        command = actions.add_parser(action.name, help=action.heading,
                                     description=action.about)
        for name, kind in action.kinds.items():
            kind.add_argument(command, name, action.defaults.get(name))
        command.add_argument("--json", action="store_true", help="print the result as JSON")
    return root


def values_from(action, arguments):
    return {name: kind.from_words(getattr(arguments, name)) for name, kind in action.kinds.items()}


class Progress:
    def __init__(self, stream):
        self.stream = stream
        self.steps_shown = self.notes_shown = 0
        self.width = 0

    def __call__(self, job):
        done = [step for step in job.steps if step.state == DONE]
        for step in done[self.steps_shown:]:
            self.line(f"{step.name}: {step.detail}" if step.detail else step.name)
        for note in job.notes[self.notes_shown:]:
            self.line(f"  {note}")
        self.steps_shown, self.notes_shown = len(done), len(job.notes)
        running = [step for step in job.steps if step.state != DONE and step.done]
        if running and self.stream.isatty():
            step = running[0]
            self.passing(f"{step.name}: {step.done:,} of {step.total:,}")

    def passing(self, text):
        self.stream.write("\r" + text.ljust(self.width))
        self.stream.flush()
        self.width = len(text)

    def line(self, text):
        if self.width:
            self.passing("")
            self.stream.write("\r")
        self.width = 0
        print(text, file=self.stream, flush=True)


def width(text):
    return sum(2 if unicodedata.east_asian_width(letter) in "WF" else 1 for letter in text)


def table_lines(columns, rows):
    if len(columns) == 1:
        return [row[0] for row in rows]
    lines = [columns, *rows]
    widths = [max(width(line[place]) for line in lines) for place in range(len(columns))]
    return ["  ".join(cell + " " * (size - width(cell)) for cell, size in zip(line, widths)).rstrip()
            for line in lines]


def show(result, as_json):
    if as_json:
        rows = [dict(zip(result.columns, row)) for row in result.rows]
        print(json.dumps(rows if result.data is None else result.data, indent=2,
                         ensure_ascii=False))
        return
    for line in table_lines(result.columns, result.rows) if result.rows else ():
        print(line)
    for line in result.lines:
        print(line)


def run(words):
    arguments = parser().parse_args(words)
    action = ACTIONS[arguments.action]
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(errors="replace")
    try:
        result = action.run(Job(Progress(sys.stderr)), values_from(action, arguments))
    except Problem as problem:
        print(f"tide {action.name}: {problem}", file=sys.stderr)
        return 2
    except (KeyboardInterrupt, Cancelled):
        print("\nStopped.", file=sys.stderr)
        return 130
    show(result, arguments.json)
    return 0 if result.ok else 1
