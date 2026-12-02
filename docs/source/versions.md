# Versions and beta

**All versions are beta.** There is no official or stable release yet.

| | Version | Online update and hoan.uk installer |
|---|---|---|
| 🌐 Latest beta the radio installs online | **v2.41-beta.2** (GitHub "Latest"), **not fully tested** | Yes |
| ✋ Earlier beta | **v2.40** and older | No, by hand |

The radio's online update and <https://hoan.uk/hardware/amberwave> follow only the release GitHub marks "Latest". Any other release, including a pre-release, is installed **by hand, at your own risk**.

## What 2.41-beta.2 changes

See "2.41-beta.2" in the [changelog](changelog.md):

* V3S NAVTEX receive mode (not yet confirmed on air).
* PC control (rigctld-compatible server, port 4532): off by default, receive only.
* New boot splash and a faster backlight on start-up.

## What 2.41-beta.1 changed


See "2.41-beta.1" in the [changelog](changelog.md): FT8/FT4 slot sync without network time, speaker mute with a click in every mode, and a reworked online-update download.

## Install a beta by hand

1. [Back up your settings](cautions.md#back-up-before-a-full-usb-flash).
2. Open [Releases](https://github.com/hoanb1/amberwave/releases), pick the release you want.
3. Download the file for your board: `amberwave-v3s.bin` or `amberwave-classic.bin`.
4. Install it:
   * 🌐 **V3S, over Wi-Fi:** [upload the file](flash.md#from-a-file).
   * 🔌 **USB (both boards):** [write the app file](flash.md#writing-a-release-file-over-usb).

A V3S needs Amberwave 2.34 or later already installed for either way. Otherwise install the "Latest" release first (see [Install, update and flash](flash.md)).

## Go back to an earlier beta

Do not count on the online update or the hoan.uk installer to offer an older version. Download the file of the earlier release, for example [v2.40](https://github.com/hoanb1/amberwave/releases/tag/v2.40), and install it by hand as above.

## Report problems

Open an [issue](https://github.com/hoanb1/amberwave/issues) with the version and build shown on the **About** screen, the board, and the steps. Remove Wi-Fi names, addresses and serial numbers from screenshots and logs.
