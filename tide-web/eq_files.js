(function (root) {
  "use strict";

  const node = typeof module !== "undefined" && module.exports;
  const { crc32, fnv32, join, pack, viewOf } = node ? require("./bytes.js") : root.RipplBytes;
  const { MOST_BANDS } = node ? require("./eq_text.js") : root.RipplEqText;
  const { audible } = node ? require("./eq_band.js") : root.RipplEqBand;
  const { RATES } = node ? require("./eq_fit.js") : root.RipplEqFit;

  const VERSION = 1;
  const FIT_METHOD = 2;
  const HEADER_BYTES = 16;
  const STAGE_BYTES = 17;
  const ENTRY_BYTES = 8 + STAGE_BYTES * MOST_BANDS;
  const SLOT_BYTES = 4096;
  const SLOTS = 100;
  const MAP_BYTES = 512;
  const FINE_FLAG = 0x80;
  const encoder = new TextEncoder();

  function curveKey({ targetRate, bands }) {
    return bands.reduce(
      (key, { frequencyHz, gainTenths, qHundredths, filter }, index) =>
        fnv32(pack("HHHBB", frequencyHz, gainTenths, qHundredths, filter, index), key),
      fnv32(pack("II", FIT_METHOD, targetRate)),
    );
  }

  function fittable({ targetRate, bands }) {
    return bands.some((band) => audible(band, targetRate));
  }

  function padded(parts, size) {
    const bytes = new Uint8Array(size);
    bytes.set(join(parts));
    return bytes;
  }

  function entryOf({ rate, worstHundredths, stages }) {
    const packed = stages.map(({ g, a1, m1, m2, band, fine }) =>
      pack("IIIIB", g, a1, m1, m2, band | (fine ? FINE_FLAG : 0)),
    );
    return padded([pack("IHBB", rate, worstHundredths, stages.length, 0), ...packed], ENTRY_BYTES);
  }

  function fitFile(key, targetRate, fits) {
    const header = [encoder.encode("RPEF"), pack("BBHII", VERSION, 0, fits.length, key, targetRate)];
    const body = join([...header, ...fits.map(entryOf)]);
    return padded([body, pack("I", crc32(body))], SLOT_BYTES);
  }

  function keyIn(bytes) {
    if (bytes.length < HEADER_BYTES + 4 || String.fromCharCode(...bytes.subarray(0, 4)) !== "RPEF") {
      return null;
    }
    const view = viewOf(bytes);
    const entries = view.getUint16(6, true);
    const size = HEADER_BYTES + entries * ENTRY_BYTES;
    const good =
      bytes[4] === VERSION && bytes[5] === 0 && entries <= RATES.length && bytes.length >= size + 4 &&
      view.getUint32(size, true) === crc32(bytes.subarray(0, size));
    return good ? view.getUint32(8, true) : null;
  }

  function slotName(slot) {
    return `E${String(slot).padStart(2, "0")}.BIN`;
  }

  function slotOf(name) {
    const match = /^e(\d\d)\.bin$/i.exec(name);
    return match ? Number(match[1]) : null;
  }

  function keyMap(keys) {
    const slots = Array.from({ length: SLOTS }, (_, slot) => keys.get(slot) ?? 0);
    const body = join([encoder.encode("RPEM"), pack("BBH", VERSION, 0, SLOTS), pack("I".repeat(SLOTS), ...slots)]);
    return padded([body, pack("I", crc32(body))], MAP_BYTES);
  }

  const files = { SLOTS, curveKey, fittable, fitFile, keyIn, slotName, slotOf, keyMap };
  root.RipplEqFiles = files;
  if (node) {
    module.exports = files;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
