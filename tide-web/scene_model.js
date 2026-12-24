(function (root) {
  "use strict";

  const node = typeof require === "function" && typeof module !== "undefined";
  const edit = node ? require("./scene_edit.js") : root.RipplSceneEdit;
  const { OPERATIONS, CHOICES, place, flatRect, turned, unturned, anchorsFor, deltas } = node
    ? require("./scene_shapes.js")
    : root.RipplSceneShapes;

  class Scene {
    constructor(source, outline, format) {
      this.source = source;
      this.outline = outline;
      this.format = format;
      this.callAt = new Map(outline.drawn.map(({ at, call }) => [at, call]));
      this.operationNames = Object.fromEntries(
        Object.entries(format.operations).map(([name, { code }]) => [code, name]),
      );
    }

    text([start, end]) {
      return this.source.slice(start, end);
    }

    argument(call, index) {
      return this.text(this.outline.calls[call].arguments[index]);
    }

    lookIn(registers) {
      const known = new Map();
      this.format.inputs.forEach((name, index) => known.set(name, registers[index]));
      for (const { name, register, constant } of this.outline.names) {
        if (constant !== null) {
          known.set(name, constant);
        } else if (register !== null) {
          known.set(name, registers[register]);
        }
      }
      return (name) => known.get(name) ?? null;
    }

    declared(name, before) {
      return this.outline.names.findLast((entry) => entry.name === name && entry.value[0] < before) ?? null;
    }

    shapes(trace) {
      const look = this.lookIn(trace.registers);
      const area = { width: look("width"), height: look("height") };
      const copies = new Map();
      const movable = new Map();
      let style = null;
      const found = [];
      for (const { at, operation, turn, values } of trace.draws) {
        const name = this.operationNames[operation];
        const call = this.callAt.get(at);
        if (name === "segment_style") {
          style = values;
        }
        if (call === undefined || !OPERATIONS[name]?.form) {
          continue;
        }
        const copy = copies.get(call) ?? 0;
        copies.set(call, copy + 1);
        const flat = flatRect(name, values, style);
        if (!(flat.width > 0) || !(flat.height > 0)) {
          continue;
        }
        if (!movable.has(call)) {
          const canShift = (index) => edit.shift(this.argument(call, index), 1, look) !== null;
          const { x, y } = place(name);
          movable.set(call, {
            moves: canShift(x) && canShift(y),
            anchors: anchorsFor(name, turn, canShift),
          });
        }
        const { form } = OPERATIONS[name];
        found.push({
          id: `${call}:${copy}`,
          call,
          copy,
          name,
          values,
          turn,
          area,
          look,
          flat,
          rect: turned(flat, turn, area),
          square: form === "square" || form === "disc",
          ...movable.get(call),
        });
      }
      return found;
    }

    shiftArgument(call, index, delta, look) {
      const span = this.outline.calls[call].arguments[index];
      const put = edit.shift(this.text(span), delta, look);
      return put === null ? null : { span, put };
    }

    shiftAnchor(call, index, delta, look) {
      const { span } = this.outline.calls[call];
      let from = this.outline.calls[call].arguments[index];
      let left = delta;
      let before = span[0];
      for (;;) {
        const anchor = edit.anchorOf(this.text(from), look);
        const name = anchor && this.declared(anchor.name, before);
        if (!name || name.constant !== null) {
          break;
        }
        left = Math.round(left / anchor.times);
        from = name.value;
        before = name.value[0];
      }
      const put = edit.shift(this.text(from), left, look);
      return put === null ? null : { span: from, put };
    }

    moved(shape, rect, together = false) {
      const after = unturned(rect, shape.turn, shape.area);
      const spots = place(shape.name);
      const changes = [];
      const all = deltas(shape.name, shape.flat, after);
      const inner = shape.values[spots.hole];
      if (spots.hole >= 0 && inner > 0 && all.has(spots.radius)) {
        all.set(spots.hole, Math.max(-inner, all.get(spots.radius)));
      }
      for (const [index, delta] of all) {
        const follows = together && (index === spots.x || index === spots.y);
        const change = follows
          ? this.shiftAnchor(shape.call, index, delta, shape.look)
          : this.shiftArgument(shape.call, index, delta, shape.look);
        if (change) {
          changes.push(change);
        }
      }
      return edit.patch(this.source, changes);
    }

    anchors(shape) {
      const { unit = 1 } = OPERATIONS[shape.name];
      const spots = place(shape.name);
      return ["x", "y"].map((axis) => {
        const text = this.argument(shape.call, spots[axis]);
        const found = edit.split(text, shape.look);
        const value = shape.values[spots[axis]];
        return {
          axis,
          index: spots[axis],
          text,
          unit,
          value,
          anchor: found?.anchor ?? null,
          offset: found?.offset ?? 0,
          at: found ? (value - found.offset) / unit : null,
        };
      });
    }

    guides() {
      const names = { x: new Set(), y: new Set() };
      for (const { name, arguments: spans, span } of this.outline.calls) {
        if (!OPERATIONS[name]?.form) {
          continue;
        }
        const { unit = 1 } = OPERATIONS[name];
        const spots = place(name);
        for (const axis of ["x", "y"]) {
          const found = edit.split(this.text(spans[spots[axis]]));
          const anchor = found && edit.anchorOf(this.text(spans[spots[axis]]));
          const from = anchor && this.declared(anchor.name, span[0]);
          if (from && from.register !== null && anchor.times === unit) {
            names[axis].add(anchor.name);
          }
        }
      }
      return { x: [...names.x], y: [...names.y] };
    }

    pinned(shape, axis, anchor) {
      const { index, unit, value, text } = this.anchors(shape).find((entry) => entry.axis === axis);
      const span = this.outline.calls[shape.call].arguments[index];
      const found = edit.split(text, shape.look);
      const at = anchor === "" ? 0 : edit.evaluate(edit.parse(anchor), shape.look) * unit;
      const offset = value - at;
      const scaled = unit === 1 ? anchor : `${/^\w+$/.test(anchor) ? anchor : `(${anchor})`} * ${unit}`;
      const tail = offset === 0 ? "" : ` ${offset < 0 ? "-" : "+"} ${Math.abs(offset)}`;
      const put = anchor === "" ? String(value) : scaled + tail;
      const within = found ? [span[0] + found.node.start, span[0] + found.node.end] : span;
      return edit.patch(this.source, [{ span: within, put }]);
    }

    colours(call, index) {
      const span = this.outline.calls[call].arguments[index];
      return edit
        .coloursIn(this.text(span))
        .map(({ value, start, end }) => {
          if (value[0] === "#") {
            return { hex: value, name: null, span: [span[0] + start, span[0] + end] };
          }
          const from = this.declared(value, span[0]);
          const hex = from && this.text(from.value);
          return from?.kind === "const" && /^#[0-9a-f]{6}$/i.test(hex) ? { hex, name: value, span: from.value } : null;
        })
        .filter(Boolean);
    }

    controls(shape) {
      const { names } = OPERATIONS[shape.name];
      return names.map((title, index) => {
        const code = this.argument(shape.call, index);
        const base = { title, index, code };
        if (title.endsWith("colour")) {
          return { ...base, kind: "colour", colours: this.colours(shape.call, index) };
        }
        if (CHOICES[title] && (CHOICES[title].includes(code) || /^"/.test(code))) {
          return /^"/.test(code)
            ? { ...base, kind: "words", words: code.slice(1, -1) }
            : { ...base, kind: "choice", choices: CHOICES[title] };
        }
        const { unit = 1 } = OPERATIONS[shape.name];
        const scaled = unit > 1 && ["x", "y", "radius", "hole"].includes(title);
        const shifts = !CHOICES[title] && edit.shift(code, 1, shape.look) !== null;
        return shifts
          ? { ...base, kind: "number", value: shape.values[index] / (scaled ? unit : 1), unit: scaled ? unit : 1 }
          : { ...base, kind: "code" };
      });
    }

    replaced(call, index, put) {
      return edit.patch(this.source, [{ span: this.outline.calls[call].arguments[index], put }]);
    }

    callNear(place) {
      const at = this.outline.calls.findIndex(({ span }) => place >= span[0] && place <= span[1]);
      return at < 0 ? null : at;
    }
  }

  root.RipplScene = Scene;
  if (typeof module !== "undefined" && module.exports) {
    module.exports = Scene;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
