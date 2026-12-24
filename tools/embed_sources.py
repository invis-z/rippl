import argparse
import json
from pathlib import Path


def embedded(root, paths):
    return {path.resolve().relative_to(root).as_posix(): path.read_text(encoding="utf-8")
            for path in sorted(paths)}


def main():
    parser = argparse.ArgumentParser(
        description="Write the files the theme editor's packer needs as a script the page can load")
    parser.add_argument("--root", type=Path, required=True, help="the repository's root")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("files", type=Path, nargs="+")
    arguments = parser.parse_args()
    files = embedded(arguments.root.resolve(), arguments.files)
    text = json.dumps(files, ensure_ascii=False, indent=0).replace("</", "<\\/")
    arguments.output.parent.mkdir(parents=True, exist_ok=True)
    arguments.output.write_text(f"globalThis.RipplSources = {text};\n", encoding="utf-8")


if __name__ == "__main__":
    main()
