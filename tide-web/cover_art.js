(function (root) {
  "use strict";

  const node = typeof module !== "undefined" && module.exports;
  const { fnv32, pack } = node ? require("./bytes.js") : root.RipplBytes;
  const picture = node ? require("./picture.js") : root.RipplPicture;
  const { parseBlob } = node
    ? require("../third_party/music-metadata/music-metadata.js")
    : root.RipplMusicMetadata;

  const FULL = 112;
  const HALF = 56;
  const COVER_BYTES = 2 * (FULL * FULL + HALF * HALF);
  const ENOUGH = 4 * FULL;
  const TRACKS_TRIED = 4;
  const FRONT = "Cover (front)";
  const IN_A_TRACK = 1;
  const A_FILE = 2;
  const STEMS = ["cover", "folder", "front", "albumart"];
  const ART = /^(cover|folder|front|albumart)\.(jpg|jpeg|png)$/i;
  const encoder = new TextEncoder();

  const folderOf = (path) => path.slice(0, Math.max(0, path.lastIndexOf("/")));

  function stampOf(path, ...numbers) {
    const words = numbers.map((number) => number % 2 ** 32);
    return fnv32(pack("III", ...words), fnv32(encoder.encode(`/${path}`)));
  }

  async function pictureIn(file) {
    try {
      const { common } = await parseBlob(file, { duration: false });
      const all = common.picture ?? [];
      return (all.find(({ type }) => type === FRONT) ?? all[0])?.data ?? null;
    } catch {
      return null;
    }
  }

  async function imageIn(card, folder) {
    const images = (await card.list(folder))
      .filter(({ name, folder: inner }) => !inner && ART.test(name))
      .sort((first, second) => (first.name < second.name ? -1 : 1));
    const best = STEMS.map((stem) => images.find(({ name }) => name.toLowerCase().startsWith(`${stem}.`)));
    return best.find((image) => image) ?? null;
  }

  async function findArt(card, paths, dateOf) {
    for (const path of paths.slice(0, TRACKS_TRIED)) {
      const file = await card.file(path);
      const data = file && (await pictureIn(file));
      if (data?.length) {
        return { data, stamp: stampOf(path, file.size, data.length, IN_A_TRACK) };
      }
    }
    for (const folder of new Set(paths.map(folderOf))) {
      const image = await imageIn(card, folder);
      if (image) {
        const file = await image.handle.getFile();
        const path = folder ? `${folder}/${image.name}` : image.name;
        const data = new Uint8Array(await file.arrayBuffer());
        return { data, stamp: stampOf(path, file.size, dateOf(file.lastModified), A_FILE) };
      }
    }
    return null;
  }

  function scaled(square, size) {
    const { rgb } = picture.resized(square, size, size);
    const pixels = new Uint8Array(2 * size * size);
    for (let from = 0, to = 0; from < rgb.length; from += 3, to += 2) {
      const value = ((rgb[from] >> 3) << 11) | ((rgb[from + 1] >> 2) << 5) | (rgb[from + 2] >> 3);
      pixels[to] = value & 0xff;
      pixels[to + 1] = value >> 8;
    }
    return pixels;
  }

  async function coverOf(data, decode = picture.decode) {
    let image;
    try {
      image = await decode(data, ENOUGH);
    } catch {
      return null;
    }
    const side = Math.min(image.width, image.height);
    const [left, top] = [image.width, image.height].map((length) => Math.floor((length - side) / 2));
    const square = picture.cropped(image, left, top, side, side);
    const cover = new Uint8Array(COVER_BYTES);
    cover.set(scaled(square, FULL));
    cover.set(scaled(square, HALF), 2 * FULL * FULL);
    return cover;
  }

  const art = { COVER_BYTES, findArt, coverOf };
  root.RipplCoverArt = art;
  if (node) {
    module.exports = art;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
