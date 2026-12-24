import { test } from "node:test";
import assert from "node:assert/strict";
import { mkdirSync, mkdtempSync, readFileSync, readdirSync, rmSync, writeFileSync } from "node:fs";
import { createRequire } from "node:module";
import { tmpdir } from "node:os";
import { join } from "node:path";

import { python } from "./beside_python.mjs";
import { FolderHandle } from "./fake_card.mjs";

const require = createRequire(import.meta.url);
const { Card, Job } = require("./card.js");
const { fitPresets } = require("./eq_card.js");
const { design } = require("./eq_band.js");

const PRESET = "Preamp: -3 dB\nFilter 1: ON PK Fc 9000 Hz Gain 4 dB Q 1.4\n";

function* quickFit(curve) {
  yield;
  return [{ rate: 44100, worstHundredths: 3, stages: [{ ...design(curve.bands[0], 44100), band: 0 }] }];
}

function folderFor(context) {
  const root = mkdtempSync(join(tmpdir(), "rippl-card-"));
  context.after(() => rmSync(root, { recursive: true }));
  mkdirSync(join(root, ".rippl"));
  return root;
}

const opened = (root) => Card.open(new FolderHandle(root));
const job = () => new Job({});

test("a folder without the player's files isn't a card", async (context) => {
  const root = folderFor(context);
  rmSync(join(root, ".rippl"), { recursive: true });
  await assert.rejects(opened(root), /hasn't used this card/);
});

test("files are written whole, into place, and removed", async (context) => {
  const root = folderFor(context);
  const card = await opened(root);
  await card.write("a/b.bin", Uint8Array.of(1, 2, 3));
  await card.write("a/b.bin", Uint8Array.of(9), { at: 1, size: 6 });
  assert.deepEqual([...(await card.read("a/b.bin"))], [1, 9, 3, 0, 0, 0]);
  await card.write("a/b.bin", Uint8Array.of(7));
  assert.deepEqual([...(await card.read("a/b.bin"))], [7]);
  await card.remove("a/b.bin");
  await card.remove("a/b.bin");
  assert.equal(await card.read("a/b.bin"), null);
  assert.deepEqual(await card.list("nowhere"), []);
});

test("presets are fitted once, and Tide finds nothing left to do", async (context) => {
  const root = folderFor(context);
  mkdirSync(join(root, "EQ"));
  const texts = {
    "b.txt": PRESET, "a.TXT": PRESET.replace("9000", "7000"), "same.txt": PRESET, "flat.txt": "Preamp: 0 dB\n",
    "wrong.txt": "Bass: 3 dB\n", ".hidden.txt": PRESET, "notes.md": "", [`${"n".repeat(61)}.txt`]: PRESET,
  };
  Object.entries(texts).forEach(([name, text]) => writeFileSync(join(root, "EQ", name), text));
  const card = await opened(root);
  await card.write(".rippl/equaliser/E05.BIN", new Uint8Array(4096));
  const states = async (...rest) =>
    (await fitPresets(card, job(), ...rest)).map(({ name, state }) => [name.replace(/n{60,}/, "long"), state]);
  const said = (fit) => [
    ["a.TXT", fit], ["b.txt", fit], ["flat.txt", "needs no fitting"], ["long.txt", "skipped: the name is too long"],
    ["same.txt", fit], ["wrong.txt", "skipped: unsupported directive"],
  ];
  assert.deepEqual(await states(quickFit), said("fitted"));
  assert.deepEqual(await states(quickFit), said("already fitted"));
  const folder = join(root, ".rippl/equaliser");
  assert.deepEqual(readdirSync(folder).sort(), ["E00.BIN", "E01.BIN", "map.bin"]);
  const map = readFileSync(join(folder, "map.bin")).toString("hex");
  const theirs = python(
    `
from pathlib import Path
from tide import eq
from tide.actions import Job
from tide.card import Volume
from tide.kinds import DriveRoot
drive = DriveRoot(Path(given), Volume("exFAT", "", "linux"))
states = [preset.state for preset in eq.fit_presets(Job(), drive, False, fit=None)]
print(json.dumps([states, (drive.rippl / "equaliser" / "map.bin").read_bytes().hex()]))`,
    root,
  );
  assert.deepEqual(theirs, [said("already fitted").map(([, state]) => state), map]);
  rmSync(join(root, "EQ", "a.TXT"));
  await states(quickFit);
  assert.equal(readdirSync(folder).filter((name) => name.startsWith("E")).length, 1);
});

test("stopped, it keeps what it finished", async (context) => {
  const root = folderFor(context);
  mkdirSync(join(root, "EQ"));
  ["a", "b"].forEach((name, index) =>
    writeFileSync(join(root, "EQ", `${name}.txt`), PRESET.replace("9000", String(8000 + index))));
  const work = job();
  let count = 0;
  function* stopping(curve) {
    work.stopped = ++count === 2;
    return yield* quickFit(curve);
  }
  const found = await fitPresets(await opened(root), work, stopping);
  assert.deepEqual(found.map(({ state }) => state), ["fitted", "not fitted yet"]);
});
