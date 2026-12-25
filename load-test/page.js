(function (root) {
  "use strict";

  const { Player, MODE, BUSY, filters } = root.RipplPlayerLink;
  const { KINDS, plan, secondsFor, measure, finish, table } = root.RipplLoadTest;

  const MARKS = { pass: "Pass", fail: "FAIL", "won't play": "Won't play", "no preset": "No preset" };
  const clock = {
    now: () => performance.now(),
    pause: (ms) => new Promise((done) => setTimeout(done, ms)),
  };

  const LoadTest = {
    setup() {
      const names = Object.keys(KINDS);
      const folder = Vue.ref("/Rippl worst case tests/Worst");
      const kinds = Vue.ref([...names]);
      const equalized = Vue.ref(true);
      const tests = Vue.ref([]);
      const state = Vue.reactive({ running: false, stopping: false, at: -1, problem: "", version: "" });
      const planned = Vue.computed(() => plan(names.filter((name) => kinds.value.includes(name)), equalized.value));
      const minutes = Vue.computed(() => Math.ceil(secondsFor(planned.value) / 60));
      const failed = Vue.computed(() => tests.value.filter(({ outcome }) => outcome && outcome.result !== "pass"));

      async function connect() {
        const [known] = await navigator.usb.getDevices();
        const player = await Player.open(known ?? (await navigator.usb.requestDevice({ filters })));
        state.version = player.version;
        if (player.mode !== MODE.connected) {
          await player.close();
          throw new Error(BUSY[player.mode]);
        }
        return player;
      }

      async function run(wanted) {
        Object.assign(state, { running: true, stopping: false, problem: "" });
        let player = null;
        try {
          player = await connect();
          for (const test of wanted) {
            if (state.stopping) {
              break;
            }
            state.at = tests.value.indexOf(test);
            test.outcome = await measure(player, folder.value, test, clock);
          }
          await finish(player);
        } catch (problem) {
          state.problem = problem.message;
        } finally {
          await player?.close();
          Object.assign(state, { running: false, at: -1 });
        }
      }

      function start() {
        tests.value = planned.value.map((test) => ({ ...test, outcome: null }));
        run(tests.value);
      }

      function save() {
        const link = document.createElement("a");
        link.href = URL.createObjectURL(new Blob([table(tests.value)], { type: "text/csv" }));
        link.download = `rippl load ${state.version}.csv`;
        link.click();
        URL.revokeObjectURL(link.href);
      }

      return {
        names, folder, kinds, equalized, tests, state, planned, minutes, failed, start, save, MARKS,
        again: () => run(failed.value),
        usable: Boolean(navigator.usb),
      };
    },
    template: `
      <v-app><div class="page">
      <header class="top"><h1>Rippl load test</h1></header>
      <main class="sheet">
        <p v-if="!usable" class="hint">This browser can't reach USB devices. Open this page in Chrome or Edge
          on a computer.</p>
        <template v-else>
          <p class="hint">Plays each worst-case file from the card on the player and reads core 1's load and
            the dropouts. The files are loud noise: take the earphones off.</p>
          <v-text-field v-model="folder" label="Folder on the card" :disabled="state.running"></v-text-field>
          <v-select v-model="kinds" :items="names" label="Files" multiple chips :disabled="state.running"></v-select>
          <v-switch v-model="equalized" label="Test up to 96 kHz with the equaliser too" color="primary"
            :disabled="state.running"></v-switch>
          <div class="player-row">
            <v-btn v-if="!state.running" color="primary" prepend-icon="play_arrow" :disabled="!planned.length"
              @click="start()">Test {{ planned.length }} (about {{ minutes }} min)</v-btn>
            <v-btn v-else color="primary" prepend-icon="stop" :loading="state.stopping"
              @click="state.stopping = true">Stop</v-btn>
            <v-btn variant="text" :disabled="state.running || !failed.length" @click="again()">Test failed again</v-btn>
            <v-btn variant="text" :disabled="!tests.length" @click="save()">Save results</v-btn>
          </div>
          <p v-if="state.problem" class="wrong" role="alert">{{ state.problem }}</p>
          <v-table v-if="tests.length" density="compact">
            <thead><tr><th>File</th><th>EQ</th><th>Result</th><th>Highest load</th><th>Average</th><th>x</th>
              <th>o</th><th>Least buffered</th></tr></thead>
            <tbody>
              <tr v-for="(test, index) in tests" :key="index">
                <td>{{ test.file }}</td>
                <td>{{ test.preset ? "On" : "Off" }}</td>
                <td v-if="state.at === index">Testing…</td>
                <td v-else :class="{ wrong: test.outcome && test.outcome.result !== 'pass' }">
                  {{ MARKS[test.outcome?.result] }}</td>
                <template v-if="test.outcome?.load !== undefined">
                  <td>{{ test.outcome.load }} %</td><td>{{ test.outcome.average }} %</td>
                  <td>{{ test.outcome.x }}</td><td>{{ test.outcome.o }}</td><td>{{ test.outcome.buffered }} ms</td>
                </template>
                <td v-else colspan="5"></td>
              </tr>
            </tbody>
          </v-table>
        </template>
      </main>
      </div></v-app>
    `,
  };

  Vue.createApp(LoadTest).use(root.RipplLook.createLook()).mount("#app");
})(globalThis);
