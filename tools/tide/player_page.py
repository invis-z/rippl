from tide.actions import Result, action
from tide.kinds import Pick, PlayerKind, Problem, Tick
from tide.player import Mode

MODES = {"connected": Mode.CONNECTED, "storage": Mode.STORAGE, "dac": Mode.DAC}
MODE_NAMES = {Mode.CONNECTED: "Connected", Mode.STORAGE: "Storage", Mode.DAC: "DAC"}


@action("Player", "The connected player",
        "Set its clock, let it rescan the card, or switch what it is to this computer.", "Apply")
def player(job, player: PlayerKind(), clock: Tick("Set the clock to this computer's") = False,
           rescan: Tick("Rescan the card") = False,
           mode: Pick("Use it as", ("connected", "storage", "dac")) = None):
    if rescan and mode is not None:
        raise Problem("Rescan the card or switch the mode, one at a time.")
    lines = []
    with player.open() as found:
        shown = [("Rippl", found.version), ("Serial number", found.serial),
                 ("Mode", MODE_NAMES[found.mode])]
        if clock:
            found.set_clock()
            lines.append("The clock is set.")
        if mode is not None and MODES[mode] != found.mode:
            found.switch(MODES[mode])
            lines.append(f"The player switches to {MODE_NAMES[MODES[mode]]}.")
        if rescan:
            found.rescan()
            lines.append("The player rescans the card and disconnects while it does.")
    return Result(lines, ("", ""), shown)
