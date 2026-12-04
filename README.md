# Amberwave

**Firmware for SI4732 radio receivers on ESP32-S3 and ESP32: FM, AM and SSB, digital-mode decoding and a built-in web page.**

🧪 **All versions are beta** · 🌐 Online update: **v2.41-beta.2** · [Changelog](CHANGELOG.md) · [MIT licence](LICENSE)

[⬇️ **Install**](https://hoan.uk/hardware/amberwave) · [📖 User guide](docs/source/manual.md) · [🔧 Hardware mod](#-hardware-mod-v3s-audio-wire-to-io11) · [⚠️ Cautions](docs/source/cautions.md)

| V3S radio screen | Web page |
|---|---|
| <img src="docs/source/_static/v3s-main.png" width="360" alt="V3S radio screen"> | <img src="docs/source/_static/web-main.png" width="480" alt="Web page: tuning, volume and memories"> |

In the screenshots the IP address is replaced by "radio IP".

Amberwave is based on [ATS-Mini](https://github.com/esp32-si4732/ats-mini). The sketch folder and the build file names are still `ats-mini` / `ats-mini.ino.*`.

## 📻 Supported boards

| | `v3s` | `classic` |
|---|---|---|
| Chip | ESP32-S3-WROOM-1 N16R8 (16 MB flash, 8 MB PSRAM) | ESP32-D0WD-V3 (4 MB flash, no PSRAM) |
| 📻 Receive FM, AM, shortwave, SSB, CW | Yes | Yes |
| 📡 Decode | FT8, FT4, SSTV, CW text, RTTY, NAVTEX (V3S; needs the [IO11 wire](#-hardware-mod-v3s-audio-wire-to-io11)) | FT8 |
| 📶 Transmit | No | FT8 / WSPR with an external Si5351, power amplifier, filter and relay. **Amateur licence required.** Not verified on hardware for the current releases |
| 🔄 Firmware update over Wi-Fi | Yes | No, USB only |

The pinout differs from the original ATS-Mini receiver: check your board against [`ats-mini/Board.h`](ats-mini/Board.h) before flashing.

## ✨ Features

| | Feature | What you get |
|---|---|---|
| 🎛️ | **One-knob screen** (V3S) | A focus ring moves over the elements on screen: click opens, hold goes back |
| 🌐 | **Web page** | Tune, change mode and band, manage memories, see decodes, waterfall and station map |
| 🎧 | **Web audio** | Listen in the browser |
| 📡 | **FT8 / FT4** | Decode list, waterfall and world map, optional [PSK Reporter](https://pskreporter.info) upload (off by default) |
| 🖼️ | **SSTV, CW text, RTTY** (V3S) | Receive pictures and text from the same radio screen |
| 🔍 | **Band scan** (V3S) | Sweep a band, jump to the stations found |
| ★ | **Memories** | Saved stations and built-in preset groups, export and import on the web page |
| 📅 | **Shortwave schedule** | Station names from the EiBi list ("Load EiBi") |
| 🔋 | **Power** (V3S) | Screen, Wi-Fi, speaker and sleep timers, bedtime Sleep Timer |
| 🎨 | **Themes** (V3S) | Amber, Lime, Ocean, Night red, Mono |

🚧 **Beta, not confirmed on air:** NAVTEX and WEFAX receive (V3S) and PC control are in v2.41-beta.2.

## 🖥️ Screens (V3S)

| Mode and Band lists | Update page |
|---|---|
| <img src="docs/source/_static/v3s-lists.png" width="480" alt="Mode and Band drop lists"> | <img src="docs/source/_static/v3s-update.png" width="360" alt="Radio Update page"> |

| 🧪 FT8 (v2.41-beta.2) | 🧪 Speaker mute (v2.41-beta.2) |
|---|---|
| <img src="docs/source/_static/v3s-ft8.png" width="360" alt="FT8 screen with the decode list, call signs masked"> | <img src="docs/source/_static/v3s-speaker.png" width="480" alt="Speaker editor: sounding and muted"> |

### Classic board

<img src="docs/source/_static/screenshot-main.png" width="320" alt="Classic board main screen">

*An older picture of the classic layout: current versions have no **Step** setting.*

## ⬇️ Install

**First install** over USB, on a computer with Chrome or Edge and a USB data cable:

1. Open **<https://hoan.uk/hardware/amberwave>**.
2. Choose the **board** and **First install** (erases everything, including saved settings) or **Update** (keeps them; only from Amberwave 2.34 or later).
3. Hold **BOOT**, plug in USB, release **BOOT**.
4. Press **Install** and choose the serial port. If the screen stays dark afterwards, press **RESET** or switch off and on.

**Online update** (V3S, Wi-Fi with Internet): **Menu → System → Update → Check**, then **Install** and push again. On the web page: **Menu → System → Firmware → Online**. Keep the power on until the radio has restarted and for 30 s more.

Version 2.37 cannot download updates, and the download in versions up to 2.40 can occasionally fail. Check the version afterwards; upload and USB methods are in [Install, update and flash](docs/source/flash.md).

## 🏷️ Versions (all beta)

There is no official or stable release yet.

| | Version | How to get it |
|---|---|---|
| 🌐 Latest beta the radio installs online | [**v2.41-beta.2**](https://github.com/hoanb1/amberwave/releases/tag/v2.41-beta.2), **not fully tested** | hoan.uk installer, online update |
| ✋ Earlier beta | [**v2.40**](https://github.com/hoanb1/amberwave/releases/tag/v2.40) | By hand (upload or USB) |

The online update and the hoan.uk installer follow only the release GitHub marks **Latest**.

**New in v2.41-beta.2:**

* New boot splash with an early backlight; V3S NAVTEX and WEFAX receive modes (beta, not confirmed on air); PC control (rigctld on port 4532, off by default).
* Classic PA safety (30 s TX limit, PA confirmation `KY1` needed after every boot), battery USB-charging detection, no speaker auto-mute in digital modes, web low-RAM protection.
* FT8/FT4 find the slot timing from the signals when there is no network time.
* A click on the speaker mutes or unmutes in every mode.
* A reworked online-update download (for updates started from this version).

How to install and how to go back: [Versions and beta](docs/source/versions.md).

## 🔧 Hardware mod: V3S audio wire to IO11

FT8/FT4 decoding, web audio and the web waterfall need **one wire** on the V3S. Tuning and the speaker work without it.

| From | To |
|---|---|
| SI4732-A10 `LOUT` (pin 1) | ESP32-S3 `IO11` (module pin 19) |

| The author's V3S, opened | Close view |
|---|---|
| <img src="docs/hardware/v3s-open.jpg" width="400" alt="Opened V3S receiver with the red audio wire"> | <img src="docs/hardware/v3s-io11-wire.jpg" width="400" alt="Wire from SI4732 pin 1 to IO11"> |

* ⚠️ Disconnect **USB and the battery** before soldering. A modification is at your own risk.
* ⚠️ Use a thin insulated wire and check for solder bridges to the neighbouring pads.
* ⚠️ Boards differ. For a board marked **V3.2** the need for this wire is **unconfirmed**: [read first](docs/source/mods.md#v32-board-unconfirmed).
* 🔎 The sketch [`tools/v3s-probe`](tools/v3s-probe) shows whether IO11 receives audio.

## ⚠️ Notes and caution

* The web page has **no password by default**: anyone on your network can control the radio, including the transmit controls on the classic board. The `Amberwave-Radio` hotspot has no Wi-Fi password. Never expose the radio to the Internet.
* **First install** or a merged-file USB flash **erases the settings**. [Back up first](docs/source/cautions.md#back-up-before-a-full-usb-flash).
* Flashing can make a receiver unusable. Back up the stock firmware if you may want to return to it ([Backup and recovery](docs/source/recovery.md)).
* Firmware files are **not signed**.
* Transmitting needs an **amateur radio licence**, a low-pass filter and a proper antenna or dummy load.

Details: [Notes and caution](docs/source/cautions.md).

## 📚 Documentation

| | |
|---|---|
| 📖 [User guide and manual](docs/source/manual.md) | ⬇️ [Install, update and flash](docs/source/flash.md) |
| ⚠️ [Notes and caution](docs/source/cautions.md) | 💾 [Backup and recovery](docs/source/recovery.md) |
| 🔧 [Hardware mods](docs/source/mods.md) | 🔌 [Hardware notes](docs/source/hardware.md) |
| 🏷️ [Versions and beta](docs/source/versions.md) | 📝 [Changelog](CHANGELOG.md) |

## 🛠️ Build

```shell
PROFILE=v3s make -C ats-mini build
```

```shell
arduino-cli compile --profile classic ats-mini
```

The Makefile selects the partition table needed for updates over Wi-Fi on the V3S. The About screen shows the build date; Makefile and CI builds add the git commit (`+` marks uncommitted changes). With plain `arduino-cli` pass `--build-property "compiler.cpp.extra_flags=-DGIT_HASH=$(git rev-parse --short=7 HEAD)"` to get it too. See [Development](docs/source/development.md).

### UI principle (V3S)

Every element that shows information is also the link to the function behind it: on the radio screen the knob moves a focus ring over the elements and a click opens that function, and on the web page the status items are buttons that open the matching control. A new on-screen or web status item needs a target; if there is no sensible one it stays non-focusable and is listed in the [manual](docs/source/manual.md#v3s-menu). Icons first, short visible labels where the meaning or a value matters, no information hidden behind hover. Click selects, turning only moves, hold goes back.

### FT8 world map

The map view plots every decoded station that sent a Maidenhead grid for 15 minutes, coloured by SNR and dimmed with age, with the great-circle path and distance from your station grid to the last one heard. The bitmap comes from [Natural Earth](https://www.naturalearthdata.com/) 1:110m (public domain); rebuild it with `python3 webui/build_lcdmap.py` (reads `ats-mini/WorldMap.h`, writes `ats-mini/Ft8MapBits.h`).

## 🙏 Credits and licence

Amberwave is based on [ATS-Mini](https://github.com/esp32-si4732/ats-mini) and keeps its [MIT licence](LICENSE).

Sources it builds on:

* Volos Projects: <https://github.com/VolosR/TEmbedFMRadio>
* PU2CLR, Ricardo: <https://github.com/pu2clr/SI4735>
* Ralph Xavier: <https://github.com/ralphxavier/SI4735>
* Goshante: <https://github.com/goshante/ats20_ats_ex>
* G8PTN, Dave: <https://github.com/G8PTN/ATS_MINI>

The shortwave schedule that "Load EiBi" downloads (<http://eibispace.de/dx/sked-b26.csv>, season B26) is compiled
by Eike Bierwirth, [EiBi](http://eibispace.de/), from sources that include HFCC. EiBi allows free use and
distribution and gives no warranty.

## 💬 Community

* Amberwave problems: [open an issue](https://github.com/hoanb1/amberwave/issues). Remove Wi-Fi names, addresses and serial numbers from screenshots and logs.
* Upstream ATS-Mini: [documentation](https://esp32-si4732.github.io/ats-mini/), [GitHub Discussions](https://github.com/esp32-si4732/ats-mini/discussions), [TalkRadio Telegram chat](https://t.me/talkradio/174172) (Russian and English), [Facebook group](https://www.facebook.com/share/g/18hjHo4HEe/) (unofficial).
