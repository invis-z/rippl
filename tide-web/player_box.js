(function (root) {
  "use strict";

  const node = typeof module !== "undefined" && module.exports;
  const { Player, Problem, MODE, BUSY, filters, isPlayer } = node
    ? require("./player_link.js")
    : root.RipplPlayerLink;
  const { names, change } = node ? require("./player_files.js") : root.RipplPlayerFiles;

  const LANGUAGES = "languages/";
  const THEMES = "themes/";
  const PACK = ".bin";
  const THEME = ".rippltheme";
  const MOST_THEMES = 8;

  const themeFile = (id) => `${THEMES}${id}${THEME}`;
  const languageFile = (code) => `${LANGUAGES}${code}${PACK}`;

  function inside(name, folder, ending) {
    return name.startsWith(folder) && name.endsWith(ending)
      ? [name.slice(folder.length, -ending.length)]
      : [];
  }

  function listed({ files, titles }) {
    const themes = files.flatMap((name) => inside(name, THEMES, THEME));
    return {
      languages: files.flatMap((name) => inside(name, LANGUAGES, PACK)),
      themes,
      titles: Object.fromEntries(themes.map((id) => [id, titles[themeFile(id)] ?? id])),
    };
  }

  function sameTheme(first, second) {
    return first.toLowerCase() === second.toLowerCase();
  }

  function planned(there, { languages = new Map(), themes = new Map(), without = [], gone = [] }) {
    const added = new Map([
      ...[...languages].map(([code, bytes]) => [languageFile(code), bytes]),
      ...[...themes].map(([id, bytes]) => [themeFile(id), bytes]),
    ]);
    const replaced = there.themes.filter(
      (id) => gone.includes(id) || [...themes.keys()].some((each) => sameTheme(each, id)),
    );
    return { added, removed: [...without.map(languageFile), ...replaced.map(themeFile)] };
  }

  function createPlayerBox(usb, state) {
    let player = null;

    function forget() {
      player = null;
      Object.assign(state, { version: "", blocked: "", languages: [], themes: [], titles: {} });
    }

    async function look() {
      if (player.mode === MODE.connected) {
        Object.assign(state, { blocked: "" }, listed(await names(player)));
      } else {
        state.blocked = BUSY[player.mode];
      }
    }

    async function use(device) {
      await player?.close();
      forget();
      player = await Player.open(device);
      state.version = player.version;
      await look();
    }

    async function doing(work, said = "") {
      if (state.busy) {
        return false;
      }
      Object.assign(state, { busy: true, problem: "", done: "" });
      try {
        await work();
        state.done = said;
        return true;
      } catch (error) {
        state.problem = error instanceof Problem ? error.message : String(error);
        return false;
      } finally {
        Object.assign(state, { busy: false, progress: null });
      }
    }

    async function connect() {
      let device;
      try {
        device = await usb.requestDevice({ filters });
      } catch {
        return false;
      }
      return doing(() => use(device));
    }

    usb?.addEventListener("disconnect", ({ device }) => {
      if (device === player?.device) {
        forget();
      }
    });

    return {
      state,
      connect,

      async resume() {
        const device = usb && !player && (await usb.getDevices()).find(isPlayer);
        if (device) {
          await doing(() => use(device));
        }
      },

      setClock() {
        return doing(() => player.setClock(), "The clock is set.");
      },

      async apply(wanted, said) {
        if (!player && !(await connect())) {
          return false;
        }
        return doing(async () => {
          if (state.blocked) {
            throw new Problem(state.blocked);
          }
          const { added, removed } = planned(state, wanted);
          await change(player, added, removed, (share) => {
            state.progress = share;
          });
          await look();
        }, said);
      },
    };
  }

  const box = { createPlayerBox, planned, listed, MOST_THEMES };
  root.RipplPlayerBox = box;
  if (node) {
    module.exports = box;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
