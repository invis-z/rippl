(function (root) {
  "use strict";

  const CRC = Uint32Array.from({ length: 256 }, (_, byte) => {
    let crc = byte;
    for (let bit = 0; bit < 8; bit++) {
      crc = (crc >>> 1) ^ (crc & 1 ? 0xedb88320 : 0);
    }
    return crc;
  });

  function crc32(bytes) {
    let crc = 0xffffffff;
    for (const byte of bytes) {
      crc = (crc >>> 8) ^ CRC[(crc ^ byte) & 0xff];
    }
    return ~crc >>> 0;
  }

  function fnv32(bytes, start = 2166136261) {
    return bytes.reduce((value, byte) => Math.imul(value ^ byte, 16777619) >>> 0, start);
  }

  function join(parts) {
    const all = new Uint8Array(parts.reduce((sum, { length }) => sum + length, 0));
    let at = 0;
    for (const part of parts) {
      all.set(part, at);
      at += part.length;
    }
    return all;
  }

  const SIZES = { B: 1, H: 2, h: 2, I: 4 };

  function pack(format, ...values) {
    const kinds = [...format];
    const bytes = new Uint8Array(kinds.reduce((sum, kind) => sum + SIZES[kind], 0));
    const view = new DataView(bytes.buffer);
    let at = 0;
    kinds.forEach((kind, index) => {
      if (kind === "B") {
        view.setUint8(at, values[index]);
      } else if (kind === "I") {
        view.setUint32(at, values[index], true);
      } else {
        view.setUint16(at, values[index], true);
      }
      at += SIZES[kind];
    });
    return bytes;
  }

  function viewOf(bytes) {
    return new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  }

  const tools = { crc32, fnv32, join, pack, viewOf };
  root.RipplBytes = tools;
  if (typeof module !== "undefined" && module.exports) {
    module.exports = tools;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
