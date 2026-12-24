(function (root) {
  "use strict";

  const node = typeof module !== "undefined" && module.exports;
  const { RIPPL } = node ? require("./card.js") : root.RipplCard;
  const { parse, ParseError, MOST_BYTES } = node ? require("./eq_text.js") : root.RipplEqText;
  const { fitAll } = node ? require("./eq_fit.js") : root.RipplEqFit;
  const files = node ? require("./eq_files.js") : root.RipplEqFiles;

  const EQ = "EQ";
  const FITS = `${RIPPL}/equaliser`;
  const MOST_PRESETS = 100;
  const MOST_NAME_BYTES = 63;
  const encoder = new TextEncoder();

  function byBytes(first, second) {
    const [one, other] = [first, second].map((name) => encoder.encode(name));
    const at = one.findIndex((byte, index) => byte !== other[index]);
    return at < 0 ? one.length - other.length : one[at] - (other[at] ?? -1);
  }

  async function presetOf({ name, handle }) {
    if (encoder.encode(name).length > MOST_NAME_BYTES) {
      return { name, state: "skipped: the name is too long" };
    }
    const file = await handle.getFile();
    const bytes = new Uint8Array(await file.slice(0, MOST_BYTES + 1).arrayBuffer());
    try {
      const curve = parse(bytes);
      return files.fittable(curve)
        ? { name, curve, key: files.curveKey(curve), state: "" }
        : { name, state: "needs no fitting" };
    } catch (error) {
      if (error instanceof ParseError) {
        return { name, state: `skipped: ${error.message}` };
      }
      throw error;
    }
  }

  async function presetsOn(card) {
    const texts = (await card.list(EQ))
      .filter(({ name, folder }) => !folder && !name.startsWith(".") && /\.txt$/i.test(name))
      .sort((first, second) => byBytes(first.name, second.name));
    return Promise.all(texts.slice(0, MOST_PRESETS).map(presetOf));
  }

  async function keptFits(card, wanted) {
    const keys = new Map();
    for (const { name } of await card.list(FITS)) {
      const slot = files.slotOf(name);
      if (slot === null) {
        continue;
      }
      const key = files.keyIn(await card.read(`${FITS}/${name}`));
      if (key !== null && wanted.has(key) && ![...keys.values()].includes(key)) {
        keys.set(slot, key);
      } else {
        await card.remove(`${FITS}/${name}`);
      }
    }
    return keys;
  }

  async function fitPresets(card, job, fit = fitAll) {
    const presets = await presetsOn(card);
    const wanted = new Map(presets.filter(({ key }) => key !== undefined).map((preset) => [preset.key, preset]));
    const keys = await keptFits(card, wanted);
    const states = new Map([...keys.values()].map((key) => [key, "already fitted"]));
    const missing = [...wanted.values()].filter(({ key }) => !states.has(key));
    const free = Array.from({ length: files.SLOTS }, (_, slot) => slot).filter((slot) => !keys.has(slot));
    for (const [index, { name, key, curve }] of missing.entries()) {
      job.show(index / missing.length, name);
      const fits = await job.finish(fit(curve));
      if (fits === null) {
        break;
      }
      await card.write(`${FITS}/${files.slotName(free[index])}`, files.fitFile(key, curve.targetRate, fits));
      keys.set(free[index], key);
      states.set(key, "fitted");
    }
    if (keys.size > 0 || (await card.folder(FITS))) {
      await card.write(`${FITS}/map.bin`, files.keyMap(keys));
    }
    return presets.map(({ name, key, state }) => ({ name, state: state || (states.get(key) ?? "not fitted yet") }));
  }

  const eqCard = { fitPresets };
  root.RipplEqCard = eqCard;
  if (node) {
    module.exports = eqCard;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
