import { mkdirSync, readFileSync, readdirSync, rmSync, statSync, writeFileSync } from "node:fs";
import { basename, join } from "node:path";

function missing(name = "NotFoundError") {
  return Object.assign(new Error(name), { name });
}

function kindOf(path) {
  try {
    return statSync(path).isDirectory() ? "directory" : "file";
  } catch {
    return null;
  }
}

class FileHandle {
  kind = "file";

  constructor(path) {
    this.path = path;
    this.name = basename(path);
  }

  async getFile() {
    const { mtimeMs } = statSync(this.path);
    return new File([readFileSync(this.path)], this.name, { lastModified: Math.floor(mtimeMs) });
  }

  async createWritable({ keepExistingData }) {
    let bytes = keepExistingData ? readFileSync(this.path) : Buffer.alloc(0);
    const sized = (size) => {
      const next = Buffer.alloc(size);
      bytes.copy(next);
      bytes = next;
    };
    return {
      truncate: async (size) => sized(size),
      write: async ({ position, data }) => {
        sized(Math.max(bytes.length, position + data.length));
        bytes.set(data, position);
      },
      close: async () => writeFileSync(this.path, bytes),
      abort: async () => {},
    };
  }
}

export class FolderHandle {
  kind = "directory";

  constructor(path) {
    this.path = path;
    this.name = basename(path);
  }

  child(name, kind, create) {
    const path = join(this.path, name);
    const found = kindOf(path);
    if (found !== null && found !== kind) {
      throw missing("TypeMismatchError");
    }
    if (found === null && !create) {
      throw missing();
    }
    return { path, fresh: found === null };
  }

  async getDirectoryHandle(name, { create = false } = {}) {
    const { path, fresh } = this.child(name, "directory", create);
    if (fresh) {
      mkdirSync(path);
    }
    return new FolderHandle(path);
  }

  async getFileHandle(name, { create = false } = {}) {
    const { path, fresh } = this.child(name, "file", create);
    if (fresh) {
      writeFileSync(path, "");
    }
    return new FileHandle(path);
  }

  async removeEntry(name) {
    if (kindOf(join(this.path, name)) === null) {
      throw missing();
    }
    rmSync(join(this.path, name));
  }

  async *values() {
    for (const name of readdirSync(this.path)) {
      const path = join(this.path, name);
      yield kindOf(path) === "directory" ? new FolderHandle(path) : new FileHandle(path);
    }
  }
}
