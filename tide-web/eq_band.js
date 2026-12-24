(function (root) {
  "use strict";

  const { FILTER, GAIN, Q } =
    typeof module !== "undefined" && module.exports ? require("./eq_text.js") : root.RipplEqText;

  const TABLE_BITS = 30n;
  const COEFFICIENT_BITS = 14n;
  const M1_BITS = 13n;
  const FINE_G_BITS = 20n;
  const FINE_C_BITS = 18n;
  const PRODUCT_SHIFT = 8n;
  const TO_RESPONSE = 14n;
  const ONE = 1n << TABLE_BITS;
  const PI_Q30 = 3373259426n;
  const SINE_LAST_TERM = 12n;
  const COSINE_LAST_TERM = 13n;
  const GAIN_TABLE_OFFSET = 24;
  const HUNDREDTHS = 100;
  const TENTHS = 10;

  const COEFFICIENT_MAX = 2 ** 16 - 1;
  const M1_MAX = 2 ** 18 - 1;
  const FINE_G_LIMIT = 2 ** 11;
  const FINE_C_LIMIT = 2 ** 13;
  const PLAIN_A1_LIMIT = 2 ** 14 - 1;
  const RESPONSE = 2 ** 16;
  const RESPONSE_CAP = 2 ** 38;
  const RESPONSE_WIDE = 2 ** 31;
  const OMEGA_LEAST = 2 ** 10;
  const OMEGA_MOST = 2 ** 22;
  const M1_TO_RESPONSE = 8;
  const M2_TO_RESPONSE = 4;
  const EXACT = 2 ** 53;

  const GAIN_Q30 = [
    269711752, 285693178, 302621563, 320553018, 339546978, 359666402, 380977976, 403552340,
    427464319, 452793173, 479622855, 508042296, 538145694, 570032831, 603809400, 639587356,
    677485290, 717628817, 760150998, 805192776, 852903448, 903441154, 956973408, 1013677647,
    1073741824, 1137365027, 1204758142, 1276144550, 1351760868, 1431857735, 1516700640,
    1606570803, 1701766107, 1802602089, 1909412977, 2022552809, 2142396597,
  ];

  const clamp = (value, { least, most }) => Math.min(Math.max(value, least), most);

  function divided(numerator, denominator) {
    return (numerator + denominator / 2n) / denominator;
  }

  function multiply(first, second) {
    return (first * second + (1n << (TABLE_BITS - 1n))) >> TABLE_BITS;
  }

  function product(first, second) {
    return divided((first >> PRODUCT_SHIFT) * (second >> PRODUCT_SHIFT), 1n << (TABLE_BITS - 2n * PRODUCT_SHIFT));
  }

  function amplitude(hundredths) {
    const last = (GAIN_Q30.length - 1) * HUNDREDTHS;
    const scaled = clamp(hundredths + GAIN_TABLE_OFFSET * HUNDREDTHS, { least: 0, most: last });
    const index = Math.floor(scaled / HUNDREDTHS);
    const fraction = scaled % HUNDREDTHS;
    const low = GAIN_Q30[index];
    return fraction === 0
      ? low
      : low + Math.floor(((GAIN_Q30[index + 1] - low) * fraction + HUNDREDTHS / 2) / HUNDREDTHS);
  }

  function series(square, last) {
    let term = ONE;
    for (let k = last; k > 0n; k -= 2n) {
      term = ONE - BigInt.asIntN(32, multiply(square, term)) / (k * (k + 1n));
    }
    return term;
  }

  function halfAngle(frequency, rate) {
    const half = (BigInt(frequency) * PI_Q30) / BigInt(rate);
    const square = multiply(half, half);
    return { sine: multiply(half, series(square, SINE_LAST_TERM)), cosine: series(square, COSINE_LAST_TERM) };
  }

  function audible({ gainTenths, frequencyHz, qHundredths, filter }, rate) {
    return (
      gainTenths !== 0 && frequencyHz > 0 && qHundredths > 0 && filter <= FILTER.highShelf &&
      frequencyHz * 20 < rate * 9
    );
  }

  function rounded(value, bits, most) {
    return clamp(Number(divided(value, 1n << (TABLE_BITS - bits))), { least: -most, most });
  }

  function coreOf(tangent, damping) {
    const fineG = divided(tangent, 1n << (TABLE_BITS - FINE_G_BITS));
    if (fineG > 0n && fineG < BigInt(FINE_G_LIMIT)) {
      const wide = fineG << (TABLE_BITS - FINE_G_BITS);
      const spread = product(wide, wide + damping);
      const complement = divided(spread << TABLE_BITS, ONE + spread);
      const fineC = divided(complement, 1n << (TABLE_BITS - FINE_C_BITS));
      if (fineC > 0n && fineC < BigInt(FINE_C_LIMIT)) {
        return { g: Number(fineG), a1: Number(fineC), m1: 0, m2: 0, fine: true };
      }
    }
    const g = rounded(tangent, COEFFICIENT_BITS, COEFFICIENT_MAX);
    const wide = BigInt(g) << (TABLE_BITS - COEFFICIENT_BITS);
    const a1 = divided(1n << (TABLE_BITS + COEFFICIENT_BITS), ONE + product(wide, wide + damping));
    return { g, a1: Number(BigInt.asIntN(32, a1)), m1: 0, m2: 0, fine: false };
  }

  function wideOf({ g, fine }) {
    return BigInt(g) << (TABLE_BITS - (fine ? FINE_G_BITS : COEFFICIENT_BITS));
  }

  function dampingOf(stage) {
    const wide = wideOf(stage);
    if (stage.fine) {
      const complement = BigInt(stage.a1) << (TABLE_BITS - FINE_C_BITS);
      const spread = divided(complement << TABLE_BITS, ONE - complement);
      return divided(spread << TABLE_BITS, wide) - wide;
    }
    const inverse = divided(1n << (TABLE_BITS + COEFFICIENT_BITS), BigInt(stage.a1));
    return divided((inverse - ONE) << (TABLE_BITS - 4n), wide >> 4n) - wide;
  }

  function design(band, rate) {
    const { sine, cosine } = halfAngle(band.frequencyHz, rate);
    const gain = clamp(band.gainTenths, GAIN) * (band.filter === FILTER.highShelf ? -1 : 1);
    const level = BigInt(amplitude(gain * TENTHS));
    const q = BigInt(clamp(band.qHundredths, Q));
    const shelf = band.filter !== FILTER.peak;
    const damping = divided(ONE << TABLE_BITS, divided((shelf ? ONE : level) * q, BigInt(HUNDREDTHS)));
    let tangent = divided(sine << TABLE_BITS, cosine);
    if (shelf) {
      tangent = multiply(tangent, BigInt(amplitude(Math.trunc((-gain * TENTHS) / 2))));
    }
    const stage = coreOf(tangent, damping);
    const more = product(level, level) - ONE;
    const effective = dampingOf(stage);
    stage.m1 = rounded(product(effective, shelf ? level - ONE : more), M1_BITS, M1_MAX);
    stage.m2 = shelf ? rounded(more, COEFFICIENT_BITS, COEFFICIENT_MAX) : 0;
    return stage;
  }

  function stageOf(g, k, m1, m2) {
    const [wide, damping, first, second] = [g, k, m1, m2].map((value) => BigInt(Math.trunc(value * 2 ** 30)));
    return {
      ...coreOf(wide, damping),
      m1: rounded(first, M1_BITS, M1_MAX),
      m2: rounded(second, COEFFICIENT_BITS, COEFFICIENT_MAX),
    };
  }

  function tangent(frequency, rate) {
    const { sine, cosine } = halfAngle(frequency, rate);
    return Number(divided(sine * BigInt(RESPONSE), cosine));
  }

  function shape(stage) {
    return {
      wide: Number(wideOf(stage)),
      k: Number(dampingOf(stage) >> TO_RESPONSE),
      m1: stage.m1 * M1_TO_RESPONSE,
      m2: stage.m2 * M2_TO_RESPONSE,
    };
  }

  function usable(stage) {
    const { g, a1, m1, m2, fine } = stage;
    return (
      g > 0 && g <= (fine ? FINE_G_LIMIT - 1 : COEFFICIENT_MAX) &&
      a1 > 0 && a1 < (fine ? FINE_C_LIMIT : PLAIN_A1_LIMIT) &&
      Math.abs(m1) <= M1_MAX && Math.abs(m2) <= COEFFICIENT_MAX &&
      shape(stage).k > 0
    );
  }

  function quotient(numerator, denominator) {
    const guess = Math.floor(numerator / denominator);
    return guess * denominator > numerator ? guess - 1 : guess;
  }

  function times(first, second) {
    const larger = Math.min(Math.max(first, second), RESPONSE_CAP);
    const smaller = Math.min(first, second);
    if (larger >= RESPONSE_WIDE) {
      return Math.min(Math.floor(larger / RESPONSE) * smaller, RESPONSE_CAP);
    }
    const whole = larger * smaller;
    const shifted = whole < EXACT
      ? Math.floor(whole / RESPONSE)
      : Number((BigInt(larger) * BigInt(smaller)) >> 16n);
    return Math.min(shifted, RESPONSE_CAP);
  }

  function powerAt(omega, { k, m1, m2 }) {
    const squared = Math.floor((omega * omega) / RESPONSE);
    const realTop = RESPONSE + m2 - squared;
    const imaginaryTop = Math.floor(((k + m1) * omega) / RESPONSE);
    const realBottom = RESPONSE - squared;
    const imaginaryBottom = Math.floor((k * omega) / RESPONSE);
    const top = realTop * realTop + imaginaryTop * imaginaryTop;
    const bottom = realBottom * realBottom + imaginaryBottom * imaginaryBottom;
    if (top < EXACT && bottom < EXACT) {
      return quotient(top, Math.max(1, Math.floor(bottom / RESPONSE)));
    }
    const sum = (one, other) => BigInt(one) ** 2n + BigInt(other) ** 2n;
    const below = sum(realBottom, imaginaryBottom) >> 16n;
    return Number(sum(realTop, imaginaryTop) / (below > 0n ? below : 1n));
  }

  function response(stageShape, tangents) {
    const { wide, m2 } = stageShape;
    const low = times(RESPONSE + m2, RESPONSE + m2);
    const half = Math.floor(wide / 2);
    return tangents.map((value) => {
      const omega = quotient(value * 2 ** 30 + half, wide);
      if (omega < OMEGA_LEAST) {
        return low;
      }
      return omega > OMEGA_MOST ? RESPONSE : powerAt(omega, stageShape);
    });
  }

  const band = { RESPONSE, amplitude, audible, design, stageOf, tangent, shape, usable, times, response, clamp };
  root.RipplEqBand = band;
  if (typeof module !== "undefined" && module.exports) {
    module.exports = band;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
