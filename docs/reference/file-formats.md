# File formats

The files Rippl keeps in `/.rippl/` on the microSD card, plus the themes and languages in internal storage. Everything is little-endian. Strings are UTF-8 (NFC), NUL-terminated or NUL-padded as noted.

- **Integrity checks:** standard **IEEE CRC-32** (`zlib.crc32`, polynomial `0xEDB88320`, init `0xFFFFFFFF`, final XOR `0xFFFFFFFF`) over the bytes before the checksum unless noted.
- **Hashes and IDs:** **FNV-1a** (32-bit or 64-bit) is used for lookup keys and IDs (path IDs, album keys, folder keys, EQ curve keys, cover stamps), not for integrity checks.
- **Damaged or missing files:** any file, slot or sector whose magic, version, bounds or CRC-32 fails reads as empty or default.

How the library is built is in [library internals](../development/library-internals.md).

## Common 8-byte header

Every binary file, A/B slot and shard header sector starts with the same 8-byte header so payloads begin on an 8-byte boundary:

| Offset | Type | Field | Meaning |
|---|---|---|---|
| 0 | `char[4]` | `magic` | Four-character `RP**` identifier |
| 4 | `u8` | `version` | Format version (`1`) |
| 5 | `u8` | `flags` | File or record flags (`0` when unused) |
| 6 | `u16` | `extra` | Count, header size or shard/segment index (`0` when unused) |

## Overview

| Path | Magic | Pre-allocated | Written by | Holds |
|---|---|---|---|---|
| `/.rippl/manifest.bin` | `RPMN` | 8,192 B (A/B 2 × 4 KiB) | Player, Tide | Segment store root, stream/region map and music fingerprint |
| `/.rippl/settings.bin` | `RPST` | 2,048 B (A/B 2 × 1 KiB) | Player, Tide | Settings, folder roles, active theme and EQ, Bluetooth pairings |
| `/.rippl/queue.bin` | `RPQU` | 1,024 B | Player | Up Next queue (up to 100 path IDs) |
| `/.rippl/resume.bin` | `RPRS` | 512 B | Player | Active playback queue and position (event-only saves) |
| `/.rippl/rippl.log` | *(text)* | 512 B initial | Player | 512 B CRC-32 status banner + errors, recovery logs and debug timings |
| `/.rippl/library/Lnnnn.BIN` | `RPLB` *(stream 0)* | 1 MiB (on demand) | Player, Tide | Pool 0 segments: library index, album table, bookmark table, scan cache A/B, scratch |
| `/.rippl/covers/Cnnnn.BIN` | `RPCV` | 4 MiB (on demand) | Player, Tide | Pool 1 segments: 512 B header + 132 sector-aligned covers (`31,744 B` each) |
| `/.rippl/bookmarks/Bnnnn.BIN` | `RPBK` | 16,896 B (on demand) | Player, Tide | 512 B header + 512 × 32 B audiobook and podcast bookmark records |
| `/.rippl/equaliser/map.bin` | `RPEM` | 512 B | Player, Tide | Preset curve key to fit slot map (100 slots) |
| `/.rippl/equaliser/Enn.BIN` | `RPEF` | 4,096 B (on demand) | Player, Tide | Fitted EQ filter stages per sample rate (`E00.BIN`–`E99.BIN`) |
| `themes/*.rippltheme` in [internal storage](#internal-storage) | `RPTH` | Variable (read-only) | Theme packer, Tide | Theme packages (colours, boxes, spacing, icons, wallpapers, scenes) |
| `languages/*.bin` in internal storage | `RPLN` | ≤ 16 KiB (read-only) | `lang_pack.py`, Tide | Language translation packs |

Every path is on the microSD card.

## Internal storage

The eMMC's user volume holds one plain ustar tar file from its first block, with no file system around it, and the rest is trimmed. Tide writes it over the [USB channel](hardware.md#usb) and the player only reads it.

- The player uses each header's name (up to 99 bytes, no prefix), size, checksum, type `0` and `ustar` magic, and ignores the rest except the links below. The first header that isn't valid ends the list.
- A theme's file name is its id. After all the files, hard links (type `1`) give its names: `themes/en/Turntable.rippltheme` and `themes/zh/唱片机.rippltheme` link to `themes/turntable.rippltheme`. The player shows the link for its language, or else the English one, or else the id, and always remembers a theme by its id. A name takes up to 63 bytes; a longer one is ignored. Tide writes links only for the languages on the player, new with every change, from the names in the theme files.
- The files carry their own CRC-32, so the tar adds none.
- To change anything, Tide reads the files, clears the first 2 KB, writes everything after them, and writes the first 2 KB last. A cut-off change leaves no files, never half of one. Then the player reloads its theme, and Tide trims what the old files leave behind.

## Default settings (`boot1`, `RPDF`)

**Set as default** writes one 512-byte sector twice, to sectors `0x0000` and `0x0400` of the eMMC's `boot1` partition, one after the other. The player takes the first copy whose checksum is right, and only when `settings.bin` is missing or damaged.

| Offset | Type | Field |
|---|---|---|
| 0 | header | `RPDF`, `version = 1`, `flags = 0`, `extra = 0` |
| 8 | `u8` | Language |
| 9 | `u8` | Orientation |
| 10 | `u8` | Brightness, 1–10 |
| 11 | `u8` | Built-in theme |
| 12 | `char[24]` | Name of the player's own theme file, or empty |
| 36 | `u32` | IEEE CRC-32 over bytes `0 .. 35` |

## Segment store (`manifest.bin`, `RPMN`)

Data lives in **streams**: chains of fixed-size segment files, 1 MiB in `library/` (Pool 0, `L0000.BIN`–`L0511.BIN`) and 4 MiB in `covers/` (Pool 1, `C0000.BIN`–`C0255.BIN`), reserved when first needed and reused after that.

`manifest.bin` is 8,192 bytes: two 4,096-byte A/B slots (`0x0000` and `0x1000`). Each commit writes the inactive slot with `sequence + 1`. On boot, both slots are checked; if both are valid, the newer one wins using wrap-safe serial comparison `(int32_t)(a - b) > 0`.

A change is a transaction: begin, write only to unused segments or past a committed stream's end, then commit by writing the inactive manifest slot. Power lost at any point leaves either the old state or the new one intact.

### Manifest slot layout (1,700 bytes used of 4,096)

| Offset | Size | Type | Field |
|---|---|---|---|
| 0 | 8 | header | `RPMN`, `version = 1`, `flags = 0`, `extra = 0` |
| 8 | 4 | `u32` | `sequence` (monotonic commit counter, wrap-safe) |
| 12 | 4 | `u16[2]` | `reserved[2]` — reserved segment counts for Pool 0 (`library/`) and Pool 1 (`covers/`) |
| 16 | 80 | `8 × 10 B` | `streams[8]` — each: `u8 pool`, `u8 pad`, `u16 head` (`0xFFFF` = empty), `u16 count`, `u32 length` |
| 96 | 30 | `3 × 10 B` | `regions[3]` — each: `u8 stream`, `u8 pad`, `u32 offset`, `u32 length` |
| 126 | 2 | `u16` | Padding (`0`) |
| 128 | 32 | `u32[8]` | `values[8]` |
| 160 | 1,536 | `u16[768]` | `next[768]` — segment linked list (`0..511` Pool 0, `512..767` Pool 1; `0xFFFF` = end) |
| 1,696 | 4 | `u32` | IEEE CRC-32 over bytes `0..1,695` |

### Streams, regions and values

| Stream | Pool | Region | Content |
|---|---|---|---|
| 0 | 0 (`L`) | 0 | Compiled library index (`RPLB`) |
| 1 | 0 (`L`) | 1 | Album table: cover slot, favourite flag and stamp (CRC-32 sectors) |
| 2 | 0 (`L`) | 2 | Bookmark table: audiobook and podcast bookmark slot lookup (CRC-32 sectors) |
| 3, 4 | 0 (`L`) | | Incremental rescan tag cache A/B (`values[0]` names the current one) |
| 5, 6 | 1 (`C`) | | Decoded cover art slots A/B (`RPCV`; `values[1]` names the current one, `values[2]` counts slots) |
| 7 | 0 (`L`) | | Rescan builder scratch, freed at commit |

Manifest `values[8]`:

- `0`: active scan cache stream (`3` or `4`)
- `1`: active cover stream (`5` or `6`)
- `2`: allocated cover slot count in active cover stream
- `3`: music fingerprint `first` (`u32`)
- `4`: music fingerprint `second` (`u32`)
- `5`: music fingerprint `entries` (`u32`)
- `6`: firmware build tag (`LIBRARY_VALUE_FIRMWARE`)
- `7`: reserved (`0`)

## Library index (`RPLB`, Stream 0)

Region 0 holds the compiled library index. Indices are `u32`. Live folder browsing reads the microSD card directly, so the library does not carry a folders section.

### Header (512 bytes)

| Offset | Size | Type | Field |
|---|---|---|---|
| 0 | 8 | header | `RPLB`, `version = 1`, `flags = 0`, `extra = 12` (section count) |
| 8 | 288 | `12 × 24 B` | Section entries |
| 296 | 212 | `u8[212]` | Reserved zero padding |
| 508 | 4 | `u32` | IEEE CRC-32 over bytes `0..507` |

Each 24-byte section entry is `u32 offset`, `u32 count`, `u16 record_size`, `u16` 0, `u32 music_count`, `u32 audiobook_count`, `u32 podcast_count`. Type-partitioned sections (Tracks, Albums, Artists, Album artists, Genres, Title order) store records contiguously in order Music → Audiobooks → Podcasts (`music_count + audiobook_count + podcast_count == count`).

| # | Section | Size | Content |
|---|---|---|---|
| 0 | Tracks | 28 | Grouped by type, then album, disc, number and title |
| 1 | Albums / Books / Shows | 24 | Grouped by type, then title and album artist |
| 2 | Artists | 12 | Grouped by type, then name |
| 3 | Album artists | 12 | Grouped by type, then name |
| 4 | Genres | 12 | Grouped by type, then name |
| 5 | Title order | 4 | Track indices by title, then artist (All Songs) |
| 6 | Playlists | 12 | Sorted by name |
| 7 | Links | 4 | Shared `u32` index lists that groups and playlists point into |
| 8 | Strings | 1 | NUL-terminated UTF-8 (NFC); offset `0` is `""` |
| 9 | Path IDs | 12 | `u64 id`, `u32 track`, sorted by ID, then track |
| 10 | Album keys | 12 | `u64 key`, `u32 album`, sorted by key, then album |
| 11 | Album ranks | 4 | Each album's position among the album keys |

| Record | Layout |
|---|---|
| Track (28 B) | `u32 title`, `u32 path`, `u32 album`, `u32 artist`, `u32 genre`, `u32 duration_ms`, `u8 disc`, `u8 number`, `u8 type` (`0` music, `1` audiobook, `2` podcast), `u8 chapters` |
| Album / Book / Show (24 B) | `u32 title`, `u32 album_artist`, `u32 genre`, `u32 first_track`, `u32 track_count`, `u16 year`, `u8 type`, `u8` 0 |
| Group (artist, album artist, genre, playlist, 12 B) | `u32 name`, `u32 first_link`, `u32 link_count` |

- String fields are byte offsets into Section 8 (Strings).
- A track `path` is relative to the microSD card root, using `/`.
- An album's tracks are `tracks[first_track ..+ track_count]`. A group's links are album indices (artists and album artists by year then title, genres by title); a playlist's are track indices in playlist order.
- A **path ID** is the 64-bit FNV-1a of the track's relative path with ASCII letters lowercased. An **album key** is the 64-bit FNV-1a of `album_artist`, `0x1F` and `title`.

## Album table (Stream 1) and covers (`RPCV`, Streams 5 & 6)

### Album table (Region 1)

Indexed by album rank from Section 11. Rewritten atomically on rescan; single 512-byte sectors are rewritten in place when toggling a favourite.

Each 512-byte sector holds 63 eight-byte rows (`rank / 63` = sector, `rank % 63` = row), 4 reserved bytes (`0`) at offset 504, and an IEEE CRC-32 over bytes `0..507` at offset 508.

Each 8-byte row is:

- `u32 slot_and_fav`: bit 31 is the favourite flag; bits `0..30` hold the cover slot (`0x7FFFFFFF` = no cover).
- `u32 stamp`: FNV-1a source/size/modification stamp (`0` = unknown). For embedded art, hashes `/` + track path, then `(file_size, picture_bytes, 1)`; for a cover file, hashes folder + file name, then `(file_size, mtime_stamp, 2)`.

### Cover shards (`covers/Cnnnn.BIN`, `RPCV`)

Each 4 MiB cover segment holds a 512-byte header sector followed by up to **132** sector-aligned covers (`512 + 132 × 31,744 = 4,190,720 B`):

- **Sector 0 (512 B):** `RPCV`, `version = 1`, `flags = 0`, `extra = segment_number`, 500 zero bytes, IEEE CRC-32 at offset 508.
- **Cover record (31,744 B = 62 × 512):** `112 × 112` RGB565 LE (`25,088 B` = 49 exact sectors), then `56 × 56` RGB565 LE (`6,272 B`), then 384 zero pad bytes so both full and half covers begin on 512-byte sector boundaries.
- Slot `n` sits in segment `n / 132` at byte offset `512 + (n % 132) × 31,744`.

## Bookmark table (Stream 2) and shards (`RPBK`)

### Bookmark table (Region 2)

Maps each audiobook (indices `0 .. audiobook_count - 1`) and podcast episode (indices `audiobook_count .. + podcast_track_count - 1`) to its slot in `bookmarks/Bnnnn.BIN`. Rebuilt atomically on rescan; single 512-byte sectors are updated in place on first play.

Each 512-byte sector holds 127 × `u32 bookmark_slot` (`0xFFFFFFFF` = none) and an IEEE CRC-32 over bytes `0..507` at offset 508.

### Bookmark shards (`bookmarks/Bnnnn.BIN`, `RPBK`)

16,896 bytes (33 sectors) per shard (`B0000.BIN`–`B0511.BIN`), reserved lazily outside the segment store so periodic 30-second saves rewrite only one 512-byte sector:

- **Sector 0 (512 B):** `RPBK`, `version = 1`, `flags = 0`, `extra = shard_number`, 500 zero bytes, IEEE CRC-32 at offset 508.
- **Sectors 1–32 (16 KiB):** 512 × 32-byte records (16 per sector). Slot `n` sits in `B{n / 512:04d}.BIN` at byte offset `512 + (n % 512) × 32`.

| Offset | Size | Type | Field |
|---|---|---|---|
| 0 | 8 | `u64` | `item_id` (64-bit FNV-1a path ID of book folder/file or podcast episode) |
| 8 | 8 | `u64` | `chapter_id` (64-bit FNV-1a path ID of current chapter file) |
| 16 | 4 | `u32` | `position_ms` |
| 20 | 2 | `u16` | `chapter` (0-based chapter index) |
| 22 | 1 | `u8` | `flags` (bit 0 = in use, bit 1 = finished) |
| 23 | 5 | `u8[5]` | Reserved (`0`) |
| 28 | 4 | `u32` | IEEE CRC-32 over bytes `0..27` |

## Scan cache (Streams 3 & 4)

Packed stream of variable-length records (max 4,096 B each) written in walk order: `u16 length`, `u8 kind` (`1` track, `2` unreadable), `u8 flags` (bit 0: album artist guessed), `u32 size`, `u32 stamp`, `u32 duration_ms`, `u16 year`, `u8 disc`, `u8 number`, `u8 type` (`0` music, `1` audiobook, `2` podcast), `u8 chapters`, then NUL-terminated UTF-8 strings: `path` and, for a track, `title`, `artist`, `album_artist`, `album` and `genre`.

## Settings (`settings.bin`, `RPST`)

2,048 bytes: two 1,024-byte A/B slots (`0x0000` and `0x0400`). Each save writes the inactive slot with `sequence + 1`; on boot, the newer valid slot wins via `(int32_t)(a - b) > 0`.

| Offset | Size | Type | Field |
|---|---|---|---|
| 0 | 8 | header | `RPST`, `version = 1`, `flags = 0`, `extra = 0` |
| 8 | 4 | `u32` | `sequence` (monotonic, wrap-safe) |
| 12 | 16 | `u8[16]` | Core settings: `brightness`, `screen_timeout`, `gain`, `output`, `start_screen`, `shuffle`, `repeat`, `volume`, `auto_off`, `usb_mode`, `dac_volume`, `orientation`, `language`, `filter`, `balance`, `pad` |
| 28 | 24 | `u8[24]` | `options[]` (`OPTION_*` scalar bytes including `OPTION_THEME` fallback, `OPTION_DEBUG_LOG` and `OPTION_DIAGNOSTICS`; trailing bytes `0`) |
| 52 | 24 | `char[24]` | `theme_name` — active `.rippltheme` stem (NUL-padded; empty = built-in `OPTION_THEME`) |
| 76 | 1 | `u8` | `eq_preset` (`0` = Off, `1` = file) |
| 77 | 3 | `u8[3]` | Padding (`0`) |
| 80 | 64 | `char[64]` | `eq_name` — active `/EQ` preset filename (NUL-padded) |
| 144 | 1 | `u8` | `bt_enabled` (`0` or `1`) |
| 145 | 1 | `u8` | `bt_count` (`0..6`) |
| 146 | 2 | `u8[2]` | Padding (`0`) |
| 148 | 228 | `6 × 38 B` | `bt_devices[6]` — each: `u8 address[6]`, `char name[32]` |
| 376 | 1 | `u8` | `music_all_other` (`1` = unlisted folders scan as Music, `0` = strict whitelist) |
| 377 | 1 | `u8` | `folder_role_count` (`0..32`) |
| 378 | 6 | `u8[6]` | Padding (`0`) |
| 384 | 384 | `32 × 12 B` | `folder_roles[32]` — each: `u64 fnv1a_folder_hash`, `u8 role` (`0` Off, `1` Music, `2` Audiobooks, `3` Podcasts), `u8 pad[3]` |
| 768 | 252 | `u8[252]` | Reserved zero padding |
| 1,020 | 4 | `u32` | IEEE CRC-32 over bytes `0..1,019` |

## Playback (`resume.bin` and `queue.bin`)

### `resume.bin` (`RPRS`)

512 bytes pre-allocated (1 atomic sector; 56 bytes used). Written only on events (track change, pause, seek, queue change, audio output loss, USB, power-off).

| Offset | Size | Type | Field |
|---|---|---|---|
| 0 | 8 | header | `RPRS`, `version = 1`, `flags` (bit 0 = `from_up_next`), `extra = 0` |
| 8 | 4 | `u32` | `manifest_sequence` |
| 12 | 4 | `u32` | `seed` (shuffle permutation seed) |
| 16 | 1 | `u8` | `source_kind` (`BrowseKind`) |
| 17 | 1 | `u8` | `source_group` (`LibrarySection`) |
| 18 | 2 | `u16` | Padding (`0`) |
| 20 | 4 | `u32` | `source_subject` |
| 24 | 4 | `u32` | `source_artist` |
| 28 | 4 | `u32` | `anchor_track` |
| 32 | 4 | `u32` | `cursor_position` |
| 36 | 4 | `u32` | `cursor_album_track` |
| 40 | 8 | `u64` | `track_id` (64-bit FNV-1a path ID) |
| 48 | 4 | `u32` | `position_ms` |
| 52 | 4 | `u32` | IEEE CRC-32 over bytes `0..51` |

### `queue.bin` (`RPQU`)

1,024 bytes pre-allocated (812 bytes used). Replaces `upnext.bin`.

| Offset | Size | Type | Field |
|---|---|---|---|
| 0 | 8 | header | `RPQU`, `version = 1`, `flags = 0`, `extra = count` (`0..100`) |
| 8 | 800 | `u64[100]` | Track path IDs (`0..count-1` active, rest `0`) |
| 808 | 4 | `u32` | IEEE CRC-32 over bytes `0..807` |

## Equaliser fits (`equaliser/map.bin` and `equaliser/Enn.BIN`)

### `equaliser/map.bin` (`RPEM`)

512 bytes pre-allocated (412 bytes used).

| Offset | Size | Type | Field |
|---|---|---|---|
| 0 | 8 | header | `RPEM`, `version = 1`, `flags = 0`, `extra = 100` (slot count) |
| 8 | 400 | `u32[100]` | Curve keys (FNV-1a), one per slot `E00.BIN`–`E99.BIN` (`0` = empty) |
| 408 | 4 | `u32` | IEEE CRC-32 over bytes `0..407` |

### `equaliser/E00.BIN`–`E99.BIN` (`RPEF`)

4,096 bytes per slot, allocated on demand.

| Offset | Size | Type | Field |
|---|---|---|---|
| 0 | 8 | header | `RPEF`, `version = 1`, `flags = 0`, `extra = entry_count` (`0..11`) |
| 8 | 4 | `u32` | `curve_key` (FNV-1a over fit method, target rate and filter specs) |
| 12 | 4 | `u32` | `target_rate` (Hz) |
| 16 | `178 × n` | entries | Each: `u32 rate`, `u16 worst_error_cB`, `u8 stage_count`, `u8` 0, `10 × 17 B` stages (`i32 g`, `i32 a1`, `i32 m1`, `i32 m2`, `u8 band_and_fine`) |
| `16 + 178 × n` | 4 | `u32` | IEEE CRC-32 over all preceding bytes |

## Unified log (`rippl.log`)

Replaces `rescan_times.bin` and `update.bin`.

- **Banner (bytes `0..511`):** 8 lines of 63 ASCII characters + `\n` (`512 B`). Line 0 is `### FFFFFFFF SSSSSSSS CCCCCCCC ################################`, where `FFFFFFFF` is the bitmask of active warnings (bit 0: card full, bit 1: couldn't save bookmark, bit 2: couldn't save settings, bit 3: couldn't save library, bit 4: couldn't save log), `SSSSSSSS` is a session counter, always 0, and `CCCCCCCC` is the IEEE CRC-32 of the 8-byte little-endian pair `(flags, session)`. Lines 1–6 hold human-readable status text (space-padded); line 7 is a `#` border.
- **Log lines (bytes `512+`):** `[YYYY-MM-DD HH:MM:SS] text\n` (or `[0000-00-00 HH:MM:SS]` uptime when the RTC is unset). Always logs errors (capped at 64 entries per session) and card-full events; when **Debug log** is enabled in Diagnostics, also logs rescan and EQ fit timings.

## Theme files (`themes/*.rippltheme`, `RPTH`)

Theme files live in internal storage; built-in themes use the same format embedded into the firmware image at build time. Packed by `tools/theme_pack.py` ([theme format](theme-format.md)):

| Offset | Size | Type | Field |
|---|---|---|---|
| 0 | 8 | header | `RPTH`, `version = 1`, `flags = 0`, `extra = header_bytes` (`48` or `56`) |
| 8 | 4 | `u32` | `head_bytes` (size of checked head: header, tables and icons; ≤ 3,072) |
| 12 | 4 | `u32` | IEEE CRC-32 over checked head bytes `16 .. head_bytes - 1` |
| 16 | … | head | Colour, box, spacing, accent, icon and asset counts, selection box, 24 B id, theme flags (bit 0: dark Cover Flow, bit 1: no Home art, bit 2: Now Playing first), RGB565 colours, 12 B boxes, spacings, layouts, accents, asset table and icon masks |
| `head_bytes` | … | assets | Wallpapers (16-colour, 4 bpp) and compiled scenes, each carrying its own IEEE CRC-32 |
| after the assets | … | names | The names by language code as JSON, `{"en":"Turntable","zh":"唱片机"}`, its size as `u32` and `RPTN`. Only Tide reads them |

Asset kinds:

- `0`: Landscape wallpaper
- `1`: Portrait wallpaper
- `2`: Now Playing scene (flags: bit 0 = own header colours, bit 1 = whole screen, bit 2 = 50 ms smooth redraw, bit 3 = hardware landscape)
- `3`: Home scene
- `4`–`7`: Editor-only scene source and design metadata (ignored by the player)

## Language packs (`languages/*.bin`, `RPLN`)

They live in internal storage, and English and Chinese are built into the firmware image at build time (`tools/lang_pack.py`; max 16,384 bytes):

| Offset | Size | Type | Field |
|---|---|---|---|
| 0 | 8 | header | `RPLN`, `version = 1`, `flags = 0`, `extra = string_count` |
| 8 | 4 | `u32` | `total_size` (total bytes including trailing CRC-32) |
| 12 | `2 × count` | `u16[]` | Offset of each string relative to the end of the offset table |
| `12 + 2 × count` | … | `char[]` | NUL-terminated UTF-8 strings (empty string falls back to English) |
| `total_size - 4` | 4 | `u32` | IEEE CRC-32 over bytes `0 .. total_size - 5` |
