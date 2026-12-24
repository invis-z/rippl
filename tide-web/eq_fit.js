(function (root) {
  "use strict";

  const node = typeof module !== "undefined" && module.exports;
  const { FILTER, GAIN } = node ? require("./eq_text.js") : root.RipplEqText;
  const { RESPONSE, amplitude, audible, design, stageOf, tangent, shape, usable, times, response, clamp } = node
    ? require("./eq_band.js")
    : root.RipplEqBand;

  const RATES = [8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000, 88200, 96000];
  const MOST_POINTS = 256;
  const LOWEST_HZ = 20;
  const HIGHEST_HZ = 20000;
  const TOP_PERCENT = 44;
  const PULL_HIGH_PERCENT = 42;
  const FREE_PERCENT = 10;
  const PERCENTS = [42, 40, 38, 36, 34, 31, 29, 27, 25];
  const PLAYER_PERCENTS = [42, 34, 25];
  const HUNDREDTHS = { least: -2400, most: 1200 };
  const LONG = { rounds: 1000, goodEnough: 0.0005, stallRounds: 10, stallShare: 0.001 };
  const PLAYER = { rounds: 200, goodEnough: 0.0023, stallRounds: 5, stallShare: 0.01 };
  const POLISH_PASSES = 8;
  const NUDGES = [-2, -1, 1, 2];
  const KEPT_STARTS = 3;
  const POINT_STEP = Math.fround(1.0293022366);
  const FROZEN = 0.0002;
  const DAMPING = { start: 0.001, down: 3, up: 4, limit: 1e10, floor: 1e-9, diagonal: 1e-15 };
  const G = { least: 1 / 16384, most: 65535 / 16384 };
  const K = { least: 0.02, most: 20 };
  const MOST_SPAN = 100;
  const M1 = { least: -31.9, most: 31.9 };
  const M2 = { least: -0.98, most: 3.99 };
  const { fround } = Math;

  const percentOf = (rate, percent) => Math.floor(rate / 100) * percent;

  function needed(curve, rate) {
    return rate !== curve.targetRate && curve.bands.some((band) => audible(band, curve.targetRate));
  }

  function fixedProduct(shapes, tangents) {
    return shapes.reduce(
      (whole, each) => response(each, tangents).map((value, at) => times(whole[at], value)),
      new Float64Array(tangents.length).fill(RESPONSE),
    );
  }

  function prepare(curve, rate) {
    const target = curve.targetRate;
    const top = Math.min(percentOf(Math.min(rate, target), TOP_PERCENT), HIGHEST_HZ);
    const hertz = [];
    for (let at = LOWEST_HZ; at <= top && hertz.length < MOST_POINTS; at = fround(at * POINT_STEP)) {
      hertz.push(Math.trunc(fround(at + 0.5)));
    }
    const rateTangent = Float64Array.from(hertz, (value) => tangent(value, rate));
    const targetTangent = Float64Array.from(hertz, (value) => tangent(value, target));
    const shapes = curve.bands.filter((band) => audible(band, target)).map((band) => shape(design(band, target)));
    const fixedTarget = fixedProduct(shapes, targetTangent).map((value) => Math.max(1, value));
    return {
      rateTangent,
      targetTangent,
      fixedTarget,
      tangent: rateTangent.map((value) => fround(value) / RESPONSE),
      target: fixedTarget.map((value) => fround(value) / RESPONSE),
    };
  }

  function powerOf(hundredths) {
    const level = fround(fround(amplitude(hundredths)) / 2 ** 30);
    const squared = fround(level * level);
    return fround(squared * squared);
  }

  function search(inside) {
    let { least: low, most: high } = HUNDREDTHS;
    while (high - low > 1) {
      const middle = Math.trunc((low + high) / 2);
      if (inside(powerOf(middle))) {
        low = middle;
      } else {
        high = middle;
      }
    }
    return { low, high };
  }

  function worstHundredths(grid, stages, level = 1) {
    const whole = fixedProduct(stages.map(shape), grid.rateTangent);
    let [least, most] = [1, 1];
    whole.forEach((value, at) => {
      const ratio = fround(fround(fround(value) / fround(grid.fixedTarget[at])) * level);
      least = Math.min(least, ratio);
      most = Math.max(most, ratio);
    });
    const below = search((power) => power <= least).low;
    const above = search((power) => power < most).high;
    return Math.max(-below, above, 0) & 0xffff;
  }

  function lift(curve, rate) {
    return curve.bands
      .filter((band) => band.filter === FILTER.highShelf && audible(band, rate))
      .reduce((sum, { gainTenths }) => sum + clamp(gainTenths, GAIN), 0);
  }

  function unfitted(curve, rate, grid) {
    const stages = curve.bands.filter((band) => audible(band, rate)).map((band) => design(band, rate));
    return worstHundredths(grid, stages, powerOf((lift(curve, rate) - lift(curve, curve.targetRate)) * 10));
  }

  function matches(grid, band, rate, target) {
    const here = response(shape(design(band, rate)), grid.rateTangent);
    const there = response(shape(design(band, target)), grid.targetTangent);
    return here.every((value, at) => Math.abs(value / there[at] - 1) < FROZEN);
  }

  function frequencyOf(wide, rate) {
    let [low, high] = [1, percentOf(rate, TOP_PERCENT)];
    const wanted = Math.floor(wide / 2 ** 14);
    while (high - low > 1) {
      const middle = Math.floor((low + high) / 2);
      if (tangent(middle, rate) <= wanted) {
        low = middle;
      } else {
        high = middle;
      }
    }
    return low;
  }

  function seeded(seed, stage, rate) {
    const before = seed.stages.find(({ band }) => band === stage.band);
    if (!before) {
      return stage;
    }
    const known = shape(before);
    const hertz = Math.min(frequencyOf(known.wide, seed.rate), percentOf(rate, PULL_HIGH_PERCENT));
    return {
      ...stage,
      g: clamp(tangent(hertz, rate) / RESPONSE, G),
      k: clamp(known.k / RESPONSE, K),
      m1: clamp(known.m1 / RESPONSE, M1),
      m2: stage.shelf ? clamp(known.m2 / RESPONSE, M2) : stage.m2,
    };
  }

  function startOf(curve, rate, grid, percent, seed) {
    const target = curve.targetRate;
    return curve.bands.flatMap((band, index) => {
      if (!audible(band, target)) {
        return [];
      }
      const pulled = !audible(band, rate);
      const placed = pulled ? { ...band, frequencyHz: percentOf(rate, percent) } : band;
      const designed = { ...design(placed, rate), band: index };
      const { wide, k, m1, m2 } = shape(designed);
      const low = band.frequencyHz * 100 < Math.min(rate, target) * FREE_PERCENT;
      const stage = {
        g: wide / 2 ** 30,
        k: k / RESPONSE,
        m1: m1 / RESPONSE,
        m2: m2 / RESPONSE,
        shelf: band.filter !== FILTER.peak,
        band: index,
        free: pulled || (!low && !matches(grid, band, rate, target)),
        designed,
      };
      return [seed !== null && stage.free ? seeded(seed, stage, rate) : stage];
    });
  }

  function applyPower(ratio, { g, k, m1, m2 }, tangents) {
    const a0 = 1 + m2;
    const b = k + m1;
    for (let at = 0; at < ratio.length; at++) {
      const omega = tangents[at] / g;
      const squared = omega * omega;
      const a = a0 - squared;
      const c = 1 - squared;
      ratio[at] *= (a * a + b * b * squared) / (c * c + k * k * squared);
    }
  }

  function slopesOf({ g, k, m1, m2, shelf }, tangents) {
    const columns = Array.from({ length: shelf ? 4 : 3 }, () => new Float64Array(tangents.length));
    const b = k + m1;
    for (let at = 0; at < tangents.length; at++) {
      const omega = tangents[at] / g;
      const squared = omega * omega;
      const a = 1 + m2 - squared;
      const c = 1 - squared;
      const top = a * a + b * b * squared;
      const bottom = c * c + k * k * squared;
      const across = (2 * omega * (b * b - 2 * a)) / top - (2 * omega * (k * k - 2 * c)) / bottom;
      columns[0][at] = (across * -omega) / g;
      columns[1][at] = 2 * squared * (b / top - k / bottom);
      columns[2][at] = (2 * squared * b) / top;
      if (shelf) {
        columns[3][at] = (2 * a) / top;
      }
    }
    return columns;
  }

  function costOf(ratio) {
    let [cost, worst] = [0, 0];
    for (const value of ratio) {
      const error = value - 1;
      cost += error * error;
      worst = Math.max(worst, Math.abs(error));
    }
    return { cost, worst };
  }

  function moved(stages, step) {
    let used = 0;
    return stages.map((stage) => {
      if (!stage.free) {
        return stage;
      }
      const g = clamp(stage.g + step[used], G);
      let k = clamp(stage.k + step[used + 1], K);
      if (g * (g + k) > MOST_SPAN) {
        k = clamp(MOST_SPAN / g - g, K);
      }
      const m1 = clamp(stage.m1 + step[used + 2], M1);
      const m2 = stage.shelf ? clamp(stage.m2 + step[used + 3], M2) : stage.m2;
      used += stage.shelf ? 4 : 3;
      return { ...stage, g, k, m1, m2 };
    });
  }

  function solved(matrix, right) {
    const rows = matrix.map((row, at) => [...row, right[at]]);
    const size = rows.length;
    for (let column = 0; column < size; column++) {
      let pivot = column;
      for (let row = column + 1; row < size; row++) {
        pivot = Math.abs(rows[row][column]) > Math.abs(rows[pivot][column]) ? row : pivot;
      }
      if (rows[pivot][column] === 0) {
        return null;
      }
      [rows[column], rows[pivot]] = [rows[pivot], rows[column]];
      for (let row = column + 1; row < size; row++) {
        const share = rows[row][column] / rows[column][column];
        for (let at = column; at <= size; at++) {
          rows[row][at] -= share * rows[column][at];
        }
      }
    }
    const found = new Array(size).fill(0);
    for (let row = size - 1; row >= 0; row--) {
      let rest = rows[row][size];
      for (let at = row + 1; at < size; at++) {
        rest -= rows[row][at] * found[at];
      }
      found[row] = rest / rows[row][row];
    }
    return found;
  }

  function dot(first, second) {
    let sum = 0;
    for (let at = 0; at < first.length; at++) {
      sum += first[at] * second[at];
    }
    return sum;
  }

  function refine(start, grid, plan) {
    const frozen = grid.target.map((value) => 1 / value);
    const free = (stages) => stages.filter((stage) => stage.free);
    start.filter((stage) => !stage.free).forEach((stage) => applyPower(frozen, stage, grid.tangent));
    const ratioOf = (stages) => {
      const ratio = frozen.slice();
      free(stages).forEach((stage) => applyPower(ratio, stage, grid.tangent));
      return ratio;
    };
    let stages = start;
    let ratio = ratioOf(stages);
    let { cost, worst } = costOf(ratio);
    let damping = DAMPING.start;
    let earlier = cost;
    for (let round = 1; free(stages).length > 0 && round <= plan.rounds && worst >= plan.goodEnough; round++) {
      const columns = free(stages).flatMap((stage) => slopesOf(stage, grid.tangent));
      columns.forEach((column) => column.forEach((value, at) => (column[at] = value * ratio[at])));
      const error = ratio.map((value) => value - 1);
      const normal = columns.map(() => []);
      columns.forEach((first, row) => {
        for (let column = row; column < columns.length; column++) {
          normal[row][column] = normal[column][row] = dot(first, columns[column]);
        }
      });
      const downhill = columns.map((column) => -dot(column, error));
      let better = null;
      for (; better === null && damping < DAMPING.limit; damping *= better ? 1 : DAMPING.up) {
        const damped = normal.map((row, at) =>
          row.map((value, column) => (at === column ? value + value * damping + DAMPING.diagonal : value)),
        );
        const step = solved(damped, downhill);
        if (step !== null) {
          const trial = moved(stages, step);
          const trialRatio = ratioOf(trial);
          const found = costOf(trialRatio);
          better = found.cost < cost ? { stages: trial, ratio: trialRatio, ...found } : null;
        }
      }
      if (better === null) {
        break;
      }
      ({ stages, ratio, cost, worst } = better);
      damping = Math.max(damping / DAMPING.down, DAMPING.floor);
      if (round % plan.stallRounds === 0) {
        if (earlier - cost < earlier * plan.stallShare) {
          break;
        }
        earlier = cost;
      }
    }
    return { stages, cost };
  }

  const fitter = (first, second) =>
    first.worst < second.worst || (first.worst === second.worst && first.cost < second.cost);

  function polish(grid, stages) {
    const candidates = stages.map(({ g, k, m1, m2, shelf, free, band, designed }) =>
      free ? { ...stageOf(g, k, m1, shelf ? m2 : 0), band } : designed,
    );
    const responseOf = (stage) => response(shape(stage), grid.rateTangent).map((value) => value / RESPONSE);
    const responses = candidates.map(responseOf);
    let ratio = grid.target.map((value, at) => responses.reduce((whole, each) => whole * each[at], 1) / value);
    let current = costOf(ratio);
    for (let pass = 0, changed = true; changed && pass < POLISH_PASSES; pass++) {
      changed = false;
      stages.forEach(({ shelf }, index) => {
        for (const name of shelf ? ["g", "a1", "m1", "m2"] : ["g", "a1", "m1"]) {
          for (const nudge of NUDGES) {
            const nudged = { ...candidates[index], [name]: candidates[index][name] + nudge };
            if (!usable(nudged)) {
              continue;
            }
            const trial = responseOf(nudged);
            const trialRatio = ratio.map((value, at) => (value / responses[index][at]) * trial[at]);
            const found = costOf(trialRatio);
            if (fitter(found, current)) {
              ratio = trialRatio;
              responses[index] = trial;
              candidates[index] = nudged;
              current = found;
              changed = true;
            }
          }
        }
      });
    }
    return candidates;
  }

  function* fit(curve, rate, seed) {
    if (!needed(curve, rate)) {
      return null;
    }
    const grid = prepare(curve, rate);
    if (grid.tangent.length === 0) {
      return null;
    }
    const pulled = curve.bands.some((band) => audible(band, curve.targetRate) && !audible(band, rate));
    const seeds = pulled && seed ? [null, seed] : [null];
    const refined = [];
    for (const percent of pulled ? PERCENTS : [PULL_HIGH_PERCENT]) {
      for (const one of seeds) {
        refined.push(refine(startOf(curve, rate, grid, percent, one), grid, LONG));
        yield;
      }
    }
    const chosen = refined.sort((first, second) => first.cost - second.cost).slice(0, KEPT_STARTS);
    for (const percent of pulled ? PLAYER_PERCENTS : [PULL_HIGH_PERCENT]) {
      for (const one of percent === PULL_HIGH_PERCENT ? seeds : [null]) {
        chosen.push(refine(startOf(curve, rate, grid, percent, one), grid, PLAYER));
        yield;
      }
    }
    let best = null;
    for (const { stages } of chosen) {
      const candidates = polish(grid, stages);
      const worst = worstHundredths(grid, candidates);
      if (best === null || worst < best.worstHundredths) {
        best = { rate, worstHundredths: worst, stages: candidates };
      }
      yield;
    }
    return best.worstHundredths < unfitted(curve, rate, grid) ? best : null;
  }

  function* fitAll(curve) {
    const fits = [];
    for (const rate of [...RATES].reverse()) {
      const found = yield* fit(curve, rate, fits.at(-1) ?? null);
      if (found) {
        fits.push(found);
      }
    }
    return fits;
  }

  const eqFit = { RATES, fitAll, prepare, worstHundredths };
  root.RipplEqFit = eqFit;
  if (node) {
    module.exports = eqFit;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
