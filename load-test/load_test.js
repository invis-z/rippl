(function (root) {
  "use strict";

  const node = typeof module !== "undefined" && module.exports;
  const { Problem, STATUS, encoder } = node ? require("../tide-web/player_link.js") : root.RipplPlayerLink;

  const COMMAND = { text: 11, play: 12, equalizer: 13, audio: 14 };
  const TRIAL = { asSet: 0, off: 1, preset: 2 };
  const TEXT_BYTES = 32;
  const MOST_TEXT = 127;
  const MOST_EQUALIZED = 96000;
  const SETTLE_MS = 2000;
  const MEASURE_MS = 6000;
  const EACH_MS = 250;
  const LEAST_PLAYED = 0.9;

  const RATES = [
    8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000, 88200, 96000, 176400, 192000, 352800,
    384000,
  ];
  const everyRate = (kind, ending) => RATES.map((rate) => [rate, `${kind} ${padded(rate)}${ending}`]);
  const KINDS = {
    "FLAC 24 raw": everyRate("FLAC 24 raw", ".flac"),
    "FLAC 24 small": everyRate("FLAC 24 small", ".flac"),
    "FLAC 24 LPC": everyRate("FLAC 24 LPC", ".flac"),
    "FLAC 32 LPC": everyRate("FLAC 32 LPC", ".flac"),
    "ALAC 24 max": everyRate("ALAC 24 max", ".m4a"),
    "ALAC 24 step8": everyRate("ALAC 24 step8", ".m4a"),
    "ALAC 32 max": everyRate("ALAC 32 max", ".m4a"),
    "ALAC 32 step8": everyRate("ALAC 32 step8", ".m4a"),
    "WAV 32": [8000, 24000, 48000, 96000, 192000, 384000].map((rate) => [rate, `WAV 32 ${padded(rate)}.wav`]),
    MP3: [
      [8000, "MP3 008000 64k.mp3"],
      [24000, "MP3 024000 160k.mp3"],
      [48000, "MP3 048000 320k.mp3"],
    ],
    AAC: [8000, 24000, 48000].map((rate) => [rate, `AAC ${padded(rate)} max.m4a`]),
    Opus: ["510k 2.5 ms", "510k 20 ms", "speech 64k 10 ms", "speech 32k 60 ms"].map((form) => [
      48000,
      `Opus 048000 ${form}.opus`,
    ]),
    QOA: [8000, 48000].map((rate) => [rate, `QOA ${padded(rate)}.qoa`]),
  };

  function padded(rate) {
    return String(rate).padStart(6, "0");
  }

  function presetFor(rate) {
    if (rate <= 16000) {
      return "Worst 8-16 kHz.txt";
    }
    return rate <= 32000 ? "Worst 22-32 kHz.txt" : "Worst 44-96 kHz.txt";
  }

  function plan(kinds, equalized) {
    return kinds.flatMap((kind) =>
      KINDS[kind].flatMap(([rate, file]) => [
        { file, rate, preset: "" },
        ...(equalized && rate <= MOST_EQUALIZED ? [{ file, rate, preset: presetFor(rate) }] : []),
      ]),
    );
  }

  function secondsFor(tests) {
    return Math.round((tests.length * (SETTLE_MS + MEASURE_MS + 500)) / 1000);
  }

  async function sendText(player, text) {
    const bytes = encoder.encode(text);
    if (bytes.length > MOST_TEXT) {
      throw new Problem(`${text} is too long for the player.`);
    }
    for (let at = 0; at <= bytes.length; at += TEXT_BYTES) {
      await player.tell(COMMAND.text, at, 0, bytes.subarray(at, at + TEXT_BYTES));
    }
  }

  async function allowed(work) {
    try {
      await work;
      return true;
    } catch (problem) {
      if (problem.status === STATUS.refused) {
        return false;
      }
      throw problem;
    }
  }

  async function equalize(player, preset) {
    await sendText(player, preset);
    return allowed(player.tell(COMMAND.equalizer, preset ? TRIAL.preset : TRIAL.off));
  }

  async function play(player, path) {
    await sendText(player, path);
    return allowed(player.tell(COMMAND.play));
  }

  async function reading(player) {
    const { bytes } = await player.tell(COMMAND.audio);
    const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    return {
      rate: view.getUint32(0, true),
      bits: bytes[4],
      codec: bytes[5],
      playing: bytes[6] !== 0,
      failed: bytes[7] !== 0,
      load: view.getUint32(8, true),
      underruns: view.getUint32(12, true),
      outputUnderruns: view.getUint32(16, true),
      buffered: view.getUint32(20, true),
      position: view.getUint32(24, true),
      clock: view.getUint32(28, true),
    };
  }

  function judged(first, readings, took) {
    const last = readings[readings.length - 1];
    if (readings.some(({ failed }) => failed)) {
      return { result: "won't play" };
    }
    const loads = readings.map(({ load }) => load);
    const x = last.underruns - first.underruns;
    const o = last.outputUnderruns - first.outputUnderruns;
    const steady = last.playing && last.position - first.position >= took * LEAST_PLAYED;
    return {
      result: x === 0 && o === 0 && steady ? "pass" : "fail",
      load: Math.max(...loads),
      average: Math.round(loads.reduce((sum, load) => sum + load, 0) / loads.length),
      x,
      o,
      buffered: Math.min(...readings.map(({ buffered }) => buffered)),
    };
  }

  async function measure(player, folder, { file, rate, preset }, { pause, now }) {
    if (!(await equalize(player, preset))) {
      return { result: "no preset" };
    }
    if (!(await play(player, `${folder.replace(/\/+$/, "")}/${file}`))) {
      return { result: "won't play" };
    }
    await pause(SETTLE_MS);
    const first = await reading(player);
    if (first.failed || first.rate !== rate) {
      return { result: "won't play" };
    }
    const began = now();
    const readings = [];
    while (now() - began < MEASURE_MS) {
      await pause(EACH_MS);
      readings.push(await reading(player));
    }
    return judged(first, readings, now() - began);
  }

  async function finish(player) {
    await sendText(player, "");
    await player.tell(COMMAND.play);
    await player.tell(COMMAND.equalizer, TRIAL.asSet);
  }

  const COLUMNS = ["result", "load", "average", "x", "o", "buffered"];

  function table(tests) {
    const rows = tests.map(({ file, preset, outcome }) => [
      file,
      preset ? "on" : "off",
      ...COLUMNS.map((column) => outcome?.[column] ?? ""),
    ]);
    const heads = ["File", "EQ", "Result", "Highest load %", "Average load %", "x", "o", "Least buffered ms"];
    return [heads, ...rows].map((row) => row.join(",")).join("\n") + "\n";
  }

  const test = { KINDS, plan, secondsFor, measure, finish, table };
  root.RipplLoadTest = test;
  if (node) {
    module.exports = test;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
