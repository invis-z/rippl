# Credits

Rippl is licensed under GPL-3.0-or-later ([LICENSE](LICENSE)). It builds on the work of others:

- **[EchoPod](https://github.com/BasilSkyWalk/echopod)** by BasilSkyWalk (GPL-3.0-or-later): the firmware Rippl is forked from, at EchoPod 0.12.0.
- **[ReChord](https://github.com/brnomt/ReChord)** (GPL-3.0): the community research into the Echo Mini's hardware. Its notes, drivers, debrick guide and its copy of Rockchip's RKNanoD SDK are where most of the hardware knowledge in [docs/reference/hardware.md](docs/reference/hardware.md), and values such as the panel and DAC set-up, come from.
- **The livetrack.club Echo Mini debrick guide**, on which the maskrom recovery steps build.
- **[libmad](https://codeberg.org/tenacityteam/libmad)** 0.16.4, by Underbit Technologies and the Tenacity team (GPL-2.0-or-later): the MP3 decoder on the player (`third_party/libmad`).
- **[Apple Lossless Audio Codec](https://github.com/macosforge/alac)** by Apple (Apache-2.0): Rippl's own ALAC decoder (`src/codec/alac.c`) follows its reference decoder's algorithm; no Apple code is included.
- **[FAAD2](https://github.com/knik0/faad2)** 2.11.4, by M. Bakker, Nero AG and the FAAD2 contributors (GPL-2.0-or-later): the AAC decoder on the player and in the simulator (`third_party/faad2`, built fixed-point and AAC-LC only).
- **[Opus](https://opus-codec.org)** 1.6.1, by the Xiph.Org Foundation, Skype, Octasic, Jean-Marc Valin, Timothy B. Terriberry, CSIRO, Gregory Maxwell, Mark Borgerding and Erik de Castro Lopo (BSD-3-Clause): the Opus decoder on the player and in the simulator (`third_party/opus`, built fixed-point, decoder only).
- **[QOA](https://github.com/phoboslab/qoa)** by Dominic Szablewski (MIT): the QOA decoder on the player and in the simulator (`third_party/qoa`, the reference implementation, with `src/codec/qoa.c` as a streaming adapter; `tools/qoa_fixture.py` follows its encoder for the test fixtures).
- **[TinyUSB](https://github.com/hathach/tinyusb)** 0.21.0, by hathach (tinyusb.org) and the TinyUSB contributors (MIT): the USB device stack and mass storage class of USB storage mode on the player (`third_party/tinyusb`, the device stack, mass storage class and DWC2 driver only).
- **[toml-patch](https://github.com/DecimalTurn/toml-patch)** 3.3.6, by Tim Hall and Martin Leduc (MIT): changing a theme's source without losing its comments, in the theme editor (`third_party/toml-patch`).
- **[music-metadata](https://github.com/Borewit/music-metadata)** 13.6.7 and the parts it uses, by Borewit, with media-typer by Douglas Christopher Wilson (MIT): finding the picture in a song, in Tide for the web (`third_party/music-metadata`).
- **[Material Color Utilities](https://github.com/material-foundation/material-color-utilities)** 0.4.0, by Google (Apache-2.0): working out a theme's colours from three, or from a picture, in the theme editor (`third_party/material-color-utilities`).
- **[rippl-boot](https://github.com/invis-z/rippl-boot)** (GPL-2.0-or-later): Rippl's DWC2 port for TinyUSB (`platform/device/board/usb_dwc2.c`), which shares the controller's single transmit FIFO between endpoints, started from rippl-boot's.
- **[dr_libs](https://github.com/mackron/dr_libs)** by David Reid (public domain or MIT-0): FLAC, MP3 and WAV decoding in the simulator (`third_party/dr_libs`).
- **[Inter](https://github.com/rsms/inter)** by Rasmus Andersson and the Inter project authors (SIL Open Font License 1.1): the UI font, pre-rendered into `src/fonts` (`assets/fonts/inter/OFL.txt`).
- **[Cascadia Mono](https://github.com/microsoft/cascadia-code)** by Microsoft (SIL Open Font License 1.1, Reserved Font Name Cascadia Code): the monospaced font of the Performance overlay and the DAC counters, pre-rendered into the glyph pack as `mono_12` (`assets/fonts/cascadia-mono/OFL.txt`).
- **[rkdeveloptool](https://github.com/rockchip-linux/rkdeveloptool)** by Rockchip (GPL-2.0): used for maskrom recovery. It isn't included; `tools/patch_rkdeveloptool.py` patches a checkout for the Echo Mini.
- **chuqiao ([foxchuqiao](https://github.com/foxchuqiao))**: the first Simplified Chinese translation of the interface (pull request 11), which `assets/lang/zh.txt` starts from. The other language files are machine translations that no native speaker has reviewed yet.
- **velppa ([velppa](https://github.com/velppa))**: the comparison with FiiO's 4.0.0 firmware behind 0.9.1 (issue 12).
- **[pid.codes](https://pid.codes)**: the USB vendor ID `1209`.

Snowsky and FiiO are trademarks of their owners. Rippl isn't made, endorsed or supported by FiiO.
