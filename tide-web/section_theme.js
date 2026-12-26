(function (root) {
  "use strict";

  const { EDITOR, sections, parts, chooseFile } = root.RipplPage;
  const words = root.RipplWords;
  const HEX = /^#[0-9a-f]{6}$/i;
  const EDGES = ["top", "bottom", "left", "right"];
  const PICTURE_SIDE = 128;

  function shown(hex) {
    const value = parseInt(hex.slice(1), 16);
    const widen = (part, bits) => (part << (8 - bits)) | (part >> (2 * bits - 8));
    const red = widen((value >> 16) >> 3, 5);
    const green = widen(((value >> 8) & 0xff) >> 2, 6);
    const blue = widen((value & 0xff) >> 3, 5);
    return `rgb(${red} ${green} ${blue})`;
  }

  const ColourPick = {
    props: { modelValue: { type: String, default: "#000000" }, label: { type: String, required: true } },
    emits: ["update:modelValue"],
    setup(props, { emit }) {
      const typed = Vue.ref(props.modelValue);
      const pipette = "EyeDropper" in window;
      Vue.watch(
        () => props.modelValue,
        (value) => {
          typed.value = value;
        },
      );

      function take(value) {
        const hex = String(value).toLowerCase().slice(0, 7);
        typed.value = value;
        if (HEX.test(hex) && hex !== props.modelValue.toLowerCase()) {
          emit("update:modelValue", hex);
        }
      }

      async function lift() {
        try {
          take((await new EyeDropper().open()).sRGBHex);
        } catch {
          typed.value = props.modelValue;
        }
      }
      return { typed, pipette, take, lift, shown };
    },
    template: `
      <v-menu :close-on-content-click="false" location="end" offset="8">
        <template #activator="{ props }">
          <button v-bind="props" class="swatch" :style="{ background: shown(modelValue) }"
            :aria-label="label + ', ' + modelValue"></button>
        </template>
        <div class="picker">
          <v-color-picker :model-value="modelValue" mode="hex" hide-inputs hide-eye-dropper width="280"
            canvas-height="140" rounded="0" elevation="0" @update:model-value="take"></v-color-picker>
          <div class="picker-row">
            <v-text-field :model-value="typed" aria-label="Colour code" spellcheck="false" hide-details
              @update:model-value="take"></v-text-field>
            <v-btn v-if="pipette" icon variant="text" density="comfortable"
              aria-label="Pick a colour from the screen" @click="lift">
              <v-icon icon="colorize"></v-icon>
            </v-btn>
          </div>
        </div>
      </v-menu>
    `,
  };

  const ColourName = {
    props: { modelValue: { type: String, default: "background" }, label: { type: String, required: true } },
    emits: ["update:modelValue"],
    setup() {
      const { colour } = useTheme();
      const items = words.colorGroups.flatMap(({ short, names }) =>
        names.map((name) => ({
          value: name,
          title: short ? `${short} ${words.colors[name][0].toLowerCase()}` : words.colors[name][0],
        })),
      );
      return { items, look: (name) => shown(colour(name)) };
    },
    template: `
      <v-select :model-value="modelValue" :items="items" :label="label"
        @update:model-value="$emit('update:modelValue', $event)">
        <template #prepend-inner><span class="dot" :style="{ background: look(modelValue) }"></span></template>
        <template #item="{ item, props }">
          <v-list-item v-bind="props">
            <template #prepend>
              <span class="dot spaced" :style="{ background: look(props.value) }"></span>
            </template>
          </v-list-item>
        </template>
      </v-select>
    `,
  };

  function useTheme() {
    const editor = Vue.inject(EDITOR);
    const { state, format } = editor;
    const colour = (name) => {
      const own = state.theme.colors?.[name];
      return HEX.test(own) ? own : format.base.colors[name];
    };
    return { editor, state, format, base: format.base, colour };
  }

  function warningsFor(state, test) {
    return state.warnings.filter(({ check }) => test(check)).map(({ text }) => text);
  }

  sections.push({
    key: "about",
    label: "Theme",
    icon: "style",
    order: 10,
    component: {
      setup() {
        const { editor, state, base } = useTheme();
        const text = (key) =>
          Vue.computed({
            get: () => state.theme[key] ?? "",
            set: (value) => editor.set([key], key === "name" ? value : value || null),
          });
        const choice = (key, fallback) =>
          Vue.computed({
            get: () => state.theme[key] ?? fallback,
            set: (value) => editor.set([key], value === fallback ? null : value, null),
          });
        const boxes = Object.entries(words.boxes).map(([value, [title]]) => ({ value, title }));
        const fits = (value) => {
          const size = new TextEncoder().encode(value).length;
          return (size > 0 && size <= 63 && !value.includes("/")) || "1 to 63 bytes, without /";
        };
        const names = Vue.computed(() => state.theme.names ?? {});
        const others = root.RipplPlayerOffers.languageNames;
        return {
          name: text("name"),
          id: Vue.computed({
            get: () => editor.id(),
            set: (value) => editor.set(["id"], value || null),
          }),
          names,
          unnamed: Vue.computed(() => others.filter(({ code }) => names.value[code] === undefined)),
          languageOf: (code) => others.find((each) => each.code === code)?.name ?? code,
          setName: (code, value) => editor.set(["names", code], value),
          fits,
          fitsId: (value) =>
            (/^[a-z0-9]+(-[a-z0-9]+)*$/.test(value) && value.length <= 23) ||
            "Up to 23 small letters and digits, with - between words",
          author: text("author"),
          adapted: text("adapted_from"),
          description: text("description"),
          selection: choice("selection", base.selection),
          stage: choice("cover_flow", "theme"),
          art: choice("home_art", true),
          first: choice("now_playing_first", false),
          boxes,
          stages: [
            { value: "theme", title: "The theme's colours" },
            { value: "dark", title: "The dark look, for light themes" },
          ],
        };
      },
      template: `
        <h2>Theme</h2>
        <div class="form">
          <v-text-field v-model="name" label="Name" :rules="[fits]"></v-text-field>
          <v-text-field v-model="id" label="Id" :rules="[fitsId]" persistent-hint
            hint="The player knows the theme by it. Keep it when you change the name."></v-text-field>
          <v-text-field v-for="(title, code) in names" :key="code" :model-value="title" :rules="[fits]"
            :label="'Name in ' + languageOf(code)" append-icon="delete"
            @click:append="setName(code, null)" @update:model-value="setName(code, $event)"></v-text-field>
          <v-menu v-if="unnamed.length" max-height="360">
            <template #activator="{ props }">
              <v-btn v-bind="props" variant="text" prepend-icon="translate" class="start">Add a name in another
                language</v-btn>
            </template>
            <v-list>
              <v-list-item v-for="each in unnamed" :key="each.code" :title="each.name"
                @click="setName(each.code, name || 'Name')"></v-list-item>
            </v-list>
          </v-menu>
          <v-text-field v-model="author" label="Author" maxlength="40"></v-text-field>
          <v-text-field v-model="adapted" label="Adapted from" maxlength="40"></v-text-field>
          <v-textarea v-model="description" label="Description" maxlength="120" counter="120" rows="2"
            auto-grow></v-textarea>
          <v-select v-model="selection" :items="boxes" label="Selected row"></v-select>
          <v-select v-model="stage" :items="stages" label="Cover Flow's text"></v-select>
          <label class="switch"><span>Album art beside Home<small>Off gives the menu the whole screen</small></span>
            <v-switch v-model="art" aria-label="Album art beside Home"></v-switch></label>
          <label class="switch"><span>Now Playing first<small>At the top of Home while a song is loaded</small></span>
            <v-switch v-model="first" aria-label="Now Playing first"></v-switch></label>
        </div>
      `,
    },
  });

  sections.push({
    key: "colours",
    label: "Colours",
    icon: "palette",
    order: 20,
    finds: ({ check }) => check && (check.color !== undefined || check.kind === "ink" || check.kind === "fills"),
    component: {
      components: { ColourPick },
      setup() {
        const { editor, state, colour } = useTheme();
        const view = Vue.inject("view");
        const own = (name) => state.theme.colors?.[name] !== undefined;
        const { MAIN, allFrom, mainFrom, isDark } = root.RipplMainColours;
        const main = Vue.reactive({});
        const reading = Vue.ref(false);
        const now = () => Object.fromEntries(Object.entries(MAIN).map(([key, name]) => [key, colour(name).toLowerCase()]));
        Vue.watch(() => state.theme, () => Object.assign(main, now()), { immediate: true });

        function setAll() {
          const colors = Object.entries(allFrom(main)).map(([name, value]) => ({ path: ["colors", name], value }));
          editor.change([...colors, { path: ["cover_flow"], value: isDark(main) ? null : "dark" }]);
        }

        async function takePicture() {
          const file = await chooseFile("image/*");
          if (!file) {
            return;
          }
          reading.value = true;
          try {
            Object.assign(main, mainFrom(await root.RipplPicture.decode(await file.arrayBuffer(), PICTURE_SIDE)));
            setAll();
          } catch {
            state.message = `${file.name} can't be read as a picture.`;
          } finally {
            reading.value = false;
          }
        }
        return {
          main,
          mains: [
            ["background", "Background"],
            ["text", "Text"],
            ["highlight", "Selected row"],
          ],
          moved: Vue.computed(() => Object.entries(now()).some(([key, value]) => main[key] !== value)),
          reading,
          setAll,
          takePicture,
          groups: words.colorGroups,
          words: words.colors,
          show: (name) => words.showColor(view, name),
          colour,
          own,
          warnings: (name) => warningsFor(state, (check) => check.color === name),
          set: (name, value) => editor.set(["colors", name], value),
          reset: (name) => editor.set(["colors", name], null, null),
        };
      },
      template: `
        <h2>Colours</h2>
        <p class="hint">Shown as the player shows them, in 16-bit colour.</p>
        <div class="tile">
          <p class="hint">Start from three colours, or from a picture. The others are worked out so they're easy to
            read, and replace the ones below.</p>
          <div class="three">
            <span v-for="[key, title] in mains" :key="key" class="shade">
              <colour-pick v-model="main[key]" :label="'Main colour: ' + title"></colour-pick>{{ title }}</span>
          </div>
          <div class="tile-row">
            <v-btn color="secondary" prepend-icon="palette" :disabled="!moved" @click="setAll">Set all colours</v-btn>
            <v-btn variant="text" prepend-icon="image" :loading="reading" @click="takePicture">From a picture</v-btn>
          </div>
        </div>
        <section v-for="group in groups" :key="group.title">
          <h3>{{ group.title }}</h3>
          <div v-for="name in group.names" :key="name" :data-color="name" class="colour"
            @click.capture="show(name)">
            <colour-pick :model-value="colour(name)" :label="words[name][0]"
              @update:model-value="set(name, $event)"></colour-pick>
            <span class="grow">{{ words[name][0] }}<small>{{ words[name][1] }}</small>
              <small v-for="text in warnings(name)" :key="text" class="warned">{{ text }}</small></span>
            <code>{{ colour(name) }}</code>
            <v-btn icon variant="text" density="compact" :style="{ visibility: own(name) ? '' : 'hidden' }"
              :aria-label="'Reset ' + words[name][0]" @click="reset(name)">
              <v-icon icon="restart_alt" size="20"></v-icon></v-btn>
          </div>
        </section>
      `,
    },
  });

  sections.push({
    key: "accents",
    label: "Accents",
    icon: "invert_colors",
    order: 30,
    screen: "list",
    component: {
      components: { ColourPick },
      setup() {
        const { editor, state, format, colour } = useTheme();
        const view = Vue.inject("view");
        const accents = Vue.computed(() => state.theme.accents ?? []);
        const shades = [
          ["selection_top", "Top"],
          ["selection_background", "Bottom"],
          ["selection_shine", "Shine"],
        ];

        function write(next) {
          editor.set(["accents"], next.length > 0 ? next : null, null);
          view.accent = Math.min(view.accent, Math.max(next.length - 1, 0));
        }

        function add() {
          const made = Object.fromEntries(shades.map(([key]) => [key, colour(key)]));
          write([...accents.value, { name: `Accent ${accents.value.length + 1}`, ...made }]);
          view.accent = accents.value.length;
        }

        function move(index, step) {
          const next = [...accents.value];
          const [taken] = next.splice(index, 1);
          next.splice(index + step, 0, taken);
          write(next);
          view.accent = index + step;
        }
        return {
          accents,
          shades,
          view,
          most: format.limits.accents,
          add,
          move,
          remove: (index) => write(accents.value.filter((_, other) => other !== index)),
          set: (index, key, value) => editor.set(["accents", index, key], value),
          fits: (value) => {
            const size = new TextEncoder().encode(value).length;
            return (size > 0 && size <= 12) || "1 to 12 bytes";
          },
        };
      },
      template: `
        <h2>Accents</h2>
        <p class="hint">Colour choices for the selected row, listed in Settings. The first one is the
          default. Without any, the theme keeps its own.</p>
        <div v-for="(accent, index) in accents" :key="index" class="tile" :class="{ on: index === view.accent }"
          @click="view.accent = index">
          <div class="tile-row">
            <v-text-field :model-value="accent.name" label="Name" :rules="[fits]"
              @update:model-value="set(index, 'name', $event)"></v-text-field>
            <v-btn icon variant="text" density="compact" :disabled="index === 0" aria-label="Move up"
              @click.stop="move(index, -1)"><v-icon icon="arrow_upward" size="20"></v-icon></v-btn>
            <v-btn icon variant="text" density="compact" :disabled="index === accents.length - 1"
              aria-label="Move down" @click.stop="move(index, 1)">
              <v-icon icon="arrow_downward" size="20"></v-icon></v-btn>
            <v-btn icon variant="text" density="compact" aria-label="Remove" @click.stop="remove(index)">
              <v-icon icon="delete" size="20"></v-icon></v-btn>
          </div>
          <div class="tile-row">
            <span v-for="[key, title] in shades" :key="key" class="shade">
              <colour-pick :model-value="accent[key]" :label="title"
                @update:model-value="set(index, key, $event)"></colour-pick>{{ title }}</span>
          </div>
        </div>
        <v-btn color="secondary" prepend-icon="add" :disabled="accents.length >= most" @click="add">Add an accent</v-btn>
      `,
    },
  });

  sections.push({
    key: "boxes",
    label: "Boxes",
    icon: "rounded_corner",
    order: 40,
    component: {
      components: { ColourName },
      setup() {
        const { editor, state, base, colour } = useTheme();
        const view = Vue.inject("view");
        const box = Vue.ref(state.theme.selection ?? base.selection);
        const own = Vue.computed(() => state.theme.boxes?.[box.value]);
        const table = Vue.computed(() => own.value ?? base.boxes[box.value]);
        const names = Object.entries(words.boxes).map(([value, [title]]) => ({ value, title }));
        const fills = Vue.computed(() => [table.value.fill ?? "background"].flat());
        const edges = Vue.computed(() => {
          const listed = table.value.border_edges ?? "all";
          return listed === "all" ? EDGES : listed;
        });

        function set(key, value) {
          const path = ["boxes", box.value];
          const edits = own.value ? [] : [{ path, value: base.boxes[box.value] }];
          editor.change([...edits, { path: [...path, key], value }], path.concat(key).join("."));
        }

        const number = (key, fallback = 0) =>
          Vue.computed({
            get: () => table.value[key] ?? fallback,
            set: (value) => set(key, value === fallback ? null : value),
          });
        const name = (key) =>
          Vue.computed({
            get: () => table.value[key] ?? "background",
            set: (value) => set(key, value),
          });
        const swatch = Vue.computed(() => {
          const [top, bottom = top] = fills.value.map((fill) => shown(colour(fill)));
          const { radius = 0, border_width: width = 0, shine_height: shine = 0, opacity = 100 } = table.value;
          const line = shown(colour(table.value.border ?? "background"));
          const lines = EDGES.filter((edge) => width && edges.value.includes(edge)).map((edge) => [
            `border-${edge}`,
            `${width * 2}px solid ${line}`,
          ]);
          const glow = shine
            ? `inset 0 ${shine * 2}px ${shown(colour(table.value.shine ?? "background"))}`
            : "none";
          return {
            background: `linear-gradient(${top}, ${bottom})`,
            borderRadius: `${radius * 2}px`,
            boxShadow: glow,
            color: shown(colour(table.value.ink ?? "background")),
            opacity: opacity / 100,
            ...Object.fromEntries(lines),
          };
        });

        Vue.watch(box, (key) => {
          view.screen = words.boxes[key][1];
        });
        return {
          box,
          names,
          own,
          fills,
          edges,
          allEdges: EDGES,
          swatch,
          page: Vue.computed(() => shown(colour("background"))),
          setFill: (index, value) =>
            set("fill", fills.value.length > 1 ? fills.value.map((old, at) => (at === index ? value : old)) : value),
          setShaded: (on) => set("fill", on ? [fills.value[0], fills.value[0]] : fills.value[0]),
          setEdges: (list) => set("border_edges", list.length === EDGES.length ? "all" : list),
          inset: Vue.computed(() => table.value.inset ?? [0, 0]),
          setInset: (index, value) => {
            const next = [...(table.value.inset ?? [0, 0])];
            next[index] = value;
            set("inset", next.some(Boolean) ? next : null);
          },
          ink: name("ink"),
          border: name("border"),
          borderWidth: number("border_width"),
          shine: name("shine"),
          shineHeight: number("shine_height"),
          radius: number("radius"),
          opacity: number("opacity", 100),
          warnings: Vue.computed(() =>
            warningsFor(state, (check) => {
              const target = check.box || (state.theme.selection ?? base.selection);
              return check.kind !== "pair" && check.box !== undefined && target === box.value;
            }),
          ),
          reset: () => editor.set(["boxes", box.value], null, null),
        };
      },
      template: `
        <h2>Boxes</h2>
        <div class="form">
          <v-select v-model="box" :items="names" label="Box"></v-select>
          <div class="box-view" :style="{ background: page }"><div :style="swatch">Aa</div></div>
          <small v-for="text in warnings" :key="text" class="warned">{{ text }}</small>
          <label class="switch"><span>Shaded</span>
            <v-switch :model-value="fills.length > 1" aria-label="Shaded" @update:model-value="setShaded"></v-switch></label>
          <div class="pair">
            <colour-name :model-value="fills[0]" :label="fills.length > 1 ? 'Top' : 'Fill'"
              @update:model-value="setFill(0, $event)"></colour-name>
            <colour-name v-if="fills.length > 1" :model-value="fills[1]" label="Bottom"
              @update:model-value="setFill(1, $event)"></colour-name>
          </div>
          <colour-name v-model="ink" label="Text and arrow"></colour-name>
          <h3>Border</h3>
          <div class="pair">
            <v-number-input v-model="borderWidth" :min="0" :max="16" label="Width"></v-number-input>
            <colour-name v-if="borderWidth" v-model="border" label="Colour"></colour-name>
          </div>
          <v-chip-group v-if="borderWidth" :model-value="edges" multiple @update:model-value="setEdges">
            <v-chip v-for="edge in allEdges" :key="edge" :value="edge" filter rounded="lg" variant="outlined">{{ edge }}</v-chip>
          </v-chip-group>
          <h3>Shine</h3>
          <div class="pair">
            <v-number-input v-model="shineHeight" :min="0" :max="16" label="Height"></v-number-input>
            <colour-name v-if="shineHeight" v-model="shine" label="Colour"></colour-name>
          </div>
          <h3>Shape</h3>
          <div class="slide"><span>Corners</span><v-slider v-model="radius" min="0" max="32" step="1" aria-label="Corners"></v-slider><b>{{ radius }}</b></div>
          <div class="slide"><span>Opacity</span><v-slider v-model="opacity" min="0" max="100" step="5" aria-label="Opacity"></v-slider><b>{{ opacity }}%</b></div>
          <div class="pair">
            <v-number-input :model-value="inset[0]" :min="0" :max="60" label="Inset across"
              @update:model-value="setInset(0, $event)"></v-number-input>
            <v-number-input :model-value="inset[1]" :min="0" :max="60" label="Inset down"
              @update:model-value="setInset(1, $event)"></v-number-input>
          </div>
          <v-btn v-if="own" color="secondary" prepend-icon="restart_alt" @click="reset">Use the player's own</v-btn>
        </div>
      `,
    },
  });

  sections.push({
    key: "spacing",
    label: "Spacing",
    icon: "format_line_spacing",
    order: 50,
    screen: "list",
    component: {
      setup() {
        const { editor, state, format } = useTheme();
        const worn = Vue.shallowRef([]);
        const read = () => {
          worn.value = editor.stage.frames[0].preview.spacing(format.spacing.length);
        };
        Vue.onActivated(read);
        Vue.watch(() => state.package, () => requestAnimationFrame(read));
        return {
          rows: format.spacing,
          words: words.spacing,
          value: (row, index) => {
            const used = worn.value[index] ?? 0;
            const margin = worn.value[format.spacing.findIndex(({ name }) => name === "padding")];
            return state.theme.spacing?.[row.name] ?? (used < row.least ? margin : used) ?? row.least;
          },
          own: (row) => state.theme.spacing?.[row.name] !== undefined,
          set: (row, value) => editor.set(["spacing", row.name], value),
          reset: (row) => editor.set(["spacing", row.name], null, null),
        };
      },
      template: `
        <h2>Spacing</h2>
        <p class="hint">In pixels. The screen is 320 × 170.</p>
        <div v-for="(row, index) in rows" :key="row.name" class="spacing">
          <div class="tile-row"><span class="grow">{{ words[row.name] }}</span><b>{{ value(row, index) }}</b>
            <v-btn icon variant="text" density="compact" :style="{ visibility: own(row) ? '' : 'hidden' }"
              :aria-label="'Reset ' + words[row.name]" @click="reset(row)">
              <v-icon icon="restart_alt" size="20"></v-icon></v-btn></div>
          <v-slider :model-value="value(row, index)" :min="row.least" :max="row.most" step="1"
            :aria-label="words[row.name]" @update:model-value="set(row, $event)"></v-slider>
        </div>
      `,
    },
  });

  const LAYOUTS = ["now_playing", "now_playing_portrait"];
  const ALIGNS = ["left", "center", "right"];
  const chosenPart = Vue.shallowReactive({ side: 0, name: null });

  function useLayout() {
    const { editor, state, format } = useTheme();
    const placed = Vue.shallowRef([[], []]);
    const read = () => {
      placed.value = editor.stage.frames.map(({ preview }) => preview.layout(format.layout.length));
    };
    const part = (side, name) => {
      const index = format.layout.findIndex((item) => item.name === name);
      const own = state.theme[LAYOUTS[side]]?.[name];
      const [x = 0, y = 0, width = 0, height = 0, align = 0] = placed.value[side][index] ?? [];
      const usual = { x, y, width, height, align: ALIGNS[align] ?? "left" };
      if (!own || own.hide) {
        return { ...usual, own: Boolean(own), hidden: Boolean(own?.hide) };
      }
      const sized = name === "cover" ? { width: own.size, height: own.size } : {};
      const { height: standard } = format.layout[index];
      return { ...usual, height: standard, align: "left", ...own, ...sized, own: true, hidden: false };
    };
    const place = (side, name, next) => {
      const now = { ...part(side, name), ...next };
      const path = [LAYOUTS[side], name];
      const value =
        name === "cover"
          ? { x: now.x, y: now.y, size: Math.max(1, Math.min(170, now.width)) }
          : { x: now.x, y: now.y, width: now.width, height: Math.min(255, now.height), align: now.align };
      editor.set(path, value);
    };
    return { editor, state, format, read, part, place };
  }

  const LayoutHandles = {
    components: { CanvasHandles: parts.CanvasHandles },
    props: { item: Object, scale: Number },
    setup(props) {
      const { state, format, read, part, place } = useLayout();
      const view = Vue.inject("view");
      const side = props.item.index;
      Vue.onMounted(() => setTimeout(read, 100));
      Vue.watch(() => state.package, () => requestAnimationFrame(read));
      Vue.watch(() => view.song, () => setTimeout(read, 100));
      const shapes = Vue.computed(() =>
        state.theme.now_playing_scene || view.screen !== "playing"
          ? []
          : format.layout
              .filter(({ name }) => name !== "lyrics" || view.song === "lyrics")
              .map(({ name }) => {
                const { x, y, width, height, hidden } = part(side, name);
                return { id: name, rect: { x, y, width, height }, square: name === "cover", hidden };
              })
              .filter(({ hidden, rect }) => !hidden && rect.width > 0),
      );
      return {
        shapes,
        selected: Vue.computed(() => (chosenPart.side === side ? chosenPart.name : null)),
        select: (name) => Object.assign(chosenPart, { side, name }),
        place: (name, rect) => place(side, name, rect),
      };
    },
    template: `
      <canvas-handles :size="item" :scale="scale" :shapes="shapes" :selected="selected"
        @select="select" @place="place"></canvas-handles>
    `,
  };

  sections.push({
    key: "layout",
    label: "Layout",
    icon: "dashboard",
    order: 60,
    screen: "playing",
    help: "Drag the parts, or use the arrow keys. Hold Alt to measure, and Ctrl to place without snapping.",
    overlay: LayoutHandles,
    component: {
      setup() {
        const { editor, state, format, read, part, place } = useLayout();
        const view = Vue.inject("view");
        Vue.watch(
          () => view.side,
          (side) => side < LAYOUTS.length && Object.assign(chosenPart, { side }),
          { immediate: true },
        );
        Vue.onActivated(() => setTimeout(read, 100));
        Vue.watch(() => state.package, () => requestAnimationFrame(read));
        const chosen = Vue.computed(() => (chosenPart.name ? part(chosenPart.side, chosenPart.name) : null));
        return {
          chosenPart,
          chosen,
          turn: (side) => {
            chosenPart.side = side;
            view.side = view.side < LAYOUTS.length ? side : view.side;
          },
          parts: format.layout.map(({ name }) => name),
          words: words.layout,
          aligns: ALIGNS,
          scene: Vue.computed(() => Boolean(state.theme.now_playing_scene)),
          part,
          pick: (name) => {
            chosenPart.name = chosenPart.name === name ? null : name;
          },
          set: (key, value) => place(chosenPart.side, chosenPart.name, { [key]: value }),
          reset: (name) => editor.set([LAYOUTS[chosenPart.side], name], null, null),
          toggle: (name) => {
            const { hidden } = part(chosenPart.side, name);
            editor.set([LAYOUTS[chosenPart.side], name], hidden ? null : { hide: true }, null);
          },
        };
      },
      template: `
        <h2>Now Playing layout</h2>
        <p v-if="scene" class="hint">This theme draws Now Playing with a scene, so the standard layout
          isn't shown. Change the scene in Scenes, or remove it there to use this.</p>
        <template v-else>
          <p class="hint">Drag the parts on the preview, or set them here. Parts you leave alone stay
            where the player puts them.</p>
          <v-btn-toggle :model-value="chosenPart.side" mandatory color="secondary" density="comfortable" class="sides"
            @update:model-value="turn">
            <v-btn :value="0" prepend-icon="crop_landscape">Landscape</v-btn>
            <v-btn :value="1" prepend-icon="crop_portrait">Portrait</v-btn>
          </v-btn-toggle>
          <div v-for="name in parts" :key="name" class="part" :class="{ on: chosenPart.name === name }">
            <button class="grow" @click="pick(name)">{{ words[name] }}
              <small v-if="part(chosenPart.side, name).own">{{ part(chosenPart.side, name).hidden ? "Hidden" : "Moved" }}</small></button>
            <v-btn v-if="part(chosenPart.side, name).own" icon variant="text" density="compact"
              :aria-label="'Reset ' + words[name]" @click="reset(name)">
              <v-icon icon="restart_alt" size="20"></v-icon></v-btn>
            <v-btn icon variant="text" density="compact"
              :aria-label="(part(chosenPart.side, name).hidden ? 'Show ' : 'Hide ') + words[name]" @click="toggle(name)">
              <v-icon :icon="part(chosenPart.side, name).hidden ? 'visibility_off' : 'visibility'" size="20"></v-icon></v-btn>
            <div v-if="chosenPart.name === name && !chosen.hidden" class="part-form">
              <v-number-input :model-value="chosen.x" :min="-320" :max="320" label="X" @update:model-value="set('x', $event)"></v-number-input>
              <v-number-input :model-value="chosen.y" :min="-320" :max="320" label="Y" @update:model-value="set('y', $event)"></v-number-input>
              <v-number-input :model-value="chosen.width" :min="1" :max="name === 'cover' ? 170 : 320"
                :label="name === 'cover' ? 'Size' : 'Width'" @update:model-value="set('width', $event)"></v-number-input>
              <v-number-input v-if="name !== 'cover'" :model-value="chosen.height" :min="1" :max="255" label="Height"
                @update:model-value="set('height', $event)"></v-number-input>
              <v-btn-toggle v-if="!['cover', 'progress', 'times'].includes(name)" :model-value="chosen.align" mandatory
                color="secondary" density="compact" class="aligns" @update:model-value="set('align', $event)">
                <v-btn v-for="align in aligns" :key="align" :value="align" icon :aria-label="align">
                  <v-icon :icon="'format_align_' + align" size="20"></v-icon></v-btn>
              </v-btn-toggle>
            </div>
          </div>
        </template>
      `,
    },
  });

  root.RipplFields = { ColourPick, ColourName, shown, useTheme };
})(globalThis);
