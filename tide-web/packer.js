(function (root) {
  "use strict";

  const node = typeof module !== "undefined" && module.exports;
  const { quoted, SceneError, outline } = node ? require("./scene_compile.js") : root.RipplSceneCompile;
  const pack = node ? require("./theme_pack.js") : root.RipplThemePack;
  const { sizes, findings } = node ? require("./theme_checks.js") : root.RipplThemeChecks;
  const picture = node ? require("./picture.js") : root.RipplPicture;
  const source = node ? require("./theme_source.js") : root.RipplThemeSource;
  const { ThemeError } = pack;

  const WHERE = "theme";
  const UI = "src/ui/include/ui/theme_";
  const SCENE = "src/np_faces/include/np_faces/scene_";
  const decoder = new TextDecoder();

  function hex(color) {
    return `#${color.map((value) => value.toString(16).padStart(2, "0")).join("")}`;
  }

  function painted(fitted, dim, paper) {
    const toward = [1, 3, 5].map((at) => parseInt(paper.slice(at, at + 2), 16));
    const dimmed = picture.blended(fitted, toward, dim / 100);
    const palette = picture.paletteOf(dimmed, pack.PALETTE_COLORS);
    const indexes = picture.dithered(dimmed, palette);
    const marks = Array.from(indexes, (index) => pack.HEX_DIGITS[index]).join("");
    const rows = Array.from({ length: dimmed.height }, (_, y) =>
      marks.slice(y * dimmed.width, (y + 1) * dimmed.width),
    );
    return { palette: palette.map(hex), rows };
  }

  function errorOf(message, from) {
    const text = message.startsWith(`${WHERE}: `) ? message.slice(WHERE.length + 2) : message;
    const line = /\bline (\d+)/.exec(text);
    const scene = pack.SCENES.find(({ key }) => text.startsWith(key));
    return { text, line: line ? Number(line[1]) : null, source: from ?? scene?.key ?? null };
  }

  class Packer {
    constructor(files, { decode = picture.decode, ready = () => {} } = {}) {
      const ui = (name) => files[`${UI}${name}.def`];
      const scene = (name) => files[`${SCENE}${name}.def`];
      this.form = pack.formatOf({
        colors: ui("colors"),
        boxes: ui("boxes"),
        spacing: ui("spacing"),
        icons: ui("icons"),
        layout: ui("layout"),
        scenes: { ops: scene("ops"), inputs: scene("inputs"), sources: scene("sources") },
      });
      this.base = source.read(files["assets/themes/dark.toml"]).theme;
      this.decode = decode;
      this.ready = ready;
      this.files = new Map();
      this.pictures = new Map();
      this.walls = new Map();
    }

    get format() {
      const { scenes, ...form } = this.form;
      return {
        ...form,
        operations: scenes.ops,
        inputs: scenes.inputs,
        sources: scenes.sources,
        base: this.base,
        limits: pack.LIMITS,
      };
    }

    setFiles(files) {
      const before = this.pictures;
      this.files = new Map(files);
      this.pictures = new Map();
      for (const [name, bytes] of this.files) {
        const old = before.get(name);
        if (old?.bytes === bytes) {
          this.pictures.set(name, old);
        }
      }
    }

    change(text, edits) {
      return source.changed(text, edits);
    }

    outline(script) {
      try {
        return outline(script, this.form.scenes);
      } catch (error) {
        if (error instanceof SceneError) {
          return null;
        }
        throw error;
      }
    }

    pictureOf(name) {
      const bytes = this.files.get(name);
      if (!bytes) {
        throw new ThemeError(`${WHERE}: the picture ${quoted(name)} isn't beside the theme`);
      }
      if (!this.pictures.has(name)) {
        const entry = { bytes, image: null, failed: false };
        this.pictures.set(name, entry);
        this.decode(bytes)
          .then((image) => (entry.image = image))
          .catch(() => (entry.failed = true))
          .then(() => this.ready());
      }
      return this.pictures.get(name);
    }

    withWallpapers(theme) {
      const paper = { ...this.base.colors, ...pack.ownTable(theme, "colors", WHERE) }.background;
      const drawn = {};
      let waiting = false;
      for (const { key, width, height } of pack.WALLPAPERS) {
        const table = theme[key];
        if (typeof table !== "object" || table === null || !Object.hasOwn(table, "image")) {
          continue;
        }
        const { image, dim = 0, ...rest } = table;
        const named = typeof image === "string" && !/[\\/]/.test(image) && Object.keys(rest).length === 0;
        if (!named || !Number.isInteger(dim) || dim < 0 || dim > pack.MOST_DIM) {
          throw new ThemeError(`${WHERE}: ${key} names an image beside the theme, and a dim of 0 to ${pack.MOST_DIM}`);
        }
        if (!pack.HEX_COLOR.test(paper)) {
          throw new ThemeError(`${WHERE}: ${key} needs a background colour to dim toward`);
        }
        const found = this.pictureOf(image);
        if (found.failed) {
          throw new ThemeError(`${WHERE}: ${key}: the picture ${quoted(image)} can't be read`);
        }
        if (found.image === null) {
          waiting = true;
          continue;
        }
        const old = this.walls.get(key);
        if (old?.found !== found) {
          this.walls.set(key, { found, fitted: picture.filling(found.image, width, height) });
        }
        const wall = this.walls.get(key);
        if (wall.dim !== dim || wall.paper !== paper) {
          Object.assign(wall, { dim, paper, table: painted(wall.fitted, dim, paper) });
        }
        drawn[key] = wall.table;
      }
      return waiting ? null : { ...theme, ...drawn };
    }

    withScenes(theme) {
      const read = {};
      for (const { key } of pack.SCENES) {
        const table = theme[key];
        if (typeof table !== "object" || table === null || !Object.hasOwn(table, "file")) {
          continue;
        }
        const { file, ...rest } = table;
        const bytes = this.files.get(String(file));
        if (!bytes) {
          throw new ThemeError(`${WHERE}: ${key} file ${quoted(String(file))} isn't beside the theme`);
        }
        read[key] = { ...rest, script: decoder.decode(bytes) };
      }
      return { ...theme, ...read };
    }

    build(text) {
      const { theme, error } = source.read(text);
      if (error) {
        return { error };
      }
      try {
        const papered = this.withWallpapers(theme);
        if (papered === null) {
          return { theme, waiting: true };
        }
        const bytes = pack.pack(this.withScenes(papered), this.base, this.form, WHERE);
        return { theme, package: bytes, sizes: sizes(bytes), warnings: findings(bytes, this.form) };
      } catch (problem) {
        if (problem instanceof ThemeError) {
          return { theme, error: errorOf(problem.message) };
        }
        throw problem;
      }
    }
  }

  root.RipplPacker = Packer;
  if (node) {
    module.exports = Packer;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
