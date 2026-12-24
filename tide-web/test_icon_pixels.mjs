import { test } from "node:test";
import assert from "node:assert/strict";
import { createRequire } from "node:module";

const require = createRequire(import.meta.url);
const icons = require("./icon_pixels.js");

test("rows of text and levels are the same icon", () => {
  const rows = [".4f.", "0a1."];
  const levels = icons.fromRows(rows);
  assert.deepEqual(levels, [
    [0, 4, 15, 0],
    [0, 10, 1, 0],
  ]);
  assert.deepEqual(icons.toRows(levels), [".4f.", ".a1."]);
});

test("resizing keeps the corner and clears the rest", () => {
  const levels = icons.resized([[1, 2]], 3, 2);
  assert.deepEqual(levels, [
    [1, 2, 0],
    [0, 0, 0],
  ]);
});

test("painting outside the icon does nothing", () => {
  const levels = icons.blank(2, 2);
  assert.equal(icons.painted(levels, 5, 0, 15), levels);
  assert.deepEqual(icons.painted(levels, 1, 0, 9)[0], [0, 9]);
});

test("filling stops at other levels", () => {
  const levels = icons.fromRows([".f.", ".f."]);
  assert.deepEqual(icons.toRows(icons.filled(levels, 0, 0, 8)), ["8f.", "8f."]);
});

test("a battery and its charge start at one size and don't overlap", () => {
  const frame = icons.starter("battery", 22, 10);
  const charge = icons.starter("battery_level", 22, 10);
  assert.ok(frame.flat().some(Boolean) && charge.flat().some(Boolean));
  assert.ok(frame.flat().every((level, at) => !level || !charge.flat()[at]));
});

test("a picture with clear parts is read by its opacity, a plain one by its darkness", () => {
  const clear = new Uint8ClampedArray([255, 255, 255, 255, 0, 0, 0, 0]);
  assert.deepEqual(icons.fromPixels({ width: 2, height: 1, data: clear }), [[15, 0]]);
  const plain = new Uint8ClampedArray([255, 255, 255, 255, 0, 0, 0, 255]);
  assert.deepEqual(icons.fromPixels({ width: 2, height: 1, data: plain }), [[0, 15]]);
});
