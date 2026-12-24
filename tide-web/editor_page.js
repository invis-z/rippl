(function (root) {
  "use strict";

  const { EDITOR, PLAYBACK, usePlayback, pages, sections, parts } = root.RipplPage;
  const { createEditor } = root.RipplThemeEditor;
  const { state: player, sendTheme } = root.RipplPlayerSection;
  const WIDTHS = "rippl-editor-widths";

  function remembered(key, fallback) {
    try {
      return { ...fallback, ...JSON.parse(localStorage.getItem(key)) };
    } catch {
      return fallback;
    }
  }

  async function readFiles(list) {
    const files = [...list];
    return Promise.all(
      files.map(async (file) => ({ name: file.name, bytes: new Uint8Array(await file.arrayBuffer()) })),
    );
  }

  async function droppedFiles(transfer) {
    const roots = [...transfer.items].map((item) => item.webkitGetAsEntry?.()).filter(Boolean);
    const files = [];
    const walk = async (entry) => {
      if (entry.isFile) {
        files.push(await new Promise((done, fail) => entry.file(done, fail)));
        return;
      }
      const reader = entry.createReader();
      for (;;) {
        const some = await new Promise((done, fail) => reader.readEntries(done, fail));
        if (some.length === 0) {
          return;
        }
        for (const inner of some) {
          await walk(inner);
        }
      }
    };
    for (const entry of roots) {
      await walk(entry);
    }
    return files.length > 0 ? files : [...transfer.files];
  }

  const Workspace = {
    components: parts,
    props: { editor: { type: Object, required: true }, examples: { type: Array, required: true } },
    setup({ editor }) {
      const { state } = editor;
      const ordered = [...sections].sort((first, second) => first.order - second.order);
      const section = Vue.ref(ordered[0].key);
      const view = Vue.reactive({
        side: 0,
        large: false,
        screen: "list",
        battery: "usual",
        song: "usual",
        accent: 0,
      });
      const widths = Vue.reactive(remembered(WIDTHS, { left: 400, right: 280 }));
      const choosing = Vue.ref(null);
      const dropping = Vue.ref(false);
      const current = Vue.computed(() => ordered.find(({ key }) => key === section.value));

      Vue.provide(EDITOR, editor);
      Vue.provide("view", view);
      Vue.provide(PLAYBACK, usePlayback(editor, view));
      Vue.provide("section", section);
      Vue.watch(widths, () => localStorage.setItem(WIDTHS, JSON.stringify(widths)));
      Vue.watch(section, () => {
        const wanted = current.value.screen;
        if (wanted) {
          view.screen = wanted;
        }
      });

      function take(entries) {
        const names = editor.themesIn(entries);
        if (names.length > 1) {
          choosing.value = { names, entries };
        } else {
          editor.open(entries);
        }
      }

      function choose(index) {
        editor.open(choosing.value.entries, index);
        choosing.value = null;
      }

      function pick(folder) {
        const input = document.createElement("input");
        input.type = "file";
        input.multiple = true;
        input.webkitdirectory = folder;
        input.addEventListener("change", async () => take(await readFiles(input.files)));
        input.click();
      }

      async function drop(event) {
        dropping.value = false;
        const files = await droppedFiles(event.dataTransfer);
        if (files.length > 0) {
          take(await readFiles(files));
        }
      }

      function dragged(event) {
        dropping.value = [...event.dataTransfer.types].includes("Files");
      }

      function go(finding) {
        const target = ordered.find(({ finds }) => finds?.(finding));
        section.value = target ? target.key : "source";
        const color = finding.check?.color;
        root.RipplWords.showColor(view, color);
        requestAnimationFrame(() =>
          document.querySelector(`[data-color="${color}"]`)?.scrollIntoView({ block: "center", behavior: "smooth" }),
        );
      }

      function shortcut(event) {
        const key = event.key.toLowerCase();
        if (!(event.ctrlKey || event.metaKey) || event.target.closest?.("input, textarea")) {
          return;
        }
        const action = { z: event.shiftKey ? "redo" : "undo", y: "redo", s: "saveSource" }[key];
        if (action) {
          event.preventDefault();
          event.stopPropagation();
          editor[action]();
        }
      }

      async function send() {
        editor.flush();
        const { package: bytes, error } = state;
        if (!error) {
          state.message = await sendTheme(bytes, editor.stem());
        }
      }

      Vue.onActivated(() => window.addEventListener("keydown", shortcut, true));
      Vue.onDeactivated(() => window.removeEventListener("keydown", shortcut, true));
      return {
        state,
        editor,
        ordered,
        section,
        current,
        view,
        widths,
        choosing,
        dropping,
        pick,
        choose,
        drop,
        dragged,
        go,
        player,
        send,
      };
    },
    template: `
      <div class="workspace" @dragover.prevent="dragged" @dragleave.self="dropping = false" @drop.prevent="drop">
        <header class="bar">
          <h2>{{ state.packed || state.theme.name || "Theme" }}</h2>
          <v-btn variant="text" prepend-icon="add" @click="editor.blank()">New</v-btn>
          <v-menu max-height="560">
            <template #activator="{ props }">
              <v-btn v-bind="props" variant="text" prepend-icon="folder_open">Open</v-btn>
            </template>
            <v-list>
              <v-list-item title="Files" subtitle="A .toml with its pictures and scenes, or a .zip"
                @click="pick(false)"></v-list-item>
              <v-list-item title="Folder" @click="pick(true)"></v-list-item>
              <v-divider></v-divider>
              <v-list-subheader>Rippl's themes</v-list-subheader>
              <v-list-item v-for="example in examples" :key="example.key" :title="example.name"
                @click="editor.startFrom(example.key)"></v-list-item>
            </v-list>
          </v-menu>
          <v-btn icon variant="text" density="comfortable" :disabled="!state.undo" aria-label="Undo"
            @click="editor.undo()"><v-icon icon="undo"></v-icon></v-btn>
          <v-btn icon variant="text" density="comfortable" :disabled="!state.redo" aria-label="Redo"
            @click="editor.redo()"><v-icon icon="redo"></v-icon></v-btn>
          <span class="grow"></span>
          <checks @go="go"></checks>
          <v-btn color="secondary" :disabled="!!state.packed" @click="editor.saveSource()">Save source</v-btn>
          <v-btn color="secondary" prepend-icon="usb" :disabled="!!state.error || !!state.packed"
            :loading="player.busy" @click="send">Send to player</v-btn>
          <v-btn color="primary" prepend-icon="download" :disabled="!!state.error || !!state.packed"
            @click="editor.download()">Download theme</v-btn>
        </header>
        <div class="body">
          <nav class="rail" aria-label="Sections">
            <button v-for="item in ordered" :key="item.key" v-ripple :class="{ on: item.key === section }"
              :aria-current="item.key === section" @click="section = item.key">
              <span class="pill"><v-icon :icon="item.icon"></v-icon></span>{{ item.label }}
            </button>
          </nav>
          <section class="panel" :style="{ width: widths.left + 'px' }">
            <div v-if="state.packed" class="hint">
              <h2>Packed theme</h2>
              <p>This is a finished theme file: you can look at it here, but not change it. To edit it,
                open its .toml source, or start a new theme.</p>
            </div>
            <keep-alive v-else><component :is="current.component" :key="section"></component></keep-alive>
          </section>
          <pane-edge v-model="widths.left" :least="300" :most="760"></pane-edge>
          <main class="centre">
            <preview-bar :editing="!!current.overlay"></preview-bar>
            <preview-frames :large="view.large || !!current.overlay">
              <template #default="slot">
                <component v-if="current.overlay && !state.packed" :is="current.overlay" v-bind="slot"></component>
              </template>
            </preview-frames>
            <song-bar></song-bar>
            <p v-if="current.help" class="hint centred">{{ current.help }}</p>
          </main>
          <template v-if="current.properties && !state.packed">
            <pane-edge v-model="widths.right" from="right" :least="220" :most="520"></pane-edge>
            <aside class="panel" :style="{ width: widths.right + 'px' }">
              <component :is="current.properties"></component>
            </aside>
          </template>
        </div>
        <div v-if="dropping" class="drop-here"><v-icon icon="upload_file" size="48"></v-icon>Drop the theme here</div>
        <v-dialog :model-value="!!choosing" max-width="420" @update:model-value="choosing = null">
          <v-card title="Which theme?">
            <v-list>
              <v-list-item v-for="(name, index) in choosing?.names" :key="name" :title="name"
                @click="choose(index)"></v-list-item>
            </v-list>
          </v-card>
        </v-dialog>
        <v-snackbar :model-value="!!state.message" timeout="5000" @update:model-value="state.message = ''">
          {{ state.message }}
        </v-snackbar>
      </div>
    `,
  };

  const ThemeEditor = {
    components: { Workspace },
    setup() {
      const editor = Vue.shallowRef(null);
      const failure = Vue.ref("");
      const files = root.RipplSources;
      const examples = Object.entries(files)
        .filter(([path]) => /^assets\/themes\/.*\.toml$/.test(path))
        .map(([path, text]) => ({
          key: path.replace(/^.*\/|\.toml$/g, ""),
          name: /^name = "(.*)"/m.exec(text)[1],
        }));
      let stage = null;
      let shown = true;

      Vue.onMounted(async () => {
        try {
          stage = await root.RipplStage.create();
          const made = createEditor(new root.RipplPacker(files), stage, files);
          made.start();
          if (shown) {
            stage.run();
          }
          editor.value = Vue.markRaw(made);
          root.ripplEditor = made;
        } catch (error) {
          failure.value = String(error);
        }
      });
      Vue.onActivated(() => {
        shown = true;
        stage?.run();
      });
      Vue.onDeactivated(() => {
        shown = false;
        stage?.pause();
      });
      return { editor, examples, failure };
    },
    template: `
      <workspace v-if="editor" :editor="editor" :examples="examples"></workspace>
      <div v-else class="starting">
        <template v-if="failure">
          <v-icon icon="cloud_off" size="48"></v-icon>
          <p>The editor couldn't start. It loads its parts from the internet, so check the connection
            and reload the page.</p>
          <p class="hint">{{ failure }}</p>
        </template>
        <template v-else>
          <v-progress-circular indeterminate color="primary" size="48"></v-progress-circular>
          <p>Getting the preview ready</p>
        </template>
      </div>
    `,
  };

  pages.push({ key: "themes", label: "Theme editor", icon: "brush", component: ThemeEditor });
})(globalThis);
