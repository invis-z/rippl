import { test } from "node:test";
import assert from "node:assert/strict";
import { createRequire } from "node:module";

import { FakeDevice } from "../tide-web/fake_usb.mjs";

const require = createRequire(import.meta.url);
const { Player } = require("../tide-web/player_link.js");
const { KINDS, plan, measure, finish, table } = require("./load_test.js");
const channel = await require(process.env.RIPPL_CHANNEL_JS)();

const FOLDER = "/Rippl worst case tests/Worst/";

function playing({ rate, load, gap = 0, speed = 1, skipsAt = Infinity }) {
  let time = 0;
  const show = () => {
    const at = channel._channel_audio();
    const view = new DataView(channel.HEAPU8.buffer, at, 32);
    view.setUint32(0, rate, true);
    channel.HEAPU8.set([24, 1, 1, time >= skipsAt ? 1 : 0], at + 4);
    view.setUint32(8, load, true);
    view.setUint32(12, gap ? Math.floor(time / gap) : 0, true);
    view.setUint32(16, 0, true);
    view.setUint32(20, 90, true);
    view.setUint32(24, time * speed, true);
    view.setUint32(28, 200, true);
  };
  show();
  return {
    now: () => time,
    pause: async (ms) => {
      time += ms;
      show();
    },
  };
}

const text = (name) => channel.UTF8ToString(channel[name]());

test("the plan has every file once, and again with the equaliser up to 96 kHz", () => {
  const kinds = Object.keys(KINDS);
  assert.equal(plan(kinds, false).length, 138);
  const both = plan(kinds, true);
  assert.equal(new Set(both.map(({ file, preset }) => file + preset)).size, both.length);
  assert.ok(both.every(({ rate, preset }) => preset === "" || rate <= 96000));
});

test("a file that keeps up passes with its path and preset sent whole", async () => {
  const player = await Player.open(new FakeDevice(channel));
  const item = { file: "Opus 048000 speech 64k 10 ms.opus", rate: 48000, preset: "Worst 44-96 kHz.txt" };
  const outcome = await measure(player, FOLDER, item, playing({ rate: 48000, load: 61 }));
  assert.deepEqual(outcome, { result: "pass", load: 61, average: 61, x: 0, o: 0, buffered: 90 });
  assert.equal(text("_channel_played"), FOLDER + item.file);
  assert.equal(text("_channel_equalized"), item.preset);
  assert.equal(channel._channel_trial(), 2);
  await finish(player);
  assert.equal(text("_channel_played"), "");
  assert.equal(channel._channel_trial(), 0);
});

test("dropouts and slow playing fail", async () => {
  const player = await Player.open(new FakeDevice(channel));
  const item = { file: "FLAC 32 LPC 192000.flac", rate: 192000, preset: "" };
  const gaps = await measure(player, FOLDER, item, playing({ rate: 192000, load: 99, gap: 1000 }));
  assert.equal(gaps.result, "fail");
  assert.equal(gaps.x, 6);
  const slow = await measure(player, FOLDER, item, playing({ rate: 192000, load: 99, speed: 0.5 }));
  assert.equal(slow.result, "fail");
  assert.match(table([{ ...item, outcome: slow }]), /^FLAC 32 LPC 192000.flac,off,fail,99,99,0,0,90$/m);
});

test("a file the player skips or doesn't have won't play", async () => {
  const player = await Player.open(new FakeDevice(channel));
  const other = await measure(player, FOLDER, { file: "a.flac", rate: 384000, preset: "" }, playing({ rate: 8000, load: 5 }));
  assert.equal(other.result, "won't play");
  for (const skipsAt of [500, 4000]) {
    const skipped = await measure(player, FOLDER, { file: "a.m4a", rate: 8000, preset: "" }, playing({ rate: 8000, load: 5, skipsAt }));
    assert.equal(skipped.result, "won't play");
  }
  const missing = await measure(player, FOLDER, { file: "missing.flac", rate: 8000, preset: "" }, playing({ rate: 8000, load: 5 }));
  assert.equal(missing.result, "won't play");
});
