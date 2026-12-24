import { test } from "node:test";
import assert from "node:assert/strict";
import { createRequire } from "node:module";

const require = createRequire(import.meta.url);
const { linesOf, snapMove, snapResize, distances, pick } = require("./placing.js");

const rect = (x, y, width, height) => ({ x, y, width, height });
const area = rect(0, 0, 320, 170);

test("a moved shape snaps to another shape's edge", () => {
  const lines = linesOf([rect(100, 40, 50, 20)], area);
  const { rect: moved, hits } = snapMove(rect(97.6, 90, 30, 12), lines);
  assert.equal(moved.x, 100);
  assert.deepEqual(hits.x, [100]);
});

test("a shape snaps to the middle of the screen", () => {
  const { rect: moved } = snapMove(rect(143, 70, 30, 30), linesOf([], area));
  assert.deepEqual([moved.x, moved.y], [145, 70]);
});

test("without reach a shape lands on whole pixels", () => {
  const { rect: moved, hits } = snapMove(rect(1.4, 2.6, 30, 30), linesOf([], area), 0);
  assert.deepEqual([moved.x, moved.y], [1, 3]);
  assert.deepEqual(hits, { x: [], y: [] });
});

test("resizing moves only the side that is held", () => {
  const lines = linesOf([rect(200, 0, 10, 10)], area);
  const { rect: sized } = snapResize(rect(20, 20, 178, 30), { right: true }, lines);
  assert.deepEqual(sized, rect(20, 20, 180, 30));
  const { rect: left } = snapResize(rect(30, 20, 5, 30), { left: true }, { x: [], y: [] });
  assert.deepEqual(left, rect(30, 20, 5, 30));
});

test("a shape never turns inside out", () => {
  const { rect: sized } = snapResize(rect(50, 20, -20, 30), { left: true }, { x: [], y: [] });
  assert.equal(sized.width, 1);
});

test("distances run between shapes, or between their edges when they overlap", () => {
  const apart = distances(rect(0, 0, 10, 10), rect(30, 0, 10, 10));
  assert.deepEqual(
    apart.map(({ axis, from, to }) => [axis, from, to]),
    [["x", 10, 30]],
  );
  const inside = distances(rect(10, 10, 10, 10), rect(0, 0, 40, 40));
  assert.deepEqual(
    inside.map(({ axis, from, to }) => [axis, from, to]),
    [
      ["x", 0, 10],
      ["x", 20, 40],
      ["y", 0, 10],
      ["y", 20, 40],
    ],
  );
});

test("clicking again picks the shape below", () => {
  const shapes = [
    { id: "page", rect: area },
    { id: "cover", rect: rect(10, 10, 50, 50) },
  ];
  const point = { x: 20, y: 20 };
  assert.equal(pick(shapes, point, null, false), "cover");
  assert.equal(pick(shapes, point, "cover", false), "cover");
  assert.equal(pick(shapes, point, "cover", true), "page");
  assert.equal(pick(shapes, point, "page", true), "cover");
  assert.equal(pick(shapes, { x: 400, y: 0 }, "cover", false), null);
});
