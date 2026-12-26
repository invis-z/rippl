(function (root) {
  "use strict";

  const TOKEN =
    /\s+|\/\/[^\n]*|#[0-9a-fA-F]{6}\b|0x[0-9a-fA-F]+|\d+|[A-Za-z_]\w*|"(?:[^"\\\n]|\\.)*"|>>>|<<|>>|<=|>=|==|!=|&&|\|\||[-+*/%&|^<>!?:(){},=;]/y;
  const LEVELS = [
    ["||"],
    ["&&"],
    ["|"],
    ["^"],
    ["&"],
    ["==", "!="],
    ["<", "<=", ">", ">="],
    ["<<", ">>", ">>>"],
    ["+", "-"],
    ["*", "/", "%"],
  ];
  const SUM = 8;
  const DO = {
    "||": (a, b) => Number(a !== 0 || b !== 0),
    "&&": (a, b) => Number(a !== 0 && b !== 0),
    "|": (a, b) => a | b,
    "^": (a, b) => a ^ b,
    "&": (a, b) => a & b,
    "==": (a, b) => Number(a === b),
    "!=": (a, b) => Number(a !== b),
    "<": (a, b) => Number(a < b),
    "<=": (a, b) => Number(a <= b),
    ">": (a, b) => Number(a > b),
    ">=": (a, b) => Number(a >= b),
    "<<": (a, b) => a << b,
    ">>": (a, b) => a >> b,
    ">>>": (a, b) => (a >>> b) | 0,
    "+": (a, b) => (a + b) | 0,
    "-": (a, b) => (a - b) | 0,
    "*": (a, b) => Math.imul(a, b),
    "/": (a, b) => (b === 0 ? 0 : Math.trunc(a / b)),
    "%": (a, b) => (b === 0 ? 0 : a % b),
  };
  const CALLS = { min: Math.min, max: Math.max, abs: Math.abs };

  function tokensOf(text) {
    const found = [];
    TOKEN.lastIndex = 0;
    let at = 0;
    while (at < text.length) {
      TOKEN.lastIndex = at;
      const match = TOKEN.exec(text);
      if (!match) {
        throw new SyntaxError(`can't read ${text.slice(at, at + 12)}`);
      }
      if (!/^(?:\s|\/\/)/.test(match[0])) {
        found.push({ text: match[0], start: at, end: at + match[0].length });
      }
      at += match[0].length;
    }
    return found;
  }

  function parse(text) {
    const tokens = tokensOf(text);
    let at = 0;
    const peek = () => tokens[at]?.text;
    const take = (wanted) => {
      if (at >= tokens.length || (wanted && peek() !== wanted)) {
        throw new SyntaxError(`expected ${wanted ?? "a value"}`);
      }
      return tokens[at++];
    };
    const whole = (first, node) => ({ ...node, start: tokens[first].start, end: tokens[at - 1].end });

    function expression() {
      const first = at;
      const test = binary(0);
      if (peek() !== "?") {
        return test;
      }
      take("?");
      const then = expression();
      take(":");
      return whole(first, { kind: "choice", test, then, other: expression() });
    }

    function binary(level) {
      if (level === LEVELS.length) {
        return unary();
      }
      const first = at;
      let left = binary(level + 1);
      while (LEVELS[level].includes(peek())) {
        const sign = take();
        left = whole(first, { kind: "binary", level, sign, left, right: binary(level + 1) });
      }
      return left;
    }

    function unary() {
      const first = at;
      if (peek() === "-" || peek() === "!") {
        const sign = take();
        return whole(first, { kind: "unary", sign, value: unary() });
      }
      return primary();
    }

    function primary() {
      const first = at;
      const token = take();
      if (token.text === "(") {
        const inner = expression();
        take(")");
        return whole(first, { kind: "group", inner });
      }
      if (/^(?:0x|\d)/.test(token.text)) {
        return whole(first, { kind: "number", value: Number(token.text) | 0 });
      }
      if (token.text[0] === "#") {
        return whole(first, { kind: "colour", hex: token.text });
      }
      if (token.text[0] === '"') {
        return whole(first, { kind: "text", text: token.text });
      }
      if (!/^[A-Za-z_]/.test(token.text)) {
        throw new SyntaxError(`${token.text} isn't a value`);
      }
      if (peek() !== "(") {
        return whole(first, { kind: "name", name: token.text });
      }
      take("(");
      const values = [];
      while (peek() !== ")") {
        if (values.length > 0) {
          take(",");
        }
        values.push(expression());
      }
      take(")");
      return whole(first, { kind: "call", name: token.text, values });
    }

    const node = expression();
    if (at < tokens.length) {
      throw new SyntaxError(`${peek()} isn't expected`);
    }
    return node;
  }

  function tryParse(text) {
    try {
      return parse(text);
    } catch {
      return null;
    }
  }

  function evaluate(node, look) {
    const value = (part) => evaluate(part, look);
    switch (node.kind) {
      case "number":
        return node.value;
      case "name":
        return look(node.name) ?? null;
      case "group":
        return value(node.inner);
      case "unary": {
        const inner = value(node.value);
        return inner === null ? null : node.sign.text === "-" ? -inner | 0 : Number(inner === 0);
      }
      case "binary": {
        const [left, right] = [value(node.left), value(node.right)];
        return left === null || right === null ? null : DO[node.sign.text](left, right);
      }
      case "choice": {
        const test = value(node.test);
        return test === null ? null : value(test ? node.then : node.other);
      }
      case "call": {
        const values = node.values.map(value);
        return CALLS[node.name] && !values.includes(null) ? CALLS[node.name](...values) : null;
      }
      default:
        return null;
    }
  }

  function settled(node, look) {
    let current = node;
    let bare = true;
    for (;;) {
      if (current.kind === "group") {
        current = current.inner;
        bare = false;
      } else if (current.kind === "choice") {
        const test = evaluate(current.test, look);
        if (test === null) {
          return null;
        }
        current = test ? current.then : current.other;
        bare = false;
      } else {
        return { node: current, bare };
      }
    }
  }

  function termsOf(node) {
    const terms = [];
    const walk = (part, negative, sign) => {
      if (part.kind === "binary" && part.level === SUM) {
        walk(part.left, negative, sign);
        walk(part.right, part.sign.text === "-", part.sign);
      } else {
        terms.push({ node: part, negative, sign });
      }
    };
    walk(node, false, null);
    return terms;
  }

  function plainNumber(node) {
    if (node.kind === "number") {
      return node.value;
    }
    const negative = node.kind === "unary" && node.sign.text === "-" && node.value.kind === "number";
    return negative ? -node.value.value : null;
  }

  function movable({ kind, level }) {
    return kind !== "binary" || level >= SUM;
  }

  function split(text, look = () => null) {
    const parsed = tryParse(text);
    const found = parsed && settled(parsed, look);
    if (!found || !movable(found.node)) {
      return null;
    }
    const terms = termsOf(found.node);
    const at = terms.findLastIndex(({ node }) => plainNumber(node) !== null);
    const term = at < 0 ? null : terms[at];
    const rest = terms.filter((_, index) => index !== at);
    const offset = term ? plainNumber(term.node) * (term.negative ? -1 : 1) : 0;
    const anchor = rest
      .map(({ node, negative }, index) => {
        const part = text.slice(node.start, node.end);
        return index === 0 ? (negative ? `-${part}` : part) : `${negative ? "-" : "+"} ${part}`;
      })
      .join(" ");
    return { node: found.node, terms, term, rest, offset, anchor };
  }

  function shift(text, delta, look) {
    const found = split(text, look);
    if (!found) {
      return null;
    }
    if (delta === 0) {
      return text;
    }
    const { node, terms, term, offset } = found;
    const next = offset + delta;
    const swap = (start, end, put) => text.slice(0, start) + put + text.slice(end);
    if (!term) {
      return swap(node.end, node.end, ` ${next < 0 ? "-" : "+"} ${Math.abs(next)}`);
    }
    if (terms.length === 1) {
      return swap(term.node.start, term.node.end, String(next));
    }
    if (term.sign) {
      const before = /\s*$/.exec(text.slice(0, term.sign.start))[0].length;
      const put = next === 0 ? "" : ` ${next < 0 ? "-" : "+"} ${Math.abs(next)}`;
      return swap(term.sign.start - before, term.node.end, put);
    }
    if (next === 0 && !terms[1].negative) {
      return swap(term.node.start, terms[1].node.start, "");
    }
    return swap(term.node.start, term.node.end, String(next));
  }

  function multiple(node) {
    if (node.kind === "name") {
      return { name: node.name, times: 1 };
    }
    if (node.kind !== "binary" || node.sign.text !== "*") {
      return null;
    }
    const [left, right] = [node.left, node.right];
    if (left.kind === "name" && right.kind === "number") {
      return { name: left.name, times: right.value };
    }
    return left.kind === "number" && right.kind === "name" ? { name: right.name, times: left.value } : null;
  }

  function anchorOf(text, look) {
    const found = split(text, look);
    const only = found?.rest.length === 1 && !found.rest[0].negative ? multiple(found.rest[0].node) : null;
    return only && only.times !== 0 ? only : null;
  }

  function coloursIn(text) {
    try {
      return tokensOf(text)
        .filter((token) => /^(?:#|[A-Za-z_])/.test(token.text))
        .map(({ text: value, start, end }) => ({ value, start, end }));
    } catch {
      return [];
    }
  }

  function patch(source, changes) {
    return [...changes]
      .sort((first, second) => second.span[0] - first.span[0])
      .reduce((text, { span, put }) => text.slice(0, span[0]) + put + text.slice(span[1]), source);
  }

  function indentAt(source, at) {
    const line = source.lastIndexOf("\n", at - 1) + 1;
    return /^[ \t]*/.exec(source.slice(line))[0];
  }

  function commentAfter(source, at) {
    return /^[ \t]*\/\/[^\n]*/.exec(source.slice(at))?.[0] ?? "";
  }

  function insertAfter(source, place, statement) {
    if (place === null) {
      const gap = source === "" || source.endsWith("\n") ? "" : "\n";
      const start = source.length + gap.length;
      return { source: `${source}${gap}${statement}\n`, start, end: start + statement.length };
    }
    const at = place + commentAfter(source, place).length;
    const indent = indentAt(source, at);
    const lines = statement.replaceAll("\n", `\n${indent}`);
    const start = at + 1 + indent.length;
    return { source: `${source.slice(0, at)}\n${indent}${lines}${source.slice(at)}`, start, end: start + lines.length };
  }

  function noteAt(source, at) {
    const comment = commentAfter(source, at);
    const [, note, group = null] = /^[ \t]*(?:\/\/)?[ \t]*(.*?)(?:(?<=^|\s|\/)@(.*?))?[ \t]*$/.exec(comment);
    return { comment, note: note.trim(), group };
  }

  const groupAt = (source, at) => noteAt(source, at).group;

  function grouped(source, at, name) {
    const { comment, note } = noteAt(source, at);
    const end = at + comment.length;
    const text = [note, name === null ? "" : `@${name}`].filter(Boolean).join(" ");
    const more = text && !comment && /^[ \t]*\S/.test(source.slice(end));
    return { span: [at, end], put: (text ? ` // ${text}` : "") + (more ? `\n${indentAt(source, at)}` : "") };
  }

  function inScope(source, from, at) {
    let depth = 0;
    for (const { text } of tokensOf(source.slice(from, at))) {
      depth += text === "{" ? 1 : text === "}" ? -1 : 0;
      if (depth < 0) {
        return false;
      }
    }
    return from < at;
  }

  function removeStatement(source, [start, finish]) {
    const end = finish + commentAfter(source, finish).length;
    const line = source.lastIndexOf("\n", start - 1) + 1;
    const next = source.indexOf("\n", end);
    const after = next < 0 ? source.length : next;
    const alone = source.slice(line, start).trim() === "" && source.slice(end, after).trim() === "";
    return alone ? source.slice(0, line) + source.slice(next < 0 ? after : after + 1) : source.slice(0, start) + source.slice(end);
  }

  const edit = {
    parse: tryParse,
    evaluate,
    split,
    shift,
    anchorOf,
    coloursIn,
    patch,
    termsOf,
    numberIn: plainNumber,
    movable,
    groupAt,
    grouped,
    inScope,
    insertAfter,
    removeStatement,
  };
  root.RipplSceneEdit = edit;
  if (typeof module !== "undefined" && module.exports) {
    module.exports = edit;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
