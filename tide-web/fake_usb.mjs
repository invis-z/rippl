import { createRequire } from "node:module";

const require = createRequire(import.meta.url);
const { filters } = require("./player_link.js");

const MESSAGE = 48;
const BLOCK = 512;

export class FakeDevice {
  constructor(channel, { mode = 0, filled = 0 } = {}) {
    this.channel = channel;
    this.vendorId = filters[0].vendorId;
    this.productId = filters[0].productId;
    this.configuration = null;
    this.failAfter = Infinity;
    this.writes = [];
    this.cleared = [];
    channel._channel_start(mode, filled);
  }

  get blocks() {
    return 0x8000;
  }

  async open() {}

  async close() {
    this.closed = true;
  }

  async clearHalt(direction, endpoint) {
    this.cleared.push([direction, endpoint]);
  }

  async selectConfiguration() {
    const alternate = (interfaceClass, interfaceSubclass, endpoints) => ({
      interfaceClass,
      interfaceSubclass,
      endpoints,
    });
    this.configuration = {
      interfaces: [
        { interfaceNumber: 0, alternate: alternate(8, 6, []) },
        {
          interfaceNumber: 1,
          alternate: alternate(0xff, 0x52, [
            { direction: "out", endpointNumber: 2 },
            { direction: "in", endpointNumber: 3 },
          ]),
        },
      ],
    };
  }

  async claimInterface(number) {
    if (number !== 1) {
      throw new Error("not the channel's interface");
    }
  }

  check({ requestType, recipient, request, index }) {
    if (requestType !== "vendor" || recipient !== "interface" || request !== 0x21 || index !== 1) {
      throw new Error("a wrong request");
    }
  }

  async controlTransferOut(setup, bytes) {
    this.check(setup);
    this.channel.HEAPU8.set(bytes, this.channel._channel_message());
    this.channel._channel_handle();
    this.command = new DataView(bytes.buffer).getUint32(8, true);
    return { status: "ok" };
  }

  async controlTransferIn(setup, length) {
    this.check(setup);
    const at = this.channel._channel_reply();
    return { status: "ok", data: new DataView(this.channel.HEAPU8.slice(at, at + Math.min(length, MESSAGE)).buffer) };
  }

  async transferOut(endpoint, bytes) {
    if (endpoint !== 2 || this.writes.length >= this.failAfter) {
      throw new Error("unplugged");
    }
    this.writes.push([this.command, bytes.length / BLOCK]);
    this.channel.HEAPU8.set(bytes, this.channel._channel_moved());
    this.channel._channel_out(bytes.length);
    return { status: "ok" };
  }

  async transferIn(endpoint, length) {
    if (endpoint !== 3) {
      throw new Error("a wrong endpoint");
    }
    const count = this.channel._channel_in(length);
    const at = this.channel._channel_moved();
    return { status: "ok", data: new DataView(this.channel.HEAPU8.slice(at, at + count).buffer) };
  }

  volume() {
    const at = this.channel._channel_volume();
    return this.channel.HEAPU8.slice(at, at + this.blocks * BLOCK);
  }

  files() {
    const text = this.channel.UTF8ToString(this.channel._channel_files());
    return Object.fromEntries(text.split("\n").filter(Boolean).map((line) => {
      const space = line.lastIndexOf(" ");
      return [line.slice(0, space), Number(line.slice(space + 1))];
    }));
  }
}

export class FakeUsb {
  constructor(device) {
    this.device = device;
    this.listeners = [];
  }

  addEventListener(name, listener) {
    this.listeners.push(listener);
  }

  async requestDevice() {
    if (!this.device) {
      throw new Error("none chosen");
    }
    return this.device;
  }

  async getDevices() {
    return this.device ? [this.device] : [];
  }

  unplug() {
    this.listeners.forEach((listener) => listener({ device: this.device }));
  }
}
