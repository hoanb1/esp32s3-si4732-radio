# Flashing the firmware

```{warning}
Flashing the firmware can make your receiver unusable.
```

Before proceeding, read [Notes and caution](cautions.md), check whether the receiver board has [BOOT & RESET buttons](mods.md#boot-and-reset-buttons), which help to [recover](recovery.md#recovery) it, and [back up](recovery.md#backup) the stock firmware if you may want to return to it.

| | You want | Use |
|---|---|---|
| 🆕 | First install | [Installer on hoan.uk](#installer-on-hoanuk) |
| 🔄 | Newer "Latest" beta, V3S | [Online update](#online-update) |
| 📁 | A downloaded file, such as an earlier beta | [Upload](#from-a-file) (V3S) or [USB](#writing-a-release-file-over-usb) |

## Installer on hoan.uk

<https://hoan.uk/hardware/amberwave> installs the release GitHub marks **Latest** (a beta, like every version) over USB. It needs Chrome or Edge on a computer and a USB data cable.

1. Choose the **board** (V3S or classic).
2. Choose the install type: **First install** erases everything, including saved settings. **Update** keeps them, and is only for Amberwave 2.34 or later.
3. Hold **BOOT**, connect USB, release BOOT.
4. Press **Install** and choose the serial port.
5. The radio restarts by itself. If it stays dark, press **RESET** or switch it off and on.

## Firmware files

The firmware releases are on [GitHub](https://github.com/hoanb1/amberwave/releases). Releases from 2.37 on carry:

| File | Board | Chip |
|------|-------|------|
| `amberwave-v3s.bin` | ESP32-S3-WROOM-1 N16R8 (receive only) | `esp32s3` |
| `amberwave-classic.bin` | ESP32-D0WD-V3, no PSRAM (receive and transmit) | `esp32` |
| `manifest.json` | read by the online update | |

```{warning}
These builds are for the two boards above. Their pinout differs from the original ATS-Mini receiver.
```

The `.bin` files are **application images only** (address `0x10000`). They have no bootloader or partition table, so they cannot be the first install on a blank or other-firmware board.

A build of your own (see [Development](development.md)) also produces:

1. `ats-mini.ino.bootloader.bin` - bootloader (address `0x0` on ESP32-S3, `0x1000` on ESP32)
2. `ats-mini.ino.partitions.bin` - partition table (**`0x8000`**)
3. `ats-mini.ino.bin` - the firmware (**`0x10000`**)
4. `ats-mini.ino.merged.bin` - the three combined (**`0x0`**). Flashing it **resets the settings**.

## Writing a release file over USB

Only for a radio that already runs Amberwave (V3S: 2.34 or later). Settings are kept. Install [uv](https://docs.astral.sh/uv/getting-started/installation/), put the radio in [download mode](cautions.md#usb-flashing-boot-and-reset) and run, for the V3S:

```shell
uvx --from esptool esptool.py --chip esp32s3 --port SERIAL_PORT --baud 921600 write-flash 0x10000 amberwave-v3s.bin
```

```shell
uvx --from esptool esptool.py --chip esp32s3 --port SERIAL_PORT erase-region 0xe000 0x2000
```

The second command is needed on the V3S: after an update over Wi-Fi the radio may boot from the second firmware slot, and **the old firmware keeps running**. It erases only that boot selection.

For the classic board only one command is needed:

```shell
uvx --from esptool esptool.py --chip esp32 --port SERIAL_PORT --baud 921600 write-flash 0x10000 amberwave-classic.bin
```

Then press **RESET** or switch off and on, and check the version in **About**.

## Updating over Wi-Fi (V3S)

Only the V3S can be updated this way; the classic board is always flashed over USB.

### Online update

On the radio: **Menu → System → Update**, then **Check** and **Install** (push twice). On the web page: **Menu → System → Firmware → Online**. The radio reads `manifest.json` of the GitHub release marked **Latest**, downloads the V3S image over HTTPS and installs it only if its size, SHA-256 and board match. Pre-releases are not offered. The new version is then confirmed or rolled back as below. Under **Source** the repository or the whole manifest address can be changed (plain `http` only for LAN addresses).

* v2.37 cannot download over HTTPS: update it by [upload](#from-a-file) or USB.
* The download code up to v2.40 can occasionally fail or restart the radio. Check the version afterwards and try again, or use upload or USB.
* 🧪 From the 2.41 beta on, the radio switches everything else off during an install (speaker muted, web page unavailable) and restarts if it fails. This applies to updates started **from** 2.41 or later.

### From a file

1. Download `amberwave-v3s.bin` from the release.
2. Open the web page of the receiver, then **Menu → System → Firmware**.
3. Choose the file, press **Upload** and confirm.
4. Keep the receiver powered until the page reloads, and for 30 more seconds while the new version is being confirmed. A reset or power loss during that time brings back the previous version. So does a new version that cannot bring up Wi-Fi.

Your settings are kept.

```{warning}
Without a web login anyone who can open the web page on your network can install firmware, and the file is not signed. Set a login (it travels unencrypted), keep the receiver on a network you trust, and never expose it to the Internet.
```

## Flash using a web browser

Works on: Windows, macOS, Linux

This is the simplest method, but you need a browser that supports the [Web Serial API](https://developer.mozilla.org/en-US/docs/Web/API/Web_Serial_API). This means Chrome and [some other browsers](https://developer.mozilla.org/en-US/docs/Web/API/Web_Serial_API#browser_compatibility). No, Firefox and Safari can't do it.

```{tip}
On Linux, please make sure that the user account that runs your browser has the [necessary permissions](https://www.reddit.com/r/linuxquestions/comments/vqzev0/browser_serial_port_fails_to_open/) to access the serial port.
```

1. Connect your receiver to a computer using USB and power it on.
2. A new serial port should appear. On Windows check the USB Serial COM port in the Windows Device Manager, on macOS it will look like `/dev/tty.usbmodemXXXX`, on Linux like `/dev/ttyACMX`.
3. Open the following link: <https://espressif.github.io/esptool-js/>
4. Press the `Connect` button and choose the right serial port.
5. Add your own build: the three separate files at the [right addresses](#firmware-files), or the merged one at `0x0` (resets the settings). For a release file see [Writing a release file over USB](#writing-a-release-file-over-usb).
6. Press the `Program` button.
7. Wait until the following text will appear in the black serial log window: `Leaving... Hard resetting via RTS pin...`
8. Press the `Disconnect` button.
9. Press RESET, or switch the receiver off and on.
10. Check out the firmware version in **About** (V3S: Menu -> System -> About; classic: Menu -> Settings -> About) on the receiver.

![](_static/esp-web-flasher.png)

## Flash Download Tool

Works on: Windows

1. Download the Expressif [Flash Download Tool](https://docs.espressif.com/projects/esp-test-tools/en/latest/esp32/production_stage/tools/flash_download_tool.html), unpack the archive.
2. Connect your receiver to a computer using USB and power it on.
3. A new serial port should appear, check the USB Serial COM port in the Windows Device Manager.
4. Run the `flash_dowload_tool` executable file.
5. Choose the `Chip Type` of your board (see the table above), `WorkMode: Develop`, `LoadMode: UART`.
6. Add either the three separate firmware files at the [right addresses](#firmware-files), or the merged one at `0x0`. Enable the check boxes next to the file bars.
7. Set the COM port and other settings.
8. After checking all information is correct, press the `START` button.
9. Wait until the following text will appear in the black log window: `is stub and send flash finish`
10. Power off and power on the receiver.
11. Check out the firmware version in **About** on the receiver.

![](_static/flash-download-tool.png)

## esptool.py (your own build)

Works on: Windows, macOS, Linux

1. Install `uv` (Windows, macOS, Linux) <https://docs.astral.sh/uv/getting-started/installation/>
2. Connect your receiver to a computer using USB and power it on.
3. A new serial port should appear. On Windows check the USB Serial COM port in the Windows Device Manager, on macOS it will look like `/dev/tty.usbmodemXXXX`, on Linux like `/dev/ttyACMX`.
3. Run **just one** of the two following commands (the first one uses three separate firmware files, the second one uses the single merged firmware file). These are for the V3S board; for the classic board use `--chip esp32` and flash the bootloader at `0x1000`:
   ```shell
   uvx --from esptool esptool.py --chip esp32s3 --port SERIAL_PORT --baud 921600 --before default-reset --after hard-reset write-flash -z --flash-mode keep --flash-freq keep --flash-size keep 0x0 ats-mini.ino.bootloader.bin 0x8000 ats-mini.ino.partitions.bin 0x10000 ats-mini.ino.bin

   # OR

   uvx --from esptool esptool.py --chip esp32s3 --port SERIAL_PORT --baud 921600 --before default-reset --after hard-reset write-flash -z --flash-mode keep --flash-freq keep --flash-size keep 0x0 ats-mini.ino.merged.bin
   ```
   On a V3S that has ever been updated over Wi-Fi, the first command (or writing only `0x10000`) also needs the boot selection erased, see [Writing a release file over USB](#writing-a-release-file-over-usb).
4. Check out the firmware version in **About** on the receiver.
