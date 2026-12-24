import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync, readdirSync } from "node:fs";
import { createRequire } from "node:module";
import { fileURLToPath } from "node:url";

import { randomFrom } from "./beside_python.mjs";

const require = createRequire(import.meta.url);
const Packer = require("./packer.js");
const { allFrom, mainFrom, isDark } = require("./main_colours.js");

const ROOT = fileURLToPath(new URL("../", import.meta.url));
const folders = ["assets/themes", "src/ui/include/ui", "src/np_faces/include/np_faces"];
const files = Object.fromEntries(
  folders.flatMap((folder) =>
    readdirSync(ROOT + folder)
      .filter((name) => /\.(toml|def)$/.test(name))
      .map((name) => [`${folder}/${name}`, readFileSync(`${ROOT}${folder}/${name}`, "utf8")]),
  ),
);
const packer = new Packer(files);
const names = Object.keys(packer.base.colors);

function warningsOf(main) {
  const colors = allFrom(main);
  assert.deepEqual(Object.keys(colors).sort(), [...names].sort());
  const lines = Object.entries(colors).map(([name, value]) => `${name} = "${value}"`);
  const stage = isDark(main) ? "" : 'cover_flow = "dark"\n';
  const { error, warnings } = packer.build(`name = "Three"\n${stage}[colors]\n${lines.join("\n")}\n`);
  assert.equal(error, undefined);
  return warnings.map(({ text }) => text);
}

const shades = (chance, least, most) =>
  `#${[0, 0, 0].map(() => (least + chance(most - least)).toString(16).padStart(2, "0")).join("")}`;

test("any highlight on a dark or a light page gives a theme that's easy to read", () => {
  const chance = randomFrom(7);
  for (let turn = 0; turn < 300; turn++) {
    const [low, high, highlight] = [shades(chance, 0, 48), shades(chance, 215, 256), shades(chance, 0, 256)];
    const main = turn % 2 ? { background: low, text: high, highlight } : { background: high, text: low, highlight };
    assert.deepEqual(warningsOf(main), [], JSON.stringify(main));
  }
});

test("the three colours themselves are kept", () => {
  const colors = allFrom({ background: "#101418", text: "#f0f0e8", highlight: "#c84028" });
  assert.deepEqual([colors.background, colors.text, colors.selection_background], ["#101418", "#f0f0e8", "#c84028"]);
});

function painted(...parts) {
  return { rgb: Uint8Array.from(parts.flatMap(([color, count]) => Array.from({ length: count }, () => color).flat())) };
}

test("a picture gives its own colour, on a page as light or dark as it is", () => {
  const night = mainFrom(painted([[12, 18, 40], 700], [[230, 90, 30], 200], [[60, 60, 70], 124]));
  assert.ok(isDark(night));
  const [red, green, blue] = [1, 3, 5].map((at) => parseInt(night.highlight.slice(at, at + 2), 16));
  assert.ok(red > green && green > blue);
  assert.deepEqual(warningsOf(night), []);
  const day = mainFrom(painted([[240, 236, 220], 800], [[40, 120, 60], 224]));
  assert.ok(!isDark(day));
  assert.deepEqual(warningsOf(day), []);
});

test("a picture without colour gives a grey theme", () => {
  const main = mainFrom(painted([[20, 20, 20], 600], [[200, 200, 200], 424]));
  const parts = [1, 3, 5].map((at) => parseInt(main.highlight.slice(at, at + 2), 16));
  assert.ok(Math.max(...parts) - Math.min(...parts) < 12);
  assert.deepEqual(warningsOf(main), []);
});
