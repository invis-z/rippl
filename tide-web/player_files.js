(function (root) {
  "use strict";

  const { Problem, BLOCK, CHUNK, encoder } =
    typeof module !== "undefined" && module.exports ? require("./player_link.js") : root.RipplPlayerLink;

  const { namesIn } =
    typeof module !== "undefined" && module.exports ? require("./theme_pack.js") : root.RipplThemePack;

  const MOST_NAME_BYTES = 99;
  const RECORD = 20 * BLOCK;
  const TRIM_BLOCKS = 0x10000;
  const SIZE_AT = 124;
  const CHECKSUM_AT = 148;
  const TYPE_AT = 156;
  const TARGET_AT = 157;
  const MAGIC_AT = 257;
  const MODE = 0o644;
  const decoder = new TextDecoder();

  const roundUp = (size, step) => Math.ceil(size / step) * step;

  function text(header, at, most) {
    const end = header.subarray(at, at + most).indexOf(0);
    return decoder.decode(header.subarray(at, end < 0 ? at + most : at + end));
  }

  function checksum(header) {
    return header.reduce(
      (sum, byte, at) => sum + (at >= CHECKSUM_AT && at < CHECKSUM_AT + 8 ? 0x20 : byte),
      0,
    );
  }

  function headerOf(name, size, target = null) {
    const bytes = encoder.encode(name);
    if (bytes.length > MOST_NAME_BYTES) {
      throw new Problem(`${name}: the name is too long for the player.`);
    }
    const header = new Uint8Array(BLOCK);
    const octal = (at, value, digits) =>
      header.set(encoder.encode(value.toString(8).padStart(digits, "0")), at);
    header.set(bytes);
    octal(100, MODE, 7);
    octal(108, 0, 7);
    octal(116, 0, 7);
    octal(SIZE_AT, size, 11);
    octal(136, 0, 11);
    header[TYPE_AT] = target === null ? 0x30 : 0x31;
    header.set(encoder.encode(target ?? ""), TARGET_AT);
    header.set(encoder.encode("ustar\u000000"), MAGIC_AT);
    octal(CHECKSUM_AT, checksum(header), 6);
    header[CHECKSUM_AT + 7] = 0x20;
    return header;
  }

  function parsed(header) {
    if (text(header, MAGIC_AT, 6) !== "ustar" || parseInt(text(header, CHECKSUM_AT, 8), 8) !== checksum(header)) {
      return null;
    }
    const size = parseInt(text(header, SIZE_AT, 12), 8);
    return Number.isNaN(size) ? null : {
      name: text(header, 0, 100),
      size,
      regular: header[TYPE_AT] === 0x30 || header[TYPE_AT] === 0,
      target: header[TYPE_AT] === 0x31 ? text(header, TARGET_AT, 100) : null,
    };
  }

  function byCode(first, second) {
    const [one, other] = [first, second].map((text) => Array.from(text, (letter) => letter.codePointAt(0)));
    const at = one.findIndex((code, index) => code !== other[index]);
    return at < 0 ? one.length - other.length : one[at] - (other[at] ?? -1);
  }

  const inOrder = (names) => [...names].sort(byCode);

  function linksTo(files, builtin) {
    const there = (code) => builtin.includes(code) || files.has(`languages/${code}.bin`);
    const links = [...files].filter(([file]) => file.startsWith("themes/")).flatMap(([file, bytes]) =>
      Object.entries(namesIn(bytes))
        .filter(([code]) => there(code))
        .map(([code, title]) => [`themes/${code}/${title}.rippltheme`, file]),
    );
    return links.sort(([one, first], [other, second]) => byCode(one, other) || byCode(first, second));
  }

  function pack(files, builtin = root.RipplPlayerOffers?.builtinLanguages ?? ["en"]) {
    const names = inOrder(files.keys());
    const links = linksTo(files, builtin);
    const sizes = names.map((name) => BLOCK + roundUp(files.get(name).length, BLOCK));
    const used = sizes.reduce((sum, size) => sum + size, links.length * BLOCK);
    const bytes = new Uint8Array(roundUp(used + 2 * BLOCK, RECORD));
    let at = 0;
    names.forEach((name, index) => {
      const file = files.get(name);
      bytes.set(headerOf(name, file.length), at);
      bytes.set(file, at + BLOCK);
      at += sizes[index];
    });
    links.forEach(([name, target], index) => bytes.set(headerOf(name, 0, target), at + index * BLOCK));
    return bytes;
  }

  async function* members(player) {
    const end = Math.floor((player.blocks * BLOCK) / CHUNK) * CHUNK;
    let held = null;
    let heldAt = -1;
    for (let at = 0; at + BLOCK <= end; ) {
      const chunk = Math.floor(at / CHUNK) * CHUNK;
      if (chunk !== heldAt) {
        held = await player.read(chunk / BLOCK, CHUNK);
        heldAt = chunk;
      }
      const member = parsed(held.subarray(at - chunk, at - chunk + BLOCK));
      const next = member && at + BLOCK + roundUp(member.size, BLOCK);
      if (!member || next > end) {
        return;
      }
      yield { ...member, at: at + BLOCK };
      at = next;
    }
  }

  async function names(player) {
    const files = [];
    const titles = {};
    for await (const { name, regular, target } of members(player)) {
      if (regular) {
        files.push(name);
      } else if (target && name.startsWith("themes/en/")) {
        titles[target] = name.slice("themes/en/".length, -".rippltheme".length);
      }
    }
    return { files, titles };
  }

  async function contents(player, { at, size }) {
    const first = Math.floor(at / CHUNK) * CHUNK;
    const bytes = await player.read(first / BLOCK, roundUp(at + size - first, CHUNK));
    return bytes.slice(at - first, at - first + size);
  }

  async function read(player) {
    const files = new Map();
    let end = null;
    for await (const member of members(player)) {
      if (member.regular) {
        files.set(member.name, await contents(player, member));
      }
      end = member.at + member.size;
    }
    return { files, end };
  }

  async function write(player, files, oldEnd, progress) {
    const bytes = pack(files);
    if (bytes.length > player.blocks * BLOCK) {
      throw new Problem("There's no room for that on the player.");
    }
    let done = 0;
    const wrote = (size) => {
      done += size;
      progress(done / bytes.length);
    };
    await player.write(0, new Uint8Array(CHUNK));
    await player.write(CHUNK / BLOCK, bytes.subarray(CHUNK), wrote);
    await player.write(0, bytes.subarray(0, CHUNK), wrote);
    await player.reload();
    const last = oldEnd === null ? player.blocks : Math.min(Math.ceil(oldEnd / BLOCK), player.blocks);
    for (let first = bytes.length / BLOCK; first < last; first += TRIM_BLOCKS) {
      await player.trim(first, Math.min(TRIM_BLOCKS, last - first));
    }
  }

  async function change(player, added, gone, progress = () => {}) {
    const { files, end } = await read(player);
    gone.forEach((name) => files.delete(name));
    added.forEach((bytes, name) => files.set(name, bytes));
    await write(player, files, end, progress);
  }

  const playerFiles = { pack, names, read, change };
  root.RipplPlayerFiles = playerFiles;
  if (typeof module !== "undefined" && module.exports) {
    module.exports = playerFiles;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
