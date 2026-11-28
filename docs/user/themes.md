# Themes

A theme sets Rippl's colours, the shape of its rows and bars, its spacing, and optionally a wallpaper, icons and its own Home and Now Playing screens. Three themes (`Dark`, `Light`, and `High contrast`) are built in under Settings → Display → Theme. Additional themes (such as `Fjord`, `Dusk`, `Neon`, `Phosphor`, `Paper`, `Olive`, and custom themes) load as `.rippltheme` files from the player's internal drive.

## Using a theme file

1. Make a folder called `Themes` at the top of the player's internal drive.
2. Copy the `.rippltheme` file into it, or let [Tide](tide.md) do it: `tide themes E: install turntable.rippltheme`.
3. On the player, pick it in Settings → Display → Theme. Theme files come after the built-in themes.

- The list shows up to 8 theme files, each under its file name. Rename the file to rename the theme.
- A name may be 1 to 23 bytes long. Longer names are skipped.
- Accent colour lists the theme's own accents, and is hidden when it has none.
- If the file is deleted or damaged, the player goes back to the built-in theme used last.
- Keep the file in `Themes` while it's worn: after USB or a rescan the player reads its wallpaper from it again.

`tide themes E:` lists the themes on the drive, and `tide themes E: remove NAME` removes one.

## Face themes

Cassette, Turntable and Tape Window are theme files that draw their own Now Playing screen, over the whole screen. They aren't in the image: the build packs them into `build/host/themes`. Copy the ones you want into `Themes` on the player's internal drive. Any other theme shows the standard Now Playing.

## Making a theme

A theme is written as TOML and packed with `tools/theme_pack.py`. The format is in the [theme format reference](../reference/theme-format.md).

## Sharing a theme

The `.rippltheme` file is the whole theme. Send it to anyone; they copy it into `Themes` on their player's internal drive.

To let others change it, send its `.toml` source too.
