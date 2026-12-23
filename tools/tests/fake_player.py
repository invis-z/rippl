import sys
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

import usb.core

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from tide import player, player_files

BLOCKS = 0x20000


class FakeEndpoint:
    def __init__(self, address, device):
        self.bEndpointAddress, self.device = address, device

    def write(self, data, timeout):
        at = self.device.at
        if at is None:
            raise usb.core.USBError("Pipe error", errno=32)
        self.device.volume[at:at + len(data)] = data
        self.device.writes.append((at // player.BLOCK, bytes(data)))

    def clear_halt(self):
        self.device.cleared.append(self.bEndpointAddress)

    def read(self, size, timeout):
        return bytes(self.device.volume[self.device.at:self.device.at + size])


class FakeInterface(list):
    bInterfaceClass, bInterfaceSubClass = player.CHANNEL_CLASS, player.CHANNEL_SUBCLASS
    bInterfaceNumber = 0


class FakeDevice:
    def __init__(self, serial="1A2B3C4D", mode=player.Mode.CONNECTED, blocks=BLOCKS):
        self.serial_number, self.mode = serial, mode
        self.volume = bytearray(blocks * player.BLOCK)
        self.commands, self.writes, self.trims, self.cleared = [], [], [], []
        self.at = self.answer = None
        self.interface = FakeInterface([FakeEndpoint(0x01, self), FakeEndpoint(0x81, self)])

    def get_active_configuration(self):
        return [SimpleNamespace(bInterfaceClass=8, bInterfaceSubClass=6), self.interface]

    def carry_out(self, command, a, b, text):
        if command == player.Command.HELLO:
            return 0, player.VERSION | self.mode << 16, len(self.volume) // player.BLOCK, "1.0.0"
        if command in (player.Command.READ, player.Command.WRITE, player.Command.TRIM):
            if self.mode != player.Mode.CONNECTED:
                return player.Status.BUSY, 0, 0, ""
            whole = command == player.Command.TRIM or b % 4 == 0
            if not whole or b == 0 or a + b > len(self.volume) // player.BLOCK:
                return player.Status.REFUSED, 0, 0, ""
            self.at = a * player.BLOCK
            if command == player.Command.TRIM:
                self.trims.append((a, b))
        if command == player.Command.CLOCK:
            self.clock = a, b
        if command == player.Command.MODE:
            self.asked = player.Mode(a)
        if command in (player.Command.MODE, player.Command.UPDATE, player.Command.RESCAN):
            if self.mode == player.Mode.STORAGE:
                return player.Status.BUSY, 0, 0, ""
        return player.Status.OK, 0, 0, ""

    def ctrl_transfer(self, kind, request, value, index, data, timeout):
        if kind & 0x80:
            return self.answer
        magic, number, command, a, b, text = player.MESSAGE.unpack(data)
        self.commands.append(player.Command(command))
        status, a, b, said = self.carry_out(command, a, b, text.rstrip(b"\0").decode())
        self.answer = player.MESSAGE.pack(magic, number, status, a, b, said.encode())
        return len(data)


def connect(test, *devices):
    for patch in (mock.patch.object(player, "devices", lambda: list(devices)),
                  mock.patch.object(player.usb.util, "dispose_resources")):
        patch.start()
        test.addCleanup(patch.stop)


def stored():
    with player.player("") as found:
        return player_files.read(found)[0]
