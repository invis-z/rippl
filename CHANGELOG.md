# Changelog

Notable changes to Rippl. Rippl is a fork of [EchoPod](https://github.com/BasilSkyWalk/echopod) 0.12.0; changes before the fork are in EchoPod's own history.

## [Unreleased]

The first Rippl release.

### Before you update

- **Files move from `/.echo` to `/.rippl`.** The first start sets the card up again: settings, the equaliser, resume, Up Next, favourites, bookmarks, Bluetooth devices, music folder choices and the library start fresh. Old `/.echo` files can be deleted.

### Added

- 32-bit WAV goes to the DAC with all 32 bits.
- **DRE** setting for the DACs' dynamic range enhancement.

### Changed

- **Library:** paths up to 1,024 bytes play.
- **Equaliser:** all formats are equalised on the second processor, which now decodes WAV and FLAC too.
- **Volume:** 85 steps of exactly 1 dB; Bluetooth gets the 3.5 mm jack's level. Filter names the DAC's five filters.
- **Faces:** Turntable shows the cover as its label.
- **Settings:** Start screen moves to System, Lyrics to Display.
- Folders list tracks by disc, number and file name again.

### Removed

- The listen history and `.scrobbler.log`.
- Settings → Sound → Bluetooth level.
- echo-sync, which built the library on a computer, and the bookmark lister.

### Fixed

- FLAC files starting with an ID3 tag play.
- Corrupt FLAC and library files can no longer overflow the decoder or reader.
