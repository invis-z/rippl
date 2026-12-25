# Building

Rippl builds with CMake. One tree produces the firmware, an SDL2 simulator for macOS, Windows and Linux, and the host tests.

## Requirements

- CMake 3.25 or later, a C11 compiler (Clang or GCC) and SDL2 for the simulator.
- Arm's GNU toolchain (`arm-none-eabi-gcc` with newlib) for the firmware. The firmware takes only newlib-nano's memory and string functions (`memcpy`, `memset`, `strlen` and the like); it has no heap, `printf` or system calls.
- Python 3.12 or later with `tools/requirements.txt` (images, fonts, language packs, Tide), and `tools/requirements-build.txt` for packaging Tide.
- `clang-format` for the formatting check.

### macOS

```sh
brew install cmake sdl2 clang-format
brew install --cask gcc-arm-embedded
python3 -m venv .venv && .venv/bin/pip install -r tools/requirements.txt
```

Homebrew's `arm-none-eabi-gcc` formula ships without newlib headers (`math.h: No such file or directory`); use Arm's `gcc-arm-embedded` cask, and uninstall the formula if it's there.

### Windows

Install [MSYS2](https://www.msys2.org) and, in its CLANG64 shell, `mingw-w64-clang-x86_64-{clang,compiler-rt,cmake,ninja,SDL2}` and `mingw-w64-clang-x86_64-arm-none-eabi-{gcc,binutils,newlib}`, plus Python 3 with `pip install -r tools/requirements.txt`. Put `C:\msys64\clang64\bin` first on the PATH, ahead of `C:\msys64\usr\bin` (whose git ignores this repository's line endings), and configure with `CMAKE_GENERATOR=Ninja CC=clang`.

### Linux

Install CMake, Clang or GCC, SDL2's development package, `clang-format`, and Arm's GNU toolchain with newlib (for example `gcc-arm-none-eabi` and `libnewlib-arm-none-eabi` on Debian and Ubuntu), then the Python packages as on macOS.

## Presets

| Preset | Output | Purpose |
|---|---|---|
| `host` | `build/host` | Simulator and host tests, Debug with sanitisers |
| `device` | `build/device` | Firmware |
| `web` | `build/web` | Tide for the web |

```sh
cmake --preset host && cmake --build --preset host && ctest --preset host
cmake --preset device && cmake --build --preset device
```

A firmware build prints how full each memory region is and writes two files:

| File | Holds |
|---|---|
| `build/device/rippl.rbfw` | The firmware image in rippl-boot's RBFW format ([hardware](../reference/hardware.md#firmware-image)) |
| `build/device/RIPPL.UF2` | The same image as a UF2 for rippl-boot's 8 GB firmware family, `0xA7BA167B` |

`tools/make_image.py` builds both; `--uf2` names the UF2 file. Rippl runs only under [rippl-boot](https://github.com/invis-z/rippl-boot). [Device testing](device-testing.md) covers installing it.

The `host` build also packs the themes from `assets/themes` into `build/host/themes` (including `mixtape.rippltheme`, `turntable.rippltheme`, `cassette_player.rippltheme`), ready to install with Tide.

## Tests

`ctest --preset host` runs the host tests: unit and app tests against a fake HAL, the formatting check, the firmware build and its memory audit, and checks that checked-in generated files (glyph packs) are up to date. Language packs and theme packs are built automatically by CMake. To regenerate glyph packs:

```sh
python3 tools/glyph_pack.py --config assets/fonts/glyph_pack.json --output src/fonts/packs
```

## Simulator

```sh
mkdir -p build/system
./build/host/platform/sim/rippl_sim --card /path/to/music --system-dir build/system
```

The simulator behaves like the player: on the first start it creates the save files in the system folder, scans the music folder and builds the covers. The music folder is only read.

| Option | Effect |
|---|---|
| `--card DIR` | Use DIR as the card's root (read only) |
| `--system-dir DIR` | Read and write `/.rippl/` in DIR; without it, nothing is saved |
| `--scale N` | Window scale (default 3) |
| `--headless` | No window; time is virtual, so runs are deterministic |
| `--frames N` | Quit after N frames |
| `--screenshot FILE.bmp` | Save the last frame on exit |
| `--keys LIST` | Play a key script, for example `down,down,play,back:long` |
| `--battery N`, `--charging` | Report the battery level and charging |
| `--clock-date YYYY-MM-DD` | Start the clock chip on that date |

| Player | Keyboard |
|---|---|
| Volume up (moves down in lists) | Down arrow |
| Volume down (moves up in lists) | Up arrow |
| ▶‖ | Return or Space |
| ≡ | M or Tab |
| ↩ | Backspace or Escape |
| Power | P |

## Tide

Run [Tide](../user/tide.md) from the source with `python3 tools/tide`. `python3 tools/package_tide.py` makes it a single file for this computer's system with PyInstaller, in `build/tide`. The `tide` workflow does the same for Windows, macOS and Linux and adds the files to a release.

## Tide for the web

Tide for the web is a static page in `build/web/tide-web`; open its `index.html` in a browser, from disk or any web server. Its preview is the player's own app and drawing code, built to WebAssembly with Emscripten against the tests' fake HAL, so it draws what the player draws. The same build makes the [load test](device-testing.md#load-test) page in `build/web/load-test`, from `load-test`.

Install the [Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html) and load its environment (`source emsdk_env.sh`), which sets `EMSDK` for the preset, then:

```sh
cmake --preset web && cmake --build --preset web && ctest --preset web
```

| Where | What |
|---|---|
| `platform/web` | The preview's C side and the page's build |
| `tide-web/preview_*.js` | Running the preview: screens, songs, keys, frames |
| `tide-web/packer.js`, `theme_pack.js`, `scene_compile.js`, `theme_checks.js` | Packing and checking a theme: `tools/theme_pack.py` and `tools/scene_compile.py`, which the firmware's build uses, again in JavaScript |
| `tide-web/picture.js` | Scaling pictures, and a wallpaper's 16 colours |
| `tide-web/theme_source.js` | Changing a theme's source without losing its comments |
| `tide-web/theme_editor.js` | The open theme: its source and files, undo, saving |
| `tide-web/canvas_handles.js`, `placing.js` | Dragging on the preview, snapping and measuring |
| `tide-web/icon_pixels.js` | Drawing icons |
| `tide-web/scene_edit.js`, `scene_shapes.js`, `scene_model.js` | Changing a scene's script from the preview |
| `tide-web/player_link.js`, `player_files.js`, `player_box.js` | The connected player: its commands over WebUSB, the tar file with its languages and themes, and changing them |
| `tide-web/card.js`, `eq_card.js`, `covers_card.js` | The card's files through the browser, and the presets and covers on it |
| `tide-web/card_store.js`, `cover_art.js` | The library's segment files, and finding and scaling an album's picture |
| `tide-web/eq_text.js`, `eq_band.js`, `eq_fit.js`, `eq_files.js` | Reading and fitting EQ presets: `tools/tide/eq_*.py` again in JavaScript |
| `tide-web/page.js`, `section_player.js`, `section_card.js`, `editor_page.js` | The page and its three parts: Player, Card and Theme editor |
| `tide-web/section_*.js` (the others), `theme_words.js`, `page_parts.js` | The theme editor's sections and preview controls |

These load from their CDNs when the page opens, at versions pinned in the page: Vue, Vuetify, Konva, CodeMirror, fflate, Roboto and Material Symbols.

The preview shows an invented library that `tools/demo_library.py` writes at build time. `ctest` runs the `test_*.mjs` files in `tide-web` under Node, which open every screen in both orientations, move every shape of our scenes, and change the files of a player that is the firmware's own USB code (`platform/web/channel_test.c`). `test_packer.mjs` holds the JavaScript packer to the Python one: our themes must come out byte for byte the same, and so must over a thousand altered ones and altered scenes, down to the words of their mistakes. A change to either packer goes into both. `test_eq.mjs` does the same for EQ presets: what is read and the filters' fixed-point numbers must match Tide's exactly, and the fits must be as close. `test_covers.mjs` makes covers on cards Tide wrote: they must be the ones Tide makes, and Tide must keep them all. These tests need the packages in `tools/requirements.txt`.
