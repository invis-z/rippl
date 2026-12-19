# Troubleshooting

What to do when something doesn't work, and what to include in a report.

## A file doesn't play or load

`/.rippl/rippl.log` on the card lists each file the player couldn't open or use, one line each: the time, what went wrong ("can't play this format", "path too long", "can't use the preset (line 4)") and the path. Files that are allowed to be missing, such as lyrics and cover images, aren't listed. A session writes at most 64 lines. The log is never cleared; delete it to empty it.

## The install doesn't take

Rippl is installed through rippl-boot's recovery drive `RIPPLBOOT` ([install](install.md#install-or-update-rippl)). After a failed install, `FAILED.TXT` on that drive says why.

1. Check the hash of `RIPPL.UF2` against its `SHA256SUMS.txt` line, or rebuild it.
2. Copy it again.

Copying an image to Rippl's own drive installs nothing: Rippl has no updater of its own.

## The player doesn't start

- **It restarts into rippl-boot's recovery:** Rippl does that when it wasn't started by rippl-boot, or when its image doesn't match the slot it was started from. Install `RIPPL.UF2` again.
- **After an install:** press the RST hole once and start it. Then turn on Diagnostics ([settings](settings.md#diagnostics)) and photograph Diagnostics → Boot.
- **Not at all:** hold Menu at power-on for rippl-boot's recovery. If that doesn't come up either, the chip's maskrom can repair rippl-boot ([recovery](../development/recovery.md)).

## "Started from backup"

rippl-boot keeps two copies of the firmware. When copy A can't start, it starts copy B, and Rippl says so for 10 seconds (any key closes it). The player works normally from copy B. To repair copy A, hold Menu while switching the player on: rippl-boot's recovery copies the good copy over the damaged one when it starts.

| Error | Copy A was |
|---|---|
| 1 | missing from rippl-boot's layout |
| 2 | unreadable |
| 3 | not a valid image (header) |
| 4 | damaged (CRC mismatch) |

If the notice comes back after a repair, the storage may be failing: copy off what you want to keep.

## A STALL or FAULT screen

White text on black with PC and LR lines: photograph it, then press RST rather than holding Power. RST keeps the player's memory, so Diagnostics → Boot → Last start and Last stack still show what stopped; holding Power on battery wipes it.

## Reporting a problem

Include what you did, your FiiO version before installing, and these Diagnostics lines: System → Firmware, the Boot rows, and USB → Last USB and USB errors. A photo of the screen helps.
