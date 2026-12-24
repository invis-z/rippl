(function (root) {
  "use strict";

  const node = typeof module !== "undefined" && module.exports;
  const { crc32, join, pack, viewOf } = node ? require("./bytes.js") : root.RipplBytes;
  const { CardStore, SECTOR, COVER_SEGMENT, DAMAGED } = node ? require("./card_store.js") : root.RipplCardStore;
  const { COVER_BYTES, findArt, coverOf } = node ? require("./cover_art.js") : root.RipplCoverArt;
  const { Problem } = node ? require("./player_link.js") : root.RipplPlayerLink;

  const REGION = { index: 0, albums: 1 };
  const STREAM = { albums: 1, covers: [5, 6] };
  const VALUE = { songs: 0, covers: 1, slots: 2, flags: 7 };
  const COVERS_INCOMPLETE = 2;
  const SECTION = { tracks: 0, albums: 1, strings: 8, keys: 10 };
  const ROWS = 63;
  const NO_COVER = 0x7fffffff;
  const FAVOURITE = 0x80000000;
  const SLOT_BYTES = COVER_BYTES + 384;
  const PER_SEGMENT = Math.floor((COVER_SEGMENT - SECTOR) / SLOT_BYTES);
  const SONGS_COMPARED = 20;
  const MOST_RECORDS = 1 << 16;
  const RECORD_HEAD = 22;
  const encoder = new TextEncoder();
  const decoder = new TextDecoder();

  function sealed(bytes) {
    const sector = new Uint8Array(SECTOR);
    sector.set(bytes);
    viewOf(sector).setUint32(SECTOR - 4, crc32(sector.subarray(0, SECTOR - 4)), true);
    return sector;
  }

  function textAt(bytes, at) {
    return decoder.decode(bytes.subarray(at, bytes.indexOf(0, at)));
  }

  function albumsIn(index) {
    const view = viewOf(index);
    if (index.length < SECTOR || String.fromCharCode(...index.subarray(0, 5)) !== "RPLB\x01") {
      throw new Problem(DAMAGED);
    }
    const section = (number) => ({ at: view.getUint32(8 + 24 * number, true), count: view.getUint32(12 + 24 * number, true) });
    const [tracks, albums, strings, keys] = ["tracks", "albums", "strings", "keys"].map((name) => section(SECTION[name]));
    const text = (offset) => textAt(index, strings.at + offset);
    return Array.from({ length: keys.count }, (_, rank) => {
      const entry = keys.at + 12 * rank;
      const album = albums.at + 24 * view.getUint32(entry + 8, true);
      const [first, count] = [view.getUint32(album + 12, true), view.getUint32(album + 16, true)];
      return {
        key: view.getBigUint64(entry, true),
        title: text(view.getUint32(album, true)),
        paths: Array.from({ length: count }, (__, track) =>
          text(view.getUint32(tracks.at + 28 * (first + track) + 4, true)),
        ),
      };
    });
  }

  function rowsIn(table) {
    const view = viewOf(table);
    const rows = [];
    for (let at = 0; at + SECTOR <= table.length; at += SECTOR) {
      const good = view.getUint32(at + SECTOR - 4, true) === crc32(table.subarray(at, at + SECTOR - 4));
      for (let row = 0; row < ROWS; row++) {
        const slot = good ? view.getUint32(at + 8 * row, true) : NO_COVER;
        rows.push({
          slot: (slot & NO_COVER) >>> 0,
          favourite: slot >= FAVOURITE,
          stamp: good ? view.getUint32(at + 8 * row + 4, true) : 0,
        });
      }
    }
    return rows;
  }

  function tableOf(rows) {
    const sectors = Array.from({ length: Math.ceil(rows.length / ROWS) }, (_, sector) => {
      const some = rows.slice(sector * ROWS, (sector + 1) * ROWS);
      const filled = Array.from({ length: ROWS }, (__, row) => some[row] ?? { slot: NO_COVER, stamp: 0 });
      return sealed(join(filled.map(({ slot, favourite, stamp }) => pack("II", slot + (favourite ? FAVOURITE : 0), stamp))));
    });
    return join(sectors);
  }

  const DATES = {
    exfat: (ms) => Math.floor(ms / 2000),
    fat: (ms, offset = new Date().getTimezoneOffset()) => {
      const at = new Date(Math.floor(ms / 1000) * 1000 - 60000 * offset);
      const day = ((at.getUTCFullYear() - 1980) << 9) | ((at.getUTCMonth() + 1) << 5) | at.getUTCDate();
      const time = (at.getUTCHours() << 11) | (at.getUTCMinutes() << 5) | (at.getUTCSeconds() >> 1);
      return ((day << 16) | time) >>> 0;
    },
    fatThen: (ms) => DATES.fat(ms, new Date(ms).getTimezoneOffset()),
  };

  async function datesOn(card, store) {
    const songs = store.value(VALUE.songs);
    const { length } = store.stream(songs);
    const records = await store.read(songs, 0, Math.min(length, MOST_RECORDS));
    const view = viewOf(records);
    let compared = 0;
    for (let at = 0; at + RECORD_HEAD < records.length && compared < SONGS_COMPARED; at += view.getUint16(at, true)) {
      const file = records.indexOf(0, at + RECORD_HEAD) > 0 && (await card.file(textAt(records, at + RECORD_HEAD)));
      if (file) {
        const stamp = view.getUint32(at + 8, true);
        const kind = Object.keys(DATES).find((name) => DATES[name](file.lastModified) === stamp);
        if (kind) {
          return { dateOf: DATES[kind], sure: true };
        }
        compared++;
      }
      if (view.getUint16(at, true) === 0) {
        break;
      }
    }
    return { dateOf: DATES.exfat, sure: compared === 0 };
  }

  class NewCovers {
    constructor(store) {
      this.store = store;
      const known = store.value(VALUE.covers);
      this.stream = STREAM.covers.includes(known) ? known : STREAM.covers[0];
      this.slots = store.stream(this.stream).count > 0 ? store.value(VALUE.slots) : 0;
      if (this.slots === 0) {
        store.setStream(this.stream, { pool: 1, head: 0xffff, count: 0, length: 0 });
      }
      this.parts = [];
      this.first = this.slots;
    }

    async add(cover) {
      this.parts.push(cover, new Uint8Array(SLOT_BYTES - cover.length));
      this.slots++;
      if (this.slots % PER_SEGMENT === 0) {
        await this.flush();
      }
      return this.slots - 1;
    }

    async flush() {
      if (this.parts.length === 0) {
        return;
      }
      const { store, stream, first } = this;
      const segment = Math.floor(first / PER_SEGMENT);
      const within = SECTOR + (first % PER_SEGMENT) * SLOT_BYTES;
      const bytes = join(this.parts);
      if (segment === store.stream(stream).count) {
        const number = store.grow(stream);
        const header = sealed(join([encoder.encode("RPCV"), pack("BBH", 1, 0, number)]));
        await store.writeSegment(stream, segment, 0, join([header, bytes]));
      } else {
        await store.writeSegment(stream, segment, within, bytes);
      }
      const length = segment * COVER_SEGMENT + within + bytes.length;
      store.setStream(stream, { ...store.stream(stream), length });
      this.parts = [];
      this.first = this.slots;
    }
  }

  async function addCovers(card, job, decode = undefined) {
    const store = await CardStore.open(card);
    const albums = albumsIn(await store.readRegion(REGION.index));
    const rows = rowsIn(await store.readRegion(REGION.albums)).slice(0, albums.length);
    if (rows.length !== albums.length) {
      throw new Problem(DAMAGED);
    }
    const { dateOf, sure } = await datesOn(card, store);
    const covers = new NewCovers(store);
    const missing = rows.flatMap((row, rank) => (row.slot >= covers.slots ? [rank] : []));
    const states = [];
    let added = 0;
    let guessed = false;
    for (const [index, rank] of missing.entries()) {
      const { key, title, paths } = albums[rank];
      if (job.stopped) {
        break;
      }
      job.show(index / missing.length, title);
      if (rank > 0 && albums[rank - 1].key === key) {
        const { slot, stamp } = rows[rank - 1];
        Object.assign(rows[rank], { slot, stamp });
        added += rows[rank].slot === NO_COVER ? 0 : 1;
        continue;
      }
      const found = await findArt(card, paths, (ms) => {
        guessed ||= !sure;
        return dateOf(ms);
      });
      const cover = found && (await coverOf(found.data, decode));
      if (cover) {
        Object.assign(rows[rank], { slot: await covers.add(cover), stamp: found.stamp });
        added++;
      } else {
        Object.assign(rows[rank], { slot: NO_COVER, stamp: 0 });
        states.push({ name: title, state: found ? "the picture can't be read" : "no picture" });
      }
      await job.breathe();
    }
    const flags = store.value(VALUE.flags);
    if (added > 0 || (flags & COVERS_INCOMPLETE && !job.stopped)) {
      await covers.flush();
      await store.replaceRegion(REGION.albums, STREAM.albums, tableOf(rows));
      store.setValue(VALUE.covers, covers.stream);
      store.setValue(VALUE.slots, covers.slots);
      store.setValue(VALUE.flags, job.stopped ? flags : flags & ~COVERS_INCOMPLETE);
      await store.commit();
    }
    return { albums: albums.length, added, states, guessed };
  }

  const covers = { addCovers, albumsIn, rowsIn, tableOf, DATES };
  root.RipplCoversCard = covers;
  if (node) {
    module.exports = covers;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
