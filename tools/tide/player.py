import struct
import time
from dataclasses import dataclass
from enum import IntEnum

import libusb_package
import usb.core
import usb.util

from tide.kinds import Problem

VENDOR = 0x1209
PRODUCTS = range(0x0004, 0x0008)
CHANNEL_CLASS, CHANNEL_SUBCLASS = 0xFF, 0x52
REQUEST = 0x21
MAGIC = 0x43505052
MESSAGE = struct.Struct("<IHHII32s")
VERSION = 1
BLOCK = 512
CHUNK = 4 * BLOCK
MOST_AT_ONCE = 32 * CHUNK
TRIM_BLOCKS = 0x10000
TIMEOUT_MS = 5000
NOT_ALLOWED = 13
NO_PLAYER = "No player found. Connect it, turn it on, and close other programs that use it."


class Command(IntEnum):
    HELLO = 1
    CLOCK = 2
    RESCAN = 3
    MODE = 4
    UPDATE = 6
    READ = 7
    WRITE = 8
    TRIM = 9
    RELOAD = 10


class Status(IntEnum):
    OK = 0
    UNKNOWN = 1
    REFUSED = 2
    BUSY = 3
    FAILED = 4


class Mode(IntEnum):
    CONNECTED = 0
    STORAGE = 1
    DAC = 2


SAYS = {Status.UNKNOWN: "The player's Rippl is too old for this. Update it first.",
        Status.REFUSED: "The player refused. Storage needs a card in it.",
        Status.FAILED: "The player couldn't read or write its internal storage."}
BUSY = {Mode.STORAGE: "The card is open on this computer. Eject it first.",
        Mode.DAC: "The player is a sound card now. Hold Back on it for a second first."}


def said(error):
    if error.errno == NOT_ALLOWED:
        return Problem("This computer doesn't let you use the player. On Linux, add the rule from "
                       "Tide's guide and connect the player again.")
    return Problem(f"The connection to the player broke: {error.strerror or error}")


def channel_of(device):
    for interface in device.get_active_configuration():
        if (interface.bInterfaceClass, interface.bInterfaceSubClass) == (CHANNEL_CLASS,
                                                                        CHANNEL_SUBCLASS):
            return interface
    raise Problem(NO_PLAYER)


def devices():
    return usb.core.find(find_all=True, backend=libusb_package.get_libusb1_backend(),
                         idVendor=VENDOR, custom_match=lambda each: each.idProduct in PRODUCTS)


class Player:
    def __init__(self, device):
        self.device, self.last = device, 0
        try:
            self.interface = channel_of(device).bInterfaceNumber
            hello = self.tell(Command.HELLO)
            self.serial = device.serial_number
        except usb.core.USBError as error:
            raise said(error) from error
        self.protocol, self.mode = hello.a & 0xFFFF, Mode(hello.a >> 16)
        self.blocks, self.version = hello.b, hello.text
        if self.protocol != VERSION:
            raise Problem(SAYS[Status.UNKNOWN])
        if self.mode == Mode.CONNECTED:
            for direction in (usb.util.ENDPOINT_IN, usb.util.ENDPOINT_OUT):
                self.move(self.endpoint(direction).clear_halt)

    def __enter__(self):
        return self

    def __exit__(self, *_):
        usb.util.dispose_resources(self.device)

    def tell(self, command, a=0, b=0, text=""):
        self.last = self.last + 1 & 0xFFFF
        message = MESSAGE.pack(MAGIC, self.last, command, a, b & 0xFFFFFFFF, text.encode("utf-8"))
        self.request(usb.util.CTRL_OUT, message)
        reply = self.reply()
        if reply.status == Status.BUSY:
            raise Problem(BUSY.get(self.mode, SAYS[Status.REFUSED]))
        if reply.status != Status.OK:
            raise Problem(SAYS[reply.status])
        return reply

    def reply(self):
        magic, number, status, a, b, text = MESSAGE.unpack(
            bytes(self.request(usb.util.CTRL_IN, MESSAGE.size)))
        if (magic, number) != (MAGIC, self.last):
            raise Problem("The player answered something else. Connect it again.")
        return Reply(Status(status), a, b, text.rstrip(b"\0").decode("utf-8", "replace"))

    def request(self, direction, data):
        kind = usb.util.build_request_type(direction, usb.util.CTRL_TYPE_VENDOR,
                                           usb.util.CTRL_RECIPIENT_INTERFACE)
        try:
            return self.device.ctrl_transfer(kind, REQUEST, 0, self.interface, data, TIMEOUT_MS)
        except usb.core.USBError as error:
            raise said(error) from error

    def endpoint(self, direction):
        return next(each for each in channel_of(self.device)
                    if usb.util.endpoint_direction(each.bEndpointAddress) == direction)

    def read(self, block, size):
        data = bytearray()
        while len(data) < size:
            part = min(size - len(data), MOST_AT_ONCE)
            self.tell(Command.READ, block + len(data) // BLOCK, part // BLOCK)
            got = self.move(lambda: self.endpoint(usb.util.ENDPOINT_IN).read(part, TIMEOUT_MS))
            if len(got) != part:
                raise Problem(SAYS[Status.FAILED])
            data += got
        return bytes(data)

    def write(self, block, data, moved=lambda size: None):
        for at in range(0, len(data), MOST_AT_ONCE):
            part = data[at:at + MOST_AT_ONCE]
            self.tell(Command.WRITE, block + at // BLOCK, len(part) // BLOCK)
            self.move(lambda: self.endpoint(usb.util.ENDPOINT_OUT).write(part, TIMEOUT_MS))
            if self.reply().status != Status.OK:
                raise Problem(SAYS[Status.FAILED])
            moved(len(part))

    def move(self, transfer):
        try:
            return transfer()
        except usb.core.USBError as error:
            raise said(error) from error

    def trim(self, block, count):
        self.tell(Command.TRIM, block, count)

    def reload(self):
        self.tell(Command.RELOAD)

    def set_clock(self):
        now = time.time()
        offset = time.localtime(now).tm_gmtoff // 60
        self.tell(Command.CLOCK, round(now), offset)

    def rescan(self):
        self.tell(Command.RESCAN)

    def switch(self, mode):
        self.tell(Command.MODE, mode)

    def restart_to_update(self):
        self.tell(Command.UPDATE)


@dataclass(frozen=True)
class Reply:
    status: Status
    a: int
    b: int
    text: str


def players():
    return [Player(device) for device in devices()]


def player(serial):
    found = [each for each in players() if not serial or each.serial == serial]
    if not found:
        raise Problem(NO_PLAYER)
    if len(found) > 1:
        raise Problem("Several players are connected. Choose one with --player: "
                      + ", ".join(each.serial for each in found))
    return found[0]
