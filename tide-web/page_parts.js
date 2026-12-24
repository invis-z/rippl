(function (root) {
  "use strict";

  const EDITOR = Symbol("editor");

  const PaneEdge = {
    props: { modelValue: Number, from: { type: String, default: "left" }, least: Number, most: Number },
    emits: ["update:modelValue"],
    setup(props, { emit }) {
      function grab(event) {
        const start = event.clientX;
        const before = props.modelValue;
        const sign = props.from === "left" ? 1 : -1;
        const bar = event.currentTarget;
        const move = (next) => {
          const width = before + sign * (next.clientX - start);
          emit("update:modelValue", Math.max(props.least, Math.min(props.most, width)));
        };
        bar.setPointerCapture(event.pointerId);
        bar.addEventListener("pointermove", move);
        bar.addEventListener("lostpointercapture", () => bar.removeEventListener("pointermove", move), {
          once: true,
        });
      }

      function nudge(step) {
        const width = props.modelValue + (props.from === "left" ? step : -step);
        emit("update:modelValue", Math.max(props.least, Math.min(props.most, width)));
      }
      return { grab, nudge };
    },
    template: `
      <div class="pane-edge" role="separator" aria-orientation="vertical" tabindex="0"
        aria-label="Resize the panel" :aria-valuenow="modelValue"
        @pointerdown.prevent="grab" @keydown.left="nudge(-16)" @keydown.right="nudge(16)"></div>
    `,
  };

  const SIDES = [
    { name: "Landscape", icon: "crop_landscape", width: 320, height: 170 },
    { name: "Portrait", icon: "crop_portrait", width: 170, height: 320 },
  ];
  const BOTH = 2;
  const GAP = 36;
  const EDGE = 40;
  const KEYS = 84;
  const SCREEN_MM = 42.72;
  const LEAST_INCHES = 5;
  const MOST_INCHES = 100;
  const LONG_SIDE = 320;
  const RULER = "rippl-pixels-per-mm";

  const ruler = Vue.ref(Number(localStorage.getItem(RULER)) || 96 / 25.4);
  Vue.watch(ruler, (value) => localStorage.setItem(RULER, value));

  const PLAYBACK = Symbol("playback");

  const PlayerKeys = {
    props: { portrait: Boolean },
    setup(props) {
      const { everywhere } = Vue.inject(PLAYBACK);
      const { KEY } = root.RipplPreviewHost;
      const held = Vue.ref(null);
      const groups = [
        [
          { key: KEY.up, icon: "play_arrow", name: props.portrait ? "Up, louder" : "Previous, quieter", mirrored: true },
          { key: KEY.down, icon: "play_arrow", name: props.portrait ? "Down, quieter" : "Next, louder" },
        ],
        [{ key: KEY.play, icon: "play_pause", name: "Play" }],
        [{ key: KEY.menu, icon: "menu", name: "Menu" }],
        [{ key: KEY.back, icon: "undo", name: "Back" }],
      ];

      function press(key) {
        if (held.value === null) {
          held.value = key;
          everywhere((preview) => preview.key(key, true, props.portrait));
        }
      }

      function release() {
        const key = held.value;
        if (key !== null) {
          held.value = null;
          everywhere((preview) => preview.key(key, false, props.portrait));
        }
      }
      Vue.onMounted(() => window.addEventListener("pointerup", release));
      Vue.onMounted(() => window.addEventListener("pointercancel", release));
      Vue.onBeforeUnmount(() => window.removeEventListener("pointerup", release));
      Vue.onBeforeUnmount(() => window.removeEventListener("pointercancel", release));
      return { held, groups, press, release };
    },
    template: `
      <div class="player-keys" :class="{ upright: portrait }" role="group"
        :aria-label="portrait ? 'The buttons in portrait' : 'The buttons in landscape'">
        <div v-for="group in groups" :key="group[0].key" class="player-key">
          <button v-for="item in group" :key="item.key" v-ripple :aria-label="item.name"
            :title="item.name + '. Hold it as on the player.'" @pointerdown="press(item.key)"
            @keydown.enter.space.prevent="press(item.key)" @keyup.enter.space="release"
            @blur="held === item.key && release()">
            <v-icon :icon="item.icon" :class="{ mirrored: item.mirrored }"></v-icon></button>
        </div>
      </div>
    `,
  };

  const PreviewFrames = {
    components: { PlayerKeys },
    props: { large: Boolean },
    setup(props) {
      const { stage } = Vue.inject(EDITOR);
      const view = Vue.inject("view");
      const host = Vue.ref(null);
      const room = Vue.reactive({ width: 800, height: 500 });
      const all = SIDES.map((side, index) => ({
        ...side,
        index,
        frame: stage.frames[index],
        hold: (canvas) => {
          stage.frames[index].canvases.main = canvas;
        },
        holdCopy: (canvas) => {
          stage.frames[index].canvases.copy = canvas;
        },
      }));
      const shown = Vue.computed(() => all.filter(({ index }) => view.side === BOTH || view.side === index));
      const real = Vue.computed(() => (SCREEN_MM * ruler.value) / LONG_SIDE);
      const copies = Vue.computed(() =>
        props.large ? Math.max(...shown.value.map(({ height }) => height)) * real.value : 0,
      );
      const below = Vue.computed(() => Math.max(copies.value, view.side === 1 ? 0 : KEYS));
      const scale = Vue.computed(() => {
        if (!props.large) {
          return real.value;
        }
        const wide = shown.value.reduce((sum, { width }) => sum + width, 0);
        const tall = Math.max(...shown.value.map(({ height }) => height));
        const keys = view.side === 0 ? 0 : KEYS;
        const across = (room.width - 2 * EDGE - keys - GAP * (shown.value.length - 1)) / wide;
        const down = (room.height - 2 * EDGE - below.value) / tall;
        const best = Math.max(0.5, Math.min(across, down));
        return Math.floor(best * devicePixelRatio * 4) / 4 / devicePixelRatio;
      });
      const watcher = new ResizeObserver(() => {
        room.width = host.value.clientWidth;
        room.height = host.value.clientHeight;
      });
      Vue.onMounted(() => watcher.observe(host.value));
      Vue.onBeforeUnmount(() => watcher.disconnect());

      return { host, shown, real, below, scale, gap: GAP };
    },
    template: `
      <div ref="host" class="frames" :style="{ paddingBottom: below + 'px' }">
        <div class="pair-of-screens" :style="{ gap: gap + 'px' }">
          <div v-for="item in shown" :key="item.name" class="held">
            <div class="screen" :class="{ real: !large }" :tabindex="large ? 0 : -1"
              :aria-label="item.name + ' preview'"
              :style="{ width: item.width * scale + 'px', height: item.height * scale + 'px' }">
              <canvas :ref="item.hold" :width="item.width" :height="item.height"></canvas>
              <slot v-if="large" :item="item" :scale="scale"></slot>
            </div>
            <player-keys :portrait="item.index === 1"></player-keys>
          </div>
        </div>
        <div v-if="large" class="copies" title="Real size">
          <canvas v-for="item in shown" :key="item.name" :ref="item.holdCopy" class="copy" aria-hidden="true"
            :width="item.width" :height="item.height"
            :style="{ width: item.width * real + 'px', height: item.height * real + 'px' }"></canvas>
        </div>
      </div>
    `,
  };

  const RealSize = {
    setup() {
      const across = Math.hypot(window.screen.width, window.screen.height) / 25.4;
      const inches = Vue.computed({
        get: () => Math.round((10 * across) / ruler.value) / 10,
        set: (value) => {
          if (value >= LEAST_INCHES && value <= MOST_INCHES) {
            ruler.value = across / value;
          }
        },
      });
      return { inches, least: LEAST_INCHES, most: MOST_INCHES };
    },
    template: `
      <v-menu :close-on-content-click="false" location="bottom" offset="8">
        <template #activator="{ props }">
          <v-btn v-bind="props" icon variant="text" density="comfortable" aria-label="Your monitor's size">
            <v-icon icon="straighten"></v-icon></v-btn>
        </template>
        <div class="real-size">
          <v-number-input v-model="inches" :min="least" :max="most" :step="0.1" :precision="1"
            label="Your monitor, in inches"></v-number-input>
          <p class="hint">Corner to corner, so Real size is as big as on the player.</p>
        </div>
      </v-menu>
    `,
  };

  function listed(entries) {
    return Object.entries(entries).map(([value, { label }]) => ({ value, title: label }));
  }

  function usePlayback({ stage, state }, view) {
    const { SCREENS, SONGS, PLAYER } = root.RipplPreviewHost;
    const accents = Vue.computed(() =>
      (state.theme.accents ?? []).map((accent, value) => ({ value, title: String(accent.name ?? value + 1) })),
    );
    const place = (key) => ({ album: SONGS[key].album, track: SONGS[key].track });
    const dragging = Vue.ref(false);
    const live = Vue.shallowReactive({
      screen: SCREENS[view.screen].title,
      title: "",
      ...place(view.song),
      at: 0.3,
      seconds: 0,
      length: 0,
      volume: 40,
      paused: false,
      silent: false,
      shuffle: 0,
      repeat: 0,
    });
    const playing = Vue.computed(() => [SCREENS.playing.title, SCREENS.home.title].includes(live.screen));
    const screen = Vue.computed(() => (live.screen === SCREENS[view.screen].title ? view.screen : live.screen));
    const song = Vue.computed(() => {
      const known = Object.keys(SONGS).find(
        (key) => SONGS[key].album === live.album && SONGS[key].track === live.track,
      );
      return known ?? live.title;
    });

    function follow() {
      const { preview } = stage.frames[view.side === 1 ? 1 : 0];
      const { state: player, position, duration, volume } = preview.status();
      Object.assign(live, { screen: preview.title(), volume, silent: player === PLAYER.idle });
      if (playing.value && duration > 0) {
        Object.assign(live, preview.playing(), {
          at: dragging.value ? live.at : Math.round((1000 * position) / duration) / 1000,
          seconds: Math.floor(position / 1000),
          length: Math.floor(duration / 1000),
          paused: player === PLAYER.paused,
        });
      }
    }

    function show() {
      stage.show({
        screen: view.screen,
        battery: view.battery,
        accent: Math.min(view.accent, Math.max(accents.value.length - 1, 0)),
        playback: {
          song: { album: live.album, track: live.track },
          paused: live.paused,
          at: live.at,
          volume: live.volume,
          shuffle: live.shuffle,
          repeat: live.repeat,
        },
      });
    }

    function visit(next) {
      if (next === view.screen) {
        show();
      }
      view.screen = next;
    }

    function choose(next) {
      view.song = next;
      Object.assign(live, place(next), { at: 0, seconds: 0, length: 0 });
      show();
    }

    function everywhere(act) {
      stage.frames.forEach(({ preview }) => act(preview));
    }

    function setModes(modes) {
      Object.assign(live, modes);
      everywhere((preview) => preview.modes(live.shuffle, live.repeat));
    }

    function setVolume(volume) {
      live.volume = volume;
      everywhere((preview) => preview.volume(volume));
    }

    function seek(at) {
      live.at = at / 1000;
      everywhere((preview) => preview.jump(live.at));
    }

    Vue.onBeforeUnmount(stage.onFrame(follow));
    Vue.watch(() => [view.screen, view.accent], show);
    Vue.watch(() => view.battery, (name) => everywhere((preview) => preview.battery(name)));
    Vue.onMounted(show);
    return { accents, playing, dragging, live, screen, visit, song, songs: listed(SONGS), choose, everywhere, seek, setModes, setVolume };
  }

  const PreviewBar = {
    components: { RealSize },
    props: { editing: Boolean },
    setup() {
      const { SCREENS, BATTERIES } = root.RipplPreviewHost;
      return {
        view: Vue.inject("view"),
        sides: SIDES,
        screens: listed(SCREENS),
        batteries: listed(BATTERIES),
        ...Vue.inject(PLAYBACK),
      };
    },
    template: `
      <div class="preview-bar">
        <v-btn-toggle v-model="view.side" mandatory color="secondary" density="comfortable" aria-label="Orientation">
          <v-btn v-for="(side, index) in sides" :key="side.name" :value="index" icon :aria-label="side.name">
            <v-icon :icon="side.icon"></v-icon></v-btn>
          <v-btn :value="sides.length" icon aria-label="Both"><v-icon icon="splitscreen_landscape"></v-icon></v-btn>
        </v-btn-toggle>
        <v-btn-toggle v-if="!editing" v-model="view.large" mandatory color="secondary" density="comfortable">
          <v-btn :value="false">Real size</v-btn>
          <v-btn :value="true">Large</v-btn>
        </v-btn-toggle>
        <real-size></real-size>
        <v-select :model-value="screen" :items="screens" label="Screen" class="pick"
          @update:model-value="visit"></v-select>
        <v-select v-model="view.battery" :items="batteries" label="Battery" class="pick"></v-select>
        <v-select v-if="accents.length" v-model="view.accent" :items="accents" label="Accent" class="pick"></v-select>
      </div>
    `,
  };

  const ModeMenu = {
    props: { modelValue: Number, title: String, items: Array, icon: String },
    emits: ["update:modelValue"],
    template: `
      <v-menu>
        <template #activator="{ props }">
          <v-btn v-bind="props" icon variant="text" density="comfortable" :color="modelValue ? 'primary' : undefined"
            :aria-label="title + ': ' + items[modelValue]" :title="title + ': ' + items[modelValue]">
            <v-icon :icon="icon"></v-icon></v-btn>
        </template>
        <v-list>
          <v-list-item v-for="(item, index) in items" :key="item" :title="item" :active="index === modelValue"
            @click="$emit('update:modelValue', index)"></v-list-item>
        </v-list>
      </v-menu>
    `,
  };

  const SongBar = {
    components: { ModeMenu },
    setup() {
      const { SHUFFLES, REPEATS } = root.RipplPreviewHost;
      const time = (seconds) => `${Math.floor(seconds / 60)}:${String(seconds % 60).padStart(2, "0")}`;
      return { ...Vue.inject(PLAYBACK), view: Vue.inject("view"), time, shuffles: SHUFFLES, repeats: REPEATS };
    },
    template: `
      <div class="song-bar" :class="{ waiting: !playing }" :inert="!playing">
        <div class="song-time" :class="{ waiting: live.silent }" :inert="live.silent">
          <span>{{ time(live.seconds) }}</span>
          <v-slider :model-value="live.at * 1000" min="0" max="1000" step="1" aria-label="Position"
            @start="dragging = true" @end="dragging = false" @update:model-value="seek"></v-slider>
          <span>{{ time(live.length) }}</span>
        </div>
        <div class="song-controls">
          <v-select :model-value="song" :items="songs" aria-label="Song" class="song-pick" prepend-inner-icon="music_note"
            :menu-props="{ width: 340 }" @update:model-value="choose"></v-select>
          <div class="song-buttons">
            <mode-menu :model-value="live.shuffle" title="Shuffle" :items="shuffles" icon="shuffle"
              @update:model-value="setModes({ shuffle: $event })"></mode-menu>
            <v-btn icon variant="text" density="comfortable" :disabled="live.silent" aria-label="Previous song"
              @click="everywhere((preview) => preview.skip(-1))"><v-icon icon="skip_previous"></v-icon></v-btn>
            <v-btn icon color="primary" size="44" :disabled="live.silent" :aria-label="live.paused ? 'Play' : 'Pause'"
              @click="everywhere((preview) => preview.toggle())">
              <v-icon :icon="live.paused ? 'play_arrow' : 'pause'"></v-icon></v-btn>
            <v-btn icon variant="text" density="comfortable" :disabled="live.silent" aria-label="Next song"
              @click="everywhere((preview) => preview.skip(1))"><v-icon icon="skip_next"></v-icon></v-btn>
            <mode-menu :model-value="live.repeat" title="Repeat" :items="repeats"
              :icon="live.repeat === 1 ? 'repeat_one' : 'repeat'"
              @update:model-value="setModes({ repeat: $event })"></mode-menu>
          </div>
          <v-slider :model-value="live.volume" min="0" max="85" step="1" aria-label="Volume" prepend-icon="volume_up"
            class="song-volume" @update:model-value="setVolume"></v-slider>
        </div>
      </div>
    `,
  };

  const SizeMeters = {
    setup() {
      const { state, format } = Vue.inject(EDITOR);
      const rows = Vue.computed(() => {
        const { limits } = format;
        const sizes = state.sizes ?? { head: 0, scenes: 0, wallpaper: 0 };
        return [
          { name: "Colours, boxes and icons", used: sizes.head, most: limits.head },
          { name: "Scenes", used: sizes.scenes, most: limits.scenes },
          { name: "Wallpaper", used: sizes.wallpaper, most: limits.wallpaper },
        ].map((row) => ({ ...row, share: (100 * row.used) / row.most }));
      });
      return { rows };
    },
    template: `
      <div class="meters">
        <div v-for="row in rows" :key="row.name">
          <div class="meter-text">
            <span>{{ row.name }}</span>
            <span>{{ row.used.toLocaleString("en-GB") }} / {{ row.most.toLocaleString("en-GB") }} B</span>
          </div>
          <v-progress-linear :model-value="row.share" rounded height="6" :aria-label="row.name"
            :color="row.share > 90 ? 'warning' : 'primary'"></v-progress-linear>
        </div>
      </div>
    `,
  };

  const Findings = {
    emits: ["go"],
    setup() {
      const { state } = Vue.inject(EDITOR);
      return { state };
    },
    template: `
      <div class="findings">
        <button v-if="state.error" class="finding error" @click="$emit('go', state.error)">
          <v-icon icon="error"></v-icon><span>{{ state.error.text }}</span>
        </button>
        <button v-for="warning in state.warnings" :key="warning.text" class="finding warning"
          @click="$emit('go', warning)">
          <v-icon icon="warning"></v-icon><span>{{ warning.text }}</span>
        </button>
        <div v-if="!state.error && !state.warnings.length && !state.packed" class="finding fine">
          <v-icon icon="check_circle"></v-icon><span>Easy to read, and it fits the player</span>
        </div>
      </div>
    `,
  };

  const Checks = {
    components: { Findings, SizeMeters },
    emits: ["go"],
    setup() {
      const { state } = Vue.inject(EDITOR);
      const open = Vue.ref(false);
      const look = Vue.computed(() => {
        const count = state.warnings.length;
        if (state.error) {
          return { icon: "error", color: "error", text: "Can't be packed" };
        }
        return count > 0
          ? { icon: "warning", color: "warning", text: `${count} ${count === 1 ? "warning" : "warnings"}` }
          : { icon: "check_circle", color: "success", text: "Ready" };
      });
      return { state, open, look };
    },
    template: `
      <v-menu v-if="!state.packed" v-model="open" :close-on-content-click="false" location="bottom end" offset="8">
        <template #activator="{ props }">
          <v-btn v-bind="props" variant="text" :aria-label="'Checks: ' + look.text">
            <template #prepend><v-icon :icon="look.icon" :color="look.color"></v-icon></template>
            {{ look.text }}</v-btn>
        </template>
        <div class="checks">
          <findings @go="open = false; $emit('go', $event)"></findings>
          <size-meters></size-meters>
        </div>
      </v-menu>
    `,
  };

  function chooseFile(accept) {
    return new Promise((done) => {
      const input = document.createElement("input");
      input.type = "file";
      input.accept = accept;
      input.addEventListener("change", () => done(input.files[0] ?? null));
      input.addEventListener("cancel", () => done(null));
      input.click();
    });
  }

  root.RipplPage = {
    EDITOR,
    chooseFile,
    PLAYBACK,
    usePlayback,
    pages: [],
    sections: [],
    parts: { PaneEdge, PreviewFrames, PreviewBar, PlayerKeys, SongBar, Checks },
  };
})(globalThis);
