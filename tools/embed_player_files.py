import argparse
import base64
import json
import re
from pathlib import Path


def text_of(path):
    return base64.b64encode(path.read_bytes()).decode("ascii")


def languages(root, packs):
    names = dict(re.findall(r'STR_LANGUAGE_(\w\w), "(.+)"', (
        root / "src/core/include/core/strings_language.def").read_text(encoding="utf-8")))
    listed = json.loads((root / "assets/lang/languages.json").read_text(encoding="utf-8"))
    return [{"code": language["code"], "name": language["name"],
             "own": names[language["code"].upper()], "file": text_of(packs / f"{language['code']}.bin")}
            for language in listed["languages"] if not language.get("builtin")]


def builtin_languages(root):
    listed = json.loads((root / "assets/lang/languages.json").read_text(encoding="utf-8"))
    return [language["code"] for language in listed["languages"] if language.get("builtin")]


def language_names(root):
    listed = json.loads((root / "assets/lang/languages.json").read_text(encoding="utf-8"))
    return [{"code": language["code"], "name": language["name"]}
            for language in listed["languages"] if language["code"] != "en"]


def themes(folder, builtin):
    return [{"file": text_of(path)}
            for path in sorted(folder.glob("*.rippltheme")) if path.stem not in builtin]


def main():
    parser = argparse.ArgumentParser(
        description="Write the languages and themes the page can put on a player as a script")
    parser.add_argument("--root", type=Path, required=True, help="the repository's root")
    parser.add_argument("--languages", type=Path, required=True, help="the built language packs")
    parser.add_argument("--themes", type=Path, required=True, help="the packed themes")
    parser.add_argument("--builtin", nargs="+", default=[], help="themes the firmware has")
    parser.add_argument("--output", type=Path, required=True)
    arguments = parser.parse_args()
    files = {"languages": languages(arguments.root, arguments.languages),
             "themes": themes(arguments.themes, arguments.builtin),
             "builtinLanguages": builtin_languages(arguments.root),
             "languageNames": language_names(arguments.root)}
    arguments.output.parent.mkdir(parents=True, exist_ok=True)
    arguments.output.write_text(
        f"globalThis.RipplPlayerOffers = {json.dumps(files, ensure_ascii=False)};\n", encoding="utf-8")


if __name__ == "__main__":
    main()
