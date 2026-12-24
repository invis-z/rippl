(function (root) {
  "use strict";

  const node = typeof module !== "undefined" && module.exports;
  const { argbFromRgb, argbFromHex, hexFromArgb, Blend, Contrast, Hct, QuantizerCelebi, Score } = node
    ? require("../third_party/material-color-utilities/material-color.js")
    : root.RipplMaterialColor;

  const MAIN = { background: "background", text: "text", highlight: "selection_background" };
  const MOST_SHADES = 128;
  const MOST_CANDIDATES = 4;
  const PAGE_CHROMA = 8;
  const STEP = 0.02;
  const MARGIN = 0.3;
  const FROM_PAGE = {
    text_secondary: { share: 0.62, ratio: 3 },
    text_tertiary: { share: 0.48, ratio: 2.5 },
    chevron: { share: 0.48, ratio: 2 },
    scrollbar_thumb: { share: 0.4, ratio: 1 },
    divider: { share: 0.17, ratio: 1 },
    header_background: { share: 0.04, ratio: 1 },
    header_top: { share: 0.14, ratio: 1 },
  };
  const SIGNALS = { danger: { hue: 26, chroma: 72 }, success: { hue: 148, chroma: 60 } };
  const PAGE = {
    dark: { background: 6, text: 94, highlight: [48, 72] },
    light: { background: 95, text: 10, highlight: [32, 50] },
  };

  const toneOf = (argb) => Hct.fromInt(argb).tone;
  const between = (value, [least, most]) => Math.max(least, Math.min(most, value));
  const contrast = (first, second) => Contrast.ratioOfTones(toneOf(first), toneOf(second));

  function toned(argb, tone) {
    const { hue, chroma } = Hct.fromInt(argb);
    return Hct.from(hue, chroma, between(tone, [0, 100])).toInt();
  }

  function mixed(page, text, { share, ratio }) {
    for (let part = share; part < 1; part += STEP) {
      const shade = Blend.cam16Ucs(page, text, part);
      if (contrast(shade, page) >= ratio + MARGIN) {
        return shade;
      }
    }
    return text;
  }

  function readable(fills, choices) {
    const worst = (ink) => Math.min(...fills.map((fill) => contrast(ink, fill)));
    return choices.find((ink) => worst(ink) >= 4.5) ?? choices.reduce((best, ink) => (worst(ink) > worst(best) ? ink : best));
  }

  function signal({ hue, chroma }, fills, dark) {
    const tones = fills.map(toneOf);
    const tone = dark
      ? Contrast.lighterUnsafe(Math.max(...tones), 3 + MARGIN)
      : Contrast.darkerUnsafe(Math.min(...tones), 3 + MARGIN);
    return Hct.from(hue, chroma, between(tone, dark ? [58, 95] : [5, 42])).toInt();
  }

  function allFrom({ background, text, highlight }) {
    const [page, ink, row] = [background, text, highlight].map(argbFromHex);
    const dark = toneOf(ink) > toneOf(page);
    const colors = { background: page, text: ink, header_text: ink };
    for (const [name, rule] of Object.entries(FROM_PAGE)) {
      colors[name] = mixed(page, ink, rule);
    }
    const top = toned(row, toneOf(row) + 10);
    Object.assign(colors, {
      selection_background: row,
      selection_top: top,
      selection_shine: toned(row, toneOf(row) + 22),
      selection_text: readable([row, top], [ink, page, argbFromHex("#ffffff"), argbFromHex("#000000")]),
    });
    const fills = [page, colors.header_background, colors.header_top];
    for (const [name, look] of Object.entries(SIGNALS)) {
      colors[name] = signal(look, fills, dark);
    }
    return Object.fromEntries(Object.entries(colors).map(([name, argb]) => [name, hexFromArgb(argb)]));
  }

  function mainFrom({ rgb }) {
    const pixels = Array.from({ length: rgb.length / 3 }, (_, at) =>
      argbFromRgb(rgb[3 * at], rgb[3 * at + 1], rgb[3 * at + 2]),
    );
    const shades = QuantizerCelebi.quantize(pixels, MOST_SHADES);
    const [commonest] = [...shades].reduce((best, shade) => (shade[1] > best[1] ? shade : best));
    const candidates = Score.score(shades, { desired: MOST_CANDIDATES, fallbackColorARGB: commonest }).map(Hct.fromInt);
    const { hue, chroma, tone } = candidates.reduce((best, shade) => (shade.chroma > best.chroma ? shade : best));
    const paper = Hct.fromInt(commonest);
    const light = [...shades].reduce((sum, [argb, count]) => sum + toneOf(argb) * count, 0) / pixels.length;
    const page = light < 55 ? PAGE.dark : PAGE.light;
    const tinted = (at) => hexFromArgb(Hct.from(paper.hue, Math.min(paper.chroma, PAGE_CHROMA), at).toInt());
    return {
      background: tinted(page.background),
      text: tinted(page.text),
      highlight: hexFromArgb(Hct.from(hue, chroma, between(tone, page.highlight)).toInt()),
    };
  }

  const isDark = ({ background, text }) => toneOf(argbFromHex(text)) > toneOf(argbFromHex(background));

  const colours = { MAIN, allFrom, mainFrom, isDark };
  root.RipplMainColours = colours;
  if (node) {
    module.exports = colours;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
