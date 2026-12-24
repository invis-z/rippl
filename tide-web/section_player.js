(function (root) {
  "use strict";

  const { pages } = root.RipplPage;
  const { createPlayerBox, MOST_THEMES, MOST_STEM_BYTES } = root.RipplPlayerBox;
  const { stemOf, encoder } = root.RipplThemeFile;
  const { isTheme, nameIn } = root.RipplThemePack;

  function bytesOf(text) {
    return Uint8Array.from(atob(text), (letter) => letter.charCodeAt(0));
  }

  function nameProblem(stem) {
    if (encoder.encode(stem).length > MOST_STEM_BYTES) {
      return `${stem}: the player shows names of up to ${MOST_STEM_BYTES} bytes.`;
    }
    return stem.includes("/") ? `${stem}: a theme's name can't have a / in it.` : "";
  }

  function ourThemes() {
    return root.RipplPlayerOffers.themes.map(({ file }) => {
      const bytes = bytesOf(file);
      return { stem: nameIn(bytes), bytes };
    });
  }

  const state = Vue.reactive({
    busy: false,
    progress: null,
    problem: "",
    done: "",
    version: "",
    blocked: "",
    languages: [],
    themes: [],
  });
  const box = createPlayerBox(navigator.usb, state);

  async function sendTheme(bytes, fileName) {
    const stem = nameIn(bytes) || fileName;
    const problem = nameProblem(stem);
    if (problem) {
      return problem;
    }
    await box.apply(
      { themes: new Map([[stem, bytes]]) },
      "The theme is on the player. Choose it under Settings, Display, Theme.",
    );
    return state.problem || state.done;
  }

  const Player = {
    setup() {
      const own = root.RipplPlayerOffers.languages;
      const files = Vue.ref(ourThemes());
      const languages = Vue.ref([]);
      const themes = Vue.ref([]);
      const fresh = Vue.ref([]);

      const rows = Vue.computed(() => {
        const known = files.value.map(({ stem }) => stem);
        const others = state.themes.filter((stem) => !known.includes(stem));
        return [...others.map((stem) => ({ stem })), ...files.value];
      });
      const changed = Vue.computed(() => {
        const differ = (wanted, there) =>
          wanted.length !== there.length || wanted.some((each) => !there.includes(each));
        return differ(languages.value, state.languages) || differ(themes.value, state.themes) ||
          fresh.value.some((stem) => themes.value.includes(stem));
      });

      function reset() {
        languages.value = [...state.languages];
        themes.value = [...state.themes];
        fresh.value = [];
      }
      Vue.watch(() => [state.languages, state.themes], reset, { immediate: true });

      function apply() {
        const added = (wanted, there) => wanted.filter((each) => !there.includes(each));
        const packs = added(languages.value, state.languages).map((code) => [
          code,
          bytesOf(own.find((each) => each.code === code).file),
        ]);
        const kept = state.themes.filter((stem) => !fresh.value.includes(stem));
        const packages = added(themes.value, kept).map((stem) => [
          stem,
          files.value.find((each) => each.stem === stem).bytes,
        ]);
        box.apply(
          {
            languages: new Map(packs),
            themes: new Map(packages),
            without: added(state.languages, languages.value),
            gone: added(state.themes, themes.value),
          },
          "Done. Restart the player to use a new language. Themes are under Settings, Display, Theme.",
        );
      }

      function addFile() {
        const input = document.createElement("input");
        input.type = "file";
        input.accept = ".rippltheme";
        input.addEventListener("change", async () => {
          const [file] = input.files;
          const bytes = new Uint8Array(await file.arrayBuffer());
          const whole = isTheme(bytes);
          const stem = (whole && nameIn(bytes)) || stemOf(file.name);
          state.problem = whole
            ? nameProblem(stem)
            : `${file.name} is damaged, or made for another version of Rippl.`;
          if (state.problem === "") {
            files.value = [
              { stem, bytes },
              ...files.value.filter((each) => each.stem !== stem),
            ];
            themes.value = [...themes.value.filter((each) => each !== stem), stem];
            fresh.value = [...fresh.value, stem];
          }
        });
        input.click();
      }

      Vue.onActivated(() => box.resume());
      return {
        state,
        own,
        rows,
        languages,
        themes,
        changed,
        most: MOST_THEMES,
        usable: Boolean(navigator.usb),
        box,
        apply,
        reset,
        addFile,
      };
    },
    template: `
      <main class="sheet">
        <p v-if="!usable" class="hint">This browser can't reach USB devices. Open this page in Chrome or Edge
          on a computer.</p>
        <template v-else-if="!state.version">
          <p class="hint">Connect the player with a data cable and leave it on. This page can then put
            languages and themes on it and set its clock.</p>
          <v-btn color="primary" prepend-icon="usb" :loading="state.busy" @click="box.connect()">Connect</v-btn>
        </template>
        <template v-else>
          <div class="player-row">
            <span class="grow">Rippl {{ state.version }}</span>
            <v-btn color="secondary" prepend-icon="schedule" :disabled="state.busy"
              @click="box.setClock()">Set the clock</v-btn>
          </div>
          <div v-if="state.blocked" class="player-row">
            <p class="hint grow">{{ state.blocked }}</p>
            <v-btn color="secondary" :disabled="state.busy" @click="box.connect()">Connect again</v-btn>
          </div>
          <div v-else class="columns">
            <section>
              <h2>Languages</h2>
              <p class="hint">English and Simplified Chinese are built in.</p>
              <label v-for="language in own" :key="language.code" class="switch">
                <span>{{ language.own }} <small>{{ language.name }}</small></span>
                <v-switch v-model="languages" :value="language.code" :disabled="state.busy"
                  :aria-label="language.name"></v-switch></label>
            </section>
            <section>
              <h2>Themes</h2>
              <p class="hint">Dark, Light and High contrast are built in. The player shows up to {{ most }} more.</p>
              <label v-for="theme in rows" :key="theme.stem" class="switch">
                <span>{{ theme.stem }}</span>
                <v-switch v-model="themes" :value="theme.stem" :disabled="state.busy"
                  :aria-label="theme.stem"></v-switch></label>
              <v-btn variant="text" prepend-icon="add" :disabled="state.busy" @click="addFile()">Add a theme file</v-btn>
            </section>
          </div>
        </template>
        <div class="player-foot">
          <v-progress-linear v-if="state.progress !== null" :model-value="100 * state.progress" rounded height="6"
            color="primary" aria-label="Writing to the player"></v-progress-linear>
          <p v-if="state.problem" class="wrong" role="alert">{{ state.problem }}</p>
          <p v-else-if="state.done" role="status">{{ state.done }}</p>
          <div v-if="state.version && !state.blocked" class="player-row">
            <v-btn color="primary" :disabled="!changed" :loading="state.busy" @click="apply()">Apply</v-btn>
            <v-btn variant="text" :disabled="!changed || state.busy" @click="reset()">Undo changes</v-btn>
          </div>
        </div>
      </main>
    `,
  };

  pages.push({ key: "player", label: "Player", icon: "usb", component: Player });
  root.RipplPlayerSection = { state, sendTheme };
})(globalThis);
