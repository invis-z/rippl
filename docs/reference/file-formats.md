# File formats

The files Rippl keeps in `/.rippl/` on the microSD card. Everything is little-endian. Strings are UTF-8 (NFC), NUL-terminated or NUL-padded as noted.

- **Checksums:** most files end with a 32-bit **FNV-1a** checksum (`hash_update`) over the bytes before it unless noted.
- **Hashes and keys:** FNV-1a is also used for lookup keys (album keys, folder keys, bookmark keys, cover stamps).
- **Damaged or missing files:** a zero-filled file, or one whose magic, version or checksum fails, reads as missing or default.

How the library is built is in [library internals](../development/library-internals.md).

## Overview

| Path | Magic | Pre-allocated | Written by | Holds |
|---|---|---|---|---|
| `/.rippl/settings.bin` | `EMST` | 4,096 B | Player | Settings |
| `/.rippl/resume.bin` | `EMRS` | 4,096 B | Player | Playback queue and position |
| `/.rippl/upnext.bin` | `EMUN` | 4,096 B | Player | Up Next queue (up to 100 tracks) |
| `/.rippl/favourites.bin` | `EMFV` | 4,096 B | Player | Favourite albums (up to 256 album keys) |
| `/.rippl/library.db` | `EMDB` | 4 MiB | Player | Library database |
| `/.rippl/covers.bin` | `EMCV` | 80 MiB (grows at a rescan) | Player | Album covers |
| `/.rippl/scan.bin` | `MESC` | 4,096 B | Player | Music fingerprint and firmware version |
| `/.rippl/bookmarks.bin` | `EMBK` | 4,096 B | Player | Audiobook and podcast bookmarks |
| `/.rippl/build.tmp` | *(none)* | 24 MiB | Player | Rescan builder scratch |
| `/.rippl/rescan_times.bin` | *(none)* | 4,096 B | Player | Last rescan's timings |
| `/.rippl/bluetooth.bin` | `BT` | 4,096 B | Player | Bluetooth on or off and pairings |
| `/.rippl/equaliser.bin` | `EMEQ` | 4,096 B | Player | Equaliser choice |
| `/.rippl/history.bin` | `EHST` | 1 MiB | Player | Listen history |
| `/.rippl/update.bin` | `EUPD` | 4,096 B | Player | Last firmware update result |
| `/.rippl/folders.bin` | `EMMF` | 4,096 B | Player | Top-level folders left out of the library |
| `/.rippl/clock.bin` | `ECLK` | 20 B (not reserved) | A computer | The computer's clock |
| `/.rippl/history-exported.txt` | *(text)* | | Player, `rippl_history.py` | Newest listen history record exported |
| `/.scrobbler.log` | *(text)* | | Player | AudioScrobbler log of listens |

The player reserves its files on every start, before the first frame (`app/card_files`): a file that exists is left alone, whatever its size, and a missing one is created at its size, along with `/.rippl` if needed.

`/` is the microSD card. Music on the player's internal storage is scanned too: its library paths start with `:internal/`, a top-level folder no FAT or exFAT card can hold (`:` isn't allowed in names).

## Library database (`library.db`, `EMDB`)

Written by the player's rescan and by the PC indexer (`tools/library_index.py`). Indices are `u16` (at most 65,535 tracks, albums, groups and folders); `0xFFFF` means none.

### Header (128 bytes)

| Offset | Type | Field |
|---|---|---|
| 0 | `char[4]` | magic `EMDB` |
| 4 | `u16` | version = 3 (the player rebuilds a library of any other version) |
| 6 | `u16` | section count = 10 |
| 8 | 10 × 12 B | section directory, in the order below |

Each section directory entry is `u32 offset`, `u32 count`, `u16 record size`, `u16 music count`. The music count is set for tracks, albums, artists, album artists, genres and title order (0 elsewhere): those sections hold their music entries first, then the spoken-word ones (audiobooks and podcasts), and the music count says where the music ends.

| # | Section | Record size | Content |
|---|---|---|---|
| 0 | Tracks | 24 | Grouped by album in album order, then disc, track number and title |
| 1 | Albums | 16 | Sorted by title, then album artist |
| 2 | Artists | 12 | Track artists, sorted by name |
| 3 | Album artists | 12 | Sorted by name |
| 4 | Genres | 12 | Sorted by name |
| 5 | Folders | 16 | Depth-first; folder 0 is the music root (empty name) |
| 6 | Title order | 2 | Track indices sorted by title, then artist (All Songs) |
| 7 | Playlists | 12 | M3U playlists, sorted by name |
| 8 | Links | 2 | Shared `u16` lists that groups, playlists and folders point into |
| 9 | Strings | 1 | NUL-terminated UTF-8; offset `0` is `""` |

| Record | Layout |
|---|---|
| Track (24 B) | `u32 title`, `u32 path`, `u16 album`, `u16 artist`, `u16 genre`, `u16 folder`, `u32 duration_ms`, `u8 disc`, `u8 number`, `u16 chapters` |
| Album (16 B) | `u32 title`, `u16 album_artist`, `u16 genre`, `u16 year`, `u16 first_track`, `u16 track_count`, `u16 cover` (reserved, always `0xFFFF`) |
| Group (artist, album artist, genre, playlist, 12 B) | `u32 name`, `u32 first_link`, `u16 link_count`, `u16` reserved |
| Folder (16 B) | `u32 name`, `u16 parent`, `u16 subfolder_count`, `u32 first_link`, `u16 track_count`, `u16` reserved |

- `u32` string fields are byte offsets into Section 9 (Strings).
- A track `path` is relative to the music root, using `/`. A track on internal storage has a path under `:internal/`, and its folder record is named `:internal`.
- A track's `chapters` counts the chapters in its `moov.udta.chpl` atom (Nero chapters), at most 255.
- An album's tracks are `tracks[first_track ..+ track_count]`. A group's links are album indices (artists and album artists by year then title, genres by title); a playlist's are track indices in playlist order. Within each section the groups' links are consecutive and in group order.
- A folder's links are first `subfolder_count` folder indices (sorted by name), then `track_count` track indices (sorted by disc, number and file name).

## Favourites (`favourites.bin`, `EMFV`)

Favourites outlive a rescan, so they hold album keys, not album indices. An **album key** is the 32-bit FNV-1a of the album artist, `0x1F` and the title (`library_album_key`).

| Offset | Type | Field |
|---|---|---|
| 0 | `char[4]` | magic `EMFV` |
| 4 | `u16` | version = 1 |
| 6 | `u16` | count (at most 256) |
| 8 | `u32[count]` | album keys |
| `8 + 4 × count` | `u32` | FNV-1a checksum of everything before it |

An album that leaves the library just stops showing up.

## Covers (`covers.bin`, `EMCV`)

Built by the player after every rescan; `tools/cover_export.py` writes the same format on a PC. It's keyed by album key, so it and `library.db` can be rebuilt on their own.

| Offset | Type | Field |
|---|---|---|
| 0 | `char[4]` | magic `EMCV` |
| 4 | `u16` | version = 1 |
| 6 | `u16` | cover count |
| 8 | `u16` | full size = 112 |
| 10 | `u16` | half size = 56 |
| 12 | `u32` | stamp table offset, or 0 for none |
| 16 | count × 8 B | index: `u32 album key`, `u32 record offset`, sorted by key |

- **Cover record (31,360 B):** `112 × 112` RGB565 LE, then `56 × 56` RGB565 LE, rows top to bottom. Readers follow the record offsets, so records may start after a larger index.
- **Stamps:** for a file of `capacity` bytes the player has room for `slots = (capacity − 16) / (8 + 4 + 31,360)` covers: the index area holds `slots` entries, the stamp table follows at `16 + slots × 8` with a `u32` stamp for each index entry in the same order, and record `n` starts at `16 + slots × 12 + n × 31,360`.
- A stamp is an FNV-1a source/size stamp (`0` = unknown, decoded again): for embedded art, from the track's size and the picture's length; for a cover file, from its size and the card's modification stamp.

## Bookmarks (`bookmarks.bin`, `EMBK`)

Remembers where each audiobook and podcast episode stopped (`playback/bookmarks`). Keyed by path hashes, so it outlives a rescan.

| Offset | Type | Field |
|---|---|---|
| 0 | `char[4]` | magic `EMBK` |
| 4 | `u16` | version = 1 |
| 6 | `u16` | count (at most 128) |
| 8 | `u32` | reserved (0) |
| 12 | count × 16 B | bookmarks, most recent first |
| `12 + 16 × count` | `u32` | FNV-1a checksum of everything before it |

Each bookmark is `u32 key`, `u32 track_key`, `u32 position_ms`, `u16 chapter`, `u8 flags` (bit 0: finished), `u8` reserved. The key is the FNV-1a of the book's folder path relative to the music root (`Audiobooks/The Long Road`), or of the track's own path for a single-file book or a podcast episode; the track key hashes the track's path. `chapter` is the track's place among its folder's tracks, checked against the track key before it's used.

## Music fingerprint (`scan.bin`)

32 bytes used. The player compares the fingerprint with the card's to decide whether a rescan is needed.

| Offset | Size | Type | Field |
|---|---|---|---|
| 0 | 4 | `u32` | magic `0x4353454D` (`MESC`) |
| 4 | 4 | `u32` | fingerprint `first` |
| 8 | 4 | `u32` | fingerprint `second` |
| 12 | 4 | `u32` | fingerprint `entries` |
| 16 | 16 | `char[16]` | firmware version that wrote it (NUL-padded) |

## Music folders (`folders.bin`, `EMMF`)

140 bytes used. Lists the top-level folders Settings → Music folders leaves out of the library; a missing, zeroed or damaged file leaves nothing out.

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | `EMMF` |
| 4 | 1 | version, 1 |
| 5 | 1 | count, at most 32 |
| 6 | 2 | reserved, 0 |
| 8 | 128 | 32 folder keys (`u32`), the first `count` used, the rest 0 |
| 136 | 4 | FNV-1a of bytes 0–135 |

A folder key is the FNV-1a of the folder's library path: its name as the file system lists it (UTF-8, case kept) for a folder in the card's root, `:internal/` followed by the name for a folder in the internal storage's root.

## Settings (`settings.bin`, `bluetooth.bin`, `equaliser.bin`)

### `settings.bin` (`EMST`)

Any other version, a value out of range or a file too short means defaults.

| Offset | Size | Type | Field |
|---|---|---|---|
| 0 | 4 | `char[4]` | `EMST` |
| 4 | 1 | `u8` | `version = 1` |
| 5 | 13 | `u8[13]` | `brightness`, `screen_timeout`, `gain`, `output`, `start_screen`, `shuffle`, `repeat`, `volume`, `auto_off`, `usb_mode`, `dac_volume`, `orientation`, `language` |
| 18 | 1 | `u8` | `filter` (top 3 bits) and `balance` (low 5 bits) |
| 19 | 1 each | `u8[]` | `options[]`, one byte per `OPTION_*` in `SettingOption` order (`0` = the default) |
| last 4 | 4 | `u32` | FNV-1a checksum of everything before it |

### `bluetooth.bin`

233 bytes, no checksum: `BT`, `u8 version` (`1`), `u8 enabled` (`0` or `1`), `u8 count` (`0..6`), then 6 × 38 B devices, each `u8 address[6]`, `char name[32]`.

### `equaliser.bin` (`EMEQ`)

84 bytes: `EMEQ`, `u8 version` (`1`), `u8` 0, `u8 preset` (`0` Off, `1`–`6` built-in presets, `7` Custom, `8` file), 7 × `u8` Custom band gains (dB + 12), `u8 name_length`, `u8` 0, `char preset_name[64]` (the `/EQ` preset file for `8`), and an FNV-1a checksum of bytes `0..79` at offset 80.

## Playback (`resume.bin` and `upnext.bin`)

Both are tied to the library they were written for: a `u32` library fingerprint (FNV-1a over the section offsets and counts of `library.db`) that no longer matches means no resume and an empty Up Next.

### `resume.bin` (`EMRS`)

44 bytes used.

| Offset | Size | Type | Field |
|---|---|---|---|
| 0 | 4 | `char[4]` | `EMRS` |
| 4 | 2 | `u16` | `version = 1` |
| 6 | 1 | `u8` | `shuffle` |
| 7 | 1 | `u8` | `repeat` |
| 8 | 4 | `u32` | library fingerprint |
| 12 | 4 | `u32` | `seed` (shuffle permutation seed) |
| 16 | 1 | `u8` | `source_kind` (`BrowseKind`) |
| 17 | 1 | `u8` | `source_group` (`LibrarySection`) |
| 18 | 2 | `u16` | `source_subject` |
| 20 | 2 | `u16` | `source_artist` |
| 22 | 2 | `u16` | `anchor_track` |
| 24 | 2 | `u16` | `cursor_position` |
| 26 | 2 | `u16` | `cursor_album_track` |
| 28 | 2 | `u16` | `track` |
| 30 | 1 | `u8` | `volume` |
| 31 | 1 | `u8` | Padding (`0`) |
| 32 | 4 | `u32` | `position_ms` |
| 36 | 1 | `u8` | `from_up_next` |
| 37 | 3 | `u8[3]` | Padding (`0`) |
| 40 | 4 | `u32` | FNV-1a checksum of bytes `0..39` |

### `upnext.bin` (`EMUN`)

216 bytes used.

| Offset | Size | Type | Field |
|---|---|---|---|
| 0 | 4 | `char[4]` | `EMUN` |
| 4 | 2 | `u16` | `version = 1` |
| 6 | 2 | `u16` | `count` (`0..100`) |
| 8 | 4 | `u32` | library fingerprint |
| 12 | 200 | `u16[100]` | Track indices (`0..count-1` used, rest `0`) |
| 212 | 4 | `u32` | FNV-1a checksum of bytes `0..211` |

## Update record (`update.bin`, `EUPD`)

Keeps what the firmware installer last did, so Diagnostics → Last update can show it after the player has been switched off (`app/update_record`, written by `board/update.c` at the end of a USB session that found a `HIFIECnn.IMG`).

| Offset | Type | Field |
|---|---|---|
| 0 | `char[4]` | magic `EUPD` |
| 4 | `u8` | result: 0 none, 1 installed, 2 failed, 3 refused, 4 already installed |
| 5 | `u8` | detail: the last progress mark shown (5 % steps) for installed and failed, the refusal code (`E` number) for refused |
| 6 | `u8` | 1 when the internal storage answered CMD13 after the install |
| 7 | `u8` | reserved (0) |
| 8 | `u32` | the eMMC status word that CMD13 returned (card state in bits 12:9, ready-for-data in bit 8) |
| 12 | `u32` | checksum: the bitwise complement of a 31-multiplier sum over the first 12 bytes |

## Listen history (`history.bin`, `EHST`)

Logs the songs the player played. The player turns it into `/.scrobbler.log` itself whenever it connects to a computer, and `tools/rippl_history.py` can do the same on a PC. It's a ring of 2,048 slots of 512 bytes; the player works out the slot count from the file's size. A record with sequence number `n` always sits in slot `(n − 1) mod slots`, so when the ring is full the newest record overwrites the oldest.

| Offset | Type | Field |
|---|---|---|
| 0 | `char[4]` | magic `EHST` |
| 4 | `u32` | sequence number, from 1, one more for every record |
| 8 | `u32` | session, one more for every start of the player that writes a record |
| 12 | `u8` | kind: 1 = a play, 2 = connected to a computer |
| 13 | `u8` | track number (0 when unknown) |
| 14 | `u16` | reserved (0) |
| 16 | `u32` | start: milliseconds since the player started, when the play began |
| 20 | `u32` | end: milliseconds since the player started, when the play ended |
| 24 | `u32` | Unix time at the end, or 0 when the player doesn't know the time |
| 28 | `u32` | milliseconds actually listened (pauses and skipped-over parts don't count) |
| 32 | `u32` | the track's length in milliseconds (0 when unknown) |
| 36 | `u32` | position in the track where the play began, in milliseconds |
| 40 | `u32` | position in the track where the play ended, in milliseconds |
| 44 | 464 B | artist, album and title, each UTF-8 and NUL-terminated, then zeros |
| 508 | `u32` | FNV-1a checksum of bytes 0–507 |

The artist and the album take at most 159 bytes each and the title gets the rest, cut at a whole UTF-8 character. A "connected to a computer" record has its start and end at the moment the USB session began and no names. A slot is a record when its magic, its checksum and its place (`(sequence − 1) mod slots`) all agree.

### Scrobbler log and export marker

`/.scrobbler.log` at the card's root is the AudioScrobbler 1.1 log Rockbox writes and Last.fm/ListenBrainz uploaders read: UTF-8 with LF line ends, three header lines (`#AUDIOSCROBBLER/1.1`, `#TZ/UTC`, `#CLIENT/Rippl <version>`), then one line per play: artist, album, title, track number (empty when 0), length in seconds, `L` (listened) or `S` (skipped), the Unix time (UTC) the play started, and an empty MusicBrainz ID, separated by tabs and ending with a tab and a newline.

`/.rippl/history-exported.txt` is the sequence number of the newest record already exported, as ten digits and a newline (`0000000042`), shared by the player and `rippl_history.py`; both export only records with a higher number.

## Clock record (`clock.bin`, `ECLK`)

20 bytes. A tool on the computer can write it, so the player can set its clock chip from the computer's when the USB session ends. The player never writes it.

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | `ECLK` |
| 4 | 1 | version, 1 |
| 5 | 1 | flags, 0 |
| 6 | 2 | reserved, 0 |
| 8 | 4 | the computer's time as Unix seconds (UTC) |
| 12 | 2 | the computer's UTC offset in minutes, signed |
| 14 | 2 | reserved, 0 |
| 16 | 4 | FNV-1a of bytes 0–15 |

The player accepts a record whose magic, version and checksum agree and whose time falls in 2024–2099, and only when its time differs from the record it saw when it started: it sets the chip to the time plus the offset (the chip keeps local time) and stores the offset as its time zone setting.
