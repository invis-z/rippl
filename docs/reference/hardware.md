# Hardware

A map of the Echo Mini hardware Rippl drives, for reading `platform/device`. Most of it was first worked out by the [ReChord](https://github.com/brnomt/ReChord) and EchoPod projects; the display controller and its DMA path were worked out from FiiO's firmware and Rockchip's RKNanoD reference manual (TRM).

## Overview

| Part | Detail |
|---|---|
| SoC | Rockchip RKNanoD, two Cortex-M3 cores, 24 MHz at boot, 96 or 200 MHz under Rippl |
| Display | 320 × 170 RGB565 panel with its own memory, on an 8-bit 8080 bus |
| Storage | 8 GB eMMC and a microSD slot, both on DW-MMC controllers |
| Audio | Two Cirrus Logic CS43131 DACs, 3.5 mm and 4.4 mm outputs |
| USB | DesignWare USB 2.0 OTG, high speed |
| Other | Bluetooth module on UART1, clock chip on I2C1, keys on the ADC |

## Processor and memory

- Core 0 runs Rippl. Core 1 runs one decoder program at a time (FLAC, ALAC and WAV; MP3; AAC; or Opus), loaded on demand, with an LPC accelerator beside it for FLAC.

| Range | Size | Use |
|---|---|---|
| `0x03000000`–`0x03004000` | 16 KB | Core 0 stack |
| `0x03004000`–`0x03050000` | 304 KB | `DATA_RAM`: state (`.bss` and `.noinit`), DMA and UI buffers (audio ring, display strips, cover scratch, theme assets), the active language pack (16 KB) and every constant (`.rodata`: tables, strings, small fonts). One pool: each part takes what it needs and the rest is free |
| `0x03050000`–`0x030A0000` | 320 KB | All permanent Core 0 code, then the shared pool in what is left (259 blocks of 512 bytes) |
| `0x01000000`–`0x0105FFFF` | 384 KB | Core 1 RAM; rescan scratch while playback is stopped |

### Two banks of Core 0 RAM

Core 0's RAM is two blocks of 320 KB, below and above `0x03050000`, each with one port. Measured on the player at 200 MHz:

- **Code in one block and data in the other run in parallel.** With both in the same block, loops that load and store a lot take 76–105% longer. Neither block is faster, and the 64 KB banks inside one don't help.
- **The DMA controller reaches both blocks** at about 305 MB/s (2.6 cycles a word).
- **Core 0 always goes first.** A tight loop running from the block that DMA is reading or writing can stop it completely. With the code in the other block, DMA runs at full speed and costs the loop at most 2.6%.

So `0x03050000` is a wall: code stays above it, and the stack, state, constants and every DMA buffer below. The linker script gives each side its own region, so the build fails if either outgrows its block. rippl-boot's Stage 2 runs in `0x03098000`–`0x030A0000` while it loads the image, so the code must end before that; the pool is only used after start. The one exception to the wall is the USB overlay, whose code and buffers share the upper block: playback is stopped then, and its card transfers are far slower than what is left for DMA.

### The shared pool

Everything that can be read again from storage shares the RAM between the end of the code and the end of the upper block (`src/gfx/pool.c`), in 512-byte blocks:

| Item | Blocks |
|---|---|
| Small cover (56 × 56) | 13 |
| Large cover (112 × 112) | 49 |
| Both scenes of the theme, and their working memory | 15 |
| FLAC header buffer, while a song opens | 9 |
| Rescan, USB or EQ fit overlay | 157, 84 or 28 |
| Channel overlay, while a computer is connected | 28 |
| A page of glyphs | 2 |

```
[code][covers, scenes][  glyphs, FLAC buffer, free  ][overlay]
```

- **Items are shared.** A screen asks for a cover by its album; if it is there, everyone gets the same one. An item is held as long as it was asked for or drawn in the last step of the main loop. After that its blocks are free, but its content stays until they are needed.
- **Glyphs take every free block,** in 1 KB pages of ten 12 px or six 16 px characters. When they are full, the character or page that wasn't drawn for the longest time goes first. When the pages shrink, the ones used last are kept.
- **Nothing moves during a frame.** Screens get their covers and scenes while they update. Gaps close by moving items down before the next one is added, and drawing looks the address up each time.
- **The FLAC header buffer only takes glyph pages,** because the next song can open between two strips of a frame.
- **Overlays end where the RAM does,** at an address the linker works out from their size.

The build fails if the pool can't hold the tightest frame, the slide between Cover Flow and Now Playing with two different albums and a computer connected, or an overlay, each next to at least 32 blocks of glyphs. Those hold 160 characters of 12 px or 96 of 16 px; plain Latin letters are built in and need none. Now Playing leaves the place of the lyrics empty during that slide and fades them in after it, so they never share those blocks with both screens' titles.

## Display

**Bus.** D0–D7 on GPIO0.16–23, WR on GPIO0.24, D/C on GPIO0.25, chip select on GPIO0.15, read strobe on GPIO0.12, reset on GPIO2.15. Two panel variants exist, told apart by the ID the panel returns to command `0x04`, each with its own init sequence; the visible area starts at panel row 35. The backlight is a 10 kHz PWM on GPIO2.4.

**GPIO path.** Rippl bit-bangs the bus only at start-up, for the panel ID read and init sequence: three port writes per byte (data with WR low twice, then WR high), six per pixel. One write, about 40 ns at 200 MHz, already exceeds the panel's write-low time.

**LCD controller (VOP).** The same pins are the chip's LCD interface (function 1 on GPIO0_C0–C7, D0, D1 and B7), driven by VOP at `0x60070000` (TRM chapter 15, LCDC in the memory map). FiiO's firmware drives the panel this way, and Rippl switches to it after the ID read and init sequence:

- **Bring-up:** release CRU reset 13, open clock gate 127, set `TIMING` from the CPU clock as FiiO does. With `x` = clock / 8 MHz: setup `x >> 3`, pulse `((2x)/3) >> 2` (1–63), hold `x >> 3` (1–31); `0x3083` at 200 MHz.
- **Commands:** `CON` = `0x800`, then the command through `CMD` (+0x28) and parameters through `DATA` (+0x2C).
- **Pixels from the CPU:** `CON` = `0x002`, one 16-bit colour per `DATA` store. Rippl uses this only for a window DMA can't take (an odd pixel count or a buffer that isn't word-aligned). Don't write `LCD_SIZE` in this mode: VOP then counts the writes as frame pixels and sends nothing.
- **Between bursts:** before writing `CON` or a command after pixels, wait for the FIFO to empty (raw interrupt status bit 4) and about 5 µs more, or the next window is lost.

**DMA.** Pixels go to VOP on DMA channel 0, request 14 (audio uses channel 5): two pixels per 32-bit word with `CON` = `0x016` (half-word swap, four-phase split), bursts of 4, both FIFO watermarks at 8, and `LCD_SIZE` and `START` set for each window. Without `LCD_SIZE` and `START`, VOP stops requesting data partway into the window.

| Path | Full 320 × 170 frame |
|---|---|
| GPIO | 8.7 ms |
| VOP, CPU-fed | 7.6 ms |
| VOP, DMA | 7.4 ms, with the CPU free |

Timings faster than 2/3/2 cycles (setup/pulse/hold) at 200 MHz corrupt pixels whether the CPU or DMA feeds them. Rippl keeps FiiO's timing.

## Keys

▶‖, ≡, ↩ and the volume rocker sit on a resistor ladder read through the ADC. Power is a separate input.

## Storage

- Under rippl-boot the eMMC user area holds, from the start: the ID block area (rippl-boot's Stage 1 and Stage 2), firmware Slot A, firmware Slot B, then the user volume, which holds the installed themes and languages as [one tar file](file-formats.md#internal-storage). The `boot0` partition holds rippl-boot's recovery module, info records and session log, and `boot1` belongs to Rippl, which keeps only the [default settings](file-formats.md#default-settings-boot1-rpdf) there.
- Rippl takes the layout from rippl-boot's two info records in `boot0`, at sectors `0x0800` and `0x0C00`: each starts with `RBIN` and is checked with a CRC-32. Rippl uses the valid one with the higher sequence number. On the 8 GB model they hold:

| Region | First sector | Sectors |
|---|---|---|
| ID block area | `0x0000` | `0x2000` |
| Slot A | `0x2000` | `0xF000` (30 MiB) |
| Slot B | `0x11000` | `0xF000` (30 MiB) |
| User volume | `0x20000`, or where the volume already was | to the end |

- Rippl reads its loaded parts (overlays, core 1 programs, glyphs, language packs and the rest) from the slot it was started from, which is Slot B after a fallback, and uses the other slot as a backup for overlays.
- Rippl writes the user volume only when Tide asks it to, and two sectors of `boot1` only for **Set as default**. The function that does takes no address, just which copy. It never writes the firmware slots, the ID block area or `boot0`.
- The microSD slot has card detect. Rippl reads and writes FAT16, FAT32 and exFAT.

## Audio

- Two CS43131 DACs, set up over I2C0 and fed by I2S1 through DMA from a ring in data RAM.
- GPIO0.13 high means a 3.5 mm plug; GPIO2.8 low means 4.4 mm.

## Clock

The player has a PCF8563-style clock chip (I2C address `0xA2`) on I2C1 at `0x40050000`: CRU gate `0x84`, soft reset `0x1B`, SDA on GPIO2.12 and SCL on GPIO2.13 with function 3, and GRF `+0xBC` = `0x000C0008` for pin group C, at 100 kHz. Registers follow the PCF8563 map: seconds at `0x02` with bit 7 VL (power was lost), up to the year at `0x08`. Rippl reads it at start, every 10 minutes and after each USB session, and writes it when the time is set by hand. It keeps standard local time. Whether every unit's chip keeps time across power-off isn't confirmed.

## USB

| Product ID | What the computer sees |
|---|---|
| `1209:0004` | Connected: the channel alone |
| `1209:0005` | Storage, with the channel beside it |
| `1209:0006` / `0007` | DAC as Audio Class 1.0 / 2.0, with the channel beside it |

- **Channel:** a vendor interface (class `0xFF`, subclass `0x52`) that Tide talks to. Windows gets its built-in WinUSB driver for it from Microsoft OS 2.0 descriptors, with the interface GUID `{6E1A5A5C-7E0E-4B0B-9C55-5F8E2A4C1D37}`. A command is a 48-byte message sent with vendor request `0x21` on endpoint 0 and the reply is read back with the same request: magic `RPPC`, an ID the reply repeats, a command or status, two numbers and a 32-byte text. `device/usb_channel.h` lists the commands: hello, set the clock, rescan, switch mode, change a setting, restart to update, read, write, trim and reload the [internal storage](file-formats.md#internal-storage), and play a file, try an EQ preset and read the audio's load for the [load test](../development/device-testing.md#load-test). A switch happens only after the computer has read the reply. In Storage and DAC the player's own screens are stopped, so rescans and settings answer *busy*. In Storage so do a switch and an update: the computer has the card open, so only an eject ends it. Blocks move over two bulk endpoints (`0x01`, `0x81`), at least 2 KB at a time, and only in the connected mode. They count from the start of the user volume and every range is checked against it, so the channel can't reach the firmware or the boot areas.
- The connected mode's code (28 blocks) sits at the end of the [shared pool](#the-shared-pool) while a computer is there, and its data in a fixed 4.5 KB, so it runs beside the music. A rescan or an equaliser fit takes that room; the player disconnects for it and connects again afterwards.
- The serial number is the eMMC's, so a computer knows the same player again in every mode.
- **Storage:** the card as a mass-storage device, high speed, on TinyUSB's device stack, which reads and writes 4 KB at a time. The controller has one transmit FIFO shared by all IN endpoints, so Rippl's DWC2 port (`platform/device/board/usb_dwc2.c`) shares it between them. `GHWCFG3` is `0x01340480`: an 11-bit transfer size and a 4-bit packet count, so one transfer holds at most 2047 bytes and 15 packets. The port splits longer transfers into pieces of 1536 bytes at high speed or 960 at full speed and reports them to TinyUSB as one. The player connects only once the card is ready to answer. If the USB clocks are on and the controller is out of reset when USB starts, a restart left it running, so the player disconnects and powers it down for 150 ms first and the computer sees a clean unplug.
- **DAC:** one mode on TinyUSB's audio and HID classes, with a HID consumer-control interface for media keys. On a high-speed link it is USB Audio Class 2.0 (product ID `1209:0007`, IAD): 44.1–384 kHz at 16, 24 or 32 bits in alternate settings 1–3, asynchronous, with an explicit 16.16 feedback endpoint (`0x81`, every 1 ms) worked out from the output ring's fill. On a full-speed link, or with **Always UAC1**, it is USB Audio Class 1.0 (product ID `1209:0006`): 16-bit at 44.1, 48, 88.2 or 96 kHz in alternate setting 1 (packets of up to 388 bytes) and 24-bit at 44.1 or 48 kHz in alternate setting 2 (up to 294 bytes), adaptive. A full-speed isochronous endpoint gets one packet per 1 ms frame, and 24-bit at 88.2 or 96 kHz needs 534 or 576 bytes, more than the receive FIFO takes. Audio Class 2.0 is never offered at full speed.
- Audio packets are read in the controller's interrupt (IRQ 5), one per microframe at high speed, straight into the output ring. The FIFO RAM is 308 words, and its split is fixed: `GHWCFG2` is `0x0820CC42`, whose bit 19 (dynamic FIFO sizing) is 0, so writes to `GRXFSIZ` and the transmit FIFO sizes are ignored. The receive FIFO is 147 words, which with the space the controller reserves for SETUP packets and status holds one packet of at most 512 bytes; it refuses any OUT endpoint whose maximum packet is larger. TX FIFO 0 is 128 words. The port writes feedback packets straight into periodic FIFO 1 for the parity of the frame the host polls, and tries the other parity if a packet sits unsent for 250 ms. When an isochronous OUT packet is missed, it moves the endpoint to the next frame's parity. When the host closes the stream (alternate setting 0), the port stops both audio endpoints, so an idle DAC takes no missed-packet interrupts.
- rippl-boot's recovery presents a drive named `RIPPLBOOT` for UF2 installs, and can jump to the boot ROM's maskrom, `2207:262d` with `bcdUSB` 2.00 ([recovery](../development/recovery.md)). On a player that still has FiiO's boot loader, the buttons held with USB connected at power-up start FiiO's recovery mode instead, the same ID with `bcdUSB` 2.01.

## Bluetooth

An external module with its own stack, powered from GPIO2.7 and driven over UART1 at 115,200 baud with short ASCII commands.

- Audio reaches the module only with the stock start-up settings applied when routing to it: GRF `+0xC4` = `0x00010000`, CRU `+0x84` = `0x00920092` and `+0xA0` = `0x00020002` (gates `0x11`, `0x14`, `0x17`, `0x81` off), CRU `+0xC0` = `0x00680068` (I2S0, SPI0 and SPI1 held in reset), GPIO2.9 low, stock's pulls on GPIO0.13 and GPIO2.8, and `CY0 00` before `CY0 1E` on connect. Which of these are needed isn't narrowed down.
- Only GPIO2.0 high mutes the wired output. Switching GPIO2.0/2.14 disturbs the jack-detect pins, so `board/jack.c` ignores them while audio goes to Bluetooth and for 500 ms after each change.

## Battery

Read through the ADC. Rippl shuts down below 3450 mV, as FiiO's firmware does.

The percentage follows a typical lithium-polymer curve at light load: 0% at 3450 mV, 5% at 3550, 10% at 3650, 50% at 3810, 90% at 4060 and 100% at 4160 mV, where a full battery settles once charging stops. The curve isn't yet measured on this player's battery.

## Firmware image

- An image is a rippl-boot RBFW image, written into each firmware slot. `tools/make_image.py` builds it as `rippl.rbfw` and wraps it as `RIPPL.UF2` (UF2 family `0xA7BA167B`, rippl-boot's 8 GB firmware). It is as long as its contents, at most `0x74C000` bytes.
- The 512-byte header holds the magic `RBFW`, a build tag of up to 15 characters, the entry point, up to four load segments, `image_size` with `body_crc32` over the whole image after the header, `boot_size` with `boot_crc32` over the boot range, and a CRC-32 of the header itself at byte 508.
- There are three load segments: the code, at `0x200` and loaded to `0x03050000`; the constants, right after it and loaded into `DATA_RAM`; and `.bss`, which has no bytes in the image and is cleared. `.data` must be empty; the linker script asserts `SIZEOF(.data) == 0`.
- The boot range is the header, the code and the constants, about 210 KiB. rippl-boot's Stage 2 loads and CRC-checks only the boot range at each start; rippl-boot's recovery installs, mirrors and verifies the whole image.
- After the code, each part the player loads on demand has a slot with room to grow, then the glyph data fills the rest:

| Offset | Slot | Holds |
|---|---|---|
| `0x000000` | 512 B | RBFW header |
| `0x000200` | | Code, then constants (boot range) |
| `0x040E00` | 512 B | Info block (`RINF`): build date in BCD and version |
| `0x041000` | 96 KB | Rescan overlay (`ROVL`) |
| `0x059000` | 72 KB | USB overlay (`RUSB`) |
| `0x06B000` | 20 KB | EQ fit overlay (`REQF`) |
| `0x070000` | 20 KB | Channel overlay (`RCHN`) |
| `0x075000` | 5 × 132 KB | Core 1 programs at `0x075000`, `0x096000`, `0x0B7000`, `0x0D8000` and `0x0F9000`: MP3, FLAC, AAC, Opus, EQ fit (`RC1M`) |
| `0x11A000` | 8 KB | Built-in UI assets (`RAST`) |
| `0x11C000` | 512 B | Glyph table (`RGPT`) |
| `0x11C200`–`0x74C000` | | Glyph faces, language packs and built-in themes |

- Every loaded part starts with a 16-byte header: its magic, size, a CRC-32 of its body and the CRC-32 of the running code and constants, so it only loads with the firmware it was built with. The image is only as long as its parts, so whatever a slot held past its end stays there; the code CRC keeps a stale part from an older image from loading.
- A core 1 program's header is a 512-byte sector with the same four words: `RC1M`, the program's size and CRC-32, and the code CRC-32.
- The glyph table is one sector: `RGPT`, the entry count and the code CRC-32, then up to 41 entries of offset, size and CRC-32 (faces, then language packs, then built-in themes), and a CRC-32 of the first 508 bytes in the last word. A table that fails either CRC is ignored. Language packs are checked against their CRC when loaded; glyph faces and themes are read in pieces and are not checked.

## Start-up

- rippl-boot's Stage 2 tries Slot A, then Slot B, and jumps to the image's entry point with `r0` and `r1` set. `r0` carries rippl-boot's handoff magic and says which slot it started, whether it fell back and why; `r1` is the image's body CRC.
- Rippl accepts the start only if `r0` carries the handoff magic and `r1` equals `body_crc32` in the header of the slot it was started from. Otherwise it writes `0xFFFF5255` to PMU register `0x5002004C` and restarts, and rippl-boot starts its recovery.
- Rippl doesn't start from FiiO's boot loader, and has no updater of its own.
