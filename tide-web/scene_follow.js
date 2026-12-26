(function (root) {
  "use strict";

  const node = typeof module !== "undefined" && module.exports;
  const { parse, termsOf, numberIn, movable } = node ? require("./scene_edit.js") : root.RipplSceneEdit;

  const FULL = 255;
  const QUIET = 4;
  const FOLLOWS = {
    position: { title: "The song's position", code: (amount) => `progress(${amount})` },
    loudness: { title: "The loudness", code: (amount) => `loudness(0) * ${amount} / ${FULL}` },
    volume: { title: "The volume", code: (amount) => `volume_width(${amount})` },
    playing: { title: "Playing or paused", code: (amount) => `(playing ? ${amount} : 0)` },
    turning: { title: "Turning while it plays", code: (amount) => `tick * ${amount}` },
  };

  const calls = (part, name) => part.kind === "call" && part.name === name && part.values.length === 1;
  const times = (part, sign) => part.kind === "binary" && part.sign.text === sign;

  function read(part) {
    if (calls(part, "progress")) {
      return ["position", numberIn(part.values[0])];
    }
    if (calls(part, "volume_width")) {
      return ["volume", numberIn(part.values[0])];
    }
    if (times(part, "/") && numberIn(part.right) === FULL && times(part.left, "*")) {
      const { left, right } = part.left;
      return calls(left, "loudness") && numberIn(left.values[0]) === 0 ? ["loudness", numberIn(right)] : null;
    }
    if (part.kind === "group" && part.inner.kind === "choice") {
      const { test, then, other } = part.inner;
      return test.name === "playing" && numberIn(other) === 0 ? ["playing", numberIn(then)] : null;
    }
    if (times(part, "*") && part.left.name === "tick") {
      return ["turning", numberIn(part.right)];
    }
    return null;
  }

  function followIn(code) {
    const whole = parse(code);
    if (!whole || !movable(whole)) {
      return null;
    }
    if (whole.kind === "choice" && whole.test.kind === "name" && whole.test.name === "playing") {
      const [on, off] = [numberIn(whole.then), numberIn(whole.other)];
      return on === null || off === null ? null : { key: "playing", amount: on - off, base: String(off) };
    }
    const terms = termsOf(whole);
    for (const [index, term] of terms.entries()) {
      const [key, amount] = read(term.node) ?? [];
      if (key && amount !== null) {
        const rest = terms.filter((_, other) => other !== index);
        const base = rest
          .map(({ node: part, negative }, at) => {
            const text = code.slice(part.start, part.end);
            return at === 0 ? (negative ? `-${text}` : text) : `${negative ? "-" : "+"} ${text}`;
          })
          .join(" ");
        return { key, amount: term.negative ? -amount : amount, base };
      }
    }
    return null;
  }

  function following(code, key, amount) {
    const base = followIn(code)?.base ?? code;
    const whole = parse(base);
    const number = whole && numberIn(whole);
    if (key === "playing" && (!base || number !== null)) {
      return `playing ? ${(number ?? 0) + Math.round(amount)} : ${number ?? 0}`;
    }
    const added = FOLLOWS[key].code(Math.round(amount));
    if (!base || number === 0) {
      return added;
    }
    return `${movable(whole) && whole.kind !== "choice" ? base : `(${base})`} + ${added}`;
  }

  function started(code, key) {
    const number = parse(code) && numberIn(parse(code));
    if (key === "turning") {
      return following(code, key, 2);
    }
    if (!number) {
      return following(code, key, 20);
    }
    return key === "loudness" && number > QUIET
      ? following(String(QUIET), key, number - QUIET)
      : following("0", key, number);
  }

  function stopped(code) {
    const { key, amount, base } = followIn(code);
    const number = base ? numberIn(parse(base)) : 0;
    return number === null ? base : String(number + (key === "turning" ? 0 : amount));
  }

  function pausedIn(code) {
    const whole = parse(code);
    const picked = whole?.kind === "choice" && whole.test.kind === "name" && whole.test.name === "playing";
    return picked ? { playing: code.slice(whole.then.start, whole.then.end) } : null;
  }

  const follow = { FOLLOWS, followIn, following, started, stopped, pausedIn };
  root.RipplSceneFollow = follow;
  if (node) {
    module.exports = follow;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
