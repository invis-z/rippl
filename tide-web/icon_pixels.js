(function (root) {
  "use strict";

  const MARKS = ".123456789abcdef";
  const SOLID = 15;
  const PAIRS = {
    battery: "battery_level",
    battery_level: "battery",
    battery_large: "battery_level_large",
    battery_level_large: "battery_large",
  };

  function fromRows(rows) {
    return rows.map((row) => [...row.toLowerCase()].map((mark) => Math.max(0, MARKS.indexOf(mark))));
  }

  function toRows(levels) {
    return levels.map((row) => row.map((level) => MARKS[level]).join(""));
  }

  function blank(width, height, level = 0) {
    return Array.from({ length: height }, () => Array(width).fill(level));
  }

  function resized(levels, width, height) {
    return blank(width, height).map((row, y) => row.map((_, x) => levels[y]?.[x] ?? 0));
  }

  function starter(name, width, height) {
    const levels = blank(width, height);
    if (!name.startsWith("battery")) {
      return levels;
    }
    const tip = width - 2;
    const level = name.startsWith("battery_level");
    return levels.map((row, y) =>
      row.map((_, x) => {
        const inside = x > 1 && x < tip - 2 && y > 1 && y < height - 2;
        const edge = x < tip && (x === 0 || x === tip - 1 || y === 0 || y === height - 1);
        const knob = x >= tip && y > height / 4 && y < (3 * height) / 4 - 1;
        return (level ? inside : edge || knob) ? SOLID : 0;
      }),
    );
  }

  function painted(levels, x, y, level) {
    if (levels[y]?.[x] === undefined || levels[y][x] === level) {
      return levels;
    }
    return levels.map((row, at) => (at === y ? row.map((old, column) => (column === x ? level : old)) : row));
  }

  function filled(levels, x, y, level) {
    const from = levels[y]?.[x];
    if (from === undefined || from === level) {
      return levels;
    }
    const next = levels.map((row) => [...row]);
    const waiting = [[x, y]];
    while (waiting.length > 0) {
      const [column, row] = waiting.pop();
      if (next[row]?.[column] === from) {
        next[row][column] = level;
        waiting.push([column + 1, row], [column - 1, row], [column, row + 1], [column, row - 1]);
      }
    }
    return next;
  }

  function shifted(levels, right, down) {
    return levels.map((row, y) => row.map((_, x) => levels[y - down]?.[x - right] ?? 0));
  }

  function mirrored(levels) {
    return levels.map((row) => [...row].reverse());
  }

  function fromPixels({ width, height, data }) {
    const clear = data.some((value, at) => at % 4 === 3 && value < 128);
    return blank(width, height).map((row, y) =>
      row.map((_, x) => {
        const at = 4 * (y * width + x);
        const [red, green, blue, alpha] = data.subarray(at, at + 4);
        const dark = 255 - (0.299 * red + 0.587 * green + 0.114 * blue);
        return Math.round(((clear ? alpha : dark) * SOLID) / 255);
      }),
    );
  }

  const pixels = {
    SOLID,
    PAIRS,
    fromRows,
    toRows,
    blank,
    resized,
    starter,
    painted,
    filled,
    shifted,
    mirrored,
    fromPixels,
  };
  root.RipplIconPixels = pixels;
  if (typeof module !== "undefined" && module.exports) {
    module.exports = pixels;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
