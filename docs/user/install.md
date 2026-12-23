# Installing Rippl

How to put Rippl on an Echo Mini, keep it up to date, and go back to FiiO's firmware.

> **Use it at your own risk.** Rippl comes with no warranty (see [LICENSE](../../LICENSE)). Replacing a player's boot loader and firmware can leave it unable to start. Read [known issues](known-issues.md) first.

> **Tested on one player.** The install below and Rippl's start under rippl-boot have run on one player ([device testing](../development/device-testing.md#what-has-been-tested)).

## Supported players

| Player | FiiO update file | Supported |
|---|---|---|
| Echo Mini 8 GB | `HIFIECnn.IMG` | Yes |
| Echo Mini 512 MB | `MINIVnnn.IMG` | No |

FiiO's Settings → About shows the player's FiiO version.

## How Rippl starts

Rippl doesn't start from FiiO's boot loader. It runs only under [rippl-boot](https://github.com/invis-z/rippl-boot), a separate boot loader with its own USB recovery. rippl-boot keeps two copies of the firmware, Slot A and Slot B, and starts Slot B if Slot A is damaged. Its recovery installs firmware from a UF2 file copied to a drive named `RIPPLBOOT`.

If Rippl finds it wasn't started by rippl-boot, or that its image doesn't match the slot it was started from, it restarts into rippl-boot's recovery.

## Firmware files

| File | What it is |
|---|---|
| `RIPPL.UF2` | The firmware for rippl-boot's recovery drive. This is the file you install. |
| `rippl.rbfw` | The same image without the UF2 wrapping, for developers |

Releases don't carry the firmware yet; until they do, build it ([building](../development/building.md)). Check a downloaded file against its `SHA256SUMS.txt` line before installing:

```sh
shasum -a 256 RIPPL.UF2          # macOS, Linux
Get-FileHash RIPPL.UF2           # Windows PowerShell
```

## Before you install

1. Copy anything you want to keep off the player's internal storage. Rippl uses that space for itself: it's no longer a drive, and **every file on it is lost**.
2. Charge the battery.

## Install rippl-boot

A player with FiiO's firmware needs rippl-boot once. The install goes through the chip's maskrom, and the only way into maskrom from FiiO's firmware is FiiO's own recovery mode: it writes a small image into the firmware slots that drops into maskrom when FiiO's loader starts it. After the install FiiO's loader is gone, and so is its recovery mode.

### What you need

| File | From |
|---|---|
| `MASKROM.IMG`, `ramrun_dryrun.bin`, `ramrun.bin`, `recovery_8gb.uf2`, `bootloader_8gb.uf2` | A [rippl-boot](https://github.com/invis-z/rippl-boot) build (`build/device/`) |
| `tools/maskrom_repair.py` | rippl-boot, with Python and `pyusb` as its README describes |
| `RIPPL.UF2` | A Rippl build ([firmware files](#firmware-files)) |
| `rkdeveloptool`, patched for the Echo Mini | Built once, below |

Also a data USB cable in a port on the computer itself, not a hub, and a paperclip for the RST hole.

### 1. Build the patched rkdeveloptool (once)

The upstream tool needs three changes for the Echo Mini: a 5000 ms command timeout, 32 sectors per transfer, and detection of recovery mode by its USB ID `2207:262d`, which it then lists as `Maskrom`. `tools/patch_rkdeveloptool.py` makes them, prints `ok: Echo Mini changes applied`, and refuses a source it doesn't recognise or one already patched. Never use another build: the upstream tool doesn't know this device.

#### Linux

```sh
sudo apt install libusb-1.0-0-dev autoconf automake pkg-config g++
mkdir -p external && cd external
git clone https://github.com/rockchip-linux/rkdeveloptool.git
cd rkdeveloptool
git checkout 304f073752fd25c854e1bcf05d8e7f925b1f4e14
python3 ../../tools/patch_rkdeveloptool.py .
autoreconf -fi && ./configure && make AM_CPPFLAGS='-Wall -Wextra -Wreturn-type -fno-strict-aliasing -D_FILE_OFFSET_BITS=64 -D_LARGE_FILE $(LIBUSB1_CFLAGS)'
./rkdeveloptool -v
```

#### Windows

In an MSYS2 CLANG64 shell with the packages from [building](../development/building.md#windows) plus `mingw-w64-clang-x86_64-autotools`, `mingw-w64-clang-x86_64-libusb` and `git`, from the repository's folder:

```sh
mkdir -p external && cd external
git clone https://github.com/rockchip-linux/rkdeveloptool.git
cd rkdeveloptool
git checkout 304f073752fd25c854e1bcf05d8e7f925b1f4e14
python ../../tools/patch_rkdeveloptool.py .
autoreconf -fi
mkdir -p build-clang64 && cd build-clang64
../configure --prefix=/clang64
make AM_CPPFLAGS='-Wall -Wextra -Wreturn-type -fno-strict-aliasing -D_FILE_OFFSET_BITS=64 -D_LARGE_FILE $(LIBUSB1_CFLAGS)'
./rkdeveloptool -v
```

The `make` lines drop upstream's `-Werror`, as MSYS2's own package does. The tool prints `rkdeveloptool ver 1.32` and needs `C:\msys64\clang64\bin` on the PATH.

#### macOS

```sh
brew install libusb automake autoconf pkgconf
mkdir -p external && cd external
git clone https://github.com/rockchip-linux/rkdeveloptool.git
cd rkdeveloptool
git checkout 304f073752fd25c854e1bcf05d8e7f925b1f4e14
python3 ../../tools/patch_rkdeveloptool.py .
./autogen.sh && ./configure && make CXXFLAGS="-g -O2 -Wno-vla-cxx-extension"
./rkdeveloptool -v
```

Apple clang rejects two run-time-sized arrays in upstream `main.cpp` without that flag.

### 2. Enter FiiO's recovery mode

1. Unplug USB and press the **RST** hole so the player is fully off. Don't use Power.
2. Hold **◀**.
3. Still holding, plug the cable in. Let go after 2–3 seconds. The screen stays black.

FiiO's recovery mode is USB `2207:262d` with `bcdUSB` 2.01; the chip's maskrom has the same ID with `bcdUSB` 2.00.

**Windows only, once per computer:** Windows lists `USB\VID_2207&PID_262D` without a driver. Run [Zadig](https://github.com/pbatard/libwdi/releases), choose Options → List All Devices, pick the entry whose USB ID reads `2207` `262D` (check both numbers: replacing another device's driver breaks it), set WinUSB and click Install Driver.

### 3. Put the maskrom image in both slots

```sh
./rkdeveloptool ld
./rkdeveloptool td
```

Continue only if `ld` shows `Maskrom` and `td` says `Test Device OK.` Then:

```sh
./rkdeveloptool wl 0 MASKROM.IMG
./rkdeveloptool wl 69632 MASKROM.IMG
./rkdeveloptool rd
```

FiiO's loader starts `MASKROM.IMG`, which drops into the chip's maskrom. From now until the install finishes, every start lands in maskrom, so a step that stops partway can simply be run again.

### 4. Check without writing

```sh
python3 tools/maskrom_repair.py --ramrun ramrun_dryrun.bin --backup-bootarea BOOTAREA.BIN --uf2 RIPPL.UF2 --uf2 recovery_8gb.uf2 --uf2 bootloader_8gb.uf2
```

This saves FiiO's boot area to `BOOTAREA.BIN` and checks every image with nothing written; each one ends in `DRY-RUN OK`. Keep `BOOTAREA.BIN`: it is the only way back to FiiO's boot loader.

### 5. Install

```sh
python3 tools/maskrom_repair.py --ramrun ramrun.bin --uf2 RIPPL.UF2 --uf2 recovery_8gb.uf2 --uf2 bootloader_8gb.uf2 --yes
```

`--yes` skips the question about a backup, which step 4 took. RAM-run writes Rippl into Slot A and Slot B and lays out the slots and the volume on the first install, keeping the existing volume and its files. Then it writes rippl-boot's recovery, and the ID block last. Any `E:` line stops it without a restart; otherwise the player restarts into Rippl.

FiiO's own updater can't install Rippl, and neither can EchoPod.

## Install or update Rippl

1. Enter rippl-boot's recovery: hold Menu while switching the player on, then press ◀ in the recovery menu for USB UF2 recovery (key names follow rippl-boot's README). With Rippl running and **Ask when connected** on, choosing *Update firmware* when you plug in does the same.
2. Connect the player. A drive named `RIPPLBOOT` appears.
3. Copy `RIPPL.UF2` to it.
4. Wait for recovery to finish. It writes one slot, checks it, copies it to the other slot and checks that too.
5. Press Power to restart into Rippl.

If the install fails, the drive shows a `FAILED.TXT` that says why. rippl-boot's README covers its recovery in full.

Copying `RIPPL.IMG`, `HIFIECnn.IMG` or `ECHOMINI.IMG` to Rippl's own drive no longer installs anything: Rippl has no updater of its own.

## Go back to FiiO's firmware

1. Enter the chip's maskrom: hold Power with ◀, ▶ or Play while switching on with USB connected, or press Play in rippl-boot's recovery menu.
2. Put FiiO's boot area back:

   ```sh
   python3 tools/maskrom_repair.py --revert-bootarea BOOTAREA.BIN
   ```

   This restores FiiO's ID block only. The firmware slots still hold Rippl, which FiiO's loader can't start.
3. FiiO's loader, and with it FiiO's recovery mode, is back. Enter it ([step 2 above](#2-enter-fiios-recovery-mode)) and write FiiO's firmware image for the **8 GB** model (`HIFIECnn.IMG`):

   ```sh
   ./rkdeveloptool ld
   ./rkdeveloptool td
   ./rkdeveloptool wl 0 HIFIECnn.IMG
   ./rkdeveloptool rd
   ```

   `wl` writes 32 MiB and prints about 2,000 progress lines up to 100 %. Don't unplug or let the computer sleep until it finishes.
4. The player starts FiiO's firmware. If it stays black, unplug, press RST, then press Power.

rippl-boot's recovery copies and records stay in boot0 and Rippl's default settings in boot1; FiiO's firmware doesn't use either.

## Using rkdeveloptool safely

- Never run `db`: it's a maskrom command, FiiO's recovery mode is FiiO's loader, and it can wedge USB. Write only `MASKROM.IMG` or a whole FiiO image: no `ul`, `ef`, `wlx`, unpacked parts or RKAF tools.
- If a command fails or hangs for more than about a minute, press Ctrl+C, unplug, press RST, enter recovery mode again and start over from `ld`.

| Symptom | Try |
|---|---|
| Nothing with `2207:262d` appears | Repeat step 2 with a data cable in a port on the computer |
| `ld` says `Loader`, not `Maskrom` | The patch didn't apply; rebuild the tool |
| `ld` lists nothing on Windows | Bind the device to WinUSB with Zadig |
| `td` hangs or times out | Unplug, press RST and start again; on Linux, disable USB autosuspend |
