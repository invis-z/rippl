(function (root) {
  "use strict";

  const { EDITOR, sections, chooseFile } = root.RipplPage;
  const icons = root.RipplIconPixels;
  const LONGEST = 1280;
  const WALLS = [
    { key: "wallpaper", title: "Landscape", size: "320 × 170", portrait: false },
    { key: "wallpaper_portrait", title: "Portrait", size: "170 × 320", portrait: true },
  ];
  const ICON_GROUPS = [
    {
      title: "Status bar",
      names: ["status_play", "status_pause", "status_bluetooth", "status_bolt", "battery", "battery_level"],
    },
    {
      title: "Status bar, portrait",
      names: [
        "status_play_large",
        "status_pause_large",
        "status_bluetooth_large",
        "status_bolt_large",
        "battery_large",
        "battery_level_large",
      ],
    },
    { title: "Rows", names: ["chevron"] },
    { title: "Over the cover", names: ["badge_play", "badge_pause", "badge_next", "badge_previous"] },
    {
      title: "Home scene",
      names: [
        "home_music",
        "home_audiobooks",
        "home_podcasts",
        "home_settings",
        "home_diagnostics",
        "home_now_playing",
      ],
    },
  ];
  const ICON_WORDS = {
    play: "Play",
    pause: "Pause",
    bluetooth: "Bluetooth",
    bolt: "Charging",
    battery: "Battery",
    battery_level: "Charge",
    chevron: "Arrow",
    next: "Next",
    previous: "Previous",
    music: "Music",
    audiobooks: "Audiobooks",
    podcasts: "Podcasts",
    settings: "Settings",
    diagnostics: "Diagnostics",
    now_playing: "Now Playing",
  };

  function iconTitle(name) {
    return ICON_WORDS[name.replace(/^(status|badge|home)_/, "").replace(/_large$/, "")];
  }

  function canvasOf(width, height) {
    const canvas = document.createElement("canvas");
    canvas.width = width;
    canvas.height = height;
    return canvas;
  }

  async function fitPicture(file) {
    const picture = await createImageBitmap(file);
    const known = /^image\/(png|jpeg)$/.test(file.type);
    const longest = Math.max(picture.width, picture.height);
    if (known && longest <= LONGEST) {
      return { bytes: new Uint8Array(await file.arrayBuffer()), ending: file.type.slice(6) };
    }
    const scale = Math.min(1, LONGEST / longest);
    const canvas = canvasOf(Math.round(picture.width * scale), Math.round(picture.height * scale));
    canvas.getContext("2d").drawImage(picture, 0, 0, canvas.width, canvas.height);
    const type = file.type === "image/jpeg" ? file.type : "image/png";
    const blob = await new Promise((done) => canvas.toBlob(done, type, 0.92));
    return { bytes: new Uint8Array(await blob.arrayBuffer()), ending: type.slice(6) };
  }

  sections.push({
    key: "wallpaper",
    label: "Wallpaper",
    icon: "wallpaper",
    order: 70,
    screen: "list",
    finds: ({ check }) => check?.kind === "wallpaper",
    component: {
      setup() {
        const editor = Vue.inject(EDITOR);
        const { state } = editor;
        const over = Vue.ref(null);
        const shown = Vue.shallowRef({});

        Vue.watch(
          () => [state.files, state.theme],
          () => {
            const next = {};
            for (const { key } of WALLS) {
              const name = state.theme[key]?.image;
              const bytes = state.files.get(name);
              const old = shown.value[key];
              if (bytes && old?.bytes === bytes) {
                next[key] = old;
                continue;
              }
              if (bytes) {
                next[key] = { bytes, url: URL.createObjectURL(new Blob([bytes])) };
              }
              if (old) {
                URL.revokeObjectURL(old.url);
              }
            }
            shown.value = next;
          },
          { immediate: true },
        );

        async function put(key, file) {
          over.value = null;
          if (!file) {
            return;
          }
          try {
            const { bytes, ending } = await fitPicture(file);
            const name = `${editor.stem()}${key === "wallpaper" ? "" : "_portrait"}.${ending === "jpeg" ? "jpg" : ending}`;
            const dim = state.theme[key]?.dim ?? 40;
            editor.place(name, bytes, [{ path: [key], value: { image: name, dim } }]);
          } catch {
            state.message = "That isn't a picture the browser can read.";
          }
        }
        return {
          state,
          walls: WALLS,
          shown,
          over,
          put,
          choose: async (key) => put(key, await chooseFile("image/*")),
          drawn: (key) => Boolean(state.theme[key]?.rows),
          dim: (key) => state.theme[key]?.dim ?? 0,
          setDim: (key, value) => editor.set([key, "dim"], value),
          remove: (key) => editor.set([key], null, null),
          warnings: Vue.computed(() => state.warnings.filter(({ check }) => check.kind === "wallpaper")),
        };
      },
      template: `
        <h2>Wallpaper</h2>
        <p class="hint">A picture behind lists, menus and the standard Now Playing, in 16 colours. The
          preview shows it as the player draws it.</p>
        <small v-for="warning in warnings" :key="warning.text" class="warned">{{ warning.text }}</small>
        <section v-for="wall in walls" :key="wall.key">
          <h3>{{ wall.title }}, {{ wall.size }}</h3>
          <button class="drop-zone" :class="{ over: over === wall.key, upright: wall.portrait, full: shown[wall.key] }"
            :aria-label="'Choose a picture for ' + wall.title" @click="choose(wall.key)"
            @dragover.prevent.stop="over = wall.key" @dragleave="over = null"
            @drop.prevent.stop="put(wall.key, $event.dataTransfer.files[0])">
            <img v-if="shown[wall.key]" :src="shown[wall.key].url" alt="">
            <span v-else-if="drawn(wall.key)">Written out in the source</span>
            <span v-else><v-icon icon="add_photo_alternate" size="32"></v-icon>Drop a picture, or click to choose</span>
          </button>
          <template v-if="state.theme[wall.key]">
            <div v-if="!drawn(wall.key)" class="slide"><span>Dim</span>
              <v-slider :model-value="dim(wall.key)" min="0" max="90" step="1" aria-label="Dim"
                @update:model-value="setDim(wall.key, $event)"></v-slider><b>{{ dim(wall.key) }}%</b></div>
            <v-btn color="secondary" prepend-icon="delete" @click="remove(wall.key)">Remove</v-btn>
          </template>
        </section>
      `,
    },
  });

  const PixelGrid = {
    props: { levels: { type: Array, required: true }, level: Number, fill: Boolean },
    emits: ["draw", "start"],
    setup(props, { emit }) {
      const canvas = Vue.ref(null);
      const cell = Vue.computed(() => Math.floor(Math.min(336 / props.levels[0].length, 336 / props.levels.length, 28)));
      let holding = false;

      function draw() {
        const context = canvas.value.getContext("2d");
        const style = getComputedStyle(canvas.value);
        const [ink, line] = [style.color, style.getPropertyValue("--grid-line")];
        const side = cell.value * devicePixelRatio;
        canvas.value.width = props.levels[0].length * side;
        canvas.value.height = props.levels.length * side;
        props.levels.forEach((row, y) =>
          row.forEach((level, x) => {
            context.globalAlpha = level / icons.SOLID;
            context.fillStyle = ink;
            context.fillRect(x * side, y * side, side, side);
            context.globalAlpha = 1;
            context.strokeStyle = line;
            context.strokeRect(x * side + 0.5, y * side + 0.5, side, side);
          }),
        );
      }

      function place(event) {
        const box = canvas.value.getBoundingClientRect();
        return [Math.floor((event.clientX - box.x) / cell.value), Math.floor((event.clientY - box.y) / cell.value)];
      }

      function paint(event) {
        const level = event.buttons === 2 ? 0 : props.level;
        emit("draw", place(event), level);
      }

      function down(event) {
        canvas.value.setPointerCapture(event.pointerId);
        holding = !props.fill;
        emit("start");
        paint(event);
      }

      function move(event) {
        if (holding && event.buttons) {
          paint(event);
        }
      }
      Vue.onMounted(draw);
      Vue.watch(() => [props.levels, cell.value], draw, { flush: "post" });
      return { canvas, cell, down, move };
    },
    template: `
      <canvas ref="canvas" class="pixels" role="img" aria-label="The icon's pixels"
        :style="{ width: levels[0].length * cell + 'px' }"
        @pointerdown.prevent="down" @pointermove="move" @contextmenu.prevent></canvas>
    `,
  };

  const IconView = {
    props: { rows: { type: Array, required: true } },
    setup(props) {
      const shades = Vue.computed(() =>
        icons.fromRows(props.rows).flatMap((row, y) =>
          row.flatMap((level, x) => (level ? [{ x, y, opacity: level / icons.SOLID }] : [])),
        ),
      );
      return { shades };
    },
    template: `
      <svg class="icon-view" :viewBox="'0 0 ' + rows[0].length + ' ' + rows.length" aria-hidden="true">
        <rect v-for="dot in shades" :key="dot.x + ',' + dot.y" :x="dot.x" :y="dot.y" width="1.02" height="1.02"
          :opacity="dot.opacity" fill="currentColor"></rect>
      </svg>
    `,
  };

  sections.push({
    key: "icons",
    label: "Icons",
    icon: "interests",
    order: 75,
    component: {
      components: { PixelGrid, IconView },
      setup() {
        const editor = Vue.inject(EDITOR);
        const view = Vue.inject("view");
        const { state, format } = editor;
        const name = Vue.ref("chevron");
        const level = Vue.ref(icons.SOLID);
        const fill = Vue.ref(false);
        const stroke = Vue.ref(0);
        const limits = Object.fromEntries(format.icons.map((icon) => [icon.name, icon]));
        const rows = (key) => {
          const found = state.theme.icons?.[key];
          return Array.isArray(found) && found.length > 0 && found[0] ? found : null;
        };
        const levels = Vue.computed(() => (rows(name.value) ? icons.fromRows(rows(name.value)) : null));

        function write(next, key = null) {
          const twin = icons.PAIRS[name.value];
          const edits = [{ path: ["icons", name.value], value: icons.toRows(next) }];
          if (twin) {
            const [width, height] = [next[0].length, next.length];
            const old = rows(twin);
            const fits = old && old[0].length === width && old.length === height;
            if (!fits) {
              const made = old ? icons.resized(icons.fromRows(old), width, height) : icons.starter(twin, width, height);
              edits.push({ path: ["icons", twin], value: icons.toRows(made) });
            }
          }
          editor.change(edits, key);
        }

        function start() {
          const { width, height } = limits[name.value];
          write(icons.starter(name.value, width, height));
        }

        function remove() {
          const twin = icons.PAIRS[name.value];
          const names = twin ? [name.value, twin] : [name.value];
          editor.change(names.map((key) => ({ path: ["icons", key], value: null })));
        }

        async function bring() {
          const file = await chooseFile("image/*");
          if (!file) {
            return;
          }
          try {
            const picture = await createImageBitmap(file);
            const limit = limits[name.value];
            const scale = Math.min(limit.width / picture.width, limit.height / picture.height, 1);
            const canvas = canvasOf(
              Math.max(1, Math.round(picture.width * scale)),
              Math.max(1, Math.round(picture.height * scale)),
            );
            const context = canvas.getContext("2d");
            context.imageSmoothingQuality = "high";
            context.drawImage(picture, 0, 0, canvas.width, canvas.height);
            write(icons.fromPixels(context.getImageData(0, 0, canvas.width, canvas.height)));
          } catch {
            state.message = "That isn't a picture the browser can read.";
          }
        }

        Vue.watch(name, (key) => {
          view.screen = key.startsWith("home_") ? "home" : /^(chevron|battery)/.test(key) ? "list" : "playing";
        });
        return {
          state,
          name,
          level,
          fill,
          groups: ICON_GROUPS,
          title: iconTitle,
          rows,
          levels,
          limit: Vue.computed(() => limits[name.value]),
          start,
          remove,
          bring,
          begin: () => stroke.value++,
          draw: ([x, y], shade) => {
            const next = (fill.value ? icons.filled : icons.painted)(levels.value, x, y, shade);
            if (next !== levels.value) {
              write(next, `gesture icon ${name.value} ${stroke.value}`);
            }
          },
          resize: (width, height) => write(icons.resized(levels.value, width, height)),
          shift: (right, down) => write(icons.shifted(levels.value, right, down)),
          mirror: () => write(icons.mirrored(levels.value)),
          homeless: Vue.computed(() => name.value.startsWith("home_") && !state.theme.home_scene),
        };
      },
      template: `
        <h2>Icons</h2>
        <p class="hint">{{ title(name) }}, at most {{ limit.width }} × {{ limit.height }}. Pick another below.</p>
        <p v-if="homeless" class="hint">Home icons only show in a Home scene that draws them.</p>
        <div v-if="!levels" class="tile-row">
          <v-btn color="secondary" prepend-icon="edit" @click="start">Draw one</v-btn>
          <v-btn color="secondary" prepend-icon="image" @click="bring">Use a picture</v-btn>
        </div>
        <template v-else>
          <pixel-grid :levels="levels" :level="level" :fill="fill" @start="begin" @draw="draw"></pixel-grid>
          <div class="levels" role="group" aria-label="Opacity to draw with">
            <button v-for="shade in 16" :key="shade" :class="{ on: level === shade - 1 }"
              :aria-label="Math.round((shade - 1) * 100 / 15) + '%'" @click="level = shade - 1">
              <span :style="{ opacity: (shade - 1) / 15 }"></span></button>
          </div>
          <p class="hint">Right-click to erase.</p>
          <div class="tile-row tools">
            <v-btn-toggle v-model="fill" mandatory color="secondary" density="compact">
              <v-btn :value="false" icon aria-label="Draw"><v-icon icon="edit" size="20"></v-icon></v-btn>
              <v-btn :value="true" icon aria-label="Fill"><v-icon icon="format_color_fill" size="20"></v-icon></v-btn>
            </v-btn-toggle>
            <v-btn icon variant="text" density="compact" aria-label="Move left" @click="shift(-1, 0)"><v-icon icon="arrow_back" size="20"></v-icon></v-btn>
            <v-btn icon variant="text" density="compact" aria-label="Move right" @click="shift(1, 0)"><v-icon icon="arrow_forward" size="20"></v-icon></v-btn>
            <v-btn icon variant="text" density="compact" aria-label="Move up" @click="shift(0, -1)"><v-icon icon="arrow_upward" size="20"></v-icon></v-btn>
            <v-btn icon variant="text" density="compact" aria-label="Move down" @click="shift(0, 1)"><v-icon icon="arrow_downward" size="20"></v-icon></v-btn>
            <v-btn icon variant="text" density="compact" aria-label="Mirror" @click="mirror"><v-icon icon="flip" size="20"></v-icon></v-btn>
          </div>
          <div class="pair sized">
            <v-number-input :model-value="levels[0].length" :min="1" :max="limit.width" label="Width"
              @update:model-value="resize($event, levels.length)"></v-number-input>
            <v-number-input :model-value="levels.length" :min="1" :max="limit.height" label="Height"
              @update:model-value="resize(levels[0].length, $event)"></v-number-input>
          </div>
          <div class="tile-row">
            <v-btn color="secondary" prepend-icon="image" @click="bring">Use a picture</v-btn>
            <v-btn color="secondary" prepend-icon="restart_alt" @click="remove">Usual icon</v-btn>
          </div>
        </template>
        <section v-for="group in groups" :key="group.title">
          <h3>{{ group.title }}</h3>
          <div class="icon-list">
            <button v-for="key in group.names" :key="key" :class="{ on: key === name }" @click="name = key">
              <icon-view v-if="rows(key)" :rows="rows(key)"></icon-view>
              <span v-else class="usual">usual</span>{{ title(key) }}
            </button>
          </div>
        </section>
      `,
    },
  });
})(globalThis);
