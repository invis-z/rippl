import { test } from "node:test";
import assert from "node:assert/strict";
import { mkdtempSync, readFileSync, rmSync, utimesSync, writeFileSync } from "node:fs";
import { createRequire } from "node:module";
import { tmpdir } from "node:os";
import { join } from "node:path";

import { python } from "./beside_python.mjs";
import { FolderHandle } from "./fake_card.mjs";

const require = createRequire(import.meta.url);
const { Card, Job } = require("./card.js");
const { CardStore } = require("./card_store.js");
const { addCovers, albumsIn, rowsIn, tableOf, DATES } = require("./covers_card.js");

const TIDE = `
import sys
from pathlib import Path
from tide import covers, store, sync
from tide.actions import Job
from tide.card import Volume
from tide.kinds import DriveRoot
root = Path(given["root"])
drive = DriveRoot(root, Volume(given.get("kind", "exFAT"), "", "linux"))
def told():
    held = store.Store(drive.rippl)
    old = covers.CoversOnCard(held)
    rows = covers.decode_table(held.read_region(store.REGION_ALBUM_TABLE))
    keys = covers.album_keys(held.read_region(store.REGION_INDEX))
    return [[str(key), row.slot, row.stamp, row.favourite, (old.cover(key) or b"").hex()] for key, row in zip(keys, rows)]
`;

const MAKE = `${TIDE}
sys.path.insert(0, str(Path(sys.path[0]) / "tests"))
import io, shutil, struct
from mutagen import File
from mutagen.apev2 import APEBinaryValue, APEv2
from mutagen.asf import ASF, ASFByteArrayAttribute
from mutagen.flac import FLAC
from mutagen.id3 import APIC, TALB
from mutagen.mp4 import MP4, MP4Cover
from PIL import Image
from tide_fixture import TAGS, add_picture, flac_picture, ogg_picture
def painted(seed, size=(150, 130), kind="PNG"):
    data = io.BytesIO()
    pixels = bytes((x * seed + y * channel * 3) & 255 for y in range(size[1]) for x in range(size[0]) for channel in (1, 2, 3))
    Image.frombytes("RGB", size, pixels).save(data, kind)
    return data.getvalue()
def song(folder, name, source):
    path = root / folder / name
    path.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(TAGS / source, path)
    tags = File(path, easy=True)
    if name.endswith(".flac"):
        tags["album"], tags["albumartist"], tags["title"] = folder, "Tester", name
        tags.save()
    return path
front = song("Flac", "1.flac", "untagged.flac"); add_picture(front, painted(2), 4); add_picture(front, painted(3), 3)
second = song("Third", "3.flac", "untagged.flac"); add_picture(second, painted(5), 0)
[song("Third", name, "untagged.flac") for name in ("1.flac", "2.flac")]
late = song("Late", "5.flac", "untagged.flac"); add_picture(late, painted(6))
[song("Late", f"{number}.flac", "untagged.flac") for number in range(1, 5)]
for folder, names in {"Files": ("front.PNG", "Folder.jpg", "other.png"), "Late": ("cover.jpeg",)}.items():
    song(folder, "9.flac", "untagged.flac")
    for index, name in enumerate(names):
        (root / folder / name).write_bytes(painted(7 + index, (90, 200), "PNG" if name.lower().endswith("png") else "JPEG"))
broken = song("Broken", "1.flac", "untagged.flac"); add_picture(broken, b"not a picture")
song("Bare", "1.flac", "untagged.flac")
for name, image in (("a/tagged.ape", 11), ("b/tagged.wma", 12), ("c/tagged.ogg", 13), ("d/aac.m4a", 14), ("e/id3v24.mp3", 15),
                    ("f/tagged.dsf", 16), ("g/tagged.dff", 17), ("h/tagged.wav", 18)):
    path = root / name
    path.parent.mkdir()
    shutil.copyfile(TAGS / path.name, path)
    data = painted(image)
    if name.endswith("ape"):
        tags = APEv2(path); tags["Album"] = name; tags["Cover Art (Front)"] = APEBinaryValue(b"a.png\\0" + data); tags.save(path)
        continue
    file = File(path)
    if name.endswith("wma"):
        file["WM/AlbumTitle"] = name
        file["WM/Picture"] = ASFByteArrayAttribute(struct.pack("<BI", 3, len(data)) + "image/png\\0d\\0".encode("utf-16le") + data)
    elif name.endswith("ogg"):
        file["album"] = name
        file["metadata_block_picture"] = ogg_picture(data)
    elif name.endswith("m4a"):
        file["\\xa9alb"] = name
        file["covr"] = [MP4Cover(data, MP4Cover.FORMAT_PNG)]
    else:
        file.tags.delall("TALB"); file.tags.add(TALB(3, name)); file.tags.delall("APIC"); file.tags.add(APIC(3, "image/png", 3, "", data))
    file.save()
for number in range(given.get("more", 0)):
    path = song(f"More {number:03}", "1.flac", "untagged.flac"); add_picture(path, painted(20 + number, (40, 40)))
drive.rippl.mkdir()
sync.sync(Job(), drive, covers=False, eq=False)
print(json.dumps(len(told())))`;

const FITTED = `${TIDE}
job = Job()
sync.sync(job, drive, eq=False)
print(json.dumps([told(), next(step.detail for step in job.steps if step.name == sync.COVERS)]))`;

const pillow = async (data) => {
  const { width, height, rgb } = python(
    `
import io
from PIL import Image
image = Image.open(io.BytesIO(bytes.fromhex(given))).convert("RGB")
print(json.dumps({"width": image.width, "height": image.height, "rgb": image.tobytes().hex()}))`,
    Buffer.from(data).toString("hex"),
  );
  return { width, height, rgb: new Uint8Array(Buffer.from(rgb, "hex")) };
};

const flat = async (data) => ({ width: 1, height: 1, rgb: Uint8Array.of(data.length & 0xff, data.length >> 8, 0) });

function cardFor(context, given = {}) {
  const root = mkdtempSync(join(tmpdir(), "rippl-covers-"));
  context.after(() => rmSync(root, { recursive: true }));
  const albums = python(MAKE, { root, ...given });
  return { root, albums, open: () => Card.open(new FolderHandle(root)) };
}

const job = () => new Job({});
const manifestOf = (root) => readFileSync(join(root, ".rippl/manifest.bin"));

test("every cover is the one Tide makes, and Tide keeps them all", async (context) => {
  const { root, albums, open } = cardFor(context);
  const before = manifestOf(root);
  const { added, states, guessed, albums: counted } = await addCovers(await open(), job(), pillow);
  assert.equal(albums, 14);
  assert.deepEqual([counted, added, guessed], [albums, albums - 2, false]);
  assert.deepEqual(states.sort((first, second) => (first.name < second.name ? -1 : 1)), [
    { name: "Bare", state: "no picture" },
    { name: "Broken", state: "the picture can't be read" },
  ]);
  const [mine] = python(`${TIDE}\nprint(json.dumps([told()]))`, { root });
  const newer = manifestOf(root);
  const old = [0, 4096].find((at) => before.readUInt32LE(at + 8) + 1 === newer.readUInt32LE((at ^ 4096) + 8));
  assert.ok(newer.subarray(old, old + 4096).equals(before.subarray(old, old + 4096)));
  const [again, detail] = python(FITTED, { root });
  assert.match(detail, new RegExp(`^${albums - 2} covers \\(${albums - 2} kept\\)`));
  const plain = (rows) => rows.map(([key, , stamp, favourite, cover]) => [key, stamp, favourite, cover]);
  assert.deepEqual(plain(again), plain(mine));
  rmSync(join(root, ".rippl"), { recursive: true });
  const [fresh] = python(`from pathlib import Path\n(Path(given["root"]) / ".rippl").mkdir()\n${FITTED}`, { root });
  assert.deepEqual(plain(fresh), plain(mine));
});

test("only what's missing is added, over many segments, and nothing old moves", async (context) => {
  const { root, albums, open } = cardFor(context, { more: 290 });
  const work = job();
  let count = 0;
  const stopping = async (data) => {
    work.stopped = ++count === 140;
    return flat(data);
  };
  const first = await addCovers(await open(), work, stopping);
  assert.equal(first.added, 140);
  const card = await open();
  const halfway = await CardStore.open(card);
  assert.deepEqual([halfway.value(2), halfway.value(7) & 2, halfway.stream(halfway.value(1)).count], [140, 0, 2]);
  const old = readFileSync(join(root, ".rippl/covers/C0000.BIN"));
  const table = rowsIn(await halfway.readRegion(1));
  table[0].favourite = table[albums - 1].favourite = true;
  await halfway.replaceRegion(1, 1, tableOf(table));
  await halfway.commit();
  const second = await addCovers(await open(), job(), flat);
  assert.deepEqual([second.added, second.states.length], [albums - 140 - 1, 1]);
  assert.ok(readFileSync(join(root, ".rippl/covers/C0000.BIN")).equals(old));
  const [rows, detail] = python(FITTED, { root });
  assert.match(detail, new RegExp(`\\(${albums - 1} kept\\)`));
  assert.deepEqual([rows[0][3], rows[1][3], rows.at(-1)[3]], [true, false, true]);
  const third = await addCovers(await open(), job(), () => assert.fail("nothing to decode"));
  assert.equal(third.added, 0);
});

test("albums that share a cover keep their own favourites", async (context) => {
  const { albums, open } = cardFor(context);
  const store = await CardStore.open(await open());
  const table = rowsIn(await store.readRegion(1));
  table.forEach((row, rank) => {
    row.favourite = rank < albums && rank % 2 === 0;
  });
  await store.replaceRegion(1, 1, tableOf(table));
  await store.commit();
  await addCovers(await open(), job(), flat);
  const after = rowsIn(await (await CardStore.open(await open())).readRegion(1)).slice(0, albums);
  assert.deepEqual(after.map(({ favourite }) => favourite), after.map((_, rank) => rank % 2 === 0));
});

test("the library's flag for missing covers is cleared once all are looked at", async (context) => {
  const { open } = cardFor(context);
  const store = await CardStore.open(await open());
  store.setValue(7, 3);
  await store.commit();
  await addCovers(await open(), job(), flat);
  assert.equal((await CardStore.open(await open())).value(7), 1);
});

test("a card that fails leaves the library as it was", async (context) => {
  const { root, open } = cardFor(context);
  const before = manifestOf(root);
  const card = await open();
  const { write } = card;
  card.write = async (path, ...rest) => {
    if (path.includes("/covers/")) {
      throw new Error("the card is full");
    }
    return write.call(card, path, ...rest);
  };
  await assert.rejects(addCovers(card, job(), flat), /full/);
  assert.ok(manifestOf(root).equals(before));
});

test("a card without a library, or with a damaged one, is left alone", async (context) => {
  const { root, open } = cardFor(context);
  const manifest = manifestOf(root);
  writeFileSync(join(root, ".rippl/manifest.bin"), manifest.fill(9, 0, 8192));
  await assert.rejects(addCovers(await open(), job(), flat), /Let the player scan it first/);
  rmSync(join(root, ".rippl/manifest.bin"));
  await assert.rejects(addCovers(await open(), job(), flat), /Let the player scan it first/);
});

for (const [kind, moved, guessed] of [["FAT32", 0, false], ["exFAT", 5000, true]]) {
  test(`dates on ${kind} ${moved ? "that don't match say so" : "are recognised"}`, async (context) => {
    const { root, open } = cardFor(context, { kind });
    const file = join(root, "Files/Folder.jpg");
    if (moved) {
      const store = await CardStore.open(await open());
      const paths = albumsIn(await store.readRegion(0)).flatMap((album) => album.paths);
      paths.forEach((path) => utimesSync(join(root, path), 1e9 + moved, 1e9 + moved));
    }
    utimesSync(file, 1_700_000_001, 1_700_000_001);
    assert.equal((await addCovers(await open(), job(), flat)).guessed, guessed);
    const [rows, detail] = python(FITTED, { root, kind });
    assert.match(detail, new RegExp(`\\(${rows.length - 1} kept\\)`));
  });
}

test("FAT32's local time is worked out from the computer's offset", () => {
  assert.equal(DATES.fat(Date.UTC(2026, 1, 3, 4, 5, 7), -60), (((46 << 9) | (2 << 5) | 3) << 16 | (5 << 11) | (5 << 5) | 3) >>> 0);
  assert.equal(DATES.exfat(7999), 3);
});
