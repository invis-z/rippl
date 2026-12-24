import { test } from "node:test";
import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { readFileSync } from "node:fs";
import { createRequire } from "node:module";

const require = createRequire(import.meta.url);
const root = new URL("../", import.meta.url).pathname;
const { Preview } = require("./preview_host.js");
const Scene = require("./scene_model.js");
const factory = require(process.env.RIPPL_PREVIEW_JS);

const PACK = `
import base64, json, sys
from pathlib import Path
root = Path(sys.argv[1])
sys.path.insert(0, str(root / "tools"))
import scene_compile, theme_pack
form = theme_pack.format_of(root / "src/ui/include/ui")
base = theme_pack.read_source(root / "assets/themes/dark.toml")
names = form["scene_names"]
made = []
for key, script in json.load(sys.stdin):
    theme = {"name": "Test", key: {"script": script, "whole_screen": key == "now_playing_scene"}}
    package = theme_pack.pack(theme, base, **form)
    made.append({"outline": scene_compile.outline(script, names),
                 "package": base64.b64encode(package).decode()})
print(json.dumps({"made": made, "format": {"operations": names["ops"], "inputs": names["inputs"]}}))
`;

function packed(key, scripts) {
  const input = JSON.stringify(scripts.map((script) => [key, script]));
  const output = execFileSync(process.env.RIPPL_PYTHON, ["-c", PACK, root], {
    input,
    maxBuffer: 1 << 28,
    encoding: "utf8",
  });
  const { made, format } = JSON.parse(output);
  return made.map(({ outline, package: bytes }, index) => ({
    scene: new Scene(scripts[index], outline, format),
    bytes: new Uint8Array(Buffer.from(bytes, "base64")),
  }));
}

function scriptIn(theme, key) {
  const text = readFileSync(`${root}assets/themes/${theme}.toml`, "utf8");
  const table = text.slice(text.indexOf(`[${key}]`));
  const file = /^file = "(.*)"/m.exec(table);
  return file ? readFileSync(`${root}assets/themes/${file[1]}`, "utf8") : /script = '''\n([^]*?)'''/.exec(table)[1];
}

const preview = await Preview.create(factory);

function shapesOf({ scene, bytes }, key, portrait) {
  preview.wear(bytes);
  preview.start({
    portrait,
    screen: key === "home_scene" ? "home" : "playing",
    playback: { paused: true, at: 0.3 },
  });
  preview.settle();
  preview.advance(2000);
  return scene.shapes(preview.trace());
}

const near = (first, second) => Math.abs(first - second) < 0.51;

const SCENES = [
  ["mixtape", "now_playing_scene"],
  ["turntable", "now_playing_scene"],
  ["cassette_player", "now_playing_scene"],
  ["capsule", "now_playing_scene"],
  ["capsule", "home_scene"],
];

for (const [theme, key] of SCENES) {
  for (const portrait of [false, true]) {
    test(`${theme} ${key}: shapes move as asked ${portrait ? "upright" : "sideways"}`, () => {
      const [first] = packed(key, [scriptIn(theme, key)]);
      const before = shapesOf(first, key, portrait);
      assert.ok(before.length > 0);
      const seen = new Set();
      const movers = before.filter(({ call, moves }) => moves && !seen.has(call) && seen.add(call));
      assert.ok(movers.length > 0);
      const target = ({ rect }) => ({ ...rect, x: rect.x + 3, y: rect.y - 2 });
      const made = packed(
        key,
        movers.map((shape) => first.scene.moved(shape, target(shape))),
      );
      movers.forEach((shape, index) => {
        const after = shapesOf(made[index], key, portrait);
        const others = (list) => list.filter(({ call }) => call !== shape.call).map(({ id, rect }) => [id, rect]);
        const now = after.find(({ id }) => id === shape.id);
        const what = `${shape.name} at ${first.scene.text(first.scene.outline.calls[shape.call].span)}`;
        assert.ok(now, what);
        assert.ok(near(now.rect.x, shape.rect.x + 3) && near(now.rect.y, shape.rect.y - 2), what);
        assert.ok(near(now.rect.width, shape.rect.width) && near(now.rect.height, shape.rect.height), what);
        assert.deepEqual(others(after), others(before), what);
      });
    });
  }
}

test("a box resizes from its left edge", () => {
  const [first] = packed("now_playing_scene", ["rect(x + 20, y + 30, width - 40, 50, #ffffff)\n"]);
  const [shape] = shapesOf(first, "now_playing_scene", false);
  const moved = first.scene.moved(shape, { x: 25, y: 30, width: 275, height: 50 });
  assert.equal(moved, "rect(x + 25, y + 30, width - 45, 50, #ffffff)\n");
});

test("a ring keeps its thickness when it grows", () => {
  const [first] = packed("now_playing_scene", ["ring(60 * 16 + 8, 60 * 16 + 8, 480, 400, #ffffff)\n"]);
  const [shape] = shapesOf(first, "now_playing_scene", false);
  const grown = { x: shape.rect.x, y: shape.rect.y, width: 70, height: 70 };
  const made = first.scene.moved(shape, grown);
  assert.match(made, /, 560, 480, #ffffff\)/);
});

test("moving together moves what the shape is measured from", () => {
  const script = "let cx = width > height ? 82 : 60\nlet qx = cx * 16 + 8\nring(qx, 968, 480, 0, #ffffff)\nrect(cx, 10, 5, 5, #ffffff)\n";
  const [first] = packed("now_playing_scene", [script]);
  const [ring] = shapesOf(first, "now_playing_scene", false);
  const moved = first.scene.moved(ring, { ...ring.rect, x: ring.rect.x + 4 }, true);
  assert.equal(moved, script.replace("? 82", "? 86"));
});

test("measuring from the right keeps the shape where it is", () => {
  const [first] = packed("now_playing_scene", ["rect(x + 20, y + 30, 40, 50, #ffffff)\n"]);
  const [shape] = shapesOf(first, "now_playing_scene", false);
  assert.equal(first.scene.pinned(shape, "x", "x + width"), "rect(x + width - 300, y + 30, 40, 50, #ffffff)\n");
  assert.equal(first.scene.pinned(shape, "x", ""), "rect(20, y + 30, 40, 50, #ffffff)\n");
});

test("a colour changes where it is named", () => {
  const [first] = packed("now_playing_scene", ["const INK = #102030\nrect(x, y, 9, 9, playing ? #ff0000 : INK)\n"]);
  const colours = first.scene.colours(0, 4);
  assert.deepEqual(colours.map(({ hex, name }) => [hex, name]), [["#ff0000", null], ["#102030", "INK"]]);
  assert.equal(first.scene.text(colours[1].span), "#102030");
});
