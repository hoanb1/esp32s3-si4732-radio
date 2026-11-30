# Amberwave

**Stable: v2.40** · Next: **2.41 beta** (pre-release, not fully tested) · Source: [github.com/hoanb1/amberwave](https://github.com/hoanb1/amberwave)

![](docs/source/_static/esp32-si4732-ui-theme.jpg)

Amberwave is firmware for SI4732 receivers with FT8/FT4 decoding and a built-in web UI. It is based on [ATS-Mini](https://github.com/esp32-si4732/ats-mini) and keeps its [MIT licence](LICENSE).

The sketch folder and firmware file names are still `ats-mini` / `ats-mini.ino.*`.

| Build profile | Board | Notes |
|---|---|---|
| `v3s` | ESP32-S3 N16R8 (8 MB PSRAM, 16 MB flash) | receive only |
| `classic` | ESP32-WROOM, 4 MB flash | receive, plus FT8/WSPR transmit with an external Si5351, PA, filter and relay (amateur licence required) |

Wiring is defined in [`ats-mini/Board.h`](ats-mini/Board.h). Build with `arduino-cli compile --profile <profile> ats-mini`; for `v3s` use `PROFILE=v3s make -C ats-mini build`, which also selects the partition table needed for updates over Wi-Fi.

Changes are listed in the [changelog](CHANGELOG.md). The About screen shows the build date; Makefile and CI builds add the git commit (`+` marks uncommitted changes). With plain `arduino-cli` pass `--build-property "compiler.cpp.extra_flags=-DGIT_HASH=$(git rev-parse --short=7 HEAD)"` to get it too.

Based on the following sources:

* Volos Projects:    https://github.com/VolosR/TEmbedFMRadio
* PU2CLR, Ricardo:   https://github.com/pu2clr/SI4735
* Ralph Xavier:      https://github.com/ralphxavier/SI4735
* Goshante:          https://github.com/goshante/ats20_ats_ex
* G8PTN, Dave:       https://github.com/G8PTN/ATS_MINI

The shortwave schedule that "Load EiBi" downloads (<http://eibispace.de/dx/sked-b26.csv>, season B26) is compiled
by Eike Bierwirth, [EiBi](http://eibispace.de/), from sources that include HFCC. EiBi allows free use and
distribution and gives no warranty.

## Quick start (V3S)

| | Do | How |
|---|---|---|
| ⬇️ | **Install** | <https://hoan.uk/hardware/amberwave> in Chrome or Edge on a computer: hold **BOOT**, plug in USB, release, press **Install** |
| 🎛️ | **Move** | Turn the knob to pick an element. Click opens it, hold (0.8 s) goes back |
| 📻 | **Mode**, then **Band** | Click, turn in the drop list, click. Mode leads: Band offers only bands that mode can use |
| 🔊 | **Volume** | Click the speaker, turn. Mute: see the [guide](docs/source/manual.md#quick-guide-v3s) |
| 🔍 | **Scan** | Click **Scan**, turn through the stations found |
| ★ | **Memory** | Click the station name |
| 🔄 | **Update** | **Menu → System → Update**: **Check**, then **Install** twice |

On the web page, click or tap the same items. Full steps: [user guide](docs/source/manual.md#quick-guide-v3s).

## ⚠️ Notes and caution

* The web page has **no password by default**. Anyone on your network can control the radio. Never expose it to the Internet.
* A full USB flash (merged file or **First install**) **erases the settings**. [Back up first](docs/source/cautions.md#back-up-before-a-full-usb-flash).
* Transmitting (classic board only) needs an **amateur radio licence**, a low-pass filter and a proper antenna or dummy load.

All of them: [Notes and caution](docs/source/cautions.md). Hardware mod photos: [hardware mods](docs/source/mods.md#v3s-audio-wire-to-io11).

## Versions

| | Version | How to get it |
|---|---|---|
| ✅ Stable | **v2.40** | Online update, <https://hoan.uk/hardware/amberwave>, [Releases](https://github.com/hoanb1/amberwave/releases/latest) |
| 🧪 Beta | **2.41 beta**, not fully tested | By hand from the GitHub [pre-release](https://github.com/hoanb1/amberwave/releases), at your own risk |

The radio's online update and the hoan.uk installer follow only the latest stable release. See [Versions and beta](docs/source/versions.md).

## Documentation

* [User guide and manual](docs/source/manual.md)
* [Install, update and flash](docs/source/flash.md) · [Backup and recovery](docs/source/recovery.md)
* [Notes and caution](docs/source/cautions.md) · [Versions and beta](docs/source/versions.md)
* [Hardware mods](docs/source/mods.md) · [Hardware notes](docs/source/hardware.md)

Documentation of the upstream ATS-Mini project: <https://esp32-si4732.github.io/ats-mini/>

## UI principle (V3S)

Every element that shows information is also the link to the function behind it: on the radio screen the knob moves a focus ring over the elements and a click opens that function, and on the web page the status items are buttons that open the matching control. A new on-screen or web status item needs a target; if there is no sensible one it stays non-focusable and is listed in the [manual](docs/source/manual.md#v3s-menu). Icons first, short visible labels where the meaning or a value matters, no information hidden behind hover. Click selects, turning only moves, hold goes back.

## FT8 world map

The FT8/FT4 screen has a **Map** view (turn the knob, or Display > FT8 view, or the web LCD view buttons): every
decoded station that sent a Maidenhead grid is plotted for 15 minutes, coloured by SNR and dimmed with age, with
the great-circle path and distance from your Station grid to the last one heard.

The map bitmap comes from [Natural Earth](https://www.naturalearthdata.com/) 1:110m (public domain). Rebuild it
with `python3 webui/build_lcdmap.py` (reads `ats-mini/WorldMap.h`, writes `ats-mini/Ft8MapBits.h`).

## Discuss

* [GitHub Discussions](https://github.com/esp32-si4732/ats-mini/discussions) - the best place for feature requests, observations, sharing, etc.
* [TalkRadio Telegram Chat](https://t.me/talkradio/174172) - informal space to chat in Russian and English.
* [Si4732 Mini Receiver All Bands](https://www.facebook.com/share/g/18hjHo4HEe/) - Facebook group (unofficial).
