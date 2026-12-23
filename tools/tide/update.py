import os
import struct
import time

from tide import drives
from tide.actions import Result, action
from tide.kinds import FirmwareFile, PlayerKind, Problem

UF2_HEADER = struct.Struct("<IIIIIIII")
UF2_START, UF2_START_2, UF2_END = 0x0A324655, 0x9E5D5157, 0x0AB16F30
UF2_BLOCK, UF2_END_AT = 512, 508
FAMILY_FLAG, FAMILY = 0x2000, 0xA7BA167B
RECOVERY = "RIPPLBOOT"
FILE_NAME = "RIPPL.UF2"
WAIT_SECONDS = 60
LOOK_SECONDS = 1
PART = 1 << 16


def read_firmware(path):
    data = path.read_bytes()
    count = len(data) // UF2_BLOCK
    good = count > 0 and len(data) % UF2_BLOCK == 0 and all(
        UF2_HEADER.unpack_from(data, at)[:2] == (UF2_START, UF2_START_2)
        and UF2_HEADER.unpack_from(data, at)[2] & FAMILY_FLAG
        and UF2_HEADER.unpack_from(data, at)[5:] == (at // UF2_BLOCK, count, FAMILY)
        and struct.unpack_from("<I", data, at + UF2_END_AT)[0] == UF2_END
        for at in range(0, len(data), UF2_BLOCK))
    if not good:
        raise Problem(f"{path.name} isn't a whole {FILE_NAME} for the player.")
    return data


def recovery_drive():
    return next((drive for drive in drives.drives() if drive.label == RECOVERY), None)


def wait_for_recovery(job):
    with job.step("Restart into recovery", WAIT_SECONDS) as step:
        for _ in range(WAIT_SECONDS):
            found = recovery_drive()
            if found:
                return found
            time.sleep(LOOK_SECONDS)
            job.advance(step)
    raise Problem(f"No drive called {RECOVERY} appeared. If this computer doesn't open drives by "
                  f"itself, open it and copy {FILE_NAME} to it.")


def copy(data, drive, job):
    with job.step("Copy the firmware", -(-len(data) // PART)) as step:
        sent = 0
        try:
            with open(drive.root / FILE_NAME, "wb", buffering=0) as file:
                while sent < len(data):
                    sent += file.write(data[sent:sent + PART])
                    job.advance(step)
                os.fsync(file.fileno())
        except OSError:
            if sent < len(data):
                raise


@action("Update", "Update the player's firmware",
        f"Choose {FILE_NAME}. The player restarts into recovery, takes the file and starts again.",
        "Update")
def update(job, player: PlayerKind(), firmware: FirmwareFile() = None):
    if firmware is None:
        raise Problem(f"Choose {FILE_NAME} first.")
    data = read_firmware(firmware)
    drive = recovery_drive()
    if drive is None:
        with player.open() as found:
            found.restart_to_update()
        drive = wait_for_recovery(job)
    copy(data, drive, job)
    return Result(["Done. The player installs it and starts again. Leave it connected until then."])
