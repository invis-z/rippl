# Changelog

Notable changes to Rippl. Rippl is a fork of [EchoPod](https://github.com/BasilSkyWalk/echopod) 0.12.0; changes before the fork are in EchoPod's own history.

## [Unreleased]

The first Rippl release.

### Before you update

- **Files move from `/.echo` to `/.rippl`.** The first start sets the card up again: settings, the equaliser, resume, Up Next, favourites, bookmarks, Bluetooth devices, music folder choices and the library start fresh. Old `/.echo` files can be deleted.
- **Rippl runs only under [rippl-boot](https://github.com/invis-z/rippl-boot).** Install rippl-boot first, then copy `RIPPL.UF2` to its recovery drive `RIPPLBOOT`. FiiO's updater and EchoPod can't install Rippl, and going back to FiiO uses rippl-boot's tools ([install](docs/user/install.md)).
- **The Now Playing face is part of the theme.** Settings → Display → Now Playing is gone: install the Mixtape, Turntable or Cassette Player theme with [Tide](docs/user/tide.md) and choose it under Theme ([themes](docs/user/themes.md#face-themes)).
- **Only English and Simplified Chinese are built in.** Install your language's pack with [Tide](docs/user/tide.md) first ([languages](docs/user/settings.md)), or the player starts in English.
- **The internal drive is gone, with every file on it.** The computer sees only the SD card. Internal storage now holds nothing but the themes and languages you install with Tide. Copy off what you want to keep first.

### Added

- **[Tide for the web](docs/user/tide-web.md)**, a page for Chrome and Edge: puts themes and languages on a connected player, sets its clock, and makes covers and fits EQ presets on its card. Its theme editor, for any browser, changes a theme's colours, accents, boxes, spacing, layout, wallpaper and icons, and draws your own Home and Now Playing, with a preview drawn by the player's own code.
- A **Started from backup** notice when rippl-boot had to start the second firmware copy, with the reason the first one failed.
- **Update firmware** in the USB prompt restarts the player into rippl-boot's recovery drive.
- A key press restarts the USB prompt's 5-second countdown.
- **The player stays connected** to a computer while it plays, over a channel of its own that needs no driver. Tide uses it to set the clock, rescan, switch between Storage and DAC, change a few settings and start a firmware update. Not yet tested on a player or on Windows.
- 352.8 and 384 kHz WAV and FLAC, and 32-bit FLAC and ALAC up to 96 kHz. 32-bit files go to the DAC with all 32 bits.
- The **DAC** USB mode is a USB Audio Class 2.0 sound card at 44.1–384 kHz and 16, 24 or 32 bits on a high-speed port, with clock feedback to the computer, and Audio Class 1.0 (16-bit at 44.1–96 kHz, 24-bit at 44.1 or 48 kHz) on a full-speed port or with **Always UAC1**. It runs on TinyUSB.
- Cassette Player, a Now Playing face that turns the screen into the player's window onto a cassette.
- **Themes**, ported from EchoPod 0.13.0: `.rippltheme` files you install with Tide change colours, boxes, spacing, icons and the picture behind the lists, and a theme can draw Now Playing and Home from a short scene script. A theme can have names in several languages, and Rippl's own have them in all 18. See [themes](docs/user/themes.md).
- **[Tide](docs/user/tide.md)**, a tool for Windows, macOS and Linux in place of echo-sync: builds the library and covers, sets folder roles, lists bookmarks, fits EQ presets, installs languages and themes, sets the player's clock, switches its USB mode and updates its firmware, from its own screens or as commands. Not yet tested on a real card.
- **Set as default** in Theme, Language, Orientation and Brightness keeps that choice in the player, for when the card has no settings.
- Lyrics fade in once the slide to Now Playing has ended, and when the next song starts.
- The selection slides from row to row; held keys still jump.
- Daylight saving for the clock: Europe, US & Canada, Australia and New Zealand.
- **DRE** setting for the DACs' dynamic range enhancement.
- **EQ on 32-bit tracks** in Settings → Sound, off by default: equalises 32-bit tracks too, rounded to 24 bits.
- `/.rippl/rippl.log`, listing files the player couldn't open or use, with the reason.
- **Diagnostics** is hidden until Settings → System → Diagnostics is on or there's no readable card, and its rows are grouped by subsystem. There's one firmware image.

### Changed

- **Library:** stored in segment files that grow with the music, with 32-bit counts. Rescans read only new or changed files; resume, Up Next and covers survive them. Paths up to 1,024 bytes play.
- **Screen:** sent through the LCD controller by DMA while the next part is drawn, so sending a frame costs almost no time. Upright, a frame is drawn in 10 parts instead of 19.
- **USB prompt:** *Charge only* is gone, since Back does the same; Storage is offered only with a card in; the countdown runs only with a card in. A charger is told apart after 2.5 seconds instead of 3.
- **USB settings:** Mode, Ask when connected and Always UAC1 are under Settings → System → USB; the last two switch on or off in place.
- **USB DAC:** packets are taken in an interrupt, so a busy screen can't drop audio; the stream fades out when the computer stops; a new screen shows the format and volume, and holding ≡ shows stream counters.
- **Equaliser:** presets come from `.txt` files in `/EQ` (Equalizer APO, AutoEQ), up to 100. Each is fitted to every rate from 8 to 96 kHz after a scan, so it sounds the same at every rate; hold ▶ on a preset to refit it. All formats are equalised on the second processor, which now decodes WAV and FLAC too.
- **Upsampling:** 32 kHz plays natively; 8 and 16 kHz are raised to 32 kHz, and 11–24 kHz to 44.1 or 48 kHz, with a 64-tap filter instead of straight lines.
- **Volume:** 85 steps of exactly 1 dB; Bluetooth gets the 3.5 mm jack's level. Filter names the DAC's five filters.
- **Faces:** Mixtape, Turntable and Cassette Player are themes with scenes that fill the whole screen; Turntable shows the cover as its turning label, and Mixtape and Turntable progress across the whole album. Upright, Cassette Player is exactly its landscape face turned.
- **Drawing:** rings, spokes and rounded boxes are anti-aliased the same way in every direction.
- **Settings:** Start screen moves to System, Lyrics to Display. Balance and Brightness are sliders you hear and see while moving: ▶ saves, ↩ cancels, and ≡ centres the balance.
- **Buttons:** in portrait, the rocker's top end is louder either way up, while holds skip and seek as in landscape. Portrait and Portrait, flipped have changed places, so Portrait suits the right hand. Swap volume buttons reverses only the volume.
- **Languages:** extra languages are packs you install with Tide; the remaining English strings are translated; GBK and JIS X 0213 names draw.
- **Memory:** Core 0's RAM is split along its two hardware banks: code on one side, and state, buffers, constants and the language pack in one pool on the other. The start-up and UI overlays are gone. Covers, theme scenes, glyphs and overlays share one pool after the code, so each takes only what it needs.
- **Firmware image:** a rippl-boot RBFW image, `RIPPL.UF2` for rippl-boot's recovery, in place of FiiO's `RKnanoFW` format. Each loaded part has a slot with room to grow and all glyph data is in one region. Rippl reads its parts from the slot rippl-boot started, so a fallback to Slot B still works.
- **Start-up:** Rippl checks rippl-boot's handoff and restarts into rippl-boot's recovery if it wasn't started by rippl-boot or its image doesn't match its slot.
- **Internal storage:** one plain tar file in place of a FAT32 drive. A change that is cut off leaves no half-written file.
- Rippl writes only inside the user volume and, for **Set as default**, two sectors of `boot1`; never the firmware slots, the ID block area or `boot0`, where rippl-boot now keeps its info records.
- **Folders:** Music → Folders is read live from the card, folders first, sorted by name.

### Removed

- Rippl's own updater: copying `RIPPL.IMG`, `HIFIECnn.IMG` or `ECHOMINI.IMG` to the player installs nothing. The `update:` lines in `rippl.log` are gone with it.
- The listen history and `.scrobbler.log`.
- The built-in and 7-band Custom equaliser presets.
- The VU meter and LCD deck faces, whose animation never followed the music.
- Settings → Sound → Bluetooth level.
- Music on the player's internal storage is no longer read.
- The Folders & playlists setting.
- Setting the clock from the computer.

### Fixed

- USB connects cleanly after a restart that left the USB controller running: the player disconnects it first.
- FLAC files starting with an ID3 tag play.
- Jumping in a damaged FLAC file no longer reads it to the end, which could freeze the player. From EchoPod 0.16.0.
- An album stays gapless when the screen turns on or off. From EchoPod 0.16.0.
- Corrupt FLAC and library files can no longer overflow the decoder or reader.
- The big scroll letter is drawn sharp from a 64 px font.
