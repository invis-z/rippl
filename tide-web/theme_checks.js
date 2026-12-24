(function (root) {
  "use strict";

  const node = typeof module !== "undefined" && module.exports;
  const { viewOf } = node ? require("./bytes.js") : root.RipplBytes;
  const pack = node ? require("./theme_pack.js") : root.RipplThemePack;

  const MOST_CONTRAST = 21;
  const CHECKS = [
    { kind: "pair", color: "text", on: "background", floor: 4.5, what: "List text" },
    { kind: "pair", color: "text_secondary", on: "background", floor: 3, what: "Secondary text" },
    { kind: "pair", color: "text_tertiary", on: "background", floor: 2.5, what: "Faint text" },
    { kind: "pair", color: "chevron", on: "background", floor: 2, what: "Row arrows" },
    { kind: "on_box", color: "danger", box: "header", floor: 2.5, what: "The low battery colour on the header" },
    { kind: "on_box", color: "success", box: "header", floor: 2.5, what: "The charging colour on the header" },
    { kind: "pair", color: "success", on: "background", floor: 3, what: "The charging colour" },
    { kind: "ink", box: "", floor: 3, what: "Text on the selected row" },
    { kind: "ink", box: "header", floor: 4.5, what: "The title on the header" },
    { kind: "ink", box: "toast", floor: 4.5, what: "Text on a toast" },
    { kind: "ink", box: "section", floor: 4.5, what: "The fast-scroll letter" },
    { kind: "fills", box: "progress_fill", on: "progress_track", floor: 2, what: "The progress bar on its track" },
    { kind: "wallpaper", color: "text", share: 10, floor: 3, what: "List text over the wallpaper" },
    { kind: "stage", color: "text", floor: 4.5, what: "The album on Cover Flow" },
    { kind: "stage", color: "text_secondary", floor: 3, what: "The artist on Cover Flow" },
  ];

  function channelLight(value, bits) {
    const wide = ((value << (8 - bits)) | (value >> (2 * bits - 8))) / 255;
    return wide <= 0.04045 ? wide / 12.92 : ((wide + 0.055) / 1.055) ** 2.4;
  }

  function luminance(color) {
    return (
      0.2126 * channelLight(color >> 11, 5) +
      0.7152 * channelLight((color >> 5) & 0x3f, 6) +
      0.0722 * channelLight(color & 0x1f, 5)
    );
  }

  function contrast(first, second) {
    const [one, other] = [luminance(first), luminance(second)];
    return (Math.max(one, other) + 0.05) / (Math.min(one, other) + 0.05);
  }

  function assetsOf(bytes) {
    const view = viewOf(bytes);
    const header = view.getUint16(6, true);
    if (header < pack.ASSET_HEADER_SIZE) {
      return [];
    }
    const at = pack.CHECKED_FROM;
    const colors = view.getUint16(at, true);
    const boxes = view.getUint16(at + 2, true);
    const [boxSize, , spaces] = bytes.subarray(at + 4, at + 7);
    const [count, sideways, upright, accents] = bytes.subarray(pack.HEADER_SIZE, pack.HEADER_SIZE + 4);
    const table =
      header + 2 * colors + boxes * boxSize + spaces + pack.LAYOUT_BOX_SIZE * (sideways + upright) +
      pack.ACCENT_SIZE * accents;
    return Array.from({ length: count }, (_, index) => {
      const entry = table + pack.ASSET_ENTRY_SIZE * index;
      return {
        kind: bytes[entry],
        flags: bytes[entry + 1],
        first: view.getUint16(entry + 2, true),
        second: view.getUint16(entry + 4, true),
        offset: view.getUint32(entry + 8, true),
      };
    });
  }

  function sizes(bytes) {
    const found = { head: viewOf(bytes).getUint32(8, true), file: bytes.length, scenes: 0, wallpaper: 0 };
    for (const { kind, flags, first, second } of assetsOf(bytes)) {
      if (kind < pack.WALLPAPERS.length) {
        found.wallpaper = Math.max(found.wallpaper, pack.assetMemory(first, second));
      } else if (pack.SCENES.some(({ code }) => code === kind)) {
        const chrome = flags & pack.SCENE_CHROME ? pack.CHROME_BYTES : 0;
        found.scenes += Math.ceil((chrome + first + second) / 4) * 4;
      }
    }
    return found;
  }

  function wallpapersOf(bytes) {
    const view = viewOf(bytes);
    return assetsOf(bytes)
      .filter(({ kind }) => kind < pack.WALLPAPERS.length)
      .map(({ first, second, offset }) => {
        const counts = new Array(pack.PALETTE_COLORS).fill(0);
        const pixels = offset + 2 * pack.PALETTE_COLORS;
        for (const pair of bytes.subarray(pixels, pixels + (first / 2) * second)) {
          counts[pair >> 4]++;
          counts[pair & 0x0f]++;
        }
        return { palette: counts.map((_, index) => view.getUint16(offset + 2 * index, true)), counts };
      });
  }

  function wallpaperContrast(color, wallpapers, share) {
    return wallpapers.reduce((lowest, { palette, counts }) => {
      const whole = counts.reduce((sum, count) => sum + count, 0);
      const ranked = palette
        .map((shade, index) => ({ ratio: contrast(color, shade), count: counts[index] }))
        .filter(({ count }) => count > 0)
        .sort((first, second) => first.ratio - second.ratio);
      let covered = 0;
      const reached = ranked.find(({ count }) => (covered += count) > (whole * share) / 100);
      return Math.min(lowest, reached?.ratio ?? lowest);
    }, MOST_CONTRAST);
  }

  function findings(bytes, { colors, boxes }) {
    const view = viewOf(bytes);
    const header = view.getUint16(6, true);
    const values = colors.map((_, index) => view.getUint16(header + 2 * index, true));
    const byName = Object.fromEntries(colors.map((name, index) => [name, values[index]]));
    const boxSize = bytes[pack.CHECKED_FROM + 4];
    const rowOf = (name) => {
      const index = name ? boxes.indexOf(name) : bytes[pack.CHECKED_FROM + 5];
      const at = header + 2 * colors.length + index * boxSize;
      return bytes.subarray(at, at + boxSize);
    };
    const dark = header >= pack.ASSET_HEADER_SIZE && bytes[pack.HEADER_SIZE + 4] & pack.FLAG_DARK_COVER_FLOW;
    const fills = (name) => [...rowOf(name).subarray(0, 2)].map((index) => values[index]);
    const lowest = {
      pair: ({ color, on }) => contrast(byName[color], byName[on]),
      on_box: ({ color, box }) => Math.min(...fills(box).map((fill) => contrast(byName[color], fill))),
      ink: ({ box }) => Math.min(...fills(box).map((fill) => contrast(values[rowOf(box)[4]], fill))),
      fills: ({ box, on }) => contrast(fills(box)[0], fills(on)[0]),
      wallpaper: ({ color, share }) => wallpaperContrast(byName[color], wallpapersOf(bytes), share),
      stage: ({ color }) => (dark ? MOST_CONTRAST : contrast(byName[color], 0)),
    };
    return CHECKS.flatMap((check) => {
      const ratio = lowest[check.kind](check);
      return ratio < check.floor
        ? [{ text: `${check.what}: contrast ${ratio.toFixed(1)}, below ${check.floor.toFixed(1)}`, check }]
        : [];
    });
  }

  const checks = { sizes, findings };
  root.RipplThemeChecks = checks;
  if (node) {
    module.exports = checks;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
