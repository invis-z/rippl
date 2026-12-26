(function (root) {
  "use strict";

  const { idFrom } = root.RipplThemePack;
  const { stemOf, expand, sort, sourceFiles, encoder, decoder } = root.RipplThemeFile;
  const TOGETHER_MS = 900;
  const MOST_STEPS = 200;
  const DRAFT = "rippl-theme-draft";
  const EMPTY = 'name = "My theme"\n';

  function toBase64(bytes) {
    let text = "";
    for (let at = 0; at < bytes.length; at += 0x8000) {
      text += String.fromCharCode(...bytes.subarray(at, at + 0x8000));
    }
    return btoa(text);
  }

  function fromBase64(text) {
    return Uint8Array.from(atob(text), (letter) => letter.charCodeAt(0));
  }

  function save(name, bytes) {
    const link = document.createElement("a");
    link.href = URL.createObjectURL(new Blob([bytes], { type: "application/octet-stream" }));
    link.download = name;
    link.click();
    setTimeout(() => URL.revokeObjectURL(link.href), 60000);
  }

  function createEditor(packer, stage, sources) {
    const state = Vue.shallowReactive({
      text: "",
      stem: "",
      files: new Map(),
      theme: {},
      error: null,
      warnings: [],
      sizes: null,
      package: null,
      scenes: {},
      packed: null,
      undo: 0,
      redo: 0,
      message: "",
    });
    const past = [];
    const future = [];
    let last = { key: null, at: 0 };
    let queued = false;

    function count() {
      state.undo = past.length;
      state.redo = future.length;
    }

    function snapshot() {
      return { text: state.text, files: state.files, stem: state.stem };
    }

    function keep(key) {
      const now = performance.now();
      const gesture = key?.startsWith("gesture ");
      const same = key !== null && key === last.key && (gesture || now - last.at < TOGETHER_MS);
      last = { key, at: now };
      if (!same) {
        past.push(snapshot());
        past.splice(0, past.length - MOST_STEPS);
      }
      future.length = 0;
      count();
    }

    function build() {
      queued = false;
      if (state.packed) {
        return;
      }
      const result = packer.build(state.text);
      if (result.theme) {
        state.theme = result.theme;
      }
      if (result.waiting) {
        return;
      }
      state.error = result.error ?? null;
      if (result.package) {
        state.warnings = result.warnings;
        state.sizes = result.sizes;
        state.package = result.package;
        state.scenes = scenesIn();
        stage.wear(result.package);
      }
      draft();
    }

    function script(key) {
      const table = state.theme[key];
      const bytes = table && state.files.get(table.file);
      return table?.script ?? (bytes ? decoder.decode(bytes) : null);
    }

    function scenesIn() {
      const found = {};
      for (const key of ["now_playing_scene", "home_scene"]) {
        const source = script(key);
        const old = state.scenes[key];
        const outline = source === null || old?.source === source ? null : packer.outline(source);
        if (outline) {
          found[key] = Vue.markRaw(new root.RipplScene(source, outline, packer.format));
        } else if (old?.source === source) {
          found[key] = old;
        }
      }
      return found;
    }

    function rebuild() {
      if (!queued) {
        queued = true;
        requestAnimationFrame(build);
      }
    }

    function draft() {
      const files = [...state.files].map(([name, bytes]) => [name, toBase64(bytes)]);
      try {
        localStorage.setItem(DRAFT, JSON.stringify({ stem: state.stem, text: state.text, files }));
      } catch {
        localStorage.removeItem(DRAFT);
      }
    }

    function restore({ text, files, stem }) {
      const moved = files !== state.files;
      state.packed = null;
      state.text = text;
      state.files = files;
      state.stem = stem;
      if (moved) {
        packer.setFiles(state.files);
      }
      last = { key: null, at: 0 };
      count();
      rebuild();
    }

    function load(stem, text, files) {
      if (state.text !== "") {
        keep(null);
      }
      restore({ text, files: new Map(files), stem });
      build();
    }

    packer.ready = rebuild;

    const editor = {
      state,
      format: packer.format,
      stage,

      start() {
        try {
          const { stem, text, files } = JSON.parse(localStorage.getItem(DRAFT));
          load(stem, text, files.map(([name, bytes]) => [name, fromBase64(bytes)]));
        } catch {
          load("", EMPTY, []);
        }
      },

      startFrom(example) {
        const path = (name) => `assets/themes/${name}`;
        const scene = `${example}.scene`;
        const files = sources[path(scene)] ? [[scene, encoder.encode(sources[path(scene)])]] : [];
        load("", sources[path(`${example}.toml`)], files);
      },

      blank() {
        load("", EMPTY, []);
      },

      open(entries, choice = 0) {
        const { sources: found, packed, beside } = sort(expand(entries, fflate.unzipSync));
        if (found.length > 0) {
          const { name, bytes } = found[choice];
          load(stemOf(name), decoder.decode(bytes), beside);
          return;
        }
        if (packed.length === 0) {
          state.message = "There's no theme in there: pick its .toml file, with its pictures and scenes.";
          return;
        }
        keep(null);
        state.packed = packed[0].name;
        state.error = null;
        state.warnings = [];
        state.sizes = null;
        if (!stage.wear(packed[0].bytes)) {
          state.message = `The player can't read ${packed[0].name}.`;
        }
      },

      themesIn(entries) {
        return sort(expand(entries, fflate.unzipSync)).sources.map(({ name }) => name);
      },

      setText(text, key = "text") {
        if (text !== state.text) {
          keep(key);
          state.text = text;
          rebuild();
        }
      },

      change(edits, key = null) {
        try {
          const text = packer.change(state.text, edits);
          this.setText(text, key);
        } catch {
          state.message = "Fix the mistake in the source first.";
        }
      },

      flush() {
        if (queued) {
          build();
        }
      },

      script,

      setScript(key, text, step) {
        const { file } = state.theme[key];
        if (file) {
          this.place(file, encoder.encode(text), [], step);
        } else {
          this.set([key, "script"], text, step);
        }
      },

      sceneOf(example, key) {
        const { theme } = packer.build(sources[`assets/themes/${example}.toml`]);
        const { file, ...table } = theme[key];
        return file ? { script: sources[`assets/themes/${file}`], ...table } : table;
      },

      set(path, value, key = path.join(".")) {
        this.change([{ path, value }], key);
      },

      place(name, bytes, edits = [], key = null) {
        const text = edits.length > 0 ? packer.change(state.text, edits) : state.text;
        keep(key);
        state.files = new Map([...state.files, [name, bytes]]);
        packer.setFiles(state.files);
        state.text = text;
        rebuild();
      },

      undo() {
        if (past.length > 0) {
          future.push(snapshot());
          restore(past.pop());
        }
      },

      redo() {
        if (future.length > 0) {
          past.push(snapshot());
          restore(future.pop());
        }
      },

      id() {
        return String(state.theme.id ?? idFrom(String(state.theme.name ?? "")));
      },

      stem() {
        return state.stem || this.id().replaceAll("-", "_");
      },

      saveSource() {
        const files = sourceFiles(this.stem(), state.text, state.files, state.theme);
        if (files.size === 1) {
          save(`${this.stem()}.toml`, files.get(`${this.stem()}.toml`));
        } else {
          save(`${this.stem()}.zip`, fflate.zipSync(Object.fromEntries(files)));
        }
      },

      download() {
        save(`${this.id()}.rippltheme`, state.package);
      },
    };
    return editor;
  }

  root.RipplThemeEditor = { createEditor };
})(globalThis);
