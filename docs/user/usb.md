# USB

Plug the player into a computer and it connects quietly: music keeps playing, no drive appears, and [Tide](tide.md) can reach it to set the clock, rescan, change the mode or a few settings, and start a firmware update. If no computer answers within 2.5 seconds it's a charger, and the player leaves the port alone.

With **Ask when connected** on (the default, under Settings → System → USB), the player also asks what to be:

- **Storage** makes the SD card a drive. It's offered only with a card in.
- **DAC** makes the player a sound card.
- **Update firmware** restarts it into rippl-boot's recovery drive ([install](install.md#install-or-update-rippl)).

With a card in, the saved **Mode** is taken after 5 seconds without a key press; without one the question waits. Back closes it, and the player stays connected and charging. With **Ask when connected** off, the saved mode starts at once, or without a card the player just stays connected. After Storage or DAC ends, the player goes back to being connected.

## Storage

1. Connect the player. Two drives appear: internal storage and the SD card.
2. Copy music to either.
3. **Eject both drives before you unplug.** Unplugging first can lose the last changes, and the player warns you.
4. If music changed, the player rescans by itself. Copying other files doesn't trigger a rescan.

During a long copy the screen goes dark after 30 seconds; any button lights it again. If the drives drop off while the cable stays in, the player reconnects by itself.

macOS leaves `._` files beside what it copies; Rippl ignores them, and `dot_clean` removes them.

### USB errors

Diagnostics → USB → **USB errors** shows what went wrong in the last session, or *None*:

| Code | Meaning |
|---|---|
| `E1/2` | Commands that failed on internal storage / the SD card |
| `r3` | SD card transfers that failed and were retried |
| `i1` | Times the card had to be started again |
| `s4:A208` | The card controller's step and status at the last failure |
| `b1` | Times the computer reset a working connection |
| `v2` | Moments the cable's power reading dropped briefly |
| `FS` / `fs` | The link fell from high speed to full speed this session / an earlier one |

## DAC

The player becomes a sound card: the computer's or phone's audio plays through the player's headphone outputs. No driver is needed on Windows 10 and later, macOS, Linux, Android or iOS (phones need an adapter that passes data).

| Port | Formats | USB |
|---|---|---|
| High speed | 16, 24 or 32-bit, 44.1–384 kHz | Audio Class 2.0; Windows 10 1703 or later |
| Full speed, or **Always UAC1** on | 16-bit at 44.1–96 kHz, 24-bit at 44.1 or 48 kHz | Audio Class 1.0 |

The player picks Audio Class 2.0 on a high-speed port and Audio Class 1.0 on a full-speed one. Settings → System → USB → **Always UAC1** always uses Audio Class 1.0, for computers and phones that don't handle 2.0.

1. Set USB → Mode to DAC (or pick it when asked), and plug in. The player shows the sample rate and bit depth.
2. On the computer, choose Rippl as the sound output.
3. Set the volume on the computer, the player, or both. DAC mode has its own remembered volume, starting at 60 of 85. Start low.
4. The player's buttons act like a headset's: ▶ play/pause, holding vol± next/previous, ≡ next when Menu button is set to Next track.
5. Unplug when done, or hold ↩ for a second to go back to the player's own music.

The volume is applied in software while in DAC mode. Music on the player stops and the drives don't appear: switch back to Storage to copy music.

With Audio Class 2.0 the player keeps its clock in step with the computer's through a feedback endpoint. With Audio Class 1.0 it occasionally drops or repeats a sample instead, up to a few hundred a minute in short bursts, which is normal.

Hold ≡ to show the stream counters; hold again to hide them. `mis` (packets that never arrived) and `rst` (restarts) should stay at 000 while music plays; if `mis` rises, please report the panel. The other counters are `drp` dropped, `rep` repeated, `sta` starts, `stp` stops, `fmt` format changes, `try` retries, `ctl` control requests, `slt` wrong slot and `irq` late interrupts; `loss` shows the last and longest loss and `gap` the gap in µs. A counter past 999 starts again at 000 with an upper-case first letter.
