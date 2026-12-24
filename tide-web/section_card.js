(function (root) {
  "use strict";

  const { pages } = root.RipplPage;
  const { Problem } = root.RipplPlayerLink;
  const { Card, Job } = root.RipplCard;
  const { fitPresets } = root.RipplEqCard;
  const { addCovers } = root.RipplCoversCard;

  const EJECT = "Eject the card before you take it out.";
  const MOST_SHOWN = 200;

  async function presets(card, job) {
    const rows = await fitPresets(card, job);
    return { rows, said: rows.length > 0 ? EJECT : "There are no presets in the card's EQ folder." };
  }

  async function covers(card, job) {
    const { albums, added, states, guessed } = await addCovers(card, job);
    const counted = `${added.toLocaleString("en-GB")} added, ${albums.toLocaleString("en-GB")} albums on the card.`;
    const dates = guessed
      ? " This card's dates don't match this computer's time zone, so the player may make some covers from " +
        "picture files again at its next rescan."
      : "";
    return { rows: states.slice(0, MOST_SHOWN), said: `${counted} ${EJECT}${dates}` };
  }

  const WORK = {
    covers: {
      title: "Covers",
      hint: "Makes the covers the player's library doesn't have yet. Let the player scan the card first; you can cancel it once it says Finding covers.",
      button: "Make the covers",
      run: covers,
    },
    eq: {
      title: "EQ presets",
      hint: "Fits the presets in the card's EQ folder to every sample rate, more closely than the player does. A preset takes a few seconds.",
      button: "Fit the presets",
      run: presets,
    },
  };

  const CardPage = {
    setup() {
      const state = Vue.reactive({ name: "", running: "", progress: 0, doing: "", problem: "", done: "", rows: [] });
      let card = null;
      let job = null;

      async function choose() {
        let handle;
        try {
          handle = await window.showDirectoryPicker({ id: "rippl-card", mode: "readwrite" });
        } catch (error) {
          state.problem = error.name === "AbortError" ? "" : error.message;
          return;
        }
        Object.assign(state, { name: "", problem: "", done: "", rows: [] });
        try {
          card = await Card.open(handle);
          state.name = card.name;
        } catch (error) {
          state.problem = error.message;
        }
      }

      async function run(key) {
        job = new Job(state);
        Object.assign(state, { running: key, progress: 0, doing: "", problem: "", done: "", rows: [] });
        try {
          const { rows, said } = await WORK[key].run(card, job);
          state.rows = rows;
          state.done = `${job.stopped ? "Stopped" : "Done"}. ${said}`;
        } catch (error) {
          state.problem = error instanceof Problem ? error.message : `The card can't be used: ${error.message}`;
        } finally {
          state.running = "";
        }
      }

      function stop() {
        job.stopped = true;
      }

      return { state, choose, run, stop, work: WORK, usable: "showDirectoryPicker" in window };
    },
    template: `
      <main class="sheet">
        <p v-if="!usable" class="hint">This browser can't change a card. Open this page in Chrome or Edge on a
          computer.</p>
        <template v-else>
          <p v-if="!state.name" class="hint">Put the player's card in this computer, or set the player to Storage.
            Then choose the card's drive, not a folder on it.</p>
          <div class="player-row">
            <span v-if="state.name" class="grow">{{ state.name }}</span>
            <v-btn :color="state.name ? 'secondary' : 'primary'" prepend-icon="sd_card" :disabled="!!state.running"
              @click="choose()">{{ state.name ? "Another card" : "Choose the card" }}</v-btn>
          </div>
          <div v-if="state.name" class="columns">
            <section v-for="(item, key) in work" :key="key">
              <h2>{{ item.title }}</h2>
              <p class="hint">{{ item.hint }}</p>
              <v-btn color="primary" :disabled="!!state.running" @click="run(key)">{{ item.button }}</v-btn>
            </section>
          </div>
          <dl v-if="state.rows.length" class="outcome">
            <template v-for="row in state.rows" :key="row.name">
              <dt>{{ row.name }}</dt><dd>{{ row.state }}</dd>
            </template>
          </dl>
        </template>
        <div class="player-foot">
          <template v-if="state.running">
            <v-progress-linear :model-value="100 * state.progress" rounded height="6" color="primary"
              :aria-label="work[state.running].title"></v-progress-linear>
            <div class="player-row">
              <span class="grow doing">{{ state.doing }}</span>
              <v-btn variant="text" @click="stop()">Stop</v-btn>
            </div>
          </template>
          <p v-if="state.problem" class="wrong" role="alert">{{ state.problem }}</p>
          <p v-else-if="state.done" role="status">{{ state.done }}</p>
        </div>
      </main>
    `,
  };

  pages.push({ key: "card", label: "Card", icon: "sd_card", component: CardPage });
})(globalThis);
