# Settings

Open Settings from Home, or hold ≡ anywhere except on Now Playing. The top of the list holds **Shuffle**, **Repeat**, **Bluetooth**, **Equaliser** and **Sleep timer**; the rest are in five groups. Each row shows its value, and a change applies at once.

## Sound

| Setting | Values |
|---|---|
| Gain | Low, High |
| Output | Auto, 3.5 mm, 4.4 mm. Both jacks share the same DACs, so this picks the volume table. |
| Filter | The DAC's five filters, by name |
| Balance | Up to 12 dB to the left or right, on a slider ([below](#sliders)) |
| DRE | Off, On, On with a lower threshold (the DACs' dynamic range enhancement; changing it restarts the DACs briefly) |
| EQ on 32-bit tracks | Off (default) or On: equalise 32-bit tracks too, rounded to 24 bits ([equaliser](playback.md#equaliser)) |

Volume has 85 steps of 1 dB.

### Sliders

Balance and Brightness open a slider, and each step takes effect while you move it. A step of balance makes the other side 1 dB quieter.

| Button | Does |
|---|---|
| ◁ ▷ | Move; holding stops for a moment at the centre |
| ≡ | Back to the centre (Balance only) |
| ▶ | Save and leave |
| ↩ | Put the old value back and leave |

A USB session puts the old value back too.

## Display

| Setting | Values |
|---|---|
| Theme | Dark (default), Light, High contrast, then up to eight of your own ([themes](themes.md)) |
| Accent colour | The selection bar's colour, on Dark and Light |
| Highlight | Gradient or flat, on themes with a gradient bar |
| Lyrics | On, Off |
| Brightness | 1 to 10, on a slider |
| Screen timeout | |
| Orientation | Landscape, Portrait, Portrait flipped |
| Animations | Normal, Slower (1.5×), Faster (0.6×) |
| Battery percentage | Show or hide the number |
| Portrait status bar | Standard, Large |
| Shuffle and repeat icons | Show them in the status bar |
| Clock | Show the time in the status bar |

**Set as default** keeps a choice in the player itself, one setting at a time: Theme, Language and Orientation have it as their last row, with the default of now beside it, and Brightness has it on ≡. The player uses its defaults when there's no card, or the card's settings are missing or damaged.

Cover Flow keeps its black stage on every theme, with the theme's text colours, or the dark look's on light themes such as Light, Paper, Olive and Cassette Player. The cover panel on Home takes the theme's background.

## Library

| Setting | Values |
|---|---|
| Folders | What each of the card's top-level folders holds: Off, Music, Audiobooks or Podcasts ([library](library.md#music-folders)) |
| Rescan library | Rebuild the library now |
| Cover Flow | 5 or 3 covers |
| Cover Flow order | By album artist or album title |
| Artist albums | List or Cover Flow |

## Buttons

| Setting | Values |
|---|---|
| Volume buttons | *Tap: volume, hold: skip* (default), *Tap: skip, hold: volume*, *Tap: volume, hold: seek* |
| Swap volume buttons | Turns the volume direction around; lists, skips and seeking stay |
| Menu button | ≡ on Now Playing opens Up Next (default) or skips to the next track |
| Power on | Press, or Hold: start only when Power is held for about a second, so a tap in a pocket doesn't start it |

Right after a volume tap, holding the rocker keeps changing the volume in every mode.

## System

| Setting | Values |
|---|---|
| Language | English and 简体中文 built in; other languages as packs (below) |
| Date & time | Set the clock ([clock](#clock)) |
| Daylight saving | Off, Europe, US & Canada, Australia, New Zealand |
| Start screen | Home, Now Playing, or a Music list |
| Auto off | Off, 1, 5 or 10 minutes without a key press (never while music plays or on cable power) |
| USB | Mode, Ask when connected and Always UAC1 ([below](#usb)) |
| Diagnostics | Off or On: shows Diagnostics on Home ([below](#diagnostics)). Without a card it's always there |

### USB

| Setting | Values |
|---|---|
| Mode | Storage or DAC ([USB](usb.md)) |
| Ask when connected | On or Off: ask each time a computer is plugged in |
| Always UAC1 | Off or On: use USB Audio Class 1 for the DAC even on a high-speed port, for computers and devices without USB Audio Class 2 |

Selecting **Ask when connected** or **Always UAC1** switches it on or off.

### Languages

Japanese, Korean, German, French, Spanish, Italian, Portuguese, Dutch, Swedish, Danish, Norwegian, Finnish, Russian, Ukrainian, Polish and Indonesian are packs you install with [Tide](tide.md) or from [Tide for the web](tide-web.md#player). Settings → Language lists the ones on the player. A change applies after a restart. Song, artist and album names are never translated.

### Clock

The player's clock chip keeps time while it's off. Set it in Settings → System → **Date & time**: vol± choose a row, ▶ edits it, ↩ saves. Set the standard (winter) time zone: UTC+01:00 for Berlin even in summer.

**Daylight saving** moves the clock by itself at the right moment. The chip keeps standard time, so Diagnostics → System → Clock is an hour behind the status bar in summer.

### Diagnostics

Diagnostics is hidden until Settings → System → **Diagnostics** is On, or while there's no card the player can read. Its rows are grouped: Audio, Display, Storage, USB, Power, System and Boot.
