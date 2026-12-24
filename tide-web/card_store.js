(function (root) {
  "use strict";

  const node = typeof module !== "undefined" && module.exports;
  const { crc32, viewOf } = node ? require("./bytes.js") : root.RipplBytes;
  const { RIPPL } = node ? require("./card.js") : root.RipplCard;
  const { Problem } = node ? require("./player_link.js") : root.RipplPlayerLink;

  const MANIFEST = `${RIPPL}/manifest.bin`;
  const SLOT_BYTES = 4096;
  const BODY_BYTES = 1696;
  const SEQUENCE_AT = 8;
  const RESERVED_AT = 12;
  const STREAMS_AT = 16;
  const REGIONS_AT = 96;
  const VALUES_AT = 128;
  const CHAINS_AT = 160;
  const ENTRY_BYTES = 10;
  const STREAMS = 8;
  const NONE = 0xffff;
  const POOLS = [
    { folder: "library", prefix: "L", size: 1 << 20, capacity: 512, base: 0 },
    { folder: "covers", prefix: "C", size: 4 << 20, capacity: 256, base: 512 },
  ];
  const DAMAGED = "The library on this card is damaged. Rescan it on the player first.";

  function bodyIn(bytes, slot) {
    const body = bytes.slice(slot * SLOT_BYTES, slot * SLOT_BYTES + BODY_BYTES);
    const at = slot * SLOT_BYTES + BODY_BYTES;
    const good =
      bytes.length >= at + 4 && viewOf(bytes).getUint32(at, true) === crc32(body) &&
      String.fromCharCode(...body.subarray(0, 5)) === "RPMN\x01";
    return good ? body : null;
  }

  class CardStore {
    static async open(card) {
      const bytes = (await card.read(MANIFEST)) ?? new Uint8Array();
      const bodies = [0, 1].map((slot) => bodyIn(bytes, slot));
      const [first, second] = bodies.map((body) => (body ? viewOf(body).getUint32(SEQUENCE_AT, true) : null));
      if (first === null && second === null) {
        throw new Problem("There's no library on this card yet. Let the player scan it first.");
      }
      const slot = first === null || (second !== null && ((second - first) | 0) > 0) ? 1 : 0;
      return new CardStore(card, slot, bodies[slot]);
    }

    constructor(card, slot, body) {
      this.card = card;
      this.slot = slot;
      this.body = body;
      this.view = viewOf(body);
      this.used = POOLS.map(() => new Set());
      for (let index = 0; index < STREAMS; index++) {
        const { pool } = this.stream(index);
        this.segments(index).forEach((number) => this.used[pool].add(number));
      }
    }

    stream(index) {
      const at = STREAMS_AT + ENTRY_BYTES * index;
      return {
        pool: this.view.getUint8(at),
        head: this.view.getUint16(at + 2, true),
        count: this.view.getUint16(at + 4, true),
        length: this.view.getUint32(at + 6, true),
      };
    }

    setStream(index, { pool, head, count, length }) {
      const at = STREAMS_AT + ENTRY_BYTES * index;
      this.view.setUint8(at, pool);
      this.view.setUint16(at + 2, head, true);
      this.view.setUint16(at + 4, count, true);
      this.view.setUint32(at + 6, length, true);
    }

    chainAt(pool, number) {
      return CHAINS_AT + 2 * (POOLS[pool].base + number);
    }

    segments(index) {
      const { pool, head, count } = this.stream(index);
      const numbers = [];
      for (let number = head; numbers.length < count; number = this.view.getUint16(this.chainAt(pool, number), true)) {
        if (!(number < POOLS[pool]?.capacity)) {
          throw new Problem(DAMAGED);
        }
        numbers.push(number);
      }
      return numbers;
    }

    value(index) {
      return this.view.getUint32(VALUES_AT + 4 * index, true);
    }

    setValue(index, value) {
      this.view.setUint32(VALUES_AT + 4 * index, value, true);
    }

    pathOf(pool, number) {
      const { folder, prefix } = POOLS[pool];
      return `${RIPPL}/${folder}/${prefix}${String(number).padStart(4, "0")}.BIN`;
    }

    async read(index, offset, length) {
      const { pool, length: whole } = this.stream(index);
      const numbers = this.segments(index);
      if (offset + length > whole) {
        throw new Problem(DAMAGED);
      }
      const bytes = new Uint8Array(length);
      const { size } = POOLS[pool];
      for (let done = 0; done < length; ) {
        const within = (offset + done) % size;
        const file = await this.card.file(this.pathOf(pool, numbers[Math.floor((offset + done) / size)]));
        const part = file && file.slice(within, within + Math.min(size - within, length - done));
        if (!part?.size) {
          throw new Problem(DAMAGED);
        }
        bytes.set(new Uint8Array(await part.arrayBuffer()), done);
        done += part.size;
      }
      return bytes;
    }

    readRegion(index) {
      const at = REGIONS_AT + ENTRY_BYTES * index;
      return this.read(this.view.getUint8(at), this.view.getUint32(at + 2, true), this.view.getUint32(at + 6, true));
    }

    grow(index) {
      const { pool, head, count, length } = this.stream(index);
      const { capacity } = POOLS[pool];
      const number = Array.from({ length: capacity }, (_, each) => each).find((each) => !this.used[pool].has(each));
      if (number === undefined) {
        throw new Problem("The card's library holds no more covers.");
      }
      const last = this.segments(index).at(-1);
      this.used[pool].add(number);
      this.view.setUint16(this.chainAt(pool, number), NONE, true);
      if (last !== undefined) {
        this.view.setUint16(this.chainAt(pool, last), number, true);
      }
      this.setStream(index, { pool, head: count === 0 ? number : head, count: count + 1, length });
      const reservedAt = RESERVED_AT + 2 * pool;
      this.view.setUint16(reservedAt, Math.max(this.view.getUint16(reservedAt, true), number + 1), true);
      return number;
    }

    async writeSegment(index, position, within, bytes) {
      const { pool } = this.stream(index);
      await this.card.write(this.pathOf(pool, this.segments(index)[position]), bytes, { at: within, size: POOLS[pool].size });
    }

    async replaceRegion(index, stream, bytes) {
      const { size } = POOLS[0];
      this.setStream(stream, { pool: 0, head: NONE, count: 0, length: bytes.length });
      for (let at = 0; at < bytes.length; at += size) {
        this.grow(stream);
        await this.writeSegment(stream, at / size, 0, bytes.subarray(at, at + size));
      }
      const at = REGIONS_AT + ENTRY_BYTES * index;
      this.view.setUint8(at, stream);
      this.view.setUint32(at + 2, 0, true);
      this.view.setUint32(at + 6, bytes.length, true);
    }

    async commit() {
      this.view.setUint32(SEQUENCE_AT, this.view.getUint32(SEQUENCE_AT, true) + 1, true);
      this.slot ^= 1;
      const bytes = new Uint8Array(BODY_BYTES + 4);
      bytes.set(this.body);
      viewOf(bytes).setUint32(BODY_BYTES, crc32(this.body), true);
      await this.card.write(MANIFEST, bytes, { at: this.slot * SLOT_BYTES, size: 2 * SLOT_BYTES });
    }
  }

  const tools = { CardStore, SECTOR: 512, COVER_SEGMENT: POOLS[1].size, DAMAGED };
  root.RipplCardStore = tools;
  if (node) {
    module.exports = tools;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
