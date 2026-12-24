(function (root) {
  "use strict";

  const node = typeof module !== "undefined" && module.exports;
  const { Problem } = node ? require("./player_link.js") : root.RipplPlayerLink;

  const RIPPL = ".rippl";
  const TURN_MS = 30;
  const GONE = ["NotFoundError", "TypeMismatchError"];

  const partsOf = (path) => path.split("/").filter((part) => part !== "");

  async function orNothing(work) {
    try {
      return await work;
    } catch (error) {
      if (GONE.includes(error.name)) {
        return null;
      }
      throw error;
    }
  }

  class Card {
    static async open(handle) {
      const card = new Card(handle);
      if (!(await card.folder(RIPPL))) {
        throw new Problem(
          "The player hasn't used this card yet. Choose the card itself, not a folder on it, and put it in " +
            "the player once before.",
        );
      }
      return card;
    }

    constructor(handle) {
      this.root = handle;
      this.name = handle.name;
    }

    async folder(path, create = false) {
      let handle = this.root;
      for (const part of partsOf(path)) {
        handle = handle && (await orNothing(handle.getDirectoryHandle(part, { create })));
      }
      return handle;
    }

    async place(path, create = false) {
      const parts = partsOf(path);
      const name = parts.pop();
      const folder = await this.folder(parts.join("/"), create);
      return { folder, name };
    }

    async list(path) {
      const folder = await this.folder(path);
      const found = [];
      for await (const handle of folder?.values() ?? []) {
        found.push({ name: handle.name, folder: handle.kind === "directory", handle });
      }
      return found;
    }

    async file(path) {
      const { folder, name } = await this.place(path);
      const handle = folder && (await orNothing(folder.getFileHandle(name)));
      return handle ? handle.getFile() : null;
    }

    async read(path) {
      const file = await this.file(path);
      return file ? new Uint8Array(await file.arrayBuffer()) : null;
    }

    async write(path, bytes, { at = 0, size = null } = {}) {
      const { folder, name } = await this.place(path, true);
      const handle = await folder.getFileHandle(name, { create: true });
      const { size: before } = await handle.getFile();
      const stream = await handle.createWritable({ keepExistingData: size !== null });
      try {
        if (size !== null && before < size) {
          await stream.truncate(size);
        }
        await stream.write({ type: "write", position: at, data: bytes });
        await stream.close();
      } catch (error) {
        await stream.abort().catch(() => {});
        throw error;
      }
    }

    async remove(path) {
      const { folder, name } = await this.place(path);
      if (folder) {
        await orNothing(folder.removeEntry(name));
      }
    }
  }

  function nextTurn() {
    return new Promise((done) => {
      const channel = new MessageChannel();
      channel.port1.onmessage = () => {
        channel.port1.close();
        done();
      };
      channel.port2.postMessage(null);
    });
  }

  class Job {
    constructor(state) {
      this.state = state;
      this.stopped = false;
      this.since = performance.now();
    }

    show(share, doing) {
      Object.assign(this.state, { progress: share, doing });
    }

    async breathe() {
      if (performance.now() - this.since > TURN_MS) {
        await nextTurn();
        this.since = performance.now();
      }
    }

    async finish(steps) {
      for (;;) {
        const { done, value } = steps.next();
        if (done || this.stopped) {
          return done ? value : null;
        }
        await this.breathe();
      }
    }
  }

  const tools = { Card, Job, RIPPL };
  root.RipplCard = tools;
  if (node) {
    module.exports = tools;
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
