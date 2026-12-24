(function (root) {
  "use strict";

  const { EDITOR, sections, parts } = root.RipplPage;
  const { OPERATIONS, TEMPLATES } = root.RipplSceneShapes;
  const { insertAfter, removeStatement, patch, evaluate, parse } = root.RipplSceneEdit;
  const { ColourPick, useTheme } = root.RipplFields;
  const EVERY_MS = 100;
  const SCENES = [
    { key: "now_playing_scene", title: "Now Playing", screen: "playing" },
    { key: "home_scene", title: "Home", screen: "home" },
  ];
  const EXAMPLES = {
    now_playing_scene: [
      ["mixtape", "Mixtape"],
      ["turntable", "Turntable"],
      ["cassette_player", "Cassette Player"],
      ["capsule", "Capsule"],
    ],
    home_scene: [["capsule", "Capsule"]],
  };
  const STARTS = {
    now_playing_scene: `const PAPER = #14161c
const INK = #f4f4f6
const SOFT = #a0a4b0
const TRACK = #3a3e4a
const HOT = #ffaa40

rect(x, y, width, height, PAPER)
if width > height {
    cover(x + 12, y + 12, 118)
    line(song, title, x + 144, y + 28, 164, 22, left, INK)
    line(artist, body, x + 144, y + 52, 164, 22, left, SOFT)
    line(album, body, x + 144, y + 74, 164, 22, left, SOFT)
    bar(x + 12, y + 142, 296, 3, TRACK, INK, HOT)
    times(small, x + 12, y + 148, 296, 16, SOFT, SOFT)
} else {
    cover(x + 21, y + 24, 128)
    line(song, title, x + 10, y + 172, 150, 22, center, INK)
    line(artist, body, x + 10, y + 196, 150, 22, center, SOFT)
    line(album, body, x + 10, y + 218, 150, 22, center, SOFT)
    bar(x + 10, y + 284, 150, 3, TRACK, INK, HOT)
    times(small, x + 10, y + 290, 150, 16, SOFT, SOFT)
}
`,
    home_scene: `const ACCENT = #7fd3ff

backdrop(x, y, width, height)
rect(x, y, 4, height, ACCENT)
menu(x + 4, y, width - 4, height)
`,
  };
  const PLAIN_PINS = {
    x: [
      ["x", "Left"],
      ["x + width / 2", "Middle"],
      ["x + width", "Right"],
    ],
    y: [
      ["y", "Top"],
      ["y + height / 2", "Middle"],
      ["y + height", "Bottom"],
    ],
  };

  const chosen = Vue.shallowReactive({ call: null, copy: 0, side: 0, from: null });
  const options = Vue.shallowReactive({ key: SCENES[0].key, together: false, guides: true });
  const traced = Vue.shallowReactive([[], []]);
  let gesture = 0;

  function choose(call, copy = 0, side = chosen.side, from = "canvas") {
    Object.assign(chosen, { call, copy, side, from });
  }

  function useScene() {
    const editor = Vue.inject(EDITOR);
    const { state } = editor;
    const scene = Vue.computed(() => state.scenes[options.key] ?? null);
    const shape = Vue.computed(() => {
      if (chosen.call === null) {
        return null;
      }
      const shown = (side) => {
        const copies = traced[side].filter(({ call }) => call === chosen.call);
        return copies.find(({ copy }) => copy === chosen.copy) ?? copies[0];
      };
      return shown(chosen.side) ?? shown(1 - chosen.side) ?? null;
    });

    function fresh(act) {
      editor.flush();
      if (scene.value && !state.error) {
        act(scene.value);
      }
    }
    const write = (text, step = null) => editor.setScript(options.key, text, step);
    return { editor, state, scene, shape, write, fresh };
  }

  function follow(editor) {
    const { stage, state } = editor;
    const last = [null, null];
    let at = 0;
    return stage.onFrame(() => {
      const now = performance.now();
      const scene = state.scenes[options.key];
      const changed = last.scene !== scene;
      if (!changed && now - at < EVERY_MS) {
        return;
      }
      at = now;
      last.scene = scene;
      const live = scene && stage.onScene === options.key;
      stage.frames.forEach(({ preview }, side) => {
        const trace = live ? preview.trace() : null;
        const same =
          !changed &&
          trace !== null &&
          trace.all.length === last[side]?.length &&
          trace.all.every((value, index) => value === last[side][index]);
        if (!same && (trace !== null || traced[side].length > 0)) {
          last[side] = trace?.all ?? null;
          traced[side] = trace ? scene.shapes(trace) : [];
        }
      });
    });
  }

  const SceneHandles = {
    components: { CanvasHandles: parts.CanvasHandles },
    props: { item: Object, scale: Number },
    setup(props) {
      const { scene, shape, write, fresh } = useScene();
      const side = props.item.index;
      const shapes = Vue.computed(() => traced[side]);
      const mine = Vue.computed(() =>
        chosen.call === null
          ? null
          : (shapes.value.find(({ id }) => id === `${chosen.call}:${chosen.copy}`) ??
            shapes.value.find(({ call }) => call === chosen.call) ??
            null),
      );
      let grabbed = null;

      const anchors = Vue.computed(() =>
        mine.value && mine.value.turn === 0
          ? scene.value.anchors(mine.value).filter(({ anchor, at }) => anchor !== null && at !== null)
          : [],
      );
      const guides = Vue.computed(() => {
        const own = anchors.value
          .filter(({ anchor }) => anchor !== "")
          .map(({ axis, at, anchor }) => ({ axis, at, label: anchor }));
        const sample = shapes.value[0];
        if (!options.guides || !scene.value || !sample || sample.turn !== 0) {
          return own;
        }
        const names = scene.value.guides();
        const quiet = ["x", "y"].flatMap((axis) =>
          names[axis]
            .map((name) => ({ axis, at: sample.look(name), label: name, quiet: true }))
            .filter(({ at }) => at !== null),
        );
        return [...quiet, ...own];
      });
      const lines = Vue.computed(() =>
        anchors.value
          .filter(({ offset }) => offset !== 0)
          .map(({ axis, at, offset, unit }) => {
            const { flat } = mine.value;
            const disc = OPERATIONS[mine.value.name].form === "disc";
            const across = axis === "x" ? "y" : "x";
            const size = axis === "x" ? "height" : "width";
            const to = at + offset / unit;
            return {
              axis,
              from: Math.min(at, to),
              to: Math.max(at, to),
              at: flat[across] + (disc ? flat[size] / 2 : Math.min(flat[size] / 2, 12)),
              label: String(Math.round((offset / unit) * 10) / 10),
            };
          }),
      );

      function placeShape(id, rect) {
        if (grabbed) {
          const { from, target } = grabbed;
          write(from.moved(target, rect, options.together), `gesture ${gesture}`);
          return;
        }
        const old = shapes.value.find((other) => other.id === id);
        fresh((current) => write(current.moved(old, rect, options.together), `nudge ${old.call}`));
      }

      function release() {
        grabbed = null;
      }
      Vue.onMounted(() => window.addEventListener("pointerup", release, true));
      Vue.onBeforeUnmount(() => window.removeEventListener("pointerup", release, true));
      return {
        shapes,
        mine,
        guides,
        lines,
        twins: Vue.computed(() =>
          shapes.value
            .filter(({ call, id }) => call === chosen.call && id !== mine.value?.id)
            .map(({ rect }) => rect),
        ),
        select: (id) => {
          const found = shapes.value.find((other) => other.id === id);
          choose(found?.call ?? null, found?.copy ?? 0, side);
        },
        grab: (id) => {
          gesture++;
          grabbed = { from: scene.value, target: shapes.value.find((other) => other.id === id) };
        },
        placeShape,
        shape,
      };
    },
    template: `
      <canvas-handles :size="item" :scale="scale" :shapes="shapes" :selected="mine ? mine.id : null"
        :guides="guides" :distances="lines" :twins="twins" @select="select" @grab="grab"
        @place="placeShape"></canvas-handles>
    `,
  };

  const ScenePanel = {
    components: { CodeEditor: root.RipplCodeEditor, ColourPick },
    setup() {
      const { editor, state, scene, write } = useScene();
      const view = Vue.inject("view");
      const { colour } = useTheme();
      const table = Vue.computed(() => state.theme[options.key] ?? null);
      const source = Vue.computed(() => {
        void state.files;
        return table.value ? (editor.script(options.key) ?? "") : "";
      });
      const error = Vue.computed(() => (state.error?.source === options.key ? state.error : null));
      const reveal = Vue.computed(() => {
        if (chosen.call === null || chosen.from !== "canvas" || !scene.value) {
          return null;
        }
        const span = scene.value.outline.calls[chosen.call]?.span;
        return span ? { start: span[0], end: span[1] } : null;
      });
      let stop = null;

      function switchTo(key) {
        options.key = key;
        choose(null);
        view.screen = SCENES.find((other) => other.key === key).screen;
      }

      function start(made) {
        editor.set([options.key], made, null);
        choose(null);
      }

      function add(code) {
        editor.flush();
        const span = chosen.call === null ? null : scene.value?.outline.calls[chosen.call]?.span;
        const { source: text, start: place } = insertAfter(source.value, span ? span[1] : null, code);
        write(text);
        editor.flush();
        choose(state.scenes[options.key]?.callNear(place) ?? null);
      }

      const flag = (key) =>
        Vue.computed({
          get: () => table.value?.[key] ?? false,
          set: (value) => {
            const edits = [{ path: [options.key, key], value: value || null }];
            if (key === "whole_screen" && !value) {
              edits.push({ path: [options.key, "landscape"], value: null });
            }
            editor.change(edits);
          },
        });

      Vue.onActivated(() => {
        switchTo(options.key);
        stop = follow(editor);
      });
      Vue.onDeactivated(() => stop?.());
      return {
        options,
        scenes: SCENES,
        examples: Vue.computed(() => EXAMPLES[options.key]),
        templates: TEMPLATES,
        table,
        source,
        error,
        reveal,
        switchTo,
        blank: () => start({ script: STARTS[options.key], whole_screen: options.key === "now_playing_scene" }),
        borrow: (example) => start(editor.sceneOf(example, options.key)),
        remove: () => {
          editor.set([options.key], null, null);
          choose(null);
        },
        write: (text) => write(text, `text ${options.key}`),
        cursor: (at) => {
          const call = scene.value?.source === source.value ? scene.value.callNear(at) : null;
          choose(call, 0, chosen.side, "text");
        },
        add,
        header: [
          ["header_top", "Top"],
          ["header_background", "Bottom"],
          ["header_text", "Text"],
        ],
        chrome: (name) => table.value?.chrome?.[name] ?? colour(name),
        dressed: Vue.computed(() => Object.keys(table.value?.chrome ?? {}).length > 0),
        setChrome: (name, value) => editor.set([options.key, "chrome", name], value),
        plainHeader: () => editor.set([options.key, "chrome"], null, null),
        whole: flag("whole_screen"),
        smooth: flag("smooth"),
        landscape: flag("landscape"),
      };
    },
    template: `
      <div class="fill">
        <div class="tile-row scene-head">
          <v-btn-toggle :model-value="options.key" mandatory color="secondary" density="comfortable"
            @update:model-value="switchTo">
            <v-btn v-for="item in scenes" :key="item.key" :value="item.key">{{ item.title }}</v-btn>
          </v-btn-toggle>
          <span class="grow"></span>
          <v-menu v-if="table" max-height="420">
            <template #activator="{ props }"><v-btn v-bind="props" color="secondary" prepend-icon="add">Add</v-btn></template>
            <v-list>
              <v-list-item v-for="item in templates" :key="item.title" :title="item.title" :prepend-icon="item.icon"
                @click="add(item.code)"></v-list-item>
            </v-list>
          </v-menu>
        </div>
        <template v-if="table">
          <p v-if="error" class="scene-error"><v-icon icon="error" size="20"></v-icon>{{ error.text }}</p>
          <code-editor class="grow" language="scene" :key="options.key" :model-value="source" :error="error"
            :reveal="reveal" @update:model-value="write" @cursor="cursor"></code-editor>
          <div class="scene-flags">
            <label class="switch"><span>Whole screen<small>Without the header</small></span>
              <v-switch v-model="whole" aria-label="Whole screen"></v-switch></label>
            <label class="switch"><span>Smooth<small>Redraws 20 times a second, not 10</small></span>
              <v-switch v-model="smooth" aria-label="Smooth"></v-switch></label>
            <label class="switch"><span>Panel in landscape<small>For designs that turn in portrait</small></span>
              <v-switch v-model="landscape" :disabled="!whole" aria-label="Panel in landscape"></v-switch></label>
          </div>
          <div v-if="!whole" class="tile scene-header">
            <p class="hint">The header's colours while this scene shows</p>
            <div class="tile-row">
              <span v-for="[name, title] in header" :key="name" class="shade">
                <colour-pick :model-value="chrome(name)" :label="'Header: ' + title"
                  @update:model-value="setChrome(name, $event)"></colour-pick>{{ title }}</span>
              <span class="grow"></span>
              <v-btn v-if="dressed" icon variant="text" density="compact" aria-label="Reset the header's colours"
                @click="plainHeader"><v-icon icon="restart_alt" size="20"></v-icon></v-btn>
            </div>
          </div>
          <v-btn variant="text" prepend-icon="delete" class="start" @click="remove">Remove this scene</v-btn>
        </template>
        <template v-else>
          <p class="hint">A scene is a script that draws the whole screen, in place of the standard one.
            You can draw it on the preview, in the script, or both.</p>
          <div class="starts">
            <v-btn color="primary" prepend-icon="add" @click="blank">Start a simple one</v-btn>
            <h3>Or start from</h3>
            <v-btn v-for="[key, title] in examples" :key="key" color="secondary" @click="borrow(key)">{{ title }}</v-btn>
          </div>
        </template>
      </div>
    `,
  };

  const SceneProperties = {
    components: { ColourPick },
    setup() {
      const { state, scene, shape, write, fresh } = useScene();
      const controls = Vue.computed(() => {
        const known = shape.value && scene.value?.outline.calls[shape.value.call]?.name === shape.value.name;
        return known ? scene.value.controls(shape.value) : [];
      });
      const pins = Vue.computed(() => {
        if (!shape.value || controls.value.length === 0) {
          return [];
        }
        const names = scene.value.guides();
        const upright = shape.value.turn === 0;
        return scene.value
          .anchors(shape.value)
          .filter(({ anchor }) => anchor !== null)
          .map((entry) => {
            const { axis, unit } = entry;
            const items = [
              ...(upright ? PLAIN_PINS[axis] : []).map(([value, title]) => ({ value, title })),
              ...names[axis].map((name) => ({ value: name, title: name })),
              { value: "", title: "Nothing" },
            ].filter(({ value }) => value === "" || evaluate(parse(value), shape.value.look) !== null);
            const strip = (text) => text.replace(/\s+/g, "");
            const scaled = (value) => (unit === 1 || value === "" ? value : `${/^\w+$/.test(value) ? value : `(${value})`}*${unit}`);
            const now = items.find(({ value }) => strip(scaled(value)) === strip(entry.anchor));
            return {
              ...entry,
              items: now ? items : [{ value: entry.anchor, title: entry.anchor }, ...items],
              now: now ? now.value : entry.anchor,
            };
          });
      });
      const edits = (act, step = null) => {
        const target = shape.value;
        fresh((current) => write(act(current, target), step));
      };
      return {
        state,
        options,
        shape,
        controls,
        pins,
        title: Vue.computed(() => (shape.value ? OPERATIONS[shape.value.name].title : "")),
        copies: Vue.computed(() => traced[chosen.side].filter(({ call }) => call === chosen.call).length),
        setNumber: (control, value) => {
          const delta = Math.round((value - control.value) * control.unit);
          edits((current, target) => {
            const change = current.shiftArgument(target.call, control.index, delta, target.look);
            return change ? patch(current.source, [change]) : current.source;
          }, `number ${chosen.call} ${control.index}`);
        },
        setCode: (control, value, step = null) =>
          edits((current, target) => current.replaced(target.call, control.index, value), step),
        setColour: ({ span }, hex) =>
          edits((current) => patch(current.source, [{ span, put: hex }]), `colour ${span[0]}`),
        repin: (axis, anchor) => edits((current, target) => current.pinned(target, axis, anchor)),
        remove: () => {
          edits((current, target) => removeStatement(current.source, current.outline.calls[target.call].span));
          choose(null);
        },
        copy: () => {
          edits((current, target) => {
            const { span } = current.outline.calls[target.call];
            return insertAfter(current.source, span[1], current.text(span)).source;
          });
          choose(chosen.call + 1, 0);
        },
        words: (value) => JSON.stringify(value.replace(/["\\]/g, "")),
      };
    },
    template: `
      <template v-if="controls.length">
        <div class="tile-row"><h2 class="grow">{{ title }}</h2>
          <v-btn icon variant="text" density="compact" aria-label="Duplicate" @click="copy"><v-icon icon="content_copy" size="20"></v-icon></v-btn>
          <v-btn icon variant="text" density="compact" aria-label="Delete" @click="remove"><v-icon icon="delete" size="20"></v-icon></v-btn></div>
        <p v-if="copies > 1" class="hint">Drawn {{ copies }} times by a loop. Moving one moves them all.</p>
        <p v-if="!shape.moves" class="hint">Its place is worked out by the script, so it can't be dragged.
          Change it in the script.</p>
        <div class="form">
          <template v-if="pins.length">
            <v-select v-for="pin in pins" :key="pin.axis" :model-value="pin.now" :items="pin.items"
              :label="pin.axis === 'x' ? 'Across, measured from' : 'Down, measured from'"
              @update:model-value="repin(pin.axis, $event)"></v-select>
            <label class="switch"><span>Move together<small>Moves what the shape is measured from, and
              everything else on it</small></span>
              <v-switch v-model="options.together" aria-label="Move together"></v-switch></label>
          </template>
          <div class="controls">
            <template v-for="control in controls" :key="shape.call + control.title">
              <v-number-input v-if="control.kind === 'number'" :model-value="Math.round(control.value)"
                :label="control.title" :title="control.code" @update:model-value="$event !== null && setNumber(control, $event)"></v-number-input>
              <v-select v-else-if="control.kind === 'choice'" class="wide" :model-value="control.code" :items="control.choices"
                :label="control.title" @update:model-value="setCode(control, $event)"></v-select>
              <v-text-field v-else-if="control.kind === 'words'" class="wide" :model-value="control.words"
                :label="control.title" @update:model-value="setCode(control, words($event), 'words')"></v-text-field>
              <div v-else-if="control.kind === 'colour' && control.colours.length" class="wide scene-colours">
                <span class="grow">{{ control.title }}</span>
                <span v-for="colour in control.colours" :key="colour.span[0]" class="shade">
                  <small v-if="colour.name">{{ colour.name }}</small>
                  <colour-pick :model-value="colour.hex" :label="control.title" @update:model-value="setColour(colour, $event)"></colour-pick></span>
              </div>
              <v-text-field v-else class="wide code-field" :model-value="control.code" :label="control.title" spellcheck="false"
                @change="setCode(control, $event.target.value)"></v-text-field>
            </template>
          </div>
        </div>
      </template>
      <template v-else>
        <h2>Shape</h2>
        <p class="hint">Click a shape on the preview, or its line in the script. Click again to reach what's below it.</p>
      </template>
      <label class="switch lines"><span>Show guides</span>
        <v-switch v-model="options.guides" aria-label="Show guides"></v-switch></label>
    `,
  };

  sections.push({
    key: "scenes",
    label: "Scenes",
    icon: "animation",
    order: 80,
    finds: ({ source }) => SCENES.some(({ key }) => key === source),
    help: "Drag shapes, or use the arrow keys. Hold Alt to measure, and Ctrl to place without snapping.",
    overlay: SceneHandles,
    properties: SceneProperties,
    component: ScenePanel,
  });
})(globalThis);
