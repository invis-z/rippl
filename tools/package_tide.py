import shutil
import sys
from pathlib import Path

import lang_pack
import PyInstaller.__main__

ROOT = Path(__file__).resolve().parents[1]
CATALOGUE = Path("src") / "core" / "include" / "core"
LANGUAGES = Path("assets") / "lang"


def main():
    work = ROOT / "build" / "tide"
    packs = work / "Languages"
    shutil.rmtree(work, ignore_errors=True)
    packs.mkdir(parents=True)
    built, _ = lang_pack.build_all(ROOT / CATALOGUE, ROOT / LANGUAGES)
    for language in lang_pack.read_languages(ROOT / LANGUAGES / "languages.json"):
        if not language.get("builtin"):
            (packs / f"{language['code']}.bin").write_bytes(built[language["code"]])
    files = {ROOT / LANGUAGES / "languages.json": LANGUAGES,
             ROOT / LANGUAGES / "theme_names.json": LANGUAGES,
             ROOT / CATALOGUE / "strings_language.def": CATALOGUE, packs: Path("lang") / "packs"}
    PyInstaller.__main__.run([
        "--onefile", "--console", "--noconfirm", "--name", "tide", "--paths", str(ROOT / "tools"),
        "--distpath", str(work), "--workpath", str(work / "work"),
        "--specpath", str(work / "work"), "--collect-all", "libusb_package",
        *(f"--add-data={source}:{target}" for source, target in files.items()),
        str(ROOT / "tools" / "tide" / "__main__.py")])


if __name__ == "__main__":
    sys.exit(main())
