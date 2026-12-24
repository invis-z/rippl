(function (root) {
  "use strict";

  const KEY = { down: 0, up: 1, play: 2, menu: 3, back: 4 };
  const PLAYER = { idle: 0, playing: 1, paused: 2 };
  const STEP_MS = 16;
  const TAP_MS = 60;
  const SETTLE_MS = 400;
  const LONG_MS = 900;
  const HELD_MS = 600000;
  const START_MS = 2000;
  const STATUS_FIELDS = 6;
  const LAYOUT_FIELDS = 5;
  const REGISTERS = 128;

  const ALBUMS = [
    "Afterglow Motel",
    "Blue Hours",
    "Everything We Meant to Say Before the Last Train",
    "Glass Harbour",
    "Lowlands",
    "Orbits",
    "Signal Fires",
    "Slow Tide",
    "Tape Season",
  ];

  const SONGS = {
    usual: { label: "Vacancy, a usual song", album: 0, track: 0 },
    lyrics: { label: "Afterglow Motel, with lyrics", album: 0, track: 1 },
    bare: { label: "The Long Way Home…, long and no cover", album: 2, track: 0 },
    none: { label: "Nothing playing", album: -1, track: -1 },
  };

  const SHUFFLES = ["Off", "Songs", "Albums"];
  const REPEATS = ["Off", "One song", "All songs"];

  const MUSIC = { coverFlow: 0, albums: 3, allSongs: 6 };

  function tap(key) {
    return { key, down: TAP_MS, after: SETTLE_MS };
  }

  function hold(key, down, after = SETTLE_MS) {
    return { key, down, after };
  }

  function taps(key, count) {
    return Array.from({ length: count }, () => tap(key));
  }

  function toMusic(entry) {
    return [tap(KEY.play), ...taps(KEY.down, entry), tap(KEY.play)];
  }

  function songScript(song) {
    return [
      ...toMusic(MUSIC.albums),
      ...taps(KEY.down, song.album),
      tap(KEY.play),
      ...taps(KEY.down, song.track),
      tap(KEY.play),
    ];
  }

  function silence() {
    return [...songScript(SONGS.usual), { run: (preview) => preview.module._preview_silence(), after: SETTLE_MS }];
  }

  const SCREENS = {
    home: { label: "Home", title: "Rippl", script: (song) => (song.album < 0 ? [] : [...songScript(song), ...taps(KEY.back, 4)]) },
    list: { label: "A list", title: "Albums", script: () => toMusic(MUSIC.albums) },
    playing: { label: "Now Playing", title: "Now Playing", script: (song) => (song.album < 0 ? silence() : songScript(song)) },
    coverFlow: { label: "Cover Flow", title: "Cover Flow", script: () => toMusic(MUSIC.coverFlow) },
    toast: {
      label: "A toast",
      title: "Albums",
      script: () => [...toMusic(MUSIC.albums), hold(KEY.play, LONG_MS)],
    },
    letters: {
      label: "Fast scroll",
      title: "All Songs",
      script: () => [...toMusic(MUSIC.allSongs), hold(KEY.down, HELD_MS, 0)],
    },
    settings: { label: "Settings", title: "Settings", script: () => [tap(KEY.down), tap(KEY.play)] },
  };

  const BATTERIES = {
    usual: { label: "Normal", percent: 80, charging: false },
    low: { label: "Low", percent: 10, charging: false },
    charging: { label: "Charging", percent: 60, charging: true },
  };

  const PLAYBACK = { song: "usual", paused: false, at: null, volume: -1, shuffle: 0, repeat: 0 };

  class Preview {
    constructor(module) {
      this.module = module;
      this.script = [];
      this.waitMs = 0;
      this.statusPointer = module._malloc(4 * STATUS_FIELDS);
    }

    static async create(factory = root.RipplPreview) {
      return new Preview(await factory());
    }

    pass(bytes, taker) {
      const pointer = this.module._malloc(Math.max(bytes.length, 1));
      this.module.HEAPU8.set(bytes, pointer);
      const taken = taker(pointer, bytes.length);
      this.module._free(pointer);
      return taken === 1;
    }

    wear(bytes) {
      return this.pass(bytes, this.module._preview_theme);
    }

    change(bytes) {
      return this.pass(bytes, this.module._preview_change);
    }

    start({ portrait = false, screen = "home", accent = 0, battery = "usual", playback = PLAYBACK } = {}) {
      const chosen = { ...PLAYBACK, ...playback };
      this.portrait = portrait;
      this.battery(battery);
      const worn = this.module._preview_start(
        portrait ? 1 : 0,
        accent,
        chosen.volume,
        chosen.shuffle,
        chosen.repeat,
      );
      const song = SONGS[chosen.song] ?? chosen.song;
      const steps = SCREENS[screen].script(song);
      if (song.album >= 0 && (screen === "playing" || screen === "home")) {
        if (chosen.at !== null) {
          steps.push({ run: (preview) => preview.jump(chosen.at), after: 2 * STEP_MS });
        }
        if (chosen.paused) {
          steps.push({ run: (preview) => preview.toggle(), after: SETTLE_MS });
        }
      }
      this.script = steps.map((step) => ({ ...step, pressed: false }));
      this.waitMs = 0;
      this.advance(START_MS);
      return worn === 1;
    }

    settle() {
      let guard = 0;
      while (this.script.some((step) => step.down !== HELD_MS) && guard++ < 1000) {
        this.advance(STEP_MS * 8);
      }
    }

    status() {
      this.module._preview_status(this.statusPointer);
      const values = this.module.HEAP32.subarray(this.statusPointer >> 2, (this.statusPointer >> 2) + STATUS_FIELDS);
      const [state, position, duration, volume, shuffle, repeat] = values;
      return { state, position, duration, volume, shuffle, repeat };
    }

    numbers(count, fill) {
      const pointer = this.module._malloc(4 * count);
      fill(pointer);
      const found = [...this.module.HEAP32.subarray(pointer >> 2, (pointer >> 2) + count)];
      this.module._free(pointer);
      return found;
    }

    spacing(count) {
      return this.numbers(count, this.module._preview_spacing);
    }

    layout(count) {
      const values = this.numbers(count * LAYOUT_FIELDS, this.module._preview_layout);
      return Array.from({ length: count }, (_, id) => values.slice(id * LAYOUT_FIELDS, (id + 1) * LAYOUT_FIELDS));
    }

    trace() {
      const { module } = this;
      const count = module._preview_trace_count();
      const fields = module._preview_trace_fields();
      const registers = module._preview_trace_registers() >> 2;
      const start = module._preview_trace_draws() >> 2;
      const all = module.HEAP32.slice(start, start + count * fields);
      const draws = Array.from({ length: count }, (_, index) => {
        const [at, operation, turn, ...values] = all.subarray(index * fields, (index + 1) * fields);
        return { at, operation, turn, values };
      });
      return { all, draws, registers: module.HEAP32.slice(registers, registers + REGISTERS) };
    }

    jump(fraction) {
      const { duration } = this.status();
      if (duration > 0) {
        this.module._preview_seek(Math.min(duration - 1, Math.round(Math.max(0, fraction) * duration)));
      }
    }

    playing() {
      const { module } = this;
      return {
        title: module.UTF8ToString(module._preview_song()),
        album: ALBUMS.indexOf(module.UTF8ToString(module._preview_album())),
        track: module._preview_place() - 1,
      };
    }

    battery(name) {
      const { percent, charging } = BATTERIES[name];
      this.module._preview_battery(percent, charging ? 1 : 0);
    }

    volume(value) {
      this.module._preview_volume(value);
    }

    toggle() {
      if (this.title() === SCREENS.playing.title) {
        this.script.push({ ...tap(KEY.play), pressed: false });
      } else {
        this.module._preview_toggle();
      }
    }

    modes(shuffle, repeat) {
      this.module._preview_modes(shuffle, repeat);
    }

    skip(direction) {
      this.module._preview_skip(direction);
    }

    key(key, pressed, portrait = this.portrait) {
      this.script = [];
      this.module._preview_swap_volume(portrait === this.portrait ? 0 : 1);
      this.module._preview_key(key, pressed ? 1 : 0);
    }

    title() {
      return this.module.UTF8ToString(this.module._preview_title());
    }

    runScript(elapsed) {
      this.waitMs -= elapsed;
      if (this.waitMs > 0 || this.script.length === 0) {
        return;
      }
      const step = this.script[0];
      if (step.run) {
        step.run(this);
        this.script.shift();
        this.waitMs = step.after;
      } else if (!step.pressed) {
        this.module._preview_key(step.key, 1);
        step.pressed = true;
        this.waitMs = step.down;
      } else {
        this.module._preview_key(step.key, 0);
        this.script.shift();
        this.waitMs = step.after;
      }
    }

    advance(milliseconds) {
      for (let behind = milliseconds; behind > 0; behind -= STEP_MS) {
        const slice = Math.min(behind, STEP_MS);
        this.runScript(slice);
        this.module._preview_step(slice);
      }
    }

    frame() {
      const width = this.module._preview_width();
      const height = this.module._preview_height();
      const pointer = this.module._preview_pixels();
      const pixels = new Uint8ClampedArray(this.module.HEAPU8.buffer, pointer, width * height * 4);
      return { width, height, pixels };
    }
  }

  const host = { KEY, PLAYER, SCREENS, ALBUMS, SONGS, SHUFFLES, REPEATS, BATTERIES, PLAYBACK, STEP_MS, Preview };
  root.RipplPreviewHost = host;
  if (typeof module !== "undefined" && module.exports) {
    module.exports = host;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
