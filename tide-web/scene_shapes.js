(function (root) {
  "use strict";

  const SIXTEENTHS = 16;
  const FINE_TURN = 1024;
  const COARSE_TURN = 256;
  const TEXTS = [
    "song",
    "artist",
    "album",
    "lyric",
    "codec",
    "stream",
    "detail",
    "modes",
    "feedback",
    "elapsed",
    "remaining",
    "byline",
    "place",
    "time_of",
  ];
  const FONTS = ["title", "body", "small"];
  const ALIGNS = ["left", "center", "right"];
  const KINDS = ["play", "pause", "next", "previous"];

  const BOX = ["x", "y", "width", "height"];
  const OPERATIONS = {
    rect: { title: "Rectangle", form: "box", names: [...BOX, "colour"] },
    rounded: { title: "Rounded box", form: "box", names: [...BOX, "corners", "colour"] },
    outline: { title: "Frame", form: "box", names: [...BOX, "colour"] },
    gradient: { title: "Shade", form: "box", names: [...BOX, "top colour", "bottom colour"] },
    trapezoid: { title: "Trapezoid", form: "box", names: [...BOX, "inset", "colour"] },
    lattice: { title: "Grid", form: "box", names: [...BOX, "pitch", "colour"] },
    clip: { title: "Clip", form: "box", names: BOX },
    backdrop: { title: "Wallpaper", form: "box", names: BOX },
    menu: { title: "Menu", form: "box", names: BOX },
    bar: { title: "Progress bar", form: "box", names: [...BOX, "track colour", "fill colour", "volume colour"] },
    text: { title: "Text", form: "box", names: ["text", "font", ...BOX, "align", "colour"] },
    line: { title: "Scrolling text", form: "box", names: ["text", "font", ...BOX, "align", "colour"] },
    plain: { title: "Plain text", form: "box", names: ["text", "font", ...BOX, "colour"] },
    times: { title: "Times", form: "box", names: ["font", ...BOX, "left colour", "right colour"] },
    format: { title: "Format", form: "box", names: ["font", ...BOX, "align", "colour"] },
    codec: { title: "Codec", form: "box", names: ["font", ...BOX, "colour"] },
    icon: { title: "Icon", form: "box", names: ["icon", ...BOX, "colour"] },
    item_icon: { title: "Menu icon", form: "box", names: ["item", ...BOX, "colour"] },
    cover: { title: "Cover", form: "square", names: ["x", "y", "size"] },
    round_cover: { title: "Round cover", form: "disc", names: ["x", "y", "radius"] },
    turned_cover: { title: "Turning cover", form: "disc", names: ["x", "y", "radius", "angle"] },
    ring: { title: "Ring", form: "disc", unit: SIXTEENTHS, names: ["x", "y", "radius", "hole", "colour"] },
    spoke: {
      title: "Spoke",
      form: "spoke",
      turn: COARSE_TURN,
      names: ["x", "y", "angle", "thickness", "from", "to", "colour"],
    },
    fine_spoke: {
      title: "Fine spoke",
      form: "spoke",
      turn: FINE_TURN,
      names: ["x", "y", "angle", "thickness", "from", "to", "colour"],
    },
    reflect: { title: "Reflection", form: "reflection", names: ["x", "y", "size", "rows"] },
    digit: { title: "Digit", form: "digit", names: ["x", "y", "segments"] },
    colon: { title: "Colon", form: "digit", names: ["x", "y", "lit"] },
    segment_style: {
      title: "Digit style",
      names: ["width", "height", "thickness", "lean", "lit colour", "unlit colour"],
    },
    unclip: { title: "End of clip", names: [] },
    turn: { title: "Turn", names: ["direction"] },
  };

  const CHOICES = { text: TEXTS, font: FONTS, align: ALIGNS, icon: KINDS };

  function place(name) {
    const { names } = OPERATIONS[name];
    return Object.fromEntries([...BOX, "size", "radius", "hole"].map((key) => [key, names.indexOf(key)]));
  }

  function flatRect(name, values, style) {
    const { form, unit = 1, turn } = OPERATIONS[name];
    const at = place(name);
    const [x, y] = [values[at.x] / unit, values[at.y] / unit];
    switch (form) {
      case "box":
        return { x, y, width: values[at.width], height: values[at.height] };
      case "square":
        return { x, y, width: values[at.size], height: values[at.size] };
      case "disc": {
        const radius = values[at.radius] / unit;
        return { x: x - radius, y: y - radius, width: 2 * radius, height: 2 * radius };
      }
      case "reflection":
        return { x, y: y + values[2], width: values[2], height: values[3] };
      case "digit":
        return { x, y, width: name === "colon" ? (style?.[2] ?? 4) + 2 : (style?.[0] ?? 12), height: style?.[1] ?? 24 };
      case "spoke": {
        const angle = (values[2] / turn) * 2 * Math.PI;
        const half = Math.max(1, values[3] / SIXTEENTHS / 2);
        const [right, down] = [Math.sin(angle), -Math.cos(angle)];
        const across = [values[4], values[5]].map((reach) => x + reach * right);
        const along = [values[4], values[5]].map((reach) => y + reach * down);
        const [left, top] = [Math.min(...across) - half, Math.min(...along) - half];
        return {
          x: left,
          y: top,
          width: Math.max(...across) + half - left,
          height: Math.max(...along) + half - top,
        };
      }
      default:
        return null;
    }
  }

  function turned({ x, y, width, height }, turn, area) {
    if (turn === 1) {
      return { x: y, y: area.height - x - width, width: height, height: width };
    }
    return turn === 2 ? { x: area.width - y - height, y: x, width: height, height: width } : { x, y, width, height };
  }

  function unturned({ x, y, width, height }, turn, area) {
    if (turn === 1) {
      return { x: area.height - y - height, y: x, width: height, height: width };
    }
    return turn === 2 ? { x: y, y: area.width - x - width, width: height, height: width } : { x, y, width, height };
  }

  function sidesOf(turn) {
    return {
      0: { left: "left", right: "right", top: "top", bottom: "bottom" },
      1: { left: "bottom", right: "top", top: "left", bottom: "right" },
      2: { left: "top", right: "bottom", top: "right", bottom: "left" },
    }[turn];
  }

  function anchorsFor(name, turn, canShift) {
    const { form } = OPERATIONS[name];
    const at = place(name);
    if (form === "square" || form === "disc") {
      const sized = canShift(at.x) && canShift(at.y) && canShift(form === "square" ? at.size : at.radius);
      return sized ? ["top-left", "top-right", "bottom-left", "bottom-right"] : [];
    }
    if (form !== "box") {
      return [];
    }
    const free = {
      left: canShift(at.x) && canShift(at.width),
      right: canShift(at.width),
      top: canShift(at.y) && canShift(at.height),
      bottom: canShift(at.height),
    };
    const sides = sidesOf(turn);
    const screen = Object.fromEntries(Object.keys(free).map((side) => [sides[side], free[side]]));
    const found = [];
    for (const [down, row] of [["top", "top"], ["", "middle"], ["bottom", "bottom"]]) {
      for (const [across, column] of [["left", "left"], ["", "center"], ["right", "right"]]) {
        const needed = [down, across].filter(Boolean);
        if (needed.length > 0 && needed.every((side) => screen[side])) {
          found.push(`${row}-${column}`);
        }
      }
    }
    return found;
  }

  function deltas(name, before, after) {
    const { form, unit = 1 } = OPERATIONS[name];
    const at = place(name);
    const changes = new Map();
    const add = (index, amount) => {
      const rounded = Math.round(amount * unit);
      if (index >= 0 && rounded !== 0) {
        changes.set(index, rounded);
      }
    };
    const grown = after.width - before.width;
    if (form === "disc") {
      const middle = (rect, start, size) => rect[start] + rect[size] / 2;
      const still = Math.abs(grown) < 1;
      const step = (amount) => (still ? Math.round(amount) : amount);
      add(at.x, step(middle(after, "x", "width") - middle(before, "x", "width")));
      add(at.y, step(middle(after, "y", "height") - middle(before, "y", "height")));
      add(at.radius, still ? 0 : grown / 2);
      return changes;
    }
    add(at.x, after.x - before.x);
    add(at.y, after.y - before.y);
    if (form === "square") {
      add(at.size, grown);
    } else if (form === "box") {
      add(at.width, grown);
      add(at.height, after.height - before.height);
    }
    return changes;
  }

  const TEMPLATES = [
    { title: "Rectangle", icon: "rectangle", code: "rect(x + 20, y + 20, 80, 40, #7fd3ff)" },
    { title: "Rounded box", icon: "rounded_corner", code: "rounded(x + 20, y + 20, 80, 40, 10, #7fd3ff)" },
    { title: "Frame", icon: "crop_square", code: "outline(x + 20, y + 20, 80, 40, #7fd3ff)" },
    { title: "Shade", icon: "gradient", code: "gradient(x + 20, y + 20, 80, 40, #7fd3ff, #1c3a5e)" },
    { title: "Disc", icon: "circle", code: "ring((x + 60) * 16 + 8, (y + 60) * 16 + 8, 480, 0, #7fd3ff)" },
    { title: "Ring", icon: "trip_origin", code: "ring((x + 60) * 16 + 8, (y + 60) * 16 + 8, 480, 400, #7fd3ff)" },
    { title: "Cover", icon: "image", code: "cover(x + 20, y + 20, 100)" },
    { title: "Round cover", icon: "album", code: "round_cover(x + 70, y + 70, 50)" },
    { title: "Turning cover", icon: "rotate_right", code: "turned_cover(x + 70, y + 70, 50, tick * 2)" },
    { title: "Song", icon: "title", code: "line(song, title, x + 20, y + 20, 130, 22, left, #ffffff)" },
    { title: "Artist", icon: "person", code: "line(artist, body, x + 20, y + 42, 130, 22, left, #c0c0c8)" },
    { title: "Words", icon: "text_fields", code: 'text("Words", body, x + 20, y + 20, 130, 22, left, #ffffff)' },
    { title: "Progress bar", icon: "linear_scale", code: "bar(x + 10, y + 130, 150, 3, #404048, #ffffff, #ffaa40)" },
    { title: "Times", icon: "timer", code: "times(small, x + 10, y + 136, 150, 16, #c0c0c8, #c0c0c8)" },
    {
      title: "Loudness bars",
      icon: "graphic_eq",
      code:
        "repeat stick from 0 to 6 {\n" +
        "    let tall = playing ? 4 + loudness(5 - stick) * 28 / 255 : 4\n" +
        "    rounded(x + 40 + stick * 9, y + 60 - tall / 2, 5, tall, 2, #ff6a3d)\n" +
        "}",
    },
    { title: "Icon", icon: "play_arrow", code: "icon(play, x + 60, y + 60, 18, 18, #ffffff)" },
  ];

  const shapes = {
    OPERATIONS,
    CHOICES,
    TEMPLATES,
    place,
    flatRect,
    turned,
    unturned,
    anchorsFor,
    deltas,
  };
  root.RipplSceneShapes = shapes;
  if (typeof module !== "undefined" && module.exports) {
    module.exports = shapes;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
