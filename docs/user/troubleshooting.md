# Troubleshooting

What to do when something doesn't work, and what to include in a report.

## The install doesn't take

If "Updating" flashes for under a second and FiiO's firmware comes back:

1. Copy the file again and check its hash on the player's drive.
2. Make sure it's the only `HIFIECnn.IMG` at the top level.

If it keeps failing, the only other way in is maskrom ([recovery](../development/recovery.md)).

## Going back to FiiO is refused

"isn't a valid image for this player": check that you copied FiiO's `HIFIECnn.IMG`, not `MINIVnnn.IMG`, and that it's unchanged.

## The player doesn't start

- **After an update:** press the RST hole once and start it. Then photograph Diagnostics → Last update, Last start and Boot hold.
- **Not at all:** the chip's maskrom mode can write FiiO's firmware back over USB ([recovery](../development/recovery.md)).

## A STALL or FAULT screen

White text on black with PC and LR lines: photograph it, then press RST rather than holding Power. RST keeps the player's memory, so Diagnostics → Last start and Last stack still show what stopped; holding Power on battery wipes it.

## Reporting a problem

Include what you did, your FiiO version before installing, and these Diagnostics lines: Firmware, Last start, Last step, Last stack, Last USB, USB errors and Last update. A photo of the screen helps.
