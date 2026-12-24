(function (root) {
  "use strict";

  const FILTER = { peak: 0, lowShelf: 1, highShelf: 2, other: 3 };
  const MOST_BANDS = 10;
  const MOST_BYTES = 4096;
  const MOST_LINE = 160;
  const WINDOW = 3 + MOST_LINE + 1;
  const MOST_TOKENS = 16;
  const MOST_FILTER_ID = 999;
  const MOST_FILTER_LINES = 32;
  const GAIN = { least: -120, most: 120 };
  const Q = { least: 10, most: 1000 };
  const PREAMP = { least: -240, most: 120 };
  const MOST_RATE = 96000;
  const TARGET_RATE = 48000;
  const TARGET = { least: 8000, most: 384000 };
  const UINT16_MAX = 0xffff;
  const MOST_SCALED = 1000000;
  const BOM = "\xef\xbb\xbf";
  const KINDS = {
    pk: FILTER.peak, peq: FILTER.peak, modal: FILTER.peak,
    lsc: FILTER.lowShelf, ls: FILTER.lowShelf,
    hsc: FILTER.highShelf, hs: FILTER.highShelf,
  };
  const FIELDS = {
    fc: { name: "frequency", unit: "hz", places: 0 },
    gain: { name: "gain", unit: "db", places: 1 },
    q: { name: "q", unit: null, places: 2 },
  };

  class ParseError extends Error {}

  const lower = (text) => text.replace(/[A-Z]/g, (letter) => letter.toLowerCase());
  const own = (table, key) => (Object.hasOwn(table, key) ? table[key] : undefined);
  const within = (value, { least, most }) => value >= least && value <= most;

  function scaled(token, places) {
    const match = /^([+-]?)(\d*)(?:\.(\d+))?$/.exec(token);
    if (!match || (match[2] === "" && match[3] === undefined)) {
      return null;
    }
    const [, sign, whole, fraction = ""] = match;
    let value = 0;
    for (const digit of whole) {
      value = value * 10 + Number(digit);
      if (value > MOST_SCALED) {
        return null;
      }
    }
    value = value * 10 ** places + Number(fraction.slice(0, places).padEnd(places, "0"));
    value += fraction.length > places && fraction[places] >= "5" ? 1 : 0;
    return sign === "-" ? -value : value;
  }

  function targetRateIn(line) {
    const match = /^[ \t]*#[ \t]*sample[ \t]+rate[ \t]*:[ \t]*(\d{1,7})[ \t]*(?:hz[ \t]*)?$/i.exec(line);
    const rate = match ? Number(match[1]) : 0;
    return within(rate, TARGET) ? rate : 0;
  }

  function checked(name, value) {
    const fine = {
      frequency: value > 0 && value <= UINT16_MAX && value * 20 < MOST_RATE * 9,
      gain: within(value, GAIN),
      q: within(value, Q),
    };
    if (!fine[name]) {
      throw new ParseError(name);
    }
    return value;
  }

  function fieldsOf(tokens, kind) {
    const values = {};
    for (let index = 4; index < tokens.length; ) {
      const field = own(FIELDS, lower(tokens[index]));
      if (!field) {
        if (index === 4 || lower(tokens[index]) === "bw") {
          return null;
        }
        throw new ParseError("syntax");
      }
      if (index + 1 >= tokens.length) {
        throw new ParseError("syntax");
      }
      if (field.name in values) {
        throw new ParseError("duplicate field");
      }
      const value = scaled(tokens[index + 1], field.places);
      if (value === null) {
        throw new ParseError("value");
      }
      values[field.name] = checked(field.name, value);
      const unit = field.unit !== null && lower(tokens[index + 2] ?? "") === field.unit;
      index += unit ? 3 : 2;
    }
    const bare = "frequency" in values && "gain" in values;
    if (kind !== FILTER.peak && bare && !("q" in values)) {
      return null;
    }
    if (!bare || !("q" in values)) {
      throw new ParseError("syntax");
    }
    return values;
  }

  class Reader {
    constructor() {
      this.curve = { preampTenths: 0, targetRate: TARGET_RATE, bands: [] };
      this.preamp = false;
      this.ids = [];
    }

    line(text) {
      const line = text.split("\0")[0];
      this.curve.targetRate = targetRateIn(line) || this.curve.targetRate;
      const bare = line.split("#")[0];
      const colons = bare.split(":").length - 1;
      if (colons > 1) {
        throw new ParseError("syntax");
      }
      const tokens = bare.split(/[: \t]/).filter((token) => token !== "");
      if (tokens.length > MOST_TOKENS) {
        throw new ParseError("syntax");
      }
      if (tokens.length === 0) {
        return;
      }
      if (colons === 0) {
        throw new ParseError("syntax");
      }
      const word = lower(tokens[0]);
      if (word === "preamp") {
        this.takePreamp(tokens);
      } else if (word === "filter") {
        this.takeFilter(tokens);
      } else {
        throw new ParseError("unsupported directive");
      }
    }

    takePreamp(tokens) {
      if (this.preamp) {
        throw new ParseError("duplicate preamp");
      }
      if (tokens.length < 2 || tokens.length > 3) {
        throw new ParseError("syntax");
      }
      const tenths = scaled(tokens[1], 1);
      if (tenths === null) {
        throw new ParseError("value");
      }
      if (tokens.length === 3 && lower(tokens[2]) !== "db") {
        throw new ParseError("syntax");
      }
      if (!within(tenths, PREAMP)) {
        throw new ParseError("preamp");
      }
      this.curve.preampTenths = tenths;
      this.preamp = true;
    }

    takeFilter(tokens) {
      if (this.ids.length === MOST_FILTER_LINES) {
        throw new ParseError("too many filters");
      }
      if (tokens.length < 4) {
        throw new ParseError("syntax");
      }
      const id = /^\d+$/.test(tokens[1]) ? Number(tokens[1]) : 0;
      if (id === 0 || id > MOST_FILTER_ID) {
        throw new ParseError("value");
      }
      if (this.ids.includes(id)) {
        throw new ParseError("duplicate filter");
      }
      const state = lower(tokens[2]);
      if (state !== "on" && state !== "off") {
        throw new ParseError("syntax");
      }
      this.ids.push(id);
      const filter = own(KINDS, lower(tokens[3])) ?? FILTER.other;
      const values = state === "off" || filter === FILTER.other ? null : fieldsOf(tokens, filter);
      if (values === null) {
        return;
      }
      if (this.curve.bands.length === MOST_BANDS) {
        throw new ParseError("too many filters");
      }
      this.curve.bands.push({
        frequencyHz: values.frequency,
        gainTenths: values.gain,
        qHundredths: values.q,
        filter,
      });
    }
  }

  function parse(bytes) {
    if (bytes.length > MOST_BYTES) {
      throw new ParseError("too large");
    }
    const data = Array.from(bytes, (byte) => String.fromCharCode(byte)).join("");
    if (data === "") {
      throw new ParseError("empty");
    }
    const reader = new Reader();
    for (let position = 0; position < data.length; ) {
      const start = position === 0 && data.startsWith(BOM) ? BOM.length : 0;
      const window = data.slice(position, position + WINDOW);
      const found = window.indexOf("\n", start);
      const end = found < 0 ? window.length : found;
      if (end - start > MOST_LINE || (found < 0 && position + window.length < data.length)) {
        throw new ParseError("line too long");
      }
      reader.line(window.slice(start, end).replace(/\r$/, ""));
      position += end + 1;
    }
    if (!reader.preamp && reader.ids.length === 0) {
      throw new ParseError("empty");
    }
    return reader.curve;
  }

  const text = { FILTER, GAIN, Q, MOST_BANDS, MOST_BYTES, ParseError, parse };
  root.RipplEqText = text;
  if (typeof module !== "undefined" && module.exports) {
    module.exports = text;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
