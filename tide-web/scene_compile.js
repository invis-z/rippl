(function (root) {
  "use strict";

  const REGISTERS = 128;
  const STRING_BASE = 64;
  const MOST_STRINGS = 64;
  const IMMEDIATE_BIT = 0x8000;
  const IMMEDIATE_LOW = -(1 << 14);
  const IMMEDIATE_HIGH = (1 << 14) - 1;
  const LOWEST = -(2 ** 31);
  const CONSTANTS = {
    title: 0, body: 1, small: 2,
    left: 0, center: 1, right: 2,
    none: 0, play: 1, pause: 2, next: 3, previous: 4,
    true: 1, false: 0,
  };
  const ESCAPES = { n: "\n", t: "\t" };
  const TOKEN = new RegExp(
    [
      String.raw`(?<space>\s+|//[^\n]*)`,
      String.raw`(?<color>#[0-9a-fA-F]{6}(?![\p{L}\p{N}_]))`,
      String.raw`(?<number>0x[0-9a-fA-F]+|[0-9]+)`,
      String.raw`(?<name>[A-Za-z_][\p{L}\p{N}_]*)`,
      String.raw`(?<string>"(?:[^"\\\n]|\\.)*")`,
      String.raw`(?<op>>>>|<<|>>|<=|>=|==|!=|&&|\|\||[\-+*\/%&\|\^<>!?:\(\)\{\},=;])`,
    ].join("|"),
    "uy",
  );
  const BINARY = [
    ["||"], ["&&"], ["|"], ["^"], ["&"], ["==", "!="], ["<", "<=", ">", ">="],
    ["<<", ">>", ">>>"], ["+", "-"], ["*", "/", "%"],
  ];
  const BINARY_OPS = {
    "+": "add", "-": "sub", "*": "mul", "/": "div", "%": "mod", "&": "and", "|": "or", "^": "xor",
    "<<": "shl", ">>": "shr", ">>>": "ushr", "<": "lt", "<=": "le", "==": "eq", "!=": "ne",
  };
  const SWAPPED = { ">": "lt", ">=": "le" };
  const encoder = new TextEncoder();

  class SceneError extends Error {}

  function quoted(text) {
    const mark = text.includes("'") && !text.includes('"') ? '"' : "'";
    const inner = text
      .replace(/\\/g, "\\\\")
      .replace(/\n/g, "\\n")
      .replace(/\t/g, "\\t")
      .replace(/\r/g, "\\r");
    return mark + (mark === "'" ? inner.replace(/'/g, "\\'") : inner) + mark;
  }

  function divided(first, second) {
    if (second === 0) {
      return 0;
    }
    return first === LOWEST && second === -1 ? first : Math.trunc(first / second) | 0;
  }

  const FOLD = {
    add: (a, b) => (a + b) | 0,
    sub: (a, b) => (a - b) | 0,
    mul: Math.imul,
    div: divided,
    mod: (a, b) => (b === 0 || b === -1 ? 0 : a % b | 0),
    and: (a, b) => a & b,
    or: (a, b) => a | b,
    xor: (a, b) => a ^ b,
    shl: (a, b) => a << b,
    shr: (a, b) => a >> b,
    ushr: (a, b) => (a >>> b) | 0,
    lt: (a, b) => Number(a < b),
    le: (a, b) => Number(a <= b),
    eq: (a, b) => Number(a === b),
    ne: (a, b) => Number(a !== b),
    min: Math.min,
    max: Math.max,
  };
  const FOLD_ONE = { neg: (a) => -a | 0, not: (a) => Number(a === 0), abs: (a) => Math.abs(a) | 0 };

  function entries(text, pattern) {
    return text.split("\n").flatMap((line) => {
      const match = pattern.exec(line.trim());
      return match ? [match.slice(1)] : [];
    });
  }

  function definitions({ ops, inputs, sources }) {
    const named = /^SCENE_(?:INPUT|SOURCE)\(\w+,\s*(\w+)\)\s*$/;
    const found = entries(ops, /^SCENE_OP\(\w+,\s*(\w+),\s*(\w+),\s*(\d+),\s*(\d+)\)\s*$/);
    return {
      ops: Object.fromEntries(
        found.map(([name, kind, count, raw], code) => [
          name,
          { code, kind, count: Number(count), raw: Number(raw) },
        ]),
      ),
      inputs: entries(inputs, named).flat(),
      sources: entries(sources, named).flat(),
    };
  }

  function rgb565(text) {
    const value = parseInt(text.slice(1), 16);
    return ((value >> 8) & 0xf800) | ((value >> 5) & 0x07e0) | ((value >> 3) & 0x001f);
  }

  function tokens(source) {
    const found = [];
    let at = 0;
    let line = 1;
    while (at < source.length) {
      TOKEN.lastIndex = at;
      const match = TOKEN.exec(source);
      if (match === null) {
        throw new SceneError(`line ${line}: can't read ${quoted(source.slice(at, at + 12))}`);
      }
      const [kind, text] = Object.entries(match.groups).find(([, group]) => group !== undefined);
      if (kind !== "space") {
        found.push({ kind, text, line, start: at, end: TOKEN.lastIndex });
      }
      line += text.split("\n").length - 1;
      at = TOKEN.lastIndex;
    }
    found.push({ kind: "end", text: "", line, start: at, end: at });
    return found;
  }

  class Parser {
    constructor(source) {
      this.tokens = tokens(source);
      this.at = 0;
      this.calls = [];
      this.names = [];
    }

    peek(offset = 0) {
      return this.tokens[Math.min(this.at + offset, this.tokens.length - 1)];
    }

    spanFrom(first) {
      return [this.tokens[first].start, this.tokens[this.at - 1].end];
    }

    spanned(parse) {
      const first = this.at;
      const node = parse.call(this);
      return [node, this.spanFrom(first)];
    }

    found(token) {
      return quoted(token.text || "the end");
    }

    take(text) {
      const token = this.peek();
      if (token.text !== text) {
        throw new SceneError(`line ${token.line}: expected ${text}, found ${this.found(token)}`);
      }
      this.at++;
    }

    takeName() {
      const token = this.peek();
      if (token.kind !== "name") {
        throw new SceneError(`line ${token.line}: expected name, found ${this.found(token)}`);
      }
      this.at++;
      return token.text;
    }

    accept(text) {
      const token = this.peek();
      const same = token.text === text && (token.kind === "op" || token.kind === "name");
      this.at += same ? 1 : 0;
      return same;
    }

    program() {
      const statements = [];
      while (this.peek().kind !== "end") {
        statements.push(this.statement());
      }
      return statements;
    }

    block() {
      this.take("{");
      const statements = [];
      while (!this.accept("}")) {
        if (this.peek().kind === "end") {
          throw new SceneError(`line ${this.peek().line}: a block is missing its }`);
        }
        statements.push(this.statement());
      }
      return statements;
    }

    statement() {
      let { line } = this.peek();
      while (this.accept(";")) {
        ({ line } = this.peek());
      }
      const token = this.peek();
      const { kind, text } = token;
      if (kind === "name") {
        if (text === "let" || text === "const") {
          return this.naming(text, line);
        }
        if (text === "if") {
          return this.condition(line);
        }
        if (text === "repeat") {
          return this.repetition(line);
        }
        if (this.peek(1).text === "=") {
          this.at += 2;
          return { kind: "assign", name: text, value: this.expression(), line };
        }
        if (this.peek(1).text === "(") {
          const first = this.at;
          const call = this.call(true);
          this.calls[call.index].span = this.spanFrom(first);
          return { kind: "call", call, line };
        }
      }
      throw new SceneError(`line ${line}: ${this.found(token)} doesn't start a statement`);
    }

    naming(kind, line) {
      this.at++;
      const name = this.takeName();
      this.take("=");
      const [value, span] = this.spanned(this.expression);
      this.names.push({ kind, name, value: span });
      return { kind, name, value, line };
    }

    condition(line) {
      this.at++;
      const condition = this.expression();
      const then = this.block();
      let otherwise = [];
      if (this.accept("else")) {
        otherwise = this.peek().text === "if" ? [this.statement()] : this.block();
      }
      return { kind: "if", condition, then, otherwise, line };
    }

    repetition(line) {
      this.at++;
      const name = this.takeName();
      this.take("from");
      const first = this.expression();
      this.take("to");
      const last = this.expression();
      return { kind: "repeat", name, first, last, body: this.block(), line };
    }

    call(record = false) {
      const { line } = this.peek();
      const name = this.takeName();
      this.take("(");
      const parts = [];
      const spans = [];
      while (!this.accept(")")) {
        if (parts.length > 0) {
          this.take(",");
        }
        const [value, span] = this.spanned(this.expression);
        parts.push(value);
        spans.push(span);
      }
      if (record) {
        this.calls.push({ name, line, arguments: spans });
      }
      return { kind: "call", name, parts, index: this.calls.length - 1 };
    }

    expression() {
      const condition = this.binary(0);
      if (!this.accept("?")) {
        return condition;
      }
      const first = this.expression();
      this.take(":");
      return { kind: "select", parts: [condition, first, this.expression()] };
    }

    binary(level) {
      if (level === BINARY.length) {
        return this.unary();
      }
      let left = this.binary(level + 1);
      while (this.peek().kind === "op" && BINARY[level].includes(this.peek().text)) {
        const operator = this.peek().text;
        this.at++;
        left = { kind: "binary", operator, parts: [left, this.binary(level + 1)] };
      }
      return left;
    }

    unary() {
      if (this.accept("-")) {
        return { kind: "unary", operator: "neg", part: this.unary() };
      }
      if (this.accept("!")) {
        return { kind: "unary", operator: "not", part: this.unary() };
      }
      return this.primary();
    }

    primary() {
      const token = this.peek();
      const { kind, text, line } = token;
      if (kind === "name" && this.peek(1).text === "(") {
        return this.call();
      }
      if (kind === "op" && text === "(") {
        this.at++;
        const inner = this.expression();
        this.take(")");
        return inner;
      }
      this.at++;
      switch (kind) {
        case "number":
          return { kind: "number", value: Number(BigInt.asIntN(32, BigInt(text))) };
        case "color":
          return { kind: "number", value: rgb565(text) };
        case "string":
          return {
            kind: "string",
            text: text.slice(1, -1).replace(/\\(.)/gsu, (_, letter) => ESCAPES[letter] ?? letter),
          };
        case "name":
          return { kind: "name", name: text, line };
        default:
          throw new SceneError(`line ${line}: ${this.found(token)} isn't a value`);
      }
    }
  }

  class Compiler {
    constructor({ ops, inputs, sources }) {
      this.ops = new Map(Object.entries(ops));
      this.code = [];
      this.registers = new Map(inputs.map((name, index) => [name, index]));
      this.constants = new Map(Object.entries(CONSTANTS));
      sources.forEach((name, index) => this.constants.set(name, index));
      this.firstVariable = inputs.length;
      this.nextRegister = inputs.length;
      this.temporary = inputs.length;
      this.strings = [];
      this.drawn = [];
    }

    emit(op, operands) {
      const { code, count } = this.ops.get(op);
      if (operands.length !== count) {
        throw new SceneError(`${op} takes ${count} values, not ${operands.length}`);
      }
      this.code.push(code);
      operands.forEach((value) => this.code.push(value & 0xff, (value >> 8) & 0xff));
    }

    fresh() {
      if (this.temporary >= REGISTERS) {
        throw new SceneError(`the scene needs more than ${REGISTERS} values at once`);
      }
      return this.temporary++;
    }

    unnamed(name, line) {
      if (this.registers.has(name) || this.constants.has(name)) {
        throw new SceneError(`line ${line}: ${quoted(name)} is already named`);
      }
    }

    variable(name, line) {
      this.unnamed(name, line);
      if (this.nextRegister >= REGISTERS) {
        throw new SceneError(`the scene names more than ${REGISTERS} values`);
      }
      const place = this.nextRegister++;
      this.registers.set(name, place);
      this.temporary = Math.max(this.temporary, this.nextRegister);
      return place;
    }

    string(text) {
      if (!this.strings.includes(text)) {
        if (this.strings.length >= MOST_STRINGS) {
          throw new SceneError(`a scene holds at most ${MOST_STRINGS} pieces of text`);
        }
        this.strings.push(text);
      }
      return STRING_BASE + this.strings.indexOf(text);
    }

    constant(node) {
      switch (node.kind) {
        case "number":
          return node.value;
        case "string":
          return this.string(node.text);
        case "name":
          return this.constants.get(node.name) ?? null;
        case "unary": {
          const value = this.constant(node.part);
          return value === null ? null : FOLD_ONE[node.operator](value);
        }
        case "binary": {
          const [first, second] = node.parts.map((part) => this.constant(part));
          return first === null || second === null ? null : this.folded(node.operator, first, second);
        }
        case "select": {
          const condition = this.constant(node.parts[0]);
          return condition === null ? null : this.constant(node.parts[condition ? 1 : 2]);
        }
        default:
          return this.foldedCall(node);
      }
    }

    foldedCall({ name, parts }) {
      if (!["min", "max", "abs"].includes(name) || parts.length < 1 || parts.length > 2) {
        return null;
      }
      const values = parts.map((part) => this.constant(part));
      if (values.includes(null)) {
        return null;
      }
      const known = values.length === 2 ? FOLD[name] : name === "abs" && FOLD_ONE.abs;
      return known ? known(...values) : null;
    }

    folded(operator, first, second) {
      if (operator === "&&") {
        return Number(first !== 0 && second !== 0);
      }
      if (operator === "||") {
        return Number(first !== 0 || second !== 0);
      }
      return SWAPPED[operator]
        ? FOLD[SWAPPED[operator]](second, first)
        : FOLD[BINARY_OPS[operator]](first, second);
    }

    immediate(value, target) {
      const short = value >= IMMEDIATE_LOW && value <= IMMEDIATE_HIGH;
      if (target === null && short) {
        return IMMEDIATE_BIT | (value & 0x7fff);
      }
      const place = target ?? this.fresh();
      if (short) {
        this.emit("set", [place, IMMEDIATE_BIT | (value & 0x7fff)]);
      } else {
        this.emit("const", [place, value & 0xffff, value >>> 16]);
      }
      return place;
    }

    value(node, target = null) {
      const known = this.constant(node);
      if (known !== null) {
        return this.immediate(known, target);
      }
      switch (node.kind) {
        case "name":
          return this.named(node, target);
        case "unary":
          return this.computed(node.operator, [this.value(node.part)], target);
        case "binary":
          return this.binary(node, target);
        case "select":
          return this.computed("select", node.parts.map((part) => this.value(part)), target);
        default:
          return this.calculated(node, target);
      }
    }

    computed(op, operands, target) {
      const place = target ?? this.fresh();
      this.emit(op, [place, ...operands]);
      return place;
    }

    named({ name, line }, target) {
      if (!this.registers.has(name)) {
        throw new SceneError(`line ${line}: ${quoted(name)} isn't named`);
      }
      const place = this.registers.get(name);
      if (target === null) {
        return place;
      }
      this.emit("set", [target, place]);
      return target;
    }

    truth(node) {
      return this.computed("ne", [this.value(node), IMMEDIATE_BIT], null);
    }

    binary({ operator, parts: [left, right] }, target) {
      if (operator === "&&" || operator === "||") {
        const both = [this.truth(left), this.truth(right)];
        return this.computed(operator === "&&" ? "and" : "or", both, target);
      }
      if (SWAPPED[operator]) {
        return this.computed(SWAPPED[operator], [this.value(right), this.value(left)], target);
      }
      return this.computed(BINARY_OPS[operator], [this.value(left), this.value(right)], target);
    }

    calculated({ name, parts }, target) {
      const entry = this.ops.get(name);
      if (entry?.kind !== "VALUE" || ["set", "const", "select"].includes(name)) {
        throw new SceneError(`${name}() isn't a function that gives a value`);
      }
      if (parts.length !== entry.count - 1) {
        throw new SceneError(`${name}() takes ${entry.count - 1} values`);
      }
      return this.computed(name, parts.map((part) => this.value(part)), target);
    }

    patch(at, target) {
      this.code[at] = target & 0xff;
      this.code[at + 1] = target >> 8;
    }

    statements(statements) {
      for (const statement of statements) {
        const saved = this.temporary;
        this.statement(statement);
        this.temporary = Math.max(saved, this.nextRegister);
      }
    }

    scoped(work) {
      const { registers, constants, nextRegister, temporary } = this;
      this.registers = new Map(registers);
      this.constants = new Map(constants);
      work();
      Object.assign(this, { registers, constants, nextRegister, temporary });
    }

    block(statements) {
      this.scoped(() => this.statements(statements));
    }

    statement(statement) {
      const { kind, name, line } = statement;
      switch (kind) {
        case "const": {
          const value = this.constant(statement.value);
          if (value === null) {
            throw new SceneError(`line ${line}: ${name} must be known before playing`);
          }
          this.unnamed(name, line);
          this.constants.set(name, value);
          break;
        }
        case "let":
          this.value(statement.value, this.variable(name, line));
          break;
        case "assign":
          if (!(this.registers.get(name) >= this.firstVariable)) {
            throw new SceneError(`line ${line}: ${quoted(name)} isn't a value made with let`);
          }
          this.value(statement.value, this.registers.get(name));
          break;
        case "if":
          this.branch(statement);
          break;
        case "repeat":
          this.scoped(() => this.loop(statement));
          break;
        default:
          this.draw(statement.call, line);
      }
    }

    branch({ condition, then, otherwise }) {
      const known = this.constant(condition);
      if (known !== null) {
        this.block(known ? then : otherwise);
        return;
      }
      this.emit("jump_zero", [this.value(condition), 0]);
      const skip = this.code.length - 2;
      this.block(then);
      if (otherwise.length === 0) {
        this.patch(skip, this.code.length);
        return;
      }
      this.emit("jump", [0]);
      const leave = this.code.length - 2;
      this.patch(skip, this.code.length);
      this.block(otherwise);
      this.patch(leave, this.code.length);
    }

    loop({ name, first, last, body, line }) {
      const counter = this.variable(name, line);
      this.value(first, counter);
      const limit = this.value(last, this.variable(` limit ${this.nextRegister}`, line));
      const start = this.code.length;
      const test = this.computed("lt", [counter, limit], null);
      this.emit("jump_zero", [test, 0]);
      const leave = this.code.length - 2;
      this.temporary--;
      this.block(body);
      this.emit("add", [counter, counter, IMMEDIATE_BIT | 1]);
      this.emit("jump", [start]);
      this.patch(leave, this.code.length);
    }

    draw({ name, parts, index }, line) {
      const entry = this.ops.get(name);
      if (entry?.kind !== "DRAW") {
        throw new SceneError(`line ${line}: ${name}() isn't something a scene can draw`);
      }
      if (parts.length !== entry.count) {
        throw new SceneError(`line ${line}: ${name}() takes ${entry.count} values`);
      }
      const operands = parts.map((part) => this.value(part));
      this.drawn.push({ at: this.code.length, call: index });
      this.emit(name, operands);
    }
  }

  function compiled(source, names) {
    const parser = new Parser(source);
    const compiler = new Compiler(names);
    compiler.statements(parser.program());
    compiler.emit("end", []);
    return { parser, compiler };
  }

  function outline(source, names) {
    const { parser, compiler } = compiled(source, names);
    const top = parser.names.map((entry) => ({
      ...entry,
      register: compiler.registers.get(entry.name) ?? null,
      constant: compiler.constants.get(entry.name) ?? null,
    }));
    return { calls: parser.calls, names: top, drawn: compiler.drawn };
  }

  function compileScene(source, names) {
    const { compiler } = compiled(source, names);
    return {
      code: Uint8Array.from(compiler.code),
      strings: encoder.encode(compiler.strings.map((text) => `${text}\0`).join("")),
    };
  }

  const sceneCompile = { SceneError, definitions, entries, rgb565, quoted, outline, compileScene };
  root.RipplSceneCompile = sceneCompile;
  if (typeof module !== "undefined" && module.exports) {
    module.exports = sceneCompile;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
