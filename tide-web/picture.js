(function (root) {
  "use strict";

  const PRECISION = 22;
  const LOBES = 3;

  function lanczos(x) {
    if (x === 0) {
      return 1;
    }
    if (x < -LOBES || x >= LOBES) {
      return 0;
    }
    const turn = x * Math.PI;
    return ((Math.sin(turn) / turn) * Math.sin(turn / LOBES)) / (turn / LOBES);
  }

  function weights(from, to) {
    const scale = from / to;
    const spread = Math.max(scale, 1);
    const support = LOBES * spread;
    return Array.from({ length: to }, (_, index) => {
      const centre = (index + 0.5) * scale;
      const first = Math.max(0, Math.trunc(centre - support + 0.5));
      const last = Math.min(from, Math.trunc(centre + support + 0.5));
      const raw = Array.from({ length: last - first }, (__, at) => lanczos((at + first - centre + 0.5) / spread));
      const whole = raw.reduce((sum, value) => sum + value, 0);
      const fixed = raw.map((value) => {
        const share = (value / whole) * (1 << PRECISION);
        return Math.trunc(share < 0 ? share - 0.5 : share + 0.5);
      });
      return { first, fixed: Int32Array.from(fixed) };
    });
  }

  function clipped(sum) {
    return Math.max(0, Math.min(255, sum >> PRECISION));
  }

  function across({ width, height, rgb }, to) {
    const all = weights(width, to);
    const out = new Uint8Array(to * height * 3);
    for (let y = 0; y < height; y++) {
      for (let x = 0; x < to; x++) {
        const { first, fixed } = all[x];
        for (let channel = 0; channel < 3; channel++) {
          let sum = 1 << (PRECISION - 1);
          let at = 3 * (y * width + first) + channel;
          for (let tap = 0; tap < fixed.length; tap++, at += 3) {
            sum += rgb[at] * fixed[tap];
          }
          out[3 * (y * to + x) + channel] = clipped(sum);
        }
      }
    }
    return { width: to, height, rgb: out };
  }

  function down({ width, height, rgb }, to) {
    const out = new Uint8Array(width * to * 3);
    const row = 3 * width;
    weights(height, to).forEach(({ first, fixed }, y) => {
      for (let x = 0; x < row; x++) {
        let sum = 1 << (PRECISION - 1);
        let at = first * row + x;
        for (let tap = 0; tap < fixed.length; tap++, at += row) {
          sum += rgb[at] * fixed[tap];
        }
        out[y * row + x] = clipped(sum);
      }
    });
    return { width, height: to, rgb: out };
  }

  function resized(picture, width, height) {
    const wide = picture.width === width ? picture : across(picture, width);
    return wide.height === height ? wide : down(wide, height);
  }

  function cropped({ width, rgb }, left, top, wide, high) {
    const out = new Uint8Array(wide * high * 3);
    for (let y = 0; y < high; y++) {
      const at = 3 * ((top + y) * width + left);
      out.set(rgb.subarray(at, at + 3 * wide), 3 * y * wide);
    }
    return { width: wide, height: high, rgb: out };
  }

  function filling(picture, width, height) {
    if (picture.width <= width && picture.height <= height) {
      return cropped(picture, 0, 0, picture.width - (picture.width % 2), picture.height);
    }
    const scale = Math.max(width / picture.width, height / picture.height);
    const wide = Math.max(width, Math.round(picture.width * scale));
    const high = Math.max(height, Math.round(picture.height * scale));
    const [left, top] = [Math.floor((wide - width) / 2), Math.floor((high - height) / 2)];
    return cropped(resized(picture, wide, high), left, top, width, height);
  }

  function blended({ width, height, rgb }, color, share) {
    return { width, height, rgb: rgb.map((value, at) => value + share * (color[at % 3] - value)) };
  }

  function boxOf(colors) {
    const least = [255, 255, 255];
    const most = [0, 0, 0];
    let count = 0;
    for (const { color, times } of colors) {
      count += times;
      color.forEach((value, channel) => {
        least[channel] = Math.min(least[channel], value);
        most[channel] = Math.max(most[channel], value);
      });
    }
    const spans = most.map((value, channel) => value - least[channel]);
    const span = Math.max(...spans);
    return { colors, count, span, channel: spans.indexOf(span) };
  }

  function halves({ colors, count, channel }) {
    const sorted = [...colors].sort((first, second) => first.color[channel] - second.color[channel]);
    let seen = 0;
    const middle = sorted.findIndex(({ times }) => (seen += times) >= count / 2);
    const cut = Math.max(1, Math.min(sorted.length - 1, middle + 1));
    return [boxOf(sorted.slice(0, cut)), boxOf(sorted.slice(cut))];
  }

  function average({ colors, count }) {
    return [0, 1, 2].map((channel) =>
      Math.round(colors.reduce((sum, { color, times }) => sum + color[channel] * times, 0) / count),
    );
  }

  function paletteOf({ rgb }, most) {
    const times = new Map();
    for (let at = 0; at < rgb.length; at += 3) {
      const key = (rgb[at] << 16) | (rgb[at + 1] << 8) | rgb[at + 2];
      times.set(key, (times.get(key) ?? 0) + 1);
    }
    const colors = [...times].map(([key, count]) => ({
      color: [key >> 16, (key >> 8) & 0xff, key & 0xff],
      times: count,
    }));
    const boxes = [boxOf(colors)];
    while (boxes.length < most) {
      const widest = boxes.reduce((best, box, index) =>
        box.span * Math.sqrt(box.count) > boxes[best].span * Math.sqrt(boxes[best].count) ? index : best, 0);
      if (boxes[widest].span === 0) {
        break;
      }
      boxes.splice(widest, 1, ...halves(boxes[widest]));
    }
    return boxes.map(average);
  }

  function nearest(palette, color) {
    let best = 0;
    let least = Infinity;
    palette.forEach((shade, index) => {
      const far = shade.reduce((sum, value, channel) => sum + (value - color[channel]) ** 2, 0);
      if (far < least) {
        least = far;
        best = index;
      }
    });
    return best;
  }

  function dithered({ width, height, rgb }, palette) {
    const error = new Float32Array((width + 2) * 3 * 2);
    const row = (width + 2) * 3;
    const indexes = new Uint8Array(width * height);
    for (let y = 0; y < height; y++) {
      error.copyWithin(0, row);
      error.fill(0, row);
      for (let x = 0; x < width; x++) {
        const at = 3 * (y * width + x);
        const here = 3 * (x + 1);
        const color = [0, 1, 2].map((channel) =>
          Math.max(0, Math.min(255, rgb[at + channel] + error[here + channel])),
        );
        const index = nearest(palette, color);
        indexes[y * width + x] = index;
        color.forEach((value, channel) => {
          const off = (value - palette[index][channel]) / 16;
          error[here + 3 + channel] += 7 * off;
          error[row + here - 3 + channel] += 3 * off;
          error[row + here + channel] += 5 * off;
          error[row + here + 3 + channel] += off;
        });
      }
    }
    return indexes;
  }

  async function decode(bytes, enough = Infinity) {
    const image = await createImageBitmap(new Blob([bytes]), { colorSpaceConversion: "none" });
    const scale = Math.min(1, enough / Math.min(image.width, image.height));
    const canvas = new OffscreenCanvas(Math.round(image.width * scale), Math.round(image.height * scale));
    const context = canvas.getContext("2d", { willReadFrequently: true });
    context.imageSmoothingQuality = "high";
    context.drawImage(image, 0, 0, canvas.width, canvas.height);
    image.close();
    const { data, width, height } = context.getImageData(0, 0, canvas.width, canvas.height);
    const rgb = new Uint8Array(width * height * 3);
    for (let from = 0, to = 0; from < data.length; from += 4, to += 3) {
      rgb[to] = data[from];
      rgb[to + 1] = data[from + 1];
      rgb[to + 2] = data[from + 2];
    }
    return { width, height, rgb };
  }

  const picture = { decode, resized, cropped, filling, blended, paletteOf, dithered };
  root.RipplPicture = picture;
  if (typeof module !== "undefined" && module.exports) {
    module.exports = picture;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
