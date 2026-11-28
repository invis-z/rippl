# Playback

Now Playing, the queue, lyrics, the equaliser and the formats Rippl plays.

## Supported formats

| Format | Extension | Sample rates | Bit depth | Notes |
|---|---|---|---|---|
| FLAC | `.flac` | 8–192 kHz | up to 24-bit | Blocks up to 16,384 samples |
| ALAC | `.m4a` | 8–192 kHz | up to 24-bit | Mono and stereo |
| WAV | `.wav` | 8–192 kHz | up to 32-bit | 32-bit goes to the DAC whole |
| MP3 | `.mp3` | 8–48 kHz | — | Gapless with a LAME tag |
| AAC | `.m4a` | 8–48 kHz | — | AAC-LC, mono and stereo; HE-AAC is refused |
| Opus | `.opus` | 48 kHz | — | Mono and stereo, packets up to 60 ms |
| QOA | `.qoa` | 8–48 kHz | 16-bit | Names come from the path; QOA has no tags |

- Files at 8–32 kHz are raised 2, 3, 4 or 6 times, to 44.1, 48 or 96 kHz, by drawing straight lines between their samples.
- `.m4b` audiobooks play as AAC or ALAC, with chapters ([audiobooks and podcasts](audiobooks-podcasts.md)).
- APE, WMA, DSF, DFF and Ogg Vorbis appear in the library but don't play; Rippl says so. WebM isn't supported: `ffmpeg -i in.webm -c copy out.opus` turns WebM with Opus audio into a file Rippl plays.
- AAC, Opus, and FLAC and ALAC above 96 kHz run the second processor at full speed, which may cost some battery.

Playback is gapless. MP3 needs the LAME tag that LAME and ffmpeg write; without one a short gap remains.

## Now Playing

Now Playing shows the cover, title, artist and album, the format and the progress. Hold ▶ to seek (vol± move, ▶ jumps there, ↩ cancels). Playback resumes, paused, where it left off after power-off.

Settings → Display → **Now Playing** picks a face:

| Face | Looks like |
|---|---|
| **Standard** | The default, in the theme's colours |
| **Cassette** | A tape deck with turning reels; the tape across the head is the song's progress |
| **VU meters** | Needle dials; the needles are for show and don't follow the music |
| **Turntable** | A record that turns, with the cover as its label, and a tonearm that moves with the song |
| **LCD deck** | Big 7-segment digits with a spectrum, also for show |

Faces fill the whole screen in their own colours and move only while a track plays.

## Queue and modes

- **Shuffle:** Off, Songs or Albums. **Repeat:** Off, One or All. Both are at the top of Settings.
- **Up Next:** hold ▶ on a song for **Play Next** or **Add to Up Next**; ≡ on Now Playing opens the queue. It holds up to 100 songs and survives power-off and rescans.
- **Sleep timer** is at the top of Settings.

## Lyrics

Put a `.lrc` file next to a song with the same name (`01 Come Together.flac` and `01 Come Together.lrc`). Now Playing on the Standard face shows it: in landscape in place of the artist and album lines, in portrait in place of the cover.

- Synced lyrics (`[mm:ss.xx]` lines) scroll with the song, with the current line in bold. Lines with several times and `[offset:]` work; word times are skipped.
- Plain lyrics move down the song as it plays.
- The file must be UTF-8. At most 3 KB of text and 160 lines are read. Lyrics inside music files aren't read.
- Settings → Display → **Lyrics** turns them off.

## Equaliser

The equaliser has FiiO's presets (Retro, Bass, Heavy, Pop, Jazz and Unique), a 7-band **Custom** equaliser and presets from files. Put up to eight `.txt` presets in an `EQ` folder on the card, in Equalizer APO's parametric format; AutoEQ's `ParametricEQ.txt` works as it is (a `Preamp:` line and up to ten `PK`, `LSC` or `HSC` filters, gain ±12 dB, Q 0.1–10).

Open it from Settings → Equaliser or by holding ≡ on Now Playing. Moving through the list plays each preset; ▶ or ↩ keeps the one you're on. A file the player can't use stays in the list and says why. ▶ on **Custom** opens its bands, 63 Hz to 16 kHz: vol± choose a band, ▶ adjusts it by up to ±12 dB, holding ▶ sets it back to 0 dB.

The player remembers the preset, and a file preset by its file name. It applies to Bluetooth too. It's off for 176.4 kHz and above, for 32-bit tracks and in USB DAC mode. Turning it on mid-track restarts the second processor, so the music pauses for a moment.
