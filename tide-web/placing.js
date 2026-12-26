(function (root) {
  "use strict";

  const REACH = 4;

  function around(rects) {
    const x = Math.min(...rects.map((rect) => rect.x));
    const y = Math.min(...rects.map((rect) => rect.y));
    const right = Math.max(...rects.map((rect) => rect.x + rect.width));
    const bottom = Math.max(...rects.map((rect) => rect.y + rect.height));
    return { x, y, width: right - x, height: bottom - y };
  }

  function edges({ x, y, width, height }) {
    return { x: [x, x + width / 2, x + width], y: [y, y + height / 2, y + height] };
  }

  function linesOf(rects, area, guides = []) {
    const lines = { x: [], y: [] };
    for (const rect of [area, ...rects]) {
      const { x, y } = edges(rect);
      lines.x.push(...x);
      lines.y.push(...y);
    }
    for (const { axis, at } of guides) {
      lines[axis].push(at);
    }
    return { x: [...new Set(lines.x)], y: [...new Set(lines.y)] };
  }

  function nearest(points, lines, reach) {
    let best = null;
    for (const point of points) {
      for (const line of lines) {
        const away = line - point;
        if (Math.abs(away) <= reach && (best === null || Math.abs(away) < Math.abs(best.away))) {
          best = { away, line };
        }
      }
    }
    return best;
  }

  function snapMove(rect, lines, reach = REACH) {
    const at = edges(rect);
    const across = nearest(at.x, lines.x, reach);
    const down = nearest(at.y, lines.y, reach);
    const moved = {
      ...rect,
      x: Math.round(rect.x + (across?.away ?? 0)),
      y: Math.round(rect.y + (down?.away ?? 0)),
    };
    return { rect: moved, hits: { x: across ? [across.line] : [], y: down ? [down.line] : [] } };
  }

  function snapResize(rect, sides, lines, reach = REACH) {
    let { x, y } = rect;
    let right = rect.x + rect.width;
    let bottom = rect.y + rect.height;
    const hits = { x: [], y: [] };
    const pull = (value, axis) => {
      const near = nearest([value], lines[axis], reach);
      if (near) {
        hits[axis].push(near.line);
      }
      return Math.round(value + (near?.away ?? 0));
    };
    x = sides.left ? pull(x, "x") : x;
    right = sides.right ? pull(right, "x") : right;
    y = sides.top ? pull(y, "y") : y;
    bottom = sides.bottom ? pull(bottom, "y") : bottom;
    const width = Math.max(1, right - x);
    const height = Math.max(1, bottom - y);
    return {
      rect: {
        x: sides.left ? right - width : x,
        y: sides.top ? bottom - height : y,
        width,
        height,
      },
      hits,
    };
  }

  function between(first, second, start, size) {
    const [a, b] = [first[start], first[start] + first[size]];
    const [c, d] = [second[start], second[start] + second[size]];
    if (b <= c) {
      return [[b, c]];
    }
    if (d <= a) {
      return [[d, a]];
    }
    return [
      [Math.min(a, c), Math.max(a, c)],
      [Math.min(b, d), Math.max(b, d)],
    ];
  }

  function distances(first, second) {
    const middle = (rect, start, size) => rect[start] + rect[size] / 2;
    const across = between(first, second, "x", "width").map(([from, to]) => ({
      axis: "x",
      from,
      to,
      at: middle(first, "y", "height"),
    }));
    const down = between(first, second, "y", "height").map(([from, to]) => ({
      axis: "y",
      from,
      to,
      at: middle(first, "x", "width"),
    }));
    return [...across, ...down].filter(({ from, to }) => to > from);
  }

  function under(shapes, point) {
    return shapes
      .filter(
        ({ rect }) =>
          point.x >= rect.x &&
          point.x < rect.x + rect.width &&
          point.y >= rect.y &&
          point.y < rect.y + rect.height,
      )
      .reverse();
  }

  function pick(shapes, point, chosen, again) {
    const found = under(shapes, point);
    const at = found.findIndex(({ id }) => id === chosen);
    if (at < 0) {
      return found[0]?.id ?? null;
    }
    return again ? found[(at + 1) % found.length].id : chosen;
  }

  const placing = { around, linesOf, snapMove, snapResize, distances, under, pick };
  root.RipplPlacing = placing;
  if (typeof module !== "undefined" && module.exports) {
    module.exports = placing;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
