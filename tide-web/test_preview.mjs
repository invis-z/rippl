import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { createRequire } from "node:module";

const require = createRequire(import.meta.url);
const factory = require(process.env.RIPPL_PREVIEW_JS);
const { Preview, SCREENS, ALBUMS, SONGS, BATTERIES, PLAYER, KEY } = require("./preview_host.js");

const preview = await Preview.create(factory);

for (const portrait of [false, true]) {
  for (const [screen, { title }] of Object.entries(SCREENS)) {
    test(`${screen} opens ${title} ${portrait ? "upright" : "sideways"}`, () => {
      preview.start({ portrait, screen });
      preview.settle();
      assert.equal(preview.title(), title);
    });
  }
}

for (const portrait of [false, true]) {
  test(`nothing plays ${portrait ? "upright" : "sideways"}, and home has the song that does`, () => {
    for (const [screen, title] of [["playing", "Now Playing"], ["home", "Rippl"]]) {
      preview.start({ portrait, screen, playback: { song: "none" } });
      preview.settle();
      assert.deepEqual([preview.title(), preview.status().state], [title, PLAYER.idle]);
      const quiet = Buffer.from(preview.frame().pixels);
      preview.start({ portrait, screen, playback: { song: "usual", paused: true, at: 0.5 } });
      preview.settle();
      assert.deepEqual([preview.title(), preview.status().state], [title, PLAYER.paused]);
      assert.notDeepEqual(Buffer.from(preview.frame().pixels), quiet);
    }
  });
}

test("shuffle and repeat change while a song plays", () => {
  preview.start({ screen: "playing", playback: { shuffle: 1, repeat: 2 } });
  preview.settle();
  assert.deepEqual([preview.status().shuffle, preview.status().repeat], [1, 2]);
  const before = Buffer.from(preview.frame().pixels);
  preview.modes(0, 1);
  preview.advance(200);
  const { shuffle, repeat, state } = preview.status();
  assert.deepEqual([shuffle, repeat, state], [0, 1, PLAYER.playing]);
  assert.notDeepEqual(Buffer.from(preview.frame().pixels), before);
});

for (const song of Object.keys(SONGS).filter((key) => key !== "none")) {
  test(`now playing plays ${song}`, () => {
    preview.start({ screen: "playing", playback: { song } });
    preview.settle();
    assert.equal(preview.status().state, PLAYER.playing);
  });
}

test("now playing can be paused halfway", () => {
  preview.start({ screen: "playing", playback: { paused: true, at: 0.5 } });
  preview.settle();
  const status = preview.status();
  assert.equal(status.state, PLAYER.paused);
  assert.ok(Math.abs(status.position - status.duration / 2) < 2000);
});

test("frames match the orientation", () => {
  preview.start({ portrait: true });
  const { width, height, pixels } = preview.frame();
  assert.ok(height > width);
  assert.equal(pixels.length, width * height * 4);
});

test("a theme changes under the screen it is on", () => {
  const folder = `${process.env.RIPPL_THEMES}/`;
  const bytes = (name) => new Uint8Array(readFileSync(`${folder}${name}.rippltheme`));
  preview.wear(bytes("paper"));
  preview.start({ screen: "list" });
  preview.settle();
  const before = Buffer.from(preview.frame().pixels);
  assert.ok(preview.change(bytes("neon")));
  preview.advance(200);
  assert.equal(preview.title(), "Albums");
  assert.notDeepEqual(Buffer.from(preview.frame().pixels), before);
});

test("the battery shows low and charging in the theme's colours", () => {
  const corner = (battery) => {
    preview.start({ screen: "list", battery });
    preview.settle();
    assert.equal(preview.title(), "Albums");
    const { width, pixels } = preview.frame();
    const seen = new Set();
    for (let y = 0; y < 24; y++) {
      for (let x = width - 60; x < width; x++) {
        seen.add([...pixels.subarray(4 * (y * width + x), 4 * (y * width + x) + 3)].join());
      }
    }
    return seen;
  };
  preview.wear(new Uint8Array(readFileSync(`${process.env.RIPPL_THEMES}/dark.rippltheme`)));
  const [danger, success] = ["239,77,57", "49,199,90"];
  const found = Object.keys(BATTERIES).map((battery) => [corner(battery).has(danger), corner(battery).has(success)]);
  assert.deepEqual(found, [
    [false, false],
    [true, false],
    [false, true],
  ]);
});

test("a song dragged to its end stays there", () => {
  preview.start({ screen: "playing" });
  preview.settle();
  const { title } = preview.playing();
  preview.jump(1);
  preview.advance(5000);
  const { duration, position, state } = preview.status();
  assert.deepEqual([position, state, preview.playing().title], [duration - 1, PLAYER.playing, title]);
  preview.jump(0.2);
  preview.advance(1000);
  assert.ok(Math.abs(preview.status().position - duration * 0.2 - 1000) < 100);
});

test("a song that plays to its end gives way to the next", () => {
  preview.start({ screen: "playing" });
  preview.settle();
  preview.jump(0.99);
  preview.advance(4000);
  assert.deepEqual(preview.playing(), { title: "Afterglow Motel", album: 0, track: 1 });
});

for (const portrait of [false, true]) {
  test(`songs skip on and back ${portrait ? "upright" : "sideways"}`, () => {
    preview.start({ portrait, screen: "playing", playback: { song: { album: 0, track: 2 } } });
    preview.settle();
    assert.equal(preview.playing().title, "Neon Pool");
    preview.skip(1);
    preview.advance(2000);
    assert.equal(preview.playing().title, "Postcards");
    preview.skip(-1);
    preview.advance(2000);
    preview.skip(-1);
    preview.advance(2000);
    assert.equal(preview.playing().title, "Afterglow Motel");
  });
}

function press(key, milliseconds) {
  preview.key(key, true);
  preview.advance(milliseconds);
  preview.key(key, false);
  preview.advance(300);
}

for (const portrait of [false, true]) {
  const way = portrait ? "upright" : "sideways";

  test(`holding the rocker's right side plays the next song ${way}`, () => {
    preview.start({ portrait, screen: "playing" });
    preview.settle();
    press(KEY.down, 1500);
    assert.equal(preview.playing().title, "Afterglow Motel");
  });

  test(`the rocker's right side picks the next row ${way}`, () => {
    preview.start({ portrait, screen: "home" });
    preview.settle();
    press(KEY.down, 60);
    press(KEY.play, 60);
    assert.equal(preview.title(), "Settings");
  });
}

test("scrubbing on the player moves the song", () => {
  preview.start({ screen: "playing", playback: { at: 0.5 } });
  preview.settle();
  const { title } = preview.playing();
  const { position } = preview.status();
  press(KEY.play, 1500);
  press(KEY.down, 60);
  press(KEY.down, 60);
  press(KEY.play, 60);
  assert.equal(preview.playing().title, title);
  assert.ok(preview.status().position - position > 6000);
});

test("every album is where the editor looks for it", () => {
  ALBUMS.forEach((_, album) => {
    preview.start({ screen: "playing", playback: { song: { album, track: 1 } } });
    preview.settle();
    const { album: found, track } = preview.playing();
    assert.deepEqual([found, track], [album, 1]);
  });
});

test("battery and volume change without leaving the screen", () => {
  preview.start({ screen: "playing", playback: { volume: 20 } });
  preview.settle();
  const before = Buffer.from(preview.frame().pixels);
  preview.battery("low");
  preview.volume(60);
  preview.advance(3000);
  assert.equal(preview.title(), "Now Playing");
  assert.equal(preview.status().volume, 60);
  assert.notDeepEqual(Buffer.from(preview.frame().pixels), before);
});

test("each strip's louder end is louder on both screens", () => {
  const strips = [
    { portrait: false, louder: KEY.down, quieter: KEY.up },
    { portrait: true, louder: KEY.up, quieter: KEY.down },
  ];
  for (const { portrait: strip, louder, quieter } of strips) {
    for (const portrait of [false, true]) {
      preview.start({ portrait, screen: "playing", playback: { volume: 40 } });
      preview.settle();
      const tap = (key) => {
        preview.key(key, true, strip);
        preview.advance(60);
        preview.key(key, false, strip);
        preview.advance(300);
        return preview.status().volume;
      };
      assert.deepEqual([tap(louder), tap(louder), tap(quieter)], [41, 42, 41]);
    }
  }
});
