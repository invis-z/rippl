import { test } from "node:test";
import assert from "node:assert/strict";
import { createRequire } from "node:module";

const require = createRequire(import.meta.url);
const { fileStem, expand, sort, sourceFiles, encoder, decoder } = require("./theme_file.js");

const entry = (name, text = "") => ({ name, bytes: encoder.encode(text) });

test("a theme's name becomes a file name the player lists", () => {
  assert.equal(fileStem("Deep Rosewood!"), "deep_rosewood");
  assert.equal(fileStem("***"), "theme");
  assert.ok(encoder.encode(fileStem("日本語のとても長いテーマの名前")).length <= 23);
});

test("files are told apart by their endings", () => {
  const { sources, packed, beside } = sort([
    entry("rose.toml"),
    entry("rose.png"),
    entry("old.rippltheme"),
    entry(".DS_Store"),
  ]);
  assert.deepEqual(sources.map(({ name }) => name), ["rose.toml"]);
  assert.deepEqual(packed.map(({ name }) => name), ["old.rippltheme"]);
  assert.deepEqual([...beside.keys()], ["rose.png"]);
});

test("a zip opens as the files in it, without its folders", () => {
  const unzip = () => ({ "rose/": new Uint8Array(), "rose/rose.toml": encoder.encode("name") });
  const opened = expand([entry("rose.zip"), entry("beside.png")], unzip);
  assert.deepEqual(opened.map(({ name }) => name), ["rose.toml", "beside.png"]);
});

test("only files the theme names are saved with it", () => {
  const files = new Map([
    ["used.png", encoder.encode("1")],
    ["now.scene", encoder.encode("2")],
    ["left.png", encoder.encode("3")],
  ]);
  const theme = { wallpaper: { image: "used.png" }, now_playing_scene: { file: "now.scene" } };
  const saved = sourceFiles("rose", "name = 1", files, theme);
  assert.deepEqual([...saved.keys()], ["rose.toml", "used.png", "now.scene"]);
  assert.equal(decoder.decode(saved.get("rose.toml")), "name = 1");
});
