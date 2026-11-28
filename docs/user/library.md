# Your music library

Where Rippl looks for music, how it builds the library, and how to control what's in it.

## Putting music on the player

- **microSD card:** FAT32 or exFAT, any folder layout. A card is required: the music and the library live on it.
- **Internal storage** (about 8 GB; the computer shows it as ECHO MINI unless you renamed it) isn't read for music, and the player never writes to it.
- **Playlists:** `.m3u` and `.m3u8` files anywhere on the card appear under Music → Playlists. Entries are matched relative to the playlist, to the card's root, or by their trailing path parts, so absolute Windows paths (as MusicBee writes) work too.
- **Covers:** art inside one of an album's first four tracks (a front cover wins), otherwise a `cover`, `folder`, `front` or `albumart` JPEG or PNG next to the tracks.
- **Ignored:** hidden files and folders, firmware images and other files that aren't music or playlists.

The [formats Rippl plays](playback.md#supported-formats) are listed with playback.

## Building the library

The player scans on the first start, after music changes over USB, and from Settings → Library → **Rescan library**. A rescan reads only new or changed files and keeps your place: the song you were playing comes back paused, and Up Next keeps its songs. Covers whose art didn't change are kept.

Most of a first scan goes to decoding covers. The player is busy until it finishes.

Missing tags fall back sensibly: the file name for the title, the folder name for the album, the artist for the album artist. Tracks of one album where only some name a featured artist still group as one album.

## Music folders

Settings → Library → **Folders** lists the card's top-level folders. ▶ on a folder chooses what it holds: **Off**, **Music**, **Audiobooks** or **Podcasts**. The first row, **New folders**, sets whether a folder without a choice is read as **Music** or **Ignored**. Leaving with Back saves the choices and rebuilds the library. The row shows **All** or a count such as **3 of 5**.

- Music directly in the card's root always stays in the library.
- On a card new to Rippl, folders named `Audiobooks` and `Podcasts` start with those choices ([audiobooks and podcasts](audiobooks-podcasts.md)); every other folder starts as Music.
- Up to 32 folders are listed. The choices are kept by folder name in `/.rippl/settings.bin`, so a renamed folder counts as new.

## Browsing

- **Cover Flow** shows every album by album artist (Settings → Library → Cover Flow order switches to album title), with 5 or 3 covers on screen. Vol± move, ▶ opens the album, holding ▶ adds or removes it from Favourites.
- **Artist albums → Cover Flow** opens an artist, album artist or genre as a Cover Flow of their albums.
- A–Z lists support fast scroll with letter jumps.
