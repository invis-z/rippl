import { test } from "node:test";
import assert from "node:assert/strict";
import { createRequire } from "node:module";

const require = createRequire(import.meta.url);
const { parse, evaluate, split, shift, anchorOf, coloursIn, patch, insertAfter, removeStatement } =
  require("./scene_edit.js");

const names = { width: 320, height: 170, x: 0, y: 24, tall: 0, wide: 1, cx: 82 };
const look = (name) => names[name];
const value = (text) => evaluate(parse(text), look);

test("expressions are worked out as the player does", () => {
  assert.equal(value("7 / 2 * 2"), 6);
  assert.equal(value("-7 / 2"), -3);
  assert.equal(value("(width - 40) / 2 + x"), 140);
  assert.equal(value("tall ? 1 : wide ? 2 : 3"), 2);
  assert.equal(value("1 + 2 << 3"), 24);
  assert.equal(value("max(3, min(9, 5))"), 5);
  assert.equal(value("width > height && !tall"), 1);
  assert.equal(value("unknown + 1"), null);
});

const shifts = [
  ["a number", "12", 5, "17"],
  ["a number below nothing", "3", -5, "-2"],
  ["an anchor and a number", "y + 80", 4, "y + 84"],
  ["an anchor minus a number", "x + width - 23", -4, "x + width - 27"],
  ["through nothing", "y + 3", -5, "y - 2"],
  ["back onto the anchor", "y + 3", -3, "y"],
  ["a bare anchor", "cx", 6, "cx + 6"],
  ["a bare anchor, back", "cx", -6, "cx - 6"],
  ["a loop's base", "bx + stick * 9", 5, "bx + stick * 9 + 5"],
  ["a leading number", "34 + stick * 9", 5, "39 + stick * 9"],
  ["a leading number that goes", "5 + stick * 9", -5, "stick * 9"],
  ["sixteenths", "cx * 16 + 8", 32, "cx * 16 + 40"],
  ["the side in use", "wide ? x + 16 : x + 35", 4, "wide ? x + 20 : x + 35"],
  ["the other side", "tall ? 85 : 82", 3, "tall ? 85 : 85"],
  ["the side in use, in brackets", "(wide ? 70 : 8)", 1, "(wide ? 71 : 8)"],
  ["a call", "polar_x(px, 1, 2)", 3, "polar_x(px, 1, 2) + 3"],
];
for (const [what, text, delta, expected] of shifts) {
  test(`shifting ${what} changes one number`, () => assert.equal(shift(text, delta, look), expected));
}

test("a shift adds exactly what was asked", () => {
  for (const text of ["12", "y + 80", "x + width - 23", "5 + cx", "wide ? x + 16 : 3", "cx - 4 + 9"]) {
    for (const delta of [-90, -9, -1, 0, 1, 7, 200]) {
      assert.equal(value(shift(text, delta, look)), value(text) + delta, `${text} by ${delta}`);
    }
  }
});

test("computed positions stay as they are", () => {
  assert.equal(shift("(67 * 16 * 298 + 128) >> 8", 3, look), null);
  assert.equal(shift("sin(tick) ? 1 : 2", 3, look), null);
  assert.equal(shift("not (closed", 3, look), null);
});

test("an anchor is the name a position is measured from", () => {
  assert.deepEqual(anchorOf("cx * 16 + 8", look), { name: "cx", times: 16 });
  assert.deepEqual(anchorOf("y + 80", look), { name: "y", times: 1 });
  assert.equal(anchorOf("x + width - 4", look), null);
  assert.equal(anchorOf("12", look), null);
  assert.equal(split("x + width - 4", look).anchor, "x + width");
});

test("colours are found by hex or by name", () => {
  assert.deepEqual(
    coloursIn("playing ? #ff8800 : DIM").map(({ value: found }) => found),
    ["playing", "#ff8800", "DIM"],
  );
});

test("changes don't move each other", () => {
  assert.equal(
    patch("rect(1, 2)", [
      { span: [5, 6], put: "100" },
      { span: [8, 9], put: "7" },
    ]),
    "rect(100, 7)",
  );
});

test("statements are added with the indent of the one before and removed whole", () => {
  const source = "if a {\n    rect(1)\n}\n";
  const { source: added, start } = insertAfter(source, source.indexOf(")") + 1, "ring(2)");
  assert.equal(added, "if a {\n    rect(1)\n    ring(2)\n}\n");
  assert.equal(added.slice(start, start + 7), "ring(2)");
  assert.equal(removeStatement(added, [start, start + 7]), source);
  assert.equal(insertAfter("", null, "ring(2)").source, "ring(2)\n");
});
