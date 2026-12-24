(function (root) {
  "use strict";

  const MOST_STEM_BYTES = 23;
  const encoder = new TextEncoder();
  const decoder = new TextDecoder();

  function baseName(path) {
    return path.slice(path.lastIndexOf("/") + 1);
  }

  function stemOf(name) {
    return name.replace(/\.[^.]*$/, "");
  }

  function fileStem(name) {
    let stem = name
      .toLowerCase()
      .replace(/[^\p{L}\p{N}]+/gu, "_")
      .replace(/^_+|_+$/g, "");
    while (encoder.encode(stem).length > MOST_STEM_BYTES) {
      stem = stem.slice(0, -1);
    }
    return stem || "theme";
  }

  function expand(entries, unzip) {
    return entries.flatMap((entry) => {
      if (!/\.zip$/i.test(entry.name)) {
        return [entry];
      }
      return Object.entries(unzip(entry.bytes))
        .filter(([path, bytes]) => bytes.length > 0 && !path.endsWith("/"))
        .map(([path, bytes]) => ({ name: baseName(path), bytes }));
    });
  }

  function sort(entries) {
    const sources = entries.filter(({ name }) => /\.toml$/i.test(name));
    const packed = entries.filter(({ name }) => /\.rippltheme$/i.test(name));
    const beside = entries.filter(({ name }) => !/\.(toml|rippltheme|zip)$/i.test(name) && name[0] !== ".");
    return { sources, packed, beside: new Map(beside.map(({ name, bytes }) => [baseName(name), bytes])) };
  }

  function namesIn(theme) {
    const tables = ["now_playing_scene", "home_scene", "wallpaper", "wallpaper_portrait"];
    const names = tables.flatMap((key) => [theme[key]?.file, theme[key]?.image]);
    return new Set(names.filter((name) => typeof name === "string"));
  }

  function sourceFiles(stem, text, files, theme) {
    const used = namesIn(theme);
    const beside = [...files].filter(([name]) => used.has(name));
    return new Map([[`${stem}.toml`, encoder.encode(text)], ...beside]);
  }

  const file = { baseName, stemOf, fileStem, expand, sort, namesIn, sourceFiles, encoder, decoder };
  root.RipplThemeFile = file;
  if (typeof module !== "undefined" && module.exports) {
    module.exports = file;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
