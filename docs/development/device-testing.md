# Testing on a player

Installing your own builds, checking them, and what to do when one fails. Make sure you can [recover the player](recovery.md) before you start.

## Install a build

Rippl runs only under [rippl-boot](https://github.com/invis-z/rippl-boot). Install it first ([install](../user/install.md#install-rippl-boot)), and keep the backup of FiiO's boot area that makes.

1. Build: `cmake --preset device && cmake --build --preset device`. This writes `build/device/RIPPL.UF2`.
2. Hold Menu at power-on for rippl-boot's recovery, then press ◀ for USB UF2 recovery. The `RIPPLBOOT` drive appears.
3. Copy `build/device/RIPPL.UF2` to it. Recovery writes one slot, verifies it, copies it to the other slot and verifies that too.
4. Press Power to restart into the build.

From maskrom, rippl-boot's `tools/maskrom_repair.py --uf2 build/device/RIPPL.UF2` streams the same file; rippl-boot's README covers it. Rippl has no updater of its own, and `rkdeveloptool` writes of Rippl images are no longer a way in.

## What has been tested

| Check | How | Result |
|---|---|---|
| Layout from boot0 records, handoff decode, image header, write guard | Host unit tests (`ctest --preset host`) | Pass |
| Slot A start: rippl-boot's real Stage 2 loads the real image, Rippl reads boot0 and the Slot A header, and runs up to display start | rippl-boot's Unicorn model, with a scratch harness that isn't in this repository | Pass |
| Slot A corrupted: Stage 2 falls back to Slot B, and Rippl reads its parts from Slot B | Same | Pass |
| Wrong `r1`, or no handoff: Rippl requests recovery and restarts | Same | Pass |
| Install from FiiO's firmware: FiiO's recovery mode, `MASKROM.IMG`, dry run, install | One player, following [install](../user/install.md#install-rippl-boot) | Pass |
| Start under rippl-boot; the volume keeps its place and USB storage shows it | Same player | Pass |
| Slot B fallback and a wrong or missing handoff on a player | | Not yet tested |

## After an install

| Check | Expect |
|---|---|
| Home | Music, Now Playing and Settings, and Diagnostics once it's turned on |
| Diagnostics → System → Firmware | The commit you built (a `+` means uncommitted changes) |
| Diagnostics → Key test | Every key registers |
| Power | A tap toggles the screen; holding 2 s switches off (with a cable, the charge screen) |
| USB | "USB connected", and the drives mount within about 10 s |
| Card | `/.rippl` with its save files, then the library in `/.rippl/library` and the covers in `/.rippl/covers`, committed with `/.rippl/manifest.bin` |

## Diagnostics

Turn it on in Settings → System → Diagnostics. Its rows are grouped:

| Group | Rows |
|---|---|
| Audio | Audio output (which core sends the I2S words), Jack (single-ended), Jack (balanced), Bluetooth |
| Display | Panel |
| Storage | SD clock, SD transfers |
| USB | Last USB, USB errors |
| Power | Battery, Last battery, Power, Power taps, Savings (turn single power savings off, such as the 96 MHz screen-off clock) |
| System | Firmware, CPU clock (24, 96 and 200 MHz), LPC accel self-test, Clock, Key test, Performance (the overlay below), Debug log |
| Boot | Boot hold, Last start, Last step, Last stack, Stack |

### Performance overlay

Green monospaced text at the top left, over the status bar, on a darkened strip. Three lines in landscape and five in portrait: frame times and draw parts, then the audio buffer and loads, then per-block times. Each field is a letter and a zero-padded number of fixed width, so nothing moves as values change; times are in milliseconds.

```
F016 u02 d009 s004 h02 a00
cv09 r03 t02 bg01 bx00 sh00
b380 x000 o000 L12%/45% dec01/003 rd00/002
```

| Field | Meaning |
|---|---|
| `F` `u` `d` `s` | Frame time, then update, draw and send |
| `h` `a` | Frame hash and audio service |
| `cv` `r` `t` `bg` `bx` `sh` | Draw parts: covers, reflections, text, backdrop, boxes, scene shapes |
| `b` | Audio buffered (ms), at most 437 |
| `x` `o` | Underruns and output underruns. They count past 999 by starting again at 000, and the letter turns upper case (`X`, `O`) |
| `L` | Core 0 audio load / core 1 load, `00`–`99` %, `xx` at 100 % or more |
| `dec` `rd` | Per audio block, average/longest: decode and card read |

A time too long for its digits shows as all nines.

### Core 1 load

The core 1 load, the second number after `L`, is a share of core 1's current clock. Core 1 runs at 200 MHz for ALAC, AAC and Opus, for FLAC above 96 kHz or above 24 bits, for rates it raises (8–24 kHz) and while the equaliser is on; otherwise at 100 MHz.

Measured with the [load test](#load-test) on the heaviest files it has, as the highest load of 200 MHz without the equaliser and with ten of the heaviest filters:

| Track | Off | On |
|---|---|---|
| FLAC 24-bit, 48 kHz | 9 % | 44 % |
| FLAC 24-bit, 96 kHz | 16 % | 75 % |
| FLAC 24-bit, 384 kHz | 88 % | — |
| FLAC 32-bit, 24 kHz | 83 % | 91 % |
| FLAC 32-bit, 48 kHz | 55 % | 82 % |
| FLAC 32-bit, 96 kHz | 97 % | too much |
| ALAC, 48 kHz | 46 % | 75 % |
| ALAC, 96 kHz | 83 % | too much |
| ALAC with 30 steps, 48 kHz | 88 % | too much |
| WAV 32-bit, 96 kHz | 7 % | 65 % |
| MP3, 24 kHz | 67 % | 82 % |
| AAC, 24 kHz | 58 % | 72 % |
| Opus, 2.5 ms packets | 73 % | 99 % |

`track_limits.c` sets how far each format plays, and with the equaliser, from these. AAC above 48 kHz wasn't measured; its limit with the equaliser is worked out from 48 kHz.

### Load test

The load test page, a [web build](building.md#tide-for-the-web) of its own, plays worst-case files on a connected player and reads the numbers itself. A file passes with no underruns and no lost time over 6 seconds, after 2 seconds to settle.

1. Put the files in one folder on the card, named as `load-test/load_test.js` lists them, and the three `Worst … kHz.txt` presets in `EQ`.
2. Connect the player and leave it on its own screens, not in Storage or DAC. Open `build/web/load-test/index.html` in Chrome or Edge.
3. Press **Test** and choose the player. **Save results** writes a CSV.

Above the limits in `track_limits.c` a file won't play, or plays without the equaliser and passes; raise them there to test further.

The EQ preset and **EQ on 32-bit tracks** go back to their settings at the end. What was playing before doesn't. If the cable comes out during a test, restart the player to get its own EQ back.

## When a build fails

| Symptom | Next step |
|---|---|
| Black screen, drives appear over USB | Install a fixed `RIPPL.UF2` through rippl-boot's recovery |
| Black screen, nothing over USB | Hold Menu at power-on for rippl-boot's recovery; failing that, maskrom ([recovery](recovery.md)) |
| The player restarts into rippl-boot's recovery | Rippl wasn't started by rippl-boot, or its image doesn't match its slot; install `RIPPL.UF2` again |
| `FAILED.TXT` on `RIPPLBOOT` | The install failed; it says why. Rebuild, copy again |
| A STALL or FAULT screen | Photograph it, then press RST |
