# Themes

A theme sets Rippl's colours, the shape of its rows and bars, its spacing, and optionally a wallpaper, icons and its own Home and Now Playing screens. Three themes (`Dark`, `Light`, and `High contrast`) are built in under Settings → Display → Theme. Additional themes (such as `Fjord`, `Dusk`, `Neon`, `Phosphor`, `Paper`, `Olive`, and custom themes) are `.rippltheme` files you install.

## Using a theme file

1. Connect the player and add the `.rippltheme` file with [Tide](tide.md) or from [Tide for the web](tide-web.md#player).
2. On the player, pick it in Settings → Display → Theme. Theme files come after the built-in themes.

- The list shows up to 8 theme files, each under the name its author gave it. Renaming the file changes nothing.
- A theme can have names in several languages, as Rippl's own do. The player shows the one for its language, or else the English one.
- The player knows a theme by its id. One with the same id takes the place of the old one, even when its name is new.
- Accent colour lists the theme's own accents, and is hidden when it has none.
- If the file is removed or damaged, the player goes back to the built-in theme used last.

## Face themes

Mixtape, Turntable and Cassette Player are theme files that draw their own Now Playing screen, over the whole screen. They aren't in the image: the build packs them into `build/host/themes`. Install the ones you want with Tide. Any other theme shows the standard Now Playing.

## Making a theme

[Tide for the web](tide-web.md) is the easiest way. A theme can also be written as TOML by hand and packed with `tools/theme_pack.py`; the format is in the [theme format reference](../reference/theme-format.md).

## Sharing a theme

The `.rippltheme` file is the whole theme. Send it to anyone; they install it with Tide.

To let others change it, send its `.toml` source too.
