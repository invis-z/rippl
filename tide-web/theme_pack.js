(function (root) {
  "use strict";

  const node = typeof module !== "undefined" && module.exports;
  const { crc32, join, pack: packed, viewOf } = node ? require("./bytes.js") : root.RipplBytes;
  const { SceneError, definitions, entries, rgb565, quoted, compileScene } = node
    ? require("./scene_compile.js")
    : root.RipplSceneCompile;

  const VERSION = 1;
  const HEADER_SIZE = 48;
  const ASSET_HEADER_SIZE = 56;
  const CHECKED_FROM = 16;
  const ID_SIZE = 24;
  const MOST_NAME_BYTES = 63;
  const NAMES_MAGIC = "RPTN";
  const NAMES_END = 8;
  const THEME_ID = /^[a-z0-9]+(-[a-z0-9]+)*$/;
  const LANGUAGE_CODE = /^[a-z]{2}$/;
  const UNFIT_IN_NAMES = /[\x00-\x1f/]/;
  const MAX_SIZE = 3072;
  const BOX_SIZE = 12;
  const OPAQUE = 15;
  const MAX_RADIUS = 32;
  const EDGES = { top: 1, bottom: 2, left: 4, right: 8 };
  const ALL_EDGES = 15;
  const BOX_KEYS = [
    "fill", "border", "shine", "ink", "border_width", "border_edges", "shine_height", "inset", "radius",
    "opacity",
  ];
  const THEME_KEYS = [
    "id", "name", "names", "author", "adapted_from", "description", "selection", "colors", "boxes", "spacing", "icons",
    "wallpaper", "wallpaper_portrait", "now_playing", "now_playing_portrait", "accents", "cover_flow",
    "now_playing_scene", "home_art", "now_playing_first", "home_scene",
  ];
  const LAYOUTS = ["now_playing", "now_playing_portrait"];
  const LAYOUT_KEYS = ["x", "y", "width", "height", "align", "hide"];
  const LAYOUT_COVER_KEYS = ["x", "y", "size", "hide"];
  const LAYOUT_BOX = "hhHBB";
  const LAYOUT_BOX_SIZE = 8;
  const LAYOUT_REACH = 320;
  const LAYOUT_MOST_COVER = 170;
  const LAYOUT_UNSET = 0xff;
  const ALIGNS = ["left", "center", "right"];
  const WALLPAPERS = [
    { key: "wallpaper", width: 320, height: 170 },
    { key: "wallpaper_portrait", width: 170, height: 320 },
  ];
  const WALLPAPER_KEYS = ["image", "dim", "palette", "rows"];
  const MOST_DIM = 90;
  const ACCENT_KEYS = ["selection_background", "selection_top", "selection_shine"];
  const ACCENT_NAMES = ["blue", "red", "orange", "green", "teal", "purple", "pink", "graphite"];
  const ACCENT_NAME_SIZE = 13;
  const ACCENT_SIZE = 7 + ACCENT_NAME_SIZE;
  const MOST_ACCENTS = 8;
  const CUSTOM_ACCENT = 0xff;
  const COVER_FLOW_STYLES = ["theme", "dark"];
  const SCENES = [
    { key: "now_playing_scene", code: 2, source: 4, design: 5 },
    { key: "home_scene", code: 3, source: 6, design: 7 },
  ];
  const SCENE_KEYS = ["script", "file", "chrome", "design", "whole_screen", "smooth", "landscape"];
  const SCENE_MOST_BYTES = 6100;
  const SCENE_FLAGS = { whole_screen: 2, smooth: 4, landscape: 8 };
  const SCENE_CHROME = 1;
  const CHROME_BYTES = 32;
  const FLAG_DARK_COVER_FLOW = 1;
  const FLAG_NO_HOME_ART = 2;
  const FLAG_NOW_PLAYING_FIRST = 4;
  const ASSET_ENTRY_SIZE = 16;
  const ASSET_MEMORY = 28224;
  const WALLPAPER_PAIR_BYTES = 1024;
  const PALETTE_COLORS = 16;
  const HEX_DIGITS = "0123456789abcdef";
  const ICON_LEVELS = ".123456789abcdef";
  const ICON_PAIRS = [["battery", "battery_level"], ["battery_large", "battery_level_large"]];
  const CREDIT_LIMITS = { author: 40, adapted_from: 40, description: 120 };
  const HEX_COLOR = /^#[0-9a-fA-F]{6}$/;
  const UNPRINTABLE = /[\p{C}\p{Zl}\p{Zp}]|(?! )\p{Zs}/u;

  const encoder = new TextEncoder();
  const isText = (value) => typeof value === "string";
  const isTable = (value) =>
    typeof value === "object" && value !== null && !Array.isArray(value) && !(value instanceof Date);
  const own = (table, key) => (Object.hasOwn(table, key) ? table[key] : undefined);
  const thousands = (value) => value.toLocaleString("en-US");

  class ThemeError extends Error {}

  function shown(value) {
    if (isText(value)) {
      return quoted(value);
    }
    if (Array.isArray(value)) {
      return `[${value.map(shown).join(", ")}]`;
    }
    if (isTable(value)) {
      return `{${Object.entries(value).map((pair) => pair.map(shown).join(": ")).join(", ")}}`;
    }
    return typeof value === "boolean" ? (value ? "True" : "False") : String(value);
  }

  function unknownIn(table, known) {
    return isTable(table)
      ? Object.keys(table).filter((key) => !known.includes(key)).sort()
      : ["it"];
  }

  function formatOf(files) {
    const sized = (match) => [match[0], Number(match[1]), Number(match[2])];
    return {
      colors: entries(files.colors, /^THEME_COLOR\(\w+,\s*(\w+)\)\s*$/).flat(),
      boxes: entries(files.boxes, /^THEME_BOX\(\w+,\s*(\w+)\)\s*$/).flat(),
      spacing: entries(files.spacing, /^THEME_SPACING\(\w+,\s*(\w+),\s*(\d+),\s*(\d+)\)\s*$/)
        .map(sized)
        .map(([name, least, most]) => ({ name, least, most })),
      icons: entries(files.icons, /^THEME_ICON\(\w+,\s*(\w+),\s*(\d+),\s*(\d+)\)\s*$/)
        .map(sized)
        .map(([name, width, height]) => ({ name, width, height })),
      layout: entries(files.layout, /^THEME_LAYOUT\(\w+,\s*(\w+),\s*(\d+)\)\s*$/).map(
        ([name, height]) => ({ name, height: Number(height) }),
      ),
      scenes: definitions(files.scenes),
    };
  }

  function shade(text, where) {
    if (!isText(text) || !HEX_COLOR.test(text)) {
      throw new ThemeError(`${where}: ${shown(text)} is not a colour like #1a2b3c`);
    }
    return rgb565(text);
  }

  function colorId(name, colors, where) {
    if (!colors.includes(name)) {
      throw new ThemeError(`${where}: ${shown(name)} is not a colour name`);
    }
    return colors.indexOf(name);
  }

  function smallNumber(value, where) {
    if (!Number.isInteger(value) || value < 0 || value > 255) {
      throw new ThemeError(`${where}: ${shown(value)} is not a whole number from 0 to 255`);
    }
    return value;
  }

  function edgesOf(value, where) {
    if (value === "all") {
      return ALL_EDGES;
    }
    if (!Array.isArray(value) || value.some((edge) => !Object.hasOwn(EDGES, edge))) {
      throw new ThemeError(`${where}: use "all" or a list of top, bottom, left, right`);
    }
    return value.reduce((edges, edge) => edges | EDGES[edge], 0);
  }

  function boxBytes(table, colors, where) {
    const unknown = unknownIn(table, BOX_KEYS);
    if (unknown.length > 0) {
      throw new ThemeError(`${where}: ${unknown.join(", ")} is not something a box has`);
    }
    const fill = own(table, "fill") ?? colors[0];
    const pair = Array.isArray(fill) ? fill : [fill, fill];
    if (pair.length !== 2) {
      throw new ThemeError(`${where}: fill is one colour name, or [top, bottom]`);
    }
    const named = [...pair, ...["border", "shine", "ink"].map((key) => own(table, key) ?? colors[0])].map(
      (name) => colorId(name, colors, where),
    );
    const [width, shine] = ["border_width", "shine_height"].map((key) =>
      smallNumber(own(table, key) ?? 0, where),
    );
    const edges = edgesOf(own(table, "border_edges") ?? (width ? "all" : []), where);
    const inset = own(table, "inset") ?? [0, 0];
    if (!Array.isArray(inset) || inset.length !== 2) {
      throw new ThemeError(`${where}: inset is [across, down]`);
    }
    const margins = inset.map((part) => smallNumber(part, where));
    const radius = smallNumber(own(table, "radius") ?? 0, where);
    if (radius > MAX_RADIUS) {
      throw new ThemeError(`${where}: a radius may be at most ${MAX_RADIUS}`);
    }
    const opacity = own(table, "opacity") ?? 100;
    if (!Number.isInteger(opacity) || opacity < 0 || opacity > 100) {
      throw new ThemeError(`${where}: opacity is a percentage from 0 to 100`);
    }
    const clear = OPAQUE - Math.floor((opacity * OPAQUE + 50) / 100);
    return Uint8Array.from([...named, width, edges, shine, ...margins, radius, clear]);
  }

  function spacingBytes(table, spacing, where) {
    const unknown = unknownIn(table, spacing.map(({ name }) => name));
    if (unknown.length > 0) {
      throw new ThemeError(`${where}: ${unknown.join(", ")} is not a spacing name`);
    }
    return Uint8Array.from(spacing, ({ name, least, most }) => {
      const value = own(table, name);
      if (value !== undefined && !(Number.isInteger(value) && value >= least && value <= most)) {
        throw new ThemeError(`${where}: ${name} must be a whole number from ${least} to ${most}`);
      }
      return value === undefined ? 0 : value + 1;
    });
  }

  function nibbles(values) {
    return Uint8Array.from({ length: values.length / 2 }, (_, at) => (values[2 * at] << 4) | values[2 * at + 1]);
  }

  function iconMask(rows, limit, where) {
    if (!Array.isArray(rows) || rows.length === 0 || !rows.every(isText)) {
      throw new ThemeError(`${where}: an icon is a list of rows of text`);
    }
    const marks = rows.map((row) => [...row.toLowerCase()]);
    const width = marks[0].length;
    if (width === 0 || marks.some((row) => row.length !== width)) {
      throw new ThemeError(`${where}: every row needs the same length`);
    }
    if (width > limit.width || rows.length > limit.height) {
      throw new ThemeError(`${where}: at most ${limit.width} wide and ${limit.height} high`);
    }
    const levels = marks.flatMap((row) => {
      const found = row.map((mark) => (mark === "0" ? 0 : ICON_LEVELS.indexOf(mark)));
      return width % 2 ? [...found, 0] : found;
    });
    if (levels.includes(-1)) {
      throw new ThemeError(`${where}: a row is made of . and 1-9, a-f, from clear to solid`);
    }
    return { width, height: rows.length, bytes: nibbles(levels) };
  }

  function iconSection(table, icons, where) {
    const unknown = unknownIn(table, icons.map(({ name }) => name));
    if (unknown.length > 0) {
      throw new ThemeError(`${where}: ${unknown.join(", ")} is not an icon name`);
    }
    const masks = icons.map((icon) =>
      Object.hasOwn(table, icon.name) ? iconMask(table[icon.name], icon, `${where}: icon ${icon.name}`) : null,
    );
    const sizeOf = (wanted) => {
      const mask = masks[icons.findIndex(({ name }) => name === wanted)];
      return mask ? `${mask.width}x${mask.height}` : "";
    };
    for (const [frame, level] of ICON_PAIRS) {
      if (sizeOf(frame) !== sizeOf(level)) {
        throw new ThemeError(`${where}: ${frame} and ${level} go together, at one size`);
      }
    }
    const count = masks.findLastIndex((mask) => mask !== null) + 1;
    let at = 0;
    const heads = masks.slice(0, count).map((mask) => {
      const head = mask ? packed("BBH", mask.width, mask.height, at) : packed("BBH", 0, 0, 0);
      at += mask?.bytes.length ?? 0;
      return head;
    });
    return { count, bytes: join([...heads, ...masks.flatMap((mask) => (mask ? [mask.bytes] : []))]) };
  }

  function idFrom(name) {
    const plain = name.normalize("NFKD").replace(/[^\x00-\x7f]/g, "").toLowerCase();
    const short = plain.replace(/[^a-z0-9]+/g, "-").replace(/^-+|-+$/g, "").slice(0, ID_SIZE - 1);
    return short.replace(/-+$/, "") || "theme";
  }

  function fits(name) {
    const size = encoder.encode(name).length;
    return size > 0 && size <= MOST_NAME_BYTES && !UNFIT_IN_NAMES.test(name);
  }

  function checkedName(name, what, where) {
    if (!isText(name) || !fits(name)) {
      throw new ThemeError(`${where}: ${what} needs 1 to ${MOST_NAME_BYTES} bytes of UTF-8, without / or line breaks`);
    }
    return name;
  }

  function namesOf(theme, where) {
    const names = { en: checkedName(own(theme, "name"), "the name", where) };
    const others = ownTable(theme, "names", where);
    for (const code of Object.keys(others).sort()) {
      if (!LANGUAGE_CODE.test(code) || code === "en") {
        throw new ThemeError(`${where}: names has ${quoted(code)}, not the code of another language, like de`);
      }
      names[code] = checkedName(others[code], `the name for ${code}`, where);
    }
    return names;
  }

  function idBytes(theme, where) {
    const given = own(theme, "id") ?? idFrom(own(theme, "name"));
    if (typeof given !== "string" || given.length >= ID_SIZE || !THEME_ID.test(given)) {
      throw new ThemeError(
        `${where}: the id needs 1 to ${ID_SIZE - 1} small letters and digits, with - between words`,
      );
    }
    return join([encoder.encode(given), new Uint8Array(ID_SIZE - given.length)]);
  }

  function namesSection(names) {
    const text = encoder.encode(JSON.stringify(names));
    return join([text, packed("I", text.length), encoder.encode(NAMES_MAGIC)]);
  }

  function checkKeys(theme, where) {
    const unknown = unknownIn(theme, THEME_KEYS);
    if (unknown.length > 0) {
      throw new ThemeError(`${where}: unknown entries: ${unknown.join(", ")}`);
    }
    for (const [key, most] of Object.entries(CREDIT_LIMITS)) {
      const value = own(theme, key) ?? "";
      if (!isText(value) || [...value].length > most || UNPRINTABLE.test(value)) {
        throw new ThemeError(`${where}: ${key} is one line of at most ${most} characters`);
      }
    }
  }

  function ownTable(theme, key, where) {
    const table = own(theme, key) ?? {};
    if (!isTable(table)) {
      throw new ThemeError(`${where}: ${key} is a table of names and values`);
    }
    return table;
  }

  function merged(base, theme, key, known, where) {
    const mine = ownTable(theme, key, where);
    const strange = Object.keys(mine).find((name) => !known.includes(name));
    if (strange !== undefined) {
      throw new ThemeError(`${where}: ${quoted(strange)} is not one of the ${key}`);
    }
    const table = { ...own(base, key), ...mine };
    const missing = known.filter((name) => !Object.hasOwn(table, name));
    if (missing.length > 0) {
      throw new ThemeError(`${where}: no value for ${key} ${missing.join(", ")}`);
    }
    return table;
  }

  function wallpaperSection(table, limit, where) {
    if (unknownIn(table, WALLPAPER_KEYS).length > 0) {
      throw new ThemeError(`${where}: a wallpaper has an image, or a palette and rows`);
    }
    const { palette, rows } = table;
    if (!Array.isArray(palette) || palette.length < 1 || palette.length > PALETTE_COLORS) {
      throw new ThemeError(`${where}: the palette is a list of 1 to ${PALETTE_COLORS} colours`);
    }
    if (!Array.isArray(rows) || rows.length === 0 || !rows.every(isText)) {
      throw new ThemeError(`${where}: rows is a list of rows of text`);
    }
    const width = rows[0].length;
    if (width < 2 || width % 2 || rows.some((row) => row.length !== width)) {
      throw new ThemeError(`${where}: every row needs the same, even length`);
    }
    if (width > limit.width || rows.length > limit.height) {
      throw new ThemeError(`${where}: at most ${limit.width} wide and ${limit.height} high`);
    }
    const shades = Array.from({ length: PALETTE_COLORS }, (_, index) =>
      index < palette.length ? shade(palette[index], where) : 0,
    );
    const indexes = [...rows.join("").toLowerCase()].map((mark) => HEX_DIGITS.indexOf(mark));
    if (indexes.some((index) => index < 0 || index >= palette.length)) {
      throw new ThemeError(`${where}: a row is made of the palette's numbers, 0-9 then a-f`);
    }
    return { width, height: rows.length, bytes: join([packed("H".repeat(PALETTE_COLORS), ...shades), nibbles(indexes)]) };
  }

  function assetMemory(width, height) {
    return WALLPAPER_PAIR_BYTES + Math.floor(width / 2) * height;
  }

  function wallpaperAssets(theme, base, where) {
    const assets = WALLPAPERS.flatMap((limit, kind) => {
      const table = own(theme, limit.key) ?? own(base, limit.key);
      if (table === undefined) {
        return [];
      }
      const { width, height, bytes } = wallpaperSection(table, limit, `${where}: ${limit.key}`);
      const memory = assetMemory(width, height);
      return [{ head: packed("BBHHH", kind, 0, width, height, 0), bytes, memory }];
    });
    const needed = Math.max(0, ...assets.map(({ memory }) => memory));
    if (needed > ASSET_MEMORY) {
      throw new ThemeError(
        `${where}: the wallpaper needs ${thousands(needed)} bytes of the player's memory, more than its ` +
          `${thousands(ASSET_MEMORY)}; use a smaller or repeating wallpaper`,
      );
    }
    return assets;
  }

  function sceneFlags(table, key, where) {
    let flags = 0;
    for (const [name, flag] of Object.entries(SCENE_FLAGS)) {
      const value = own(table, name) ?? false;
      if (typeof value !== "boolean") {
        throw new ThemeError(`${where}: ${key}.${name} must be true or false`);
      }
      flags |= value ? flag : 0;
    }
    if (flags & SCENE_FLAGS.landscape && !(flags & SCENE_FLAGS.whole_screen)) {
      throw new ThemeError(`${where}: ${key}.landscape requires whole_screen = true`);
    }
    return flags;
  }

  function sceneAssets(theme, scene, colorTable, form, where) {
    const { key } = scene;
    const table = ownTable(theme, key, where);
    if (Object.keys(table).length === 0) {
      return [];
    }
    if (unknownIn(table, SCENE_KEYS).length > 0 || !isText(own(table, "script"))) {
      throw new ThemeError(`${where}: ${key} has a script (or a file) and may have chrome`);
    }
    let compiled;
    try {
      compiled = compileScene(table.script, form.scenes);
    } catch (error) {
      if (error instanceof SceneError) {
        throw new ThemeError(`${where}: ${key}: ${error.message}`);
      }
      throw error;
    }
    const chrome = ownTable(table, "chrome", `${where}: ${key}`);
    const unknown = unknownIn(chrome, form.colors);
    if (unknown.length > 0) {
      throw new ThemeError(`${where}: ${key}.chrome: ${unknown.join(", ")} is not a colour name`);
    }
    const dressed = Object.keys(chrome).length > 0;
    const flags = sceneFlags(table, key, where) | (dressed ? SCENE_CHROME : 0);
    const shades = { ...colorTable, ...chrome };
    const paint = dressed
      ? form.colors.map((name) => packed("H", shade(shades[name], `${where}: chrome ${name}`)))
      : [];
    const { code, strings } = compiled;
    const text = (kind, value) => ({ head: packed("BBHHH", kind, 0, 0, 0, 0), bytes: encoder.encode(value) });
    const found = [
      {
        head: packed("BBHHH", scene.code, flags, code.length, strings.length, 0),
        bytes: join([...paint, code, strings]),
        scene: true,
      },
      text(scene.source, table.script),
    ];
    const design = own(table, "design");
    if (design !== undefined && !isText(design)) {
      throw new ThemeError(`${where}: ${key}.design is the editor's text`);
    }
    return design === undefined ? found : [...found, text(scene.design, design)];
  }

  function allScenes(theme, colorTable, form, where) {
    const found = SCENES.flatMap((scene) => sceneAssets(theme, scene, colorTable, form, where));
    const scenes = found.filter(({ scene }) => scene);
    const total = scenes.reduce((sum, { bytes }) => sum + Math.ceil(bytes.length / 4) * 4, 0);
    if (total > SCENE_MOST_BYTES) {
      const what = scenes.length === 1 ? "the scene is" : "the Now Playing and Home scenes together are";
      throw new ThemeError(
        `${where}: ${what} ${thousands(total)} bytes; at most ${thousands(SCENE_MOST_BYTES)}`,
      );
    }
    return found;
  }

  function layoutNumber(value, key, least, most, where) {
    if (!Number.isInteger(value) || value < least || value > most) {
      throw new ThemeError(`${where}: ${key} must be a whole number from ${least} to ${most}`);
    }
    return value;
  }

  function layoutBox(table, { name, height: usual }, where) {
    const keys = name === "cover" ? LAYOUT_COVER_KEYS : LAYOUT_KEYS;
    if (unknownIn(table, keys).length > 0) {
      throw new ThemeError(`${where}: a place has ${[...keys].sort().join(", ")}`);
    }
    if (Object.hasOwn(table, "hide")) {
      if (table.hide !== true || Object.keys(table).length !== 1) {
        throw new ThemeError(`${where}: hide = true stands alone`);
      }
      return packed(LAYOUT_BOX, 0, 0, 0, usual, 0);
    }
    const [x, y] = ["x", "y"].map((key) => layoutNumber(table[key], key, -LAYOUT_REACH, LAYOUT_REACH, where));
    if (name === "cover") {
      return packed(LAYOUT_BOX, x, y, layoutNumber(table.size, "size", 1, LAYOUT_MOST_COVER, where), 0, 0);
    }
    const width = layoutNumber(table.width, "width", 1, LAYOUT_REACH, where);
    const height = layoutNumber(table.height ?? usual, "height", 1, 255, where);
    const align = table.align ?? "left";
    if (!ALIGNS.includes(align)) {
      throw new ThemeError(`${where}: align is ${ALIGNS.join(", ")}`);
    }
    return packed(LAYOUT_BOX, x, y, width, height, ALIGNS.indexOf(align));
  }

  function layoutBytes(theme, base, layout, key, where) {
    const table = { ...own(base, key), ...ownTable(theme, key, where) };
    const unknown = unknownIn(table, layout.map(({ name }) => name));
    if (unknown.length > 0) {
      throw new ThemeError(`${where}: ${unknown.join(", ")} is not something ${key} places`);
    }
    if (Object.keys(table).length === 0) {
      return [];
    }
    return layout.map((element) =>
      Object.hasOwn(table, element.name)
        ? layoutBox(table[element.name], element, `${where}: ${key}.${element.name}`)
        : packed(LAYOUT_BOX, 0, 0, 0, 0, LAYOUT_UNSET),
    );
  }

  function accentBytes(accent, where) {
    const keys = ["name", ...ACCENT_KEYS];
    if (unknownIn(accent, keys).length > 0 || keys.some((key) => !Object.hasOwn(accent, key))) {
      throw new ThemeError(
        `${where}: an accent has a name, selection_background, selection_top and selection_shine`,
      );
    }
    const { name } = accent;
    if (!isText(name)) {
      throw new ThemeError(`${where}: an accent's name is text`);
    }
    const encoded = encoder.encode(name);
    if (encoded.length === 0 || encoded.length >= ACCENT_NAME_SIZE) {
      throw new ThemeError(
        `${where}: accent ${quoted(name)}: a name needs 1 to ${ACCENT_NAME_SIZE - 1} bytes of UTF-8`,
      );
    }
    const standard = ACCENT_NAMES.indexOf(name.toLowerCase());
    const shades = ACCENT_KEYS.map((key) => shade(accent[key], `${where}: accent ${name}: ${key}`));
    const bytes = new Uint8Array(ACCENT_SIZE);
    bytes.set(packed("HHHB", ...shades, standard < 0 ? CUSTOM_ACCENT : standard));
    if (standard < 0) {
      bytes.set(encoded, ACCENT_SIZE - ACCENT_NAME_SIZE);
    }
    return bytes;
  }

  function accentsOf(theme, where) {
    const accents = own(theme, "accents") ?? [];
    if (!Array.isArray(accents) || accents.length > MOST_ACCENTS) {
      throw new ThemeError(`${where}: accents is a list of at most ${MOST_ACCENTS} [[accents]]`);
    }
    return accents.map((accent) => accentBytes(accent, where));
  }

  function flagsOf(theme, where) {
    const style = own(theme, "cover_flow") ?? COVER_FLOW_STYLES[0];
    if (!COVER_FLOW_STYLES.includes(style)) {
      throw new ThemeError(`${where}: cover_flow is ${COVER_FLOW_STYLES.map(quoted).join(" or ")}`);
    }
    const [homeArt, playingFirst] = [["home_art", true], ["now_playing_first", false]].map(([key, usual]) => {
      const value = own(theme, key) ?? usual;
      if (typeof value !== "boolean") {
        throw new ThemeError(`${where}: ${key} is true or false`);
      }
      return value;
    });
    return (
      (style === "dark" ? FLAG_DARK_COVER_FLOW : 0) |
      (homeArt ? 0 : FLAG_NO_HOME_ART) |
      (playingFirst ? FLAG_NOW_PLAYING_FIRST : 0)
    );
  }

  function assetTable(assets, first) {
    let at = first;
    return assets.map(({ head, bytes }) => {
      const entry = join([head, packed("II", at, crc32(bytes))]);
      at += bytes.length;
      return entry;
    });
  }

  function pack(theme, base, form, where = "theme") {
    const { colors, boxes } = form;
    checkKeys(theme, where);
    const colorTable = merged(base, theme, "colors", colors, where);
    const boxTable = merged(base, theme, "boxes", boxes, where);
    const selection = own(theme, "selection") ?? own(base, "selection") ?? boxes[0];
    if (!boxes.includes(selection)) {
      throw new ThemeError(`${where}: selection ${shown(selection)} is not a box name`);
    }
    const spaces = spacingBytes({ ...own(base, "spacing"), ...ownTable(theme, "spacing", where) }, form.spacing, where);
    const icons = iconSection({ ...own(base, "icons"), ...ownTable(theme, "icons", where) }, form.icons, where);
    const assets = [...wallpaperAssets(theme, base, where), ...allScenes(theme, colorTable, form, where)];
    const placed = LAYOUTS.map((key) => layoutBytes(theme, base, form.layout, key, where));
    const accents = accentsOf(theme, where);
    const flags = flagsOf(theme, where);
    const counts = [assets.length, placed[0].length, placed[1].length, accents.length, flags];
    const long = counts.some((count) => count > 0);
    const names = namesOf(theme, where);
    const body = join([
      packed("HHBBBB", colors.length, boxes.length, BOX_SIZE, boxes.indexOf(selection), spaces.length, icons.count),
      idBytes(theme, where),
      Uint8Array.from(long ? [...counts, 0, 0, 0] : []),
      ...colors.map((name) => packed("H", shade(colorTable[name], `${where}: ${name}`))),
      ...boxes.map((name) => boxBytes(boxTable[name], colors, `${where}: box ${name}`)),
      spaces,
      ...placed.flat(),
      ...accents,
    ]);
    const size = CHECKED_FROM + body.length + ASSET_ENTRY_SIZE * assets.length + icons.bytes.length;
    if (size > MAX_SIZE) {
      throw new ThemeError(
        `${where}: the colours, shapes and icons take ${thousands(size)} bytes, more than the ` +
          `${thousands(MAX_SIZE)} the player keeps for them; make some icons smaller, or draw fewer`,
      );
    }
    const checked = join([body, ...assetTable(assets, size), icons.bytes]);
    const header = packed("BBHII", VERSION, 0, long ? ASSET_HEADER_SIZE : HEADER_SIZE, size, crc32(checked));
    return join([encoder.encode("RPTH"), header, checked, ...assets.map(({ bytes }) => bytes), namesSection(names)]);
  }

  function idIn(bytes) {
    const field = bytes.subarray(24, 24 + ID_SIZE);
    const end = field.indexOf(0);
    return new TextDecoder().decode(end < 0 ? field : field.subarray(0, end));
  }

  function namesIn(bytes) {
    const end = bytes.length - NAMES_END;
    const text = new TextDecoder();
    const size = end >= 0 ? viewOf(bytes).getUint32(end, true) : 0;
    const inside = idIn(bytes);
    let names = THEME_ID.test(inside) ? {} : { en: inside };
    if (end >= size && text.decode(bytes.subarray(end + 4)) === NAMES_MAGIC) {
      try {
        names = JSON.parse(text.decode(bytes.subarray(end - size, end)));
      } catch {
        return {};
      }
    }
    return Object.fromEntries(Object.entries(names).filter(([, name]) => fits(name)));
  }

  function about(bytes, fileName) {
    const inside = idIn(bytes);
    const names = namesIn(bytes);
    const name = names.en ?? (inside || fileName);
    return { id: THEME_ID.test(inside) ? inside : idFrom(name), name };
  }

  function isTheme(bytes) {
    if (bytes.length < CHECKED_FROM || String.fromCharCode(...bytes.subarray(0, 4)) !== "RPTH") {
      return false;
    }
    const view = viewOf(bytes);
    const size = view.getUint32(8, true);
    return (
      view.getUint8(4) === VERSION &&
      view.getUint8(5) === 0 &&
      size >= CHECKED_FROM &&
      size <= bytes.length &&
      crc32(bytes.subarray(CHECKED_FROM, size)) === view.getUint32(12, true)
    );
  }

  const tools = {
    ThemeError,
    SCENES,
    WALLPAPERS,
    MOST_DIM,
    HEX_COLOR,
    HEX_DIGITS,
    PALETTE_COLORS,
    SCENE_CHROME,
    CHROME_BYTES,
    HEADER_SIZE,
    ASSET_HEADER_SIZE,
    CHECKED_FROM,
    ASSET_ENTRY_SIZE,
    LAYOUT_BOX_SIZE,
    ACCENT_SIZE,
    FLAG_DARK_COVER_FLOW,
    LIMITS: { head: MAX_SIZE, scenes: SCENE_MOST_BYTES, wallpaper: ASSET_MEMORY, accents: MOST_ACCENTS },
    assetMemory,
    formatOf,
    isTheme,
    about,
    idFrom,
    namesIn,
    ownTable,
    pack,
  };
  root.RipplThemePack = tools;
  if (node) {
    module.exports = tools;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
