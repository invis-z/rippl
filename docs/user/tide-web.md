# Tide for the web

A page in the browser that sets up the player and its card, and makes themes:

| Page | What it does |
|---|---|
| [Player](#player) | Puts languages and themes on the player and sets its clock |
| [Card](#card) | Makes covers and fits EQ presets on the player's card |
| [Theme editor](#theme-editor) | Makes a theme, with a preview drawn by the player's own code |

It doesn't build the library, set folder roles, list bookmarks or update the firmware; [Tide](tide.md) does.

Build the page from the source ([building](../development/building.md#tide-for-the-web)) and open `build/web/tide-web/index.html` in a browser. It needs an internet connection, but your files stay on your computer.

## Player

This works in Chrome, Edge and other browsers built on Chromium, on a computer. Connect the player with a data cable, leave it on, then press **Connect** and choose it. On Linux, add [Tide's rule](tide.md#connect-the-player) first.

- **Set the clock** gives the player this computer's time and time zone.
- Switch on the languages and themes you want on the player, switch off the others, then press **Apply**. A new language needs a restart of the player. **Add a theme file** takes a `.rippltheme` of your own. Themes get their names in the languages on the player.

While the player is a drive or a sound card, only the clock can be set: eject the card, or hold ↩ on the player for a second, then connect again. If it's unplugged while files are being written, its languages and themes are gone, and you can apply them again.

This hasn't been tried with a real player yet.

## Card

This too needs Chrome, Edge or another browser built on Chromium, on a computer. Put the card in the computer, or set the player to Storage, then press **Choose the card** and pick its drive. The player must have used the card once before. Eject it when you're done.

- **Covers** makes the covers the player's library doesn't have yet, which is most of the work of a first scan. Let the player scan the card first. Once it says "Finding covers" you can cancel it, and make them here instead. Covers the player already has stay as they are. Stopped halfway, the ones made so far are kept.
- **EQ presets** works out each preset in the card's `EQ` folder for every sample rate, as [Tide](tide.md) does and more closely than the player does itself. A preset takes 2 to 10 seconds, and only new or changed ones are done.

This hasn't been tried with a player's card yet.

## Theme editor

### Starting

**New** starts an empty theme. **Open** has Rippl's own themes to start from, and takes a theme's `.toml` with its pictures and scenes, as files, a folder or a `.zip`; you can also drop them on the page. Undo goes back to the theme you had before. A finished `.rippltheme` can be looked at, but not changed.

The theme you're working on is kept in the browser, so it's still there when you come back.

- **Save source** saves the `.toml`, as a `.zip` when the theme has pictures or scenes of its own. Keep it: it's what you edit later.
- **Send to player** puts the theme on a [connected player](#player). It replaces a theme with the same **Id**, set under **Theme**.
- **Download theme** saves the `.rippltheme` for the player ([using a theme file](themes.md#using-a-theme-file)).

### The preview

| Control | What it does |
|---|---|
| Landscape, Portrait, Both | Which way up |
| Real size, Large | As big as on the player, or as big as fits. Large keeps a real-size copy in the corner: check there that your theme can still be read |
| Ruler | Your monitor's size in inches, which Real size needs to be right |
| Screen, Accent | What the player shows |
| Battery | Normal, low or charging. Clicking the Low battery or Charging colour picks it for you |
| The bar below the screen | Position, song, shuffle, repeat, skipping, pause and volume, on Now Playing and Home. **Nothing playing** in the list of songs shows both without one. A song that plays to its end gives way to the next; dragged to its end, it stays there so you can see how that looks |

The preview has no sound, so `loudness` in a scene shows a made-up beat there.

The strips of buttons are the player's: the volume rocker, play, menu and back. Landscape has its strip below the screen, and portrait to its right, where the top end of the rocker is the louder one. They work as on the player, held down too, and either strip works both screens. Power is left out.

The button at the top says **Ready**, or what's wrong: text that's hard to read, or a theme too big for the player. It also shows how much room is left.

### Sections

| Section | What's there |
|---|---|
| Theme | Name, its id and names in other languages, author, description, and choices for Home and Cover Flow |
| Colours | The 16 colours, shown as the player shows them. Start from three colours or a picture, and the others are worked out so they're easy to read |
| Accents | Up to eight colour choices for the selected row |
| Boxes | The selected row, header, toast, scrollbar and progress bar: shading, border, corners |
| Spacing | Row height and margins |
| Layout | Where the parts of the standard Now Playing go |
| Wallpaper | A picture behind the lists, for each way up |
| Icons | Drawn pixel by pixel, or read from a picture |
| Scenes | Your own Now Playing or Home |
| Source | The `.toml` itself |

The round arrow beside a value goes back to the player's own.

### Placing things

In Layout and Scenes, drag a part to move it and its handles to resize it.

- It snaps to other parts, the edges and the middle. Hold Ctrl (⌘ on a Mac) to place it freely.
- The arrow keys move it by a pixel, with Shift by ten.
- Hold Alt and point at another part to measure the distance.
- Click again to reach what's underneath.

### Scenes

A scene is a script that draws the whole screen ([language](../reference/theme-format.md#scenes)). Start a simple one or take one of Rippl's, then change it on the preview, in the script, or both: selecting a shape selects its line, and the other way round.

- **Add** puts a new shape after the selected one.
- **Several shapes:** Shift and click adds a shape to the selection or takes it away. Drag one, or use the arrow keys, to move them all. **Group** (Ctrl+G) keeps them together: a click then selects them all, and another click one of them. The group is a note behind each shape in the script, `// @Name`. Ctrl+Shift+G ungroups.
- **Copy, cut and paste** with Ctrl+C, Ctrl+X and Ctrl+V, also into the other scene or another theme, with the colours and values the shapes need. Ctrl+D duplicates and Delete removes. On a Mac, use ⌘.
- **Loudness bars** in **Add** are six sticks that show how loud the music was in the last half second.
- **Follows**, the button in a number, makes it follow the song's position, the loudness, the volume, or whether the music plays, between a smallest and a largest value. A turning cover's or a spoke's angle can turn while the music plays. **Nothing** makes it a plain number again. A colour can be another one when paused. The script gets the sum for it; one you wrote differently stays as it is.
- **The header's colours** can be set for a scene that isn't on the whole screen.
- **Measured from** says what a shape's position counts from: an edge, the middle, or a name in the script. The shape stays where it is when you change it. Shapes measured from the right or bottom edge keep their distance to it in both orientations.
- **Move together** moves what the shape is measured from, and with it everything else measured from the same place.
- Shapes drawn in a loop move together.
- When a script gives two values, as in `wide ? 20 : 8`, only the one for the screen you're changing is touched.
- A position the script works out, such as a clock hand's, can't be dragged. Change it in the script.
