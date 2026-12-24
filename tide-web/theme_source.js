(function (root) {
  "use strict";

  const node = typeof module !== "undefined" && module.exports;
  const { parse, patch } = node ? require("../third_party/toml-patch/toml-patch.js") : root.RipplToml;

  const LONG_LIST = 4;
  const MARK = "@@rippl-";

  const isTable = (value) => typeof value === "object" && value !== null && !Array.isArray(value);

  function laidOut(value, kept) {
    if (typeof value === "string" && value.includes("\n") && !value.includes("'''")) {
      kept.push({ text: value, script: true });
      return `${MARK}${kept.length - 1}@@`;
    }
    if (Array.isArray(value)) {
      if (value.length > LONG_LIST && value.every((part) => typeof part === "string")) {
        const rows = value.map((part) => `    ${JSON.stringify(part)},\n`).join("");
        kept.push({ text: `[\n${rows}]`, script: false });
        return `${MARK}${kept.length - 1}@@`;
      }
      return value.map((part) => laidOut(part, kept));
    }
    if (isTable(value)) {
      return Object.fromEntries(Object.entries(value).map(([key, part]) => [key, laidOut(part, kept)]));
    }
    return value;
  }

  function withLayout(text, kept) {
    return kept.reduce((whole, { text: value, script }, index) => {
      const mark = `${MARK}${index}@@`;
      const quoted = new RegExp(`(["'])${mark}\\1(?!['"])`);
      const inside = script ? `'''\n${value}'''` : value;
      return quoted.test(whole)
        ? whole.replace(quoted, () => inside)
        : whole.replace(mark, () => value);
    }, text);
  }

  function remove(document, path) {
    const holders = [document];
    for (const key of path.slice(0, -1)) {
      const next = holders.at(-1)[key];
      if (typeof next !== "object" || next === null) {
        return;
      }
      holders.push(next);
    }
    const last = path.at(-1);
    if (Array.isArray(holders.at(-1))) {
      holders.at(-1).splice(last, 1);
      return;
    }
    delete holders.at(-1)[last];
    for (let depth = holders.length - 1; depth > 0; depth--) {
      const empty = isTable(holders[depth]) && Object.keys(holders[depth]).length === 0;
      if (!empty || path.slice(0, depth).some((key) => typeof key === "number")) {
        return;
      }
      delete holders[depth - 1][path[depth - 1]];
    }
  }

  function put(document, path, value) {
    let holder = document;
    for (const key of path.slice(0, -1)) {
      holder[key] ??= {};
      holder = holder[key];
    }
    holder[path.at(-1)] = value;
  }

  function changed(text, edits) {
    if (edits.length === 0) {
      return text;
    }
    const document = parse(text);
    const kept = [];
    for (const { path, value } of edits) {
      if (value === undefined || value === null) {
        remove(document, path);
      } else {
        put(document, path, laidOut(value, kept));
      }
    }
    const result = withLayout(patch(text, document, { inlineTableStart: 2 }), kept);
    const tidy = result.replace(/^(\[(\w+)\]\n)\n(?=\[\2\.)/gm, (all, head) => (text.includes(head) ? all : ""));
    return `${tidy.replace(/\n+$/, "")}\n`;
  }

  function read(text) {
    try {
      return { theme: parse(text) };
    } catch (error) {
      const message = error.message.split("\n").at(-1);
      return { error: { text: `line ${error.line}: ${message}`, line: error.line ?? null, source: "toml" } };
    }
  }

  const source = { read, changed };
  root.RipplThemeSource = source;
  if (node) {
    module.exports = source;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
