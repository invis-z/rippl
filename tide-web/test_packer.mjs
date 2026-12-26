import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync, readdirSync } from "node:fs";
import { createRequire } from "node:module";
import { fileURLToPath } from "node:url";

import { python, randomFrom } from "./beside_python.mjs";

const require = createRequire(import.meta.url);
const Packer = require("./packer.js");
const { pack, about, idFrom, namesIn, ThemeError } = require("./theme_pack.js");
const { findings } = require("./theme_checks.js");
const { compileScene, outline, SceneError } = require("./scene_compile.js");
const { resized, paletteOf, dithered } = require("./picture.js");
const { changed, read } = require("./theme_source.js");

const ROOT = fileURLToPath(new URL("../", import.meta.url));
const folders = ["assets/themes", "src/ui/include/ui", "src/np_faces/include/np_faces"];
const files = Object.fromEntries(
  folders.flatMap((folder) =>
    readdirSync(ROOT + folder)
      .filter((name) => /\.(toml|scene|def)$/.test(name))
      .map((name) => [`${folder}/${name}`, readFileSync(`${ROOT}${folder}/${name}`, "utf8")]),
  ),
);
const themes = Object.keys(files).flatMap((path) => /^assets\/themes\/(.*)\.toml$/.exec(path)?.[1] ?? []);
const source = (stem) => files[`assets/themes/${stem}.toml`];
const beside = new Map(
  Object.entries(files)
    .filter(([path]) => path.endsWith(".scene"))
    .map(([path, text]) => [path.replace(/^.*\//, ""), new TextEncoder().encode(text)]),
);
const hex = (bytes) => Buffer.from(bytes).toString("hex");

function packer(options) {
  const made = new Packer(files, options);
  made.setFiles(beside);
  return made;
}

for (const stem of themes) {
  test(`${stem} packs byte for byte as the build does`, () => {
    const { package: bytes, warnings } = packer().build(source(stem));
    const built = readFileSync(`${process.env.RIPPL_THEMES}/${stem}.rippltheme`);
    assert.equal(hex(bytes), hex(built));
    assert.deepEqual(warnings, []);
  });
}

const ODD = [
  null, true, false, -1, 0, 3, 40, 101, 300, "", "text", "#12345", "#a0b0c0", "all", "left", "Ünïcode ’", "a/b", "Ä & \"b\" \\", { de: "Ein Name", zh: "名" }, { en: "x" },
  [], ["top"], ["top", "left"], [1, 2], [1, 2, 3], ["..", "ff"], ["..", "f"], ["zz"], {}, { x: 1 }, { hide: true },
  { hide: false }, "let a = 1", { script: "end(" }, [{}], [{ name: "Ruby" }],
  [{ name: "Ruby", selection_background: "#102030", selection_top: "#000000", selection_shine: "#ffffff" }],
];

function places(value, path = []) {
  const inner = typeof value === "object" && value !== null
    ? Object.entries(value).flatMap(([key, part]) => places(part, [...path, key]))
    : [];
  return [path, ...inner];
}

function gentle(value, chance) {
  if (typeof value === "number") {
    return Math.max(0, value + chance(5) - 2);
  }
  if (typeof value === "boolean") {
    return !value;
  }
  return /^#/.test(value) ? `#${(chance(1 << 24) + (1 << 24)).toString(16).slice(1)}` : value;
}

function altered(theme, chance) {
  const copy = structuredClone(theme);
  for (let turn = chance(2); turn >= 0; turn--) {
    const all = places(copy).filter((path) => path.length > 0 && path.length < 4);
    const path = [...all[chance(all.length)]];
    if (chance(4) === 0) {
      path[path.length - 1] = "strange";
    }
    let holder = copy;
    for (const key of path.slice(0, -1)) {
      holder = holder[key];
    }
    if (typeof holder !== "object" || holder === null) {
      continue;
    }
    const value = chance(4) ? gentle(holder[path.at(-1)], chance) : ODD[chance(ODD.length)];
    if (value === null || value === undefined) {
      delete holder[path.at(-1)];
    } else {
      holder[path.at(-1)] = structuredClone(value);
    }
  }
  return JSON.parse(JSON.stringify(copy));
}

test("changed and broken themes give the same bytes or the same words as in Python", () => {
  const made = packer();
  const chance = randomFrom(7);
  const whole = themes.map((stem) => made.withScenes(read(source(stem)).theme));
  const extra = {
    id: "my-id", names: { de: "Meins", zh: "我的" }, home_art: false, now_playing_first: true, cover_flow: "dark", author: "Me", selection: "selection_flat",
    wallpaper: { palette: ["#000000", "#ff8800"], rows: ["0101", "1010"] },
    now_playing: { cover: { x: 4, y: 5, size: 60 }, title: { x: 80, y: 4, width: 90, align: "center" } },
    now_playing_portrait: { album: { hide: true } },
    icons: { chevron: ["..", "ff", "3f"] },
  };
  const tried = Array.from({ length: 1500 }, (_, index) =>
    altered(index % 2 ? { ...whole[index % whole.length], ...extra } : whole[index % whole.length], chance),
  );
  const expected = python(
    `
from pathlib import Path
import theme_pack
root = Path(given["root"])
form = theme_pack.format_of(root / "src/ui/include/ui")
base = theme_pack.read_source(root / "assets/themes/dark.toml")
said = []
for theme in given["themes"]:
    try:
        package = theme_pack.pack(theme, base, **form)
        found = [theme_pack.finding_text(*each) for each in theme_pack.findings(package, form["colors"], form["boxes"])]
        said.append([package.hex(), found])
    except theme_pack.ThemeError as error:
        said.append([str(error), []])
    except (AttributeError, TypeError, ValueError) as error:
        said.append(None)
print(json.dumps(said))`,
    { root: ROOT, themes: tried },
  );
  let packed = 0;
  tried.forEach((theme, index) => {
    if (expected[index] === null) {
      return;
    }
    let got;
    try {
      const bytes = pack(theme, made.base, made.form);
      got = [hex(bytes), findings(bytes, made.form).map(({ text }) => text)];
      packed++;
    } catch (error) {
      assert.ok(error instanceof ThemeError, `${error.stack}\n${JSON.stringify(theme).slice(0, 300)}`);
      got = [error.message, []];
    }
    assert.deepEqual(got, expected[index]);
  });
  assert.ok(packed > 200, String(packed));
  assert.ok(expected.filter((each) => each === null).length < 200);
});

test("a theme's id and names are found in its file", () => {
  const { package: bytes } = packer().build('name = "Nuit d\'été"\n[names]\nzh = "夏夜"\n');
  assert.deepEqual(about(bytes, "file"), {
    id: "nuit-d-ete",
    name: "Nuit d'été",
  });
  assert.deepEqual(namesIn(bytes), { en: "Nuit d'été", zh: "夏夜" });
  const old = new Uint8Array(48);
  old.set(new TextEncoder().encode("Cassette Player"), 24);
  assert.deepEqual([namesIn(old), about(old, "x").id, about(new Uint8Array(48), "My File").id], [{ en: "Cassette Player" }, "cassette-player", "my-file"]);
  assert.deepEqual(["磁带", "A".repeat(30), `${"a".repeat(22)} bc`].map(idFrom), ["theme", "a".repeat(23), "a".repeat(22)]);
});

test("scenes compile as in Python, whole, cut short and with parts swapped", () => {
  const { scenes } = packer().form;
  const chance = randomFrom(3);
  const scripts = [...beside.values()].map((bytes) => new TextDecoder().decode(bytes));
  const small = [
    "let a = 7 / -2 + 7 % -2\nlet b = -2147483648 / -1\nlet c = 1 << 33 >>> 1\nlet d = 99999999999 * 3",
    "const a = min(1, 2)\nlet b = a > 1 ? abs(0 - 4) : -5\nrepeat i from 0 to 3 { let c = i * b }",
    'let a = "ü\\n\\"" == "x"\nif wide && !(tick >= 3) || tick { let b = 40000 } else if tick { let c = -40000 }',
  ];
  const mixed = Array.from({ length: 600 }, () => {
    const words = scripts[chance(scripts.length)].split(/(\s+|[(),])/);
    const at = chance(words.length);
    if (chance(2)) {
      return words.slice(0, at).join("");
    }
    words[at] = [words[chance(words.length)], "", "~", "0x7fffffff", "-1", "if", "}", '"a'][chance(8)];
    return words.join("");
  });
  const tried = [...scripts, ...small, ...mixed];
  const expected = python(
    `
import scene_compile
names = scene_compile.definitions(given["folder"])
said = []
for script in given["scripts"]:
    try:
        code, strings = scene_compile.compile_scene(script, names)
        said.append([(code + strings).hex(), scene_compile.outline(script, names)])
    except scene_compile.SceneError as error:
        said.append([str(error), None])
print(json.dumps(said))`,
    { folder: `${ROOT}src/np_faces/include/np_faces`, scripts: tried },
  );
  tried.forEach((script, index) => {
    let got;
    try {
      const { code, strings } = compileScene(script, scenes);
      got = [hex(code) + hex(strings), JSON.parse(JSON.stringify(outline(script, scenes)))];
    } catch (error) {
      assert.ok(error instanceof SceneError, `${error.stack}\n${script}`);
      got = [error.message, null];
    }
    assert.deepEqual(got, expected[index], script);
  });
  assert.ok(expected.filter(([, whole]) => whole).length > 50);
});

function noise(width, height, seed) {
  const chance = randomFrom(seed);
  const rgb = Uint8Array.from({ length: 3 * width * height }, (_, at) => (at / 7 + chance(90)) & 0xff);
  return { width, height, rgb };
}

test("pictures are scaled as Pillow scales them", () => {
  const sizes = [[300, 200, 112, 112], [61, 47, 112, 112], [500, 500, 56, 56], [112, 90, 112, 56]];
  const tried = sizes.map(([width, height, wide, high], index) => ({ picture: noise(width, height, index + 1), wide, high }));
  const expected = python(
    `
from PIL import Image
print(json.dumps([Image.frombytes("RGB", (each["width"], each["height"]), bytes.fromhex(each["rgb"])).resize(
    (each["wide"], each["high"]), Image.Resampling.LANCZOS).tobytes().hex() for each in given]))`,
    tried.map(({ picture: { width, height, rgb }, wide, high }) => ({ width, height, rgb: hex(rgb), wide, high })),
  );
  tried.forEach(({ picture, wide, high }, index) => {
    assert.equal(hex(resized(picture, wide, high).rgb), expected[index]);
  });
});

test("a wallpaper keeps its colours, and few colours stay exact", () => {
  const picture = noise(64, 40, 5);
  const palette = paletteOf(picture, 16);
  const indexes = dithered(picture, palette);
  assert.equal(palette.length, 16);
  for (let channel = 0; channel < 3; channel++) {
    const mean = (of) => of.reduce((sum, value) => sum + value, 0) / of.length;
    const before = mean(Array.from(indexes, (_, at) => picture.rgb[3 * at + channel]));
    const after = mean(Array.from(indexes, (index) => palette[index][channel]));
    assert.ok(Math.abs(before - after) < 3);
  }
  const flat = { width: 2, height: 2, rgb: Uint8Array.from([255, 0, 0, 0, 0, 255, 255, 0, 0, 1, 2, 3]) };
  const exact = paletteOf(flat, 16);
  assert.deepEqual([...dithered(flat, exact)].flatMap((index) => exact[index]), [...flat.rgb]);
});

const ROSE = `name = "Rose"

[colors]
background = "#102030" # deep
`;

test("a picture is waited for, then drawn, and again when its dimming changes", async () => {
  let called = 0;
  const made = packer({ decode: async () => noise(400, 300, 9), ready: () => called++ });
  made.setFiles([["wall.png", new Uint8Array(3)]]);
  const paper = (dim) => `${ROSE}\n[wallpaper]\nimage = "wall.png"\ndim = ${dim}\n`;
  assert.ok(made.build(paper(0)).waiting);
  await new Promise((done) => setTimeout(done));
  assert.equal(called, 1);
  const [first, second] = [0, 60].map((dim) => made.build(paper(dim)));
  assert.equal(first.sizes.wallpaper, 1024 + 160 * 170);
  assert.notEqual(hex(first.package), hex(second.package));
});

test("a missing or damaged picture says so", async () => {
  const made = packer({ decode: () => Promise.reject(new Error()) });
  const paper = `${ROSE}\n[wallpaper]\nimage = "wall.png"\n`;
  assert.match(made.build(paper).error.text, /'wall.png' isn't beside the theme/);
  made.setFiles([["wall.png", new Uint8Array(3)]]);
  made.build(paper);
  await new Promise((done) => setTimeout(done));
  assert.match(made.build(paper).error.text, /can't be read/);
});

test("mistakes say where they are", () => {
  const made = packer();
  const { error, package: bytes } = made.build("name = \n");
  assert.equal(bytes, undefined);
  assert.deepEqual([error.source, error.line], ["toml", 1]);
  const scene = made.build(`${ROSE}\n[home_scene]\nscript = '''\nlet a = 1\nrect(1)\n'''\n`);
  assert.deepEqual([scene.error.source, scene.error.line], ["home_scene", 2]);
});

const edit = (path, value = null) => ({ path, value });

test("comments stay when a value changes, and no edits change nothing", () => {
  assert.equal(changed(ROSE, [edit(["colors", "background"], "#000000")]), ROSE.replace("#102030", "#000000"));
  assert.equal(changed(ROSE, []), ROSE);
  assert.equal(changed(ROSE, [edit(["spacing", "padding"]), edit(["selection"])]), ROSE);
});

test("tables are made and removed", () => {
  const text = changed(ROSE, [
    edit(["now_playing", "cover"], { x: 1, y: 2, size: 60 }),
    edit(["now_playing", "cover", "x"], 9),
  ]);
  assert.deepEqual({ ...read(text).theme.now_playing.cover }, { x: 9, y: 2, size: 60 });
  assert.ok(text.includes("[now_playing.cover]\n") && !text.includes("[now_playing]\n"));
  assert.equal(changed(text, [edit(["now_playing", "cover"])]), ROSE);
});

test("accents are a list of tables", () => {
  const text = changed(ROSE, [
    edit(["accents"], [{ name: "One" }, { name: "Two" }]),
    edit(["accents", 1, "name"], "Ruby"),
  ]);
  assert.equal(text.split("[[accents]]").length, 3);
  assert.equal(read(text).theme.accents[1].name, "Ruby");
  assert.equal(read(changed(text, [edit(["accents", 0])])).theme.accents[0].name, "Ruby");
});

test("scripts and icons are written on lines, first and changed", () => {
  for (const script of ["let a = 1\nrect(a, 0, 1, 1, #ffffff)\n", 'let b = "\\n" // it\'s\n', "a '''\nb\n"]) {
    for (const rows of [["..", "ff", "..", "ff", ".."], ["ff", "ff"]]) {
      const edits = [edit(["home_scene"], { script }), edit(["icons", "chevron"], rows)];
      const text = changed(ROSE, edits);
      const again = changed(text, [edit(["home_scene", "script"], `${script}// more\n`), edit(["icons", "chevron"], rows)]);
      assert.equal(read(text).theme.home_scene.script, script);
      assert.equal(read(again).theme.home_scene.script, `${script}// more\n`);
      assert.deepEqual([...read(again).theme.icons.chevron], rows);
      assert.ok(script.includes("'''") || text.includes(`'''\n${script}`));
      assert.ok(rows.length < 5 || text.includes('\n    "ff",\n'));
    }
  }
});

test("every theme of ours survives a change to each of its parts", () => {
  for (const stem of themes) {
    const text = source(stem);
    for (const path of places(read(text).theme).filter(({ length }) => length > 0)) {
      const keys = path.map((key) => (/^\d+$/.test(key) ? Number(key) : key));
      const value = keys.reduce((holder, key) => holder[key], read(text).theme);
      if (typeof value !== "string") {
        continue;
      }
      const wanted = structuredClone(JSON.parse(JSON.stringify(read(text).theme)));
      const holder = keys.slice(0, -1).reduce((inner, key) => inner[key], wanted);
      holder[keys.at(-1)] = "changed";
      const after = changed(text, [edit(keys, "changed")]);
      assert.deepEqual(JSON.parse(JSON.stringify(read(after).theme)), wanted, `${stem} ${keys.join(".")}`);
      const comments = (of) => of.split("\n").filter((line) => /^\s*#/.test(line)).length;
      assert.equal(comments(after), comments(text));
    }
  }
});
