import { test } from "node:test";
import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { createRequire } from "node:module";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { fileURLToPath } from "node:url";

import { FakeDevice, FakeUsb } from "./fake_usb.mjs";

const require = createRequire(import.meta.url);
const { Player } = require("./player_link.js");
const { pack, names, read, change } = require("./player_files.js");
const { createPlayerBox } = require("./player_box.js");
const channel = await require(process.env.RIPPL_CHANNEL_JS)();

const german = Uint8Array.from({ length: 15000 }, (_, at) => at);
const theme = new Uint8Array(200000).fill(7);
const THEME = "themes/night-owl.rippltheme";
const GERMAN = "languages/de.bin";
const EMPTY = {
  busy: false,
  progress: null,
  problem: "",
  done: "",
  version: "",
  blocked: "",
  languages: [],
  themes: [],
  titles: {},
};

function named(bytes, names) {
  const text = Buffer.from(JSON.stringify(names));
  const size = Buffer.alloc(4);
  size.writeUInt32LE(text.length);
  return new Uint8Array(Buffer.concat([bytes, text, size, Buffer.from("RPTN")]));
}

const boxed = (device) => createPlayerBox(new FakeUsb(device), { ...EMPTY });

test("the tar file is the one Tide writes, with links for theme names", () => {
  const folder = mkdtempSync(join(tmpdir(), "rippl-"));
  try {
    const night = named(theme, { en: "Night Owl", zh: "夜猫子", de: "Nachteule", fr: "Hibou" });
    const files = new Map([
      [THEME, night],
      [GERMAN, german],
      ["themes/a-b.rippltheme", named(new Uint8Array(512), { en: "Ä b", de: "Zwei" })],
      ["themes/old.rippltheme", new Uint8Array(512)],
    ]);
    [...files.values()].forEach((bytes, index) => writeFileSync(join(folder, String(index)), bytes));
    const script = `
import sys
from pathlib import Path
tools, folder, *names = sys.argv[1:]
sys.path.insert(0, tools)
from tide import player_files
files = {name: (Path(folder) / str(index)).read_bytes() for index, name in enumerate(names)}
sys.stdout.buffer.write(player_files.packed(files))`;
    const tools = fileURLToPath(new URL("../tools", import.meta.url));
    const expected = execFileSync(process.env.RIPPL_PYTHON, ["-c", script, tools, folder, ...files.keys()], {
      maxBuffer: 1 << 24,
    });
    assert.ok(expected.equals(Buffer.from(pack(files, ["en", "zh"]))));
  } finally {
    rmSync(folder, { recursive: true });
  }
});

test("files are added, replaced and removed, and the player lists them", async () => {
  const device = new FakeDevice(channel);
  const player = await Player.open(device);
  assert.equal(player.version, "1.2.3");
  await change(player, new Map([[GERMAN, german], [THEME, new Uint8Array(3)]]), []);
  assert.deepEqual(device.files(), { [GERMAN]: german.length, [THEME]: 3 });
  await change(player, new Map([[THEME, theme]]), [GERMAN]);
  assert.deepEqual(device.files(), { [THEME]: theme.length });
  assert.deepEqual(await names(player), { files: [THEME], titles: {} });
  assert.deepEqual((await read(player)).files.get(THEME), theme);
  await change(player, new Map(), [THEME]);
  assert.deepEqual(device.files(), {});
  assert.equal(channel._channel_reloads(), 3);
});

test("the first blocks are cleared first and written last", async () => {
  const device = new FakeDevice(channel);
  await change(await Player.open(device), new Map([[THEME, theme]]), []);
  assert.equal(device.writes[0][0], 0);
  assert.equal(device.writes.at(-1)[0], 0);
  assert.ok(device.writes.slice(1, -1).every(([block]) => block > 0));
});

test("stopped halfway, the player has no broken files", async () => {
  const device = new FakeDevice(channel);
  const player = await Player.open(device);
  await change(player, new Map([[GERMAN, german]]), []);
  device.failAfter = device.writes.length + 2;
  await assert.rejects(change(player, new Map([[THEME, theme]]), []), /connection to the player broke/);
  assert.deepEqual(device.files(), {});
});

test("what's left over from before is dropped, and a player that fails is let go", async () => {
  const device = new FakeDevice(channel);
  await Player.open(device);
  assert.deepEqual([device.cleared, device.closed], [[["in", 3], ["out", 2]], undefined]);
  device.controlTransferIn = async () => ({ status: "stall" });
  await assert.rejects(Player.open(device), /connection to the player broke/);
  assert.ok(device.closed);
});

test("a damaged size ends the list", async () => {
  const device = new FakeDevice(channel);
  const player = await Player.open(device);
  await change(player, new Map([[GERMAN, german], [THEME, new Uint8Array(3)]]), []);
  const bytes = device.volume();
  const at = 512 + Math.ceil(german.length / 512) * 512;
  const header = bytes.subarray(at, at + 512);
  header.fill(0x7a, 124, 135);
  const sum = header.reduce((total, byte, index) => total + (index >= 148 && index < 156 ? 0x20 : byte), 0);
  header.set(new TextEncoder().encode(`${sum.toString(8).padStart(6, "0")}\0 `), 148);
  await player.write(0, bytes.slice(0, 64 * 1024));
  assert.deepEqual((await names(player)).files, [GERMAN]);
});

test("what was in the storage before is freed", async () => {
  const device = new FakeDevice(channel, { filled: 0xa5 });
  await change(await Player.open(device), new Map([[GERMAN, german]]), []);
  const size = pack(new Map([[GERMAN, german]])).length;
  assert.ok(device.volume().subarray(size).every((byte) => byte === 0));
});

test("a set that's too big is refused before anything is written", async () => {
  const device = new FakeDevice(channel);
  const huge = new Uint8Array(device.blocks * 512);
  await assert.rejects(change(await Player.open(device), new Map([[THEME, huge]]), []), /no room/);
  assert.deepEqual(device.writes, []);
});

test("the clock is set with the computer's offset", async () => {
  const player = await Player.open(new FakeDevice(channel));
  await player.setClock({ getTime: () => 1_800_000_000_400, getTimezoneOffset: () => 330 });
  const at = channel._channel_clock();
  const clock = new DataView(channel.HEAPU8.slice(at, at + 8).buffer);
  assert.deepEqual([clock.getInt32(0, true), clock.getInt32(4, true)], [1_800_000_000, -330]);
});

test("the box connects, applies changes and replaces a theme with the same id", async () => {
  const device = new FakeDevice(channel);
  const box = boxed(device);
  const first = named(theme, { en: "Night Owl", de: "Nachteule" });
  assert.ok(await box.apply({ languages: new Map([["de", german]]), themes: new Map([["night-owl", first]]) }, "Done"));
  assert.deepEqual([box.state.done, box.state.version], ["Done", "1.2.3"]);
  assert.deepEqual([box.state.languages, box.state.themes], [["de"], ["night-owl"]]);
  assert.deepEqual(box.state.titles, { "night-owl": "Night Owl" });
  await box.apply({ themes: new Map([["NIGHT-OWL", theme]]), without: ["de"] });
  assert.deepEqual([box.state.languages, box.state.themes], [[], ["NIGHT-OWL"]]);
  assert.deepEqual(box.state.titles, { "NIGHT-OWL": "NIGHT-OWL" });
});

for (const [mode, words] of [[1, /Eject it first/], [2, /sound card/]]) {
  test(`in mode ${mode} only the clock can be set`, async () => {
    const box = boxed(new FakeDevice(channel, { mode }));
    await box.connect();
    assert.match(box.state.blocked, words);
    assert.ok(await box.setClock());
    assert.ok(!(await box.apply({ without: ["de"] })));
    assert.match(box.state.problem, words);
  });
}

test("an unplugged player is forgotten, and none chosen changes nothing", async () => {
  const usb = new FakeUsb(new FakeDevice(channel));
  const box = createPlayerBox(usb, { ...EMPTY });
  await box.resume();
  assert.equal(box.state.version, "1.2.3");
  usb.unplug();
  assert.equal(box.state.version, "");
  usb.device = null;
  assert.ok(!(await box.connect()));
  assert.equal(box.state.problem, "");
});
