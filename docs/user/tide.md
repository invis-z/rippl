# Tide

Tide prepares a memory card and the player's internal drive on a computer. It builds the library and covers, so the player doesn't have to scan the card, and looks after folders, bookmarks, EQ presets, languages and themes. It runs on Windows, macOS and Linux, and hasn't been tested on a real card yet.

## Get Tide

Download it from the release's assets. It's a single file with nothing to install:

| Computer | File |
|---|---|
| Windows | `tide-windows-x64.exe` |
| Mac with Apple silicon | `tide-macos-arm64` |
| Linux (x86-64) | `tide-linux-x64` |

- **Windows:** double-click it. If Windows "protected your PC" (the file isn't signed), click **More info**, then **Run anyway**.
- **Mac:** allow it once, then run it:
  ```sh
  chmod +x ~/Downloads/tide-macos-arm64
  xattr -d com.apple.quarantine ~/Downloads/tide-macos-arm64
  ```
- **Linux:** `chmod +x tide-linux-x64`.
- **Other computers, or from the source:** install Python 3.12 or later and the packages once (`python3 -m pip install -r tools/requirements.txt`), then run `python3 tools/tide`. On Windows, `tools\tide.bat` finds Python for you.

## Use it

Run `tide` on its own to open its screens. Everything works with the keyboard or the mouse.

1. Pick your music card from the list of drives. Tide never picks one itself; press **d** to change it. Languages and Themes use the player's internal drive and ask for that instead.
2. Choose what to do on the left, set the options, then press the button or Ctrl+R.
3. When it's done, eject the drive.

The line at the bottom shows the command that does the same, to copy into a script. Every command needs its drive:

| Screen | Command |
|---|---|
| Sync | `tide sync E:` |
| Folders | `tide folders E: "DJ sets=off" Talks=podcasts` |
| Bookmarks | `tide bookmarks E:` |
| EQ presets | `tide eq E:` |
| Languages | `tide languages F: install de fr` or `remove de` |
| Themes | `tide themes F: install turntable.rippltheme` or `remove turntable` |

On a Mac or Linux the drive is a folder, such as `/Volumes/CARD`. Without anything after the drive, `folders`, `languages` and `themes` only list what's there. `--json` prints any result as JSON, and `tide sync --help` lists a command's options.

## Sync

Tide reads the card as the player does and writes the library, covers and scan records into `/.rippl`. It writes beside what the player uses and switches over at the very end, so stopping it leaves the old library as it was. Covers whose picture didn't change are kept.

| Option | Effect |
|---|---|
| `--no-covers` | Keep the card's covers without looking for new ones |
| `--no-eq` | Leave the EQ presets for the player to fit |
| `--no-fingerprint` | Let the player scan the card again |
| `--dry-run` | Read everything and report, but write nothing |
| `--check` | Only say whether the player would scan the card |

### When the player scans anyway

After USB the player compares the names, sizes and times of the music with the last scan. Tide records the same, so nothing looks new. The player still scans, losing nothing, when:

- the music changed after Tide ran;
- an exFAT file time was saved without a time zone (some cameras and old devices);
- the card is FAT32 and the computer is a Mac or runs Linux, whose file times may differ from the player's;
- folders are more than 31 levels deep or paths longer than 1,023 bytes;
- a name was saved decomposed (for example by Linux) and read on a Mac, or only as a DOS short name with accented letters.

`--check` after the player has scanned a card says whether your computer and card agree.

## Folders

Each folder at the top of the card is Music, Audiobooks, Podcasts or Off, the same choice as Settings → Library → Folders. **New folders** (`*` in a command) is what folders you add later start as. Sync the card afterwards, or let the player rescan it.

## Bookmarks

Lists where you are in each book and episode. `--finished` prints the paths of the finished ones, one to a line.

## EQ presets

Fits each preset in the card's `EQ` folder to every sample rate, more closely than the player does, and removes the fits of presets that are gone. A preset takes a few seconds. Presets the player can't use are listed with the reason. Sync does this too.
