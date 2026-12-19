# USB recovery

How to get a player that doesn't start back to a working state.

A player with Rippl runs [rippl-boot](https://github.com/invis-z/rippl-boot), and its recovery is rippl-boot's. FiiO's recovery mode belongs to FiiO's boot loader, which the install replaces, so it no longer exists on the player; installing uses it once ([install](../user/install.md#install-rippl-boot)).

| Way in | What it does |
|---|---|
| Hold Menu at power-on | rippl-boot's recovery menu. ◀ starts USB UF2 recovery (the `RIPPLBOOT` drive), Play jumps to the chip's maskrom, Power restarts |
| Rippl's own request | Rippl writes `0xFFFF5255` to PMU register `0x5002004C` and restarts when it wasn't started by rippl-boot or its image doesn't match its slot; rippl-boot then starts its recovery |
| Power with ◀, ▶ or Play at power-on, USB connected | Straight to the chip's maskrom (USB `2207:262d`) |

In USB UF2 recovery, copy `RIPPL.UF2` to `RIPPLBOOT` to reinstall Rippl ([install](../user/install.md#install-or-update-rippl)). From maskrom, rippl-boot's `tools/maskrom_repair.py` repairs rippl-boot, streams UF2 files (`--uf2`, including `RIPPL.UF2`) and puts back a saved FiiO boot area (`--revert-bootarea`). Key names, timeouts and the maskrom tools are in [rippl-boot's README](https://github.com/invis-z/rippl-boot); follow it rather than this page.
