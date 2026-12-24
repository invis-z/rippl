import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync, readdirSync } from "node:fs";
import { createRequire } from "node:module";
import { fileURLToPath } from "node:url";

import { python, randomFrom } from "./beside_python.mjs";

const require = createRequire(import.meta.url);
const { parse, ParseError } = require("./eq_text.js");
const { design, tangent, shape, response, stageOf, times } = require("./eq_band.js");
const { fitAll, prepare, worstHundredths, RATES } = require("./eq_fit.js");
const { curveKey, fittable, fitFile, keyIn, keyMap, slotOf } = require("./eq_files.js");

const PRESETS = fileURLToPath(new URL("../tools/tests/eq_presets", import.meta.url));
const presets = readdirSync(PRESETS)
  .filter((name) => name.endsWith(".txt"))
  .map((name) => readFileSync(`${PRESETS}/${name}`, "latin1"));
const bytesOf = (text) => Uint8Array.from(text, (letter) => letter.charCodeAt(0));
const hex = (bytes) => Buffer.from(bytes).toString("hex");

function done(work) {
  for (;;) {
    const { done: finished, value } = work.next();
    if (finished) {
      return value;
    }
  }
}

function writtenPreset(chance) {
  const pick = (all) => all[chance(all.length)];
  const lines = [pick(["Preamp: -6.55 dB", "preamp:-3", "Preamp: +1.25 DB", "", "# Sample rate: 44100 Hz\nPreamp: 0 dB"])];
  for (let id = 1; id <= 1 + chance(11); id++) {
    const frequency = pick([20 + chance(200), 200 + chance(3000), 3000 + chance(21000)]);
    const gain = pick([`${chance(25) - 12}`, `${(chance(240) - 120) / 10}`, `-${chance(9)}.${chance(999)}`]);
    const q = pick([` Q ${(10 + chance(700)) / 100}`, " Q 0.707", ""]);
    const kind = pick(["PK", "PK", "PEQ", "LSC", "HSC", "HS", "LP"]);
    lines.push(`Filter ${id}: ${pick(["ON", "ON", "ON", "OFF"])} ${kind} Fc ${frequency} Hz Gain ${gain} dB${q}`);
  }
  return lines.join(pick(["\n", "\r\n"])) + pick(["", "\n"]);
}

function damagedPreset(text, chance) {
  const at = chance(text.length + 1);
  const put = [" ", ":", "\0", "#", "9", ".", "-", "\t", "\n", "Q 1", "x".repeat(170), "Hz", "bw 1"][chance(13)];
  return chance(2) ? text.slice(0, at) + put + text.slice(at) : text.slice(0, at) + text.slice(at + 1 + chance(4));
}

const chance = randomFrom(11);
const written = Array.from({ length: 700 }, () => writtenPreset(chance));
const texts = [
  ...presets,
  "", "\xef\xbb\xbfPreamp: -1.45 dB\r\nFilter 1: ON PK Fc 105 Hz Gain 6.55 dB Q 0.707\n", "x".repeat(4097),
  "# Sample rate: 7000\nPreamp: 0 dB\n", " # SAMPLE  rate :96000 hz \nPreamp: 0 dB\n", "Filter 1: ON PK Fc 1.5.2 Hz",
  ...written,
  ...Array.from({ length: 1500 }, () => damagedPreset(written[chance(written.length)], chance)),
];

test("presets are read, or refused, as in Python, and have the same keys", () => {
  const expected = python(
    `
from tide import eq_files, eq_text
said = []
for text in given:
    try:
        curve = eq_text.parse(text.encode("latin-1"))
        bands = [[band.frequency_hz, band.gain_tenths, band.q_hundredths, band.filter] for band in curve.bands]
        said.append([curve.preamp_tenths, curve.target(), bands, eq_files.curve_key(curve), eq_files.fittable(curve)])
    except eq_text.ParseError as error:
        said.append(str(error))
print(json.dumps(said))`,
    texts,
  );
  texts.forEach((text, index) => {
    let got;
    try {
      const curve = parse(bytesOf(text));
      const bands = curve.bands.map(({ frequencyHz, gainTenths, qHundredths, filter }) => [
        frequencyHz, gainTenths, qHundredths, filter,
      ]);
      got = [curve.preampTenths, curve.targetRate, bands, curveKey(curve), fittable(curve)];
    } catch (error) {
      assert.ok(error instanceof ParseError, error.stack);
      got = error.message;
    }
    assert.deepEqual(got, expected[index], JSON.stringify(text));
  });
  assert.ok(expected.filter(Array.isArray).length > 300);
});

test("filters and their responses are the player's to the last bit", () => {
  const bands = Array.from({ length: 400 }, () => ({
    frequencyHz: 1 + chance(chance(2) ? 400 : 40000),
    gainTenths: chance(241) - 120,
    qHundredths: 10 + chance(991),
    filter: chance(3),
  }));
  const rates = bands.map(() => [...RATES, 192000, 384000][chance(RATES.length + 2)]);
  const free = Array.from({ length: 300 }, () => [
    chance(1 << 22) / (1 << 20) + 1e-4, 0.02 + chance(2000) / 100, (chance(6000) - 3000) / 100, (chance(490) - 98) / 100,
  ]);
  const hertz = [20, 21, 50, 100, 333, 1000, 5000, 12000, 20000];
  const pairs = Array.from({ length: 400 }, () => [2 ** chance(38) + chance(1 << 20), 2 ** chance(38) + chance(1 << 20)]);
  const expected = python(
    `
import numpy
from tide import eq_band, eq_text
Q30 = float(1 << 30)
def told(stage, tangents):
    shape = eq_band.shape(stage)
    return [stage.g, stage.a1, stage.m1, stage.m2, stage.fine, shape.g_wide, shape.k,
            eq_band.response_squared(shape, tangents).tolist()]
designed = []
for band, rate in zip(given["bands"], given["rates"]):
    tangents = [eq_band.tangent(value, rate) for value in given["hertz"] if value * 20 < rate * 9]
    made = eq_text.Band(band["frequencyHz"], band["gainTenths"], band["qHundredths"], band["filter"])
    designed.append([tangents, told(eq_band.design(made, rate), tangents)] if eq_band.audible(made, rate) else None)
tangents = [eq_band.tangent(value, 48000) for value in given["hertz"]]
free = [told(eq_band.stage_of(*[int(value * Q30) for value in each]), tangents) for each in given["free"]]
pairs = [int(eq_band.times(numpy.int64(first), numpy.int64(second))) for first, second in given["pairs"]]
print(json.dumps([designed, free, pairs]))`,
    { bands, rates, free, hertz, pairs },
  );
  const told = (stage, tangents) => {
    const { wide, k } = shape(stage);
    return [stage.g, stage.a1, stage.m1, stage.m2, stage.fine, wide, k, [...response(shape(stage), Float64Array.from(tangents))]];
  };
  let designed = 0;
  bands.forEach((band, index) => {
    if (expected[0][index]) {
      const tangents = hertz.filter((value) => value * 20 < rates[index] * 9).map((value) => tangent(value, rates[index]));
      assert.deepEqual([tangents, told(design(band, rates[index]), tangents)], expected[0][index]);
      designed++;
    }
  });
  assert.ok(designed > 200);
  const tangents = hertz.map((value) => tangent(value, 48000));
  free.forEach((each, index) => assert.deepEqual(told(stageOf(...each), tangents), expected[1][index]));
  pairs.forEach(([first, second], index) => assert.equal(times(first, second), expected[2][index]));
});

test("fits are as close as Tide's, and measured the same", () => {
  const shelf = "Preamp: -5 dB\nFilter 1: ON LSC Fc 90 Hz Gain 6 dB Q 0.7\nFilter 2: ON HSC Fc 11000 Hz Gain -4 dB Q 0.7\n";
  const some = [readFileSync(`${PRESETS}/Moondrop Chu 2.txt`, "latin1"), shelf];
  const curves = some.map((text) => parse(bytesOf(text)));
  const ours = curves.map((curve) => done(fitAll(curve)));
  const files = curves.map((curve, index) => fitFile(curveKey(curve), curve.targetRate, ours[index]));
  const expected = python(
    `
from tide import eq_band, eq_files, eq_fit, eq_text
said = []
for text, ours in given:
    curve = eq_text.parse(text.encode("latin-1"))
    measured = []
    for each in ours:
        grid = eq_fit.prepare(curve, each["rate"])
        stages = [eq_band.Stage(one["g"], one["a1"], one["m1"], one["m2"], one["band"], one["fine"]) for one in each["stages"]]
        measured.append(eq_fit.worst_hundredths(*eq_fit.spread(grid, stages)))
    theirs = eq_fit.fit_all(curve)
    again = [eq_fit.Fit(each["rate"], curve.target(), each["worstHundredths"], [eq_band.Stage(
        one["g"], one["a1"], one["m1"], one["m2"], one["band"], one["fine"]) for one in each["stages"]]) for each in ours]
    said.append([measured, {fit.rate: fit.worst_hundredths for fit in theirs},
                 eq_files.fit_file(eq_files.curve_key(curve), curve.target(), again).hex()])
print(json.dumps(said))`,
    some.map((text, index) => [text, ours[index]]),
  );
  curves.forEach((curve, index) => {
    const [measured, theirs, file] = expected[index];
    assert.deepEqual(ours[index].map((fit) => fit.worstHundredths), measured);
    assert.deepEqual(ours[index].map(({ rate }) => String(rate)).sort(), Object.keys(theirs).sort());
    const near = ours[index].map(({ rate, worstHundredths: worst }) => [rate, worst, theirs[rate]]);
    near.forEach(([rate, worst, best]) => assert.ok(worst <= best * 1.1 + 2, `${rate}: ${worst} against ${best}`));
    assert.equal(hex(files[index]), file);
    assert.equal(keyIn(files[index]), curveKey(curve));
    for (const { rate, stages, worstHundredths: worst } of ours[index]) {
      assert.equal(worstHundredths(prepare(curve, rate), stages), worst);
    }
  });
});

test("damaged fit files are refused, and the map is the one Tide writes", () => {
  const file = fitFile(7, 48000, [{ rate: 44100, worstHundredths: 3, stages: [] }]);
  assert.equal(file.length, 4096);
  assert.equal(keyIn(file), 7);
  assert.equal(keyIn(file.with(20, 9)), null);
  assert.equal(keyIn(new Uint8Array(3)), null);
  assert.deepEqual([slotOf("e42.bin"), slotOf("E7.BIN")], [42, null]);
  const theirs = python("from tide import eq_files\nprint(json.dumps(eq_files.key_map({3: 0xFFFFFFFE, 99: 5}).hex()))", 0);
  assert.equal(hex(keyMap(new Map([[3, 0xfffffffe], [99, 5]]))), theirs);
});
