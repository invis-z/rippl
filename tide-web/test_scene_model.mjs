import { test } from "node:test";
import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { readFileSync } from "node:fs";
import { createRequire } from "node:module";

const require = createRequire(import.meta.url);
const root = new URL("../", import.meta.url).pathname;
const { Preview } = require("./preview_host.js");
const Scene = require("./scene_model.js");
const { following, followIn, started, stopped, pausedIn } = require("./scene_follow.js");
const { insertAfter } = require("./scene_edit.js");
const { TEMPLATES } = require("./scene_shapes.js");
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

const PAIR = `const INK = #102030
let cx = width > height ? 80 : 60
rect(cx, y + 20, 30, 10, INK) // @Head
if playing {
    ring(cx * 16 + 8, (y + 60) * 16 + 8, 320, 0, #ff0000)  // @Head
}
rect(x + 5, y + 5, 9, 9, #00ff00) // a note
`;

test("several shapes move at once, also when they share what they're measured from", () => {
  const [first] = packed("now_playing_scene", [PAIR]);
  const shapes = shapesOf(first, "now_playing_scene", false).filter(({ call }) => call !== 1);
  const apart = packed("now_playing_scene", [
    first.scene.movedAll(shapes, 7, 3),
    first.scene.movedAll(shapes, 7, 3, true),
  ]);
  for (const made of apart) {
    const after = shapesOf(made, "now_playing_scene", false).filter(({ call }) => call !== 1);
    after.forEach(({ rect }, index) => {
      assert.ok(near(rect.x, shapes[index].rect.x + 7) && near(rect.y, shapes[index].rect.y + 3));
    });
  }
});

test("a group is a note behind its shapes, and goes with them", () => {
  const [{ scene }] = packed("now_playing_scene", [PAIR]);
  assert.deepEqual([scene.groupOf(0), scene.groupOf(2)], [{ name: "Head", calls: [0, 1] }, null]);
  assert.equal(scene.freeName(), "Group 1");
  const plain = scene.groupedAs([0, 1], null);
  assert.ok(!plain.includes("@"));
  const [{ scene: bare }] = packed("now_playing_scene", [plain]);
  assert.deepEqual(bare.groupedAs([0, 1], "Head").match(/@Head/g).length, 2);
  const noted = scene.groupedAs([2], "Other");
  assert.equal(noted, PAIR.replace("// a note", "// a note @Other"));
  const [{ scene: other }] = packed("now_playing_scene", [noted]);
  assert.deepEqual([other.groupOf(2).name, other.groupedAs([2], null)], ["Other", PAIR]);
  const [{ scene: tight }] = packed("now_playing_scene", ["if playing { rect(x, y, 9, 9, #000000) }\n"]);
  const [{ scene: open }] = packed("now_playing_scene", [tight.groupedAs([0], "One")]);
  assert.equal(open.groupOf(0).name, "One");
  assert.equal(scene.without([0, 2]), PAIR.replace("rect(cx, y + 20, 30, 10, INK) // @Head\n", "").replace("rect(x + 5, y + 5, 9, 9, #00ff00) // a note\n", ""));
});

test("pasted shapes bring what they need, and a group of their own", () => {
  const other = "rect(x, y, width, height, #000000)\nrepeat step from 0 to 2 {\n    let cx = step\n    rect(cx, 0, 4, 4, #ffffff)\n}\n";
  const [first, second] = packed("now_playing_scene", [PAIR, other]);
  const { look } = shapesOf(first, "now_playing_scene", false)[0];
  const clip = { scene: first.scene, calls: [1, 0], look };
  const here = first.scene.pasted(first.scene.outline.calls[0].span[1], clip, 8);
  assert.equal(
    here.source.slice(here.start, here.end),
    "rect(cx + 8, y + 28, 30, 10, INK) // @Head 2\nring(cx * 16 + 136, (y + 60) * 16 + 136, 320, 0, #ff0000) // @Head 2",
  );
  assert.ok(here.source.includes("INK) // @Head\nrect(cx + 8"));
  const there = second.scene.pasted(null, clip, 0);
  const wanted = "const INK = #102030\nlet cx = width > height ? 80 : 60\nrect(cx, y + 20, 30, 10, INK) // @Head\n";
  assert.ok(there.source.startsWith(other + wanted), there.source);
  const [made, again] = packed("now_playing_scene", [there.source, here.source]);
  assert.equal(shapesOf(made, "now_playing_scene", false).filter(({ name }) => name === "ring").length, 1);
  assert.equal(again.scene.groupOf(1).name, "Head 2");
});

test("following the music is written as a script would, and read back", () => {
  const cases = [
    ["30", "loudness", 26, "30 + loudness(0) * 26 / 255"],
    ["x + 20", "position", 30, "x + 20 + progress(30)"],
    ["a ? 1 : 2", "volume", 9, "(a ? 1 : 2) + volume_width(9)"],
    ["0", "turning", 3, "tick * 3"],
    ["4 + loudness(0) * 26 / 255", "playing", 5, "playing ? 9 : 4"],
    ["x + 4", "playing", 5, "x + 4 + (playing ? 5 : 0)"],
  ];
  for (const [code, key, amount, wanted] of cases) {
    assert.equal(following(code, key, amount), wanted);
    const { key: found, amount: much } = followIn(wanted);
    assert.deepEqual([found, much], [key, amount]);
  }
  const plain = ["x + 20 + progress(30)", "tick * 3", "4 + loudness(0) * 26 / 255", "playing ? 30 : 4"];
  assert.deepEqual(plain.map(stopped), ["x + 20", "0", "30", "30"]);
  assert.equal(started("30", "loudness"), "4 + loudness(0) * 26 / 255");
  assert.deepEqual(["progress(w)", "loudness(1) * 9 / 255", "12", "a +"].map(followIn), [null, null, null, null]);
  assert.deepEqual([pausedIn("playing ? #ff0000 : INK"), pausedIn("INK")], [{ playing: "#ff0000" }, null]);
});

test("a shape that follows the music still moves and tells its numbers", () => {
  const [first] = packed("now_playing_scene", ["rect(x + 20, y + 30, 40, 4 + progress(100), #ffffff)\n"]);
  const [shape] = shapesOf(first, "now_playing_scene", false);
  assert.ok(near(shape.rect.height, 34));
  const control = first.scene.controls(shape).find(({ title }) => title === "height");
  assert.deepEqual([control.kind, control.key, control.amount, control.value], ["follow", "position", 100, 4]);
  assert.ok(first.scene.moved(shape, { ...shape.rect, x: 25 }).startsWith("rect(x + 25, y + 30, 40, 4 + progress(100)"));
});

test("every shape in the Add menu can be drawn, inside a loop too", () => {
  const start = "repeat step from 0 to 1 {\n    rect(x, y, 9, 9, #000000) // @A\n}\n";
  const at = start.indexOf(")", start.indexOf("rect")) + 1;
  const scripts = TEMPLATES.flatMap(({ code }) => [`${code}\n`, insertAfter(start, at, code).source]);
  packed("now_playing_scene", scripts).forEach((made, index) => {
    assert.ok(shapesOf(made, "now_playing_scene", false).length > 0, scripts[index]);
  });
  const bars = TEMPLATES.find(({ title }) => title === "Loudness bars").code;
  const { source, end } = insertAfter(start, at, bars);
  assert.ok(source.slice(0, end).endsWith("\n    }"));
});
