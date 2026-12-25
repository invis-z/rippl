(function (root) {
  "use strict";

  const VENDOR = 0x1209;
  const PRODUCTS = [0x0004, 0x0005, 0x0006, 0x0007];
  const CHANNEL_CLASS = 0xff;
  const CHANNEL_SUBCLASS = 0x52;
  const REQUEST = 0x21;
  const MAGIC = 0x43505052;
  const VERSION = 1;
  const MESSAGE_BYTES = 48;
  const TEXT_AT = 16;
  const BLOCK = 512;
  const CHUNK = 4 * BLOCK;
  const MOST_AT_ONCE = 32 * CHUNK;

  const COMMAND = { hello: 1, clock: 2, read: 7, write: 8, trim: 9, reload: 10 };
  const STATUS = { ok: 0, unknown: 1, refused: 2, busy: 3, failed: 4 };
  const MODE = { connected: 0, storage: 1, dac: 2 };

  const SAYS = {
    [STATUS.unknown]: "The player's Rippl is too old for this. Update it first.",
    [STATUS.refused]: "The player refused.",
    [STATUS.failed]: "The player couldn't read or write its internal storage.",
  };
  const BUSY = {
    [MODE.storage]: "The card is open on this computer. Eject it first.",
    [MODE.dac]: "The player is a sound card now. Hold Back on it for a second first.",
  };
  const BROKE = "The connection to the player broke. Connect it again.";
  const NOT_ALLOWED =
    "This computer doesn't let the browser use the player. Close other programs that use it. On Linux, " +
    "add the rule from Tide's guide and connect the player again.";

  class Problem extends Error {
    constructor(message, status) {
      super(message);
      this.status = status;
    }
  }

  const encoder = new TextEncoder();
  const decoder = new TextDecoder();

  function packed(id, code, a, b, text) {
    const bytes = new Uint8Array(MESSAGE_BYTES);
    const view = new DataView(bytes.buffer);
    view.setUint32(0, MAGIC, true);
    view.setUint16(4, id, true);
    view.setUint16(6, code, true);
    view.setUint32(8, a, true);
    view.setUint32(12, b, true);
    bytes.set(text, TEXT_AT);
    return bytes;
  }

  function unpacked(view) {
    const text = new Uint8Array(view.buffer, view.byteOffset + TEXT_AT, MESSAGE_BYTES - TEXT_AT);
    const end = text.indexOf(0);
    return {
      magic: view.getUint32(0, true),
      id: view.getUint16(4, true),
      code: view.getUint16(6, true),
      a: view.getUint32(8, true),
      b: view.getUint32(12, true),
      bytes: text,
      text: decoder.decode(end < 0 ? text : text.subarray(0, end)),
    };
  }

  function channelOf(device) {
    return device.configuration?.interfaces.find(
      ({ alternate }) =>
        alternate.interfaceClass === CHANNEL_CLASS && alternate.interfaceSubclass === CHANNEL_SUBCLASS,
    );
  }

  async function moved(transfer) {
    let result;
    try {
      result = await transfer;
    } catch {
      throw new Problem(BROKE);
    }
    if (result.status !== "ok") {
      throw new Problem(BROKE);
    }
    return result;
  }

  class Player {
    static async open(device) {
      const player = new Player(device);
      try {
        await device.open();
        if (device.configuration === null) {
          await device.selectConfiguration(1);
        }
        player.channel = channelOf(device);
        await device.claimInterface(player.channel.interfaceNumber);
      } catch {
        await player.close();
        throw new Problem(NOT_ALLOWED);
      }
      try {
        await player.greet();
      } catch (error) {
        await player.close();
        throw error;
      }
      return player;
    }

    constructor(device) {
      this.device = device;
      this.last = 0;
    }

    async greet() {
      const hello = await this.tell(COMMAND.hello);
      if ((hello.a & 0xffff) !== VERSION) {
        throw new Problem(SAYS[STATUS.unknown]);
      }
      this.mode = hello.a >>> 16;
      this.blocks = hello.b;
      this.version = hello.text;
      if (this.mode === MODE.connected) {
        try {
          await this.device.clearHalt("in", this.endpoint("in"));
          await this.device.clearHalt("out", this.endpoint("out"));
        } catch {
          throw new Problem(BROKE);
        }
      }
    }

    async close() {
      await this.device.close().catch(() => {});
    }

    get setup() {
      return {
        requestType: "vendor",
        recipient: "interface",
        request: REQUEST,
        value: 0,
        index: this.channel.interfaceNumber,
      };
    }

    endpoint(direction) {
      return this.channel.alternate.endpoints.find((each) => each.direction === direction).endpointNumber;
    }

    async tell(code, a = 0, b = 0, text = []) {
      this.last = (this.last + 1) & 0xffff;
      await moved(this.device.controlTransferOut(this.setup, packed(this.last, code, a, b, text)));
      const reply = await this.reply();
      if (reply.code === STATUS.busy) {
        throw new Problem(BUSY[this.mode] ?? SAYS[STATUS.refused]);
      }
      if (reply.code !== STATUS.ok) {
        throw new Problem(SAYS[reply.code] ?? BROKE, reply.code);
      }
      return reply;
    }

    async reply() {
      const { data } = await moved(this.device.controlTransferIn(this.setup, MESSAGE_BYTES));
      const reply = data.byteLength === MESSAGE_BYTES ? unpacked(data) : {};
      if (reply.magic !== MAGIC || reply.id !== this.last) {
        throw new Problem("The player answered something else. Connect it again.");
      }
      return reply;
    }

    async read(block, size) {
      const found = new Uint8Array(size);
      for (let at = 0; at < size; at += MOST_AT_ONCE) {
        const part = Math.min(size - at, MOST_AT_ONCE);
        await this.tell(COMMAND.read, block + at / BLOCK, part / BLOCK);
        const { data } = await moved(this.device.transferIn(this.endpoint("in"), part));
        if (data.byteLength !== part) {
          throw new Problem(SAYS[STATUS.failed]);
        }
        found.set(new Uint8Array(data.buffer, data.byteOffset, part), at);
      }
      return found;
    }

    async write(block, bytes, wrote = () => {}) {
      for (let at = 0; at < bytes.length; at += MOST_AT_ONCE) {
        const part = bytes.slice(at, at + MOST_AT_ONCE);
        await this.tell(COMMAND.write, block + at / BLOCK, part.length / BLOCK);
        await moved(this.device.transferOut(this.endpoint("out"), part));
        if ((await this.reply()).code !== STATUS.ok) {
          throw new Problem(SAYS[STATUS.failed]);
        }
        wrote(part.length);
      }
    }

    trim(block, count) {
      return this.tell(COMMAND.trim, block, count);
    }

    reload() {
      return this.tell(COMMAND.reload);
    }

    setClock(now = new Date()) {
      return this.tell(COMMAND.clock, Math.round(now.getTime() / 1000), -now.getTimezoneOffset());
    }
  }

  const filters = PRODUCTS.map((productId) => ({ vendorId: VENDOR, productId }));

  function isPlayer(device) {
    return device.vendorId === VENDOR && PRODUCTS.includes(device.productId);
  }

  const link = { Player, Problem, STATUS, MODE, BUSY, BLOCK, CHUNK, filters, isPlayer, encoder };
  root.RipplPlayerLink = link;
  if (typeof module !== "undefined" && module.exports) {
    module.exports = link;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
