import os
from dataclasses import dataclass

from tide import card as cards
from tide import eq_files, eq_fit, eq_text
from tide.actions import Result, action, count
from tide.kinds import Card, Tick

EQ_FOLDER = "EQ"
FITS_FOLDER = "equaliser"
MAP_FILE = "map.bin"
STEP = "Fit the EQ presets"
MOST_PRESETS = 100
MOST_NAME_BYTES = 63


@dataclass
class Preset:
    name: str
    curve: eq_text.Curve = None
    state: str = ""

    @property
    def key(self):
        return eq_files.curve_key(self.curve)


def read_preset(entry):
    name = entry.name.decode("utf-8", "replace")
    if len(entry.name) > MOST_NAME_BYTES:
        return Preset(name, state="skipped: the name is too long")
    with open(entry.path, "rb") as file:
        data = file.read(eq_text.MAX_BYTES + 1)
    try:
        curve = eq_text.parse(data)
    except eq_text.ParseError as error:
        return Preset(name, state=f"skipped: {error}")
    return Preset(name, curve, "" if eq_files.fittable(curve) else "needs no fitting")


def presets_on(drive):
    folder = drive.root / EQ_FOLDER
    if not folder.is_dir():
        return []
    texts = [entry for entry in sorted(cards.listing(folder, drive.volume))
             if not entry.directory and cards.has_suffix(entry.name, (b".txt",))]
    return [read_preset(entry) for entry in texts[:MOST_PRESETS]]


def fits_in(folder):
    if not folder.is_dir():
        return {}
    slots = {eq_files.slot_of(path.name): path for path in folder.iterdir()}
    slots.pop(None, None)
    return {slot: eq_files.read_header(path.read_bytes()) for slot, path in sorted(slots.items())}


def write_file(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "wb") as file:
        file.write(data)
        file.flush()
        os.fsync(file.fileno())


def fit_presets(job, drive, dry_run, fit=eq_fit.fit_all):
    presets, folder = presets_on(drive), drive.rippl / FITS_FOLDER
    wanted = {preset.key: preset for preset in presets if not preset.state}
    keys = {}
    for slot, header in fits_in(folder).items():
        if header and header[0] in wanted and header[0] not in keys.values():
            keys[slot] = header[0]
            wanted[header[0]].state = "already fitted"
        elif not dry_run:
            (folder / eq_files.slot_name(slot)).unlink()
    missing = [key for key in wanted if key not in keys.values()]
    free = [slot for slot in range(eq_files.SLOTS) if slot not in keys]
    with job.step(STEP, len(missing)) as step:
        for slot, key in zip(free, missing):
            preset = wanted[key]
            job.advance(step, preset.name)
            if not dry_run:
                data = eq_files.fit_file(key, preset.curve.target(), fit(preset.curve))
                write_file(folder / eq_files.slot_name(slot), data)
            keys[slot] = key
            preset.state = "would be fitted" if dry_run else "fitted"
        for preset in presets:
            preset.state = preset.state or wanted[preset.key].state
        if not dry_run and (keys or folder.is_dir()):
            write_file(folder / MAP_FILE, eq_files.key_map(keys))
        fitted = sum(preset.state == "fitted" for preset in presets)
        step.detail = f"{count(len(presets), 'preset')}, {fitted} fitted now"
    return presets


@action("EQ presets", "Fit the EQ presets",
        "Works out each preset in the card's EQ folder for every sample rate, so the player "
        "doesn't have to. A preset takes a few seconds.", "Fit")
def eq(job, card: Card(), dry_run: Tick("Only show what would change") = False):
    presets = fit_presets(job, card, dry_run)
    lines = [] if presets else ["There are no presets in the card's EQ folder."]
    return Result(lines, ("Preset", ""), [(preset.name, preset.state) for preset in presets])
