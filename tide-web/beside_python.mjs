import { execFileSync } from "node:child_process";
import { fileURLToPath } from "node:url";

const TOOLS = fileURLToPath(new URL("../tools", import.meta.url));

export function python(script, input) {
  const start = `import json, sys\nsys.path.insert(0, ${JSON.stringify(TOOLS)})\ngiven = json.load(sys.stdin)\n`;
  const said = execFileSync(process.env.RIPPL_PYTHON, ["-c", start + script], {
    input: JSON.stringify(input),
    maxBuffer: 1 << 28,
  });
  return JSON.parse(said);
}

export function randomFrom(seed) {
  let state = seed;
  return (most) => {
    state = (Math.imul(state, 1103515245) + 12345) >>> 0;
    return (state >>> 8) % most;
  };
}
