# Versions and beta

**All versions are beta.** There is no official or stable release yet.

| | Version | Online update and hoan.uk installer |
|---|---|---|
| 🌐 Latest beta the radio installs online | **v2.40** (GitHub "Latest") | Yes |
| 🧪 Newest beta (manual) | **2.41-beta.x** (GitHub "Pre-release"), **not fully tested** | No |

The radio's online update and <https://hoan.uk/hardware/amberwave> follow only the release GitHub marks "Latest". A pre-release is installed **by hand, at your own risk**.

## What the newest beta changes

See "2.41-beta.1" in the [changelog](changelog.md): FT8/FT4 slot sync without network time, speaker mute with a click in every mode, and a reworked online-update download.

## Install the newest beta

1. [Back up your settings](cautions.md#back-up-before-a-full-usb-flash).
2. Open [Releases](https://github.com/hoanb1/amberwave/releases), pick the entry marked **Pre-release**.
3. Download the file for your board: `amberwave-v3s.bin` or `amberwave-classic.bin`.
4. Install it:
   * 🌐 **V3S, over Wi-Fi:** [upload the file](flash.md#from-a-file).
   * 🔌 **USB (both boards):** [write the app file](flash.md#writing-a-release-file-over-usb).

A V3S needs Amberwave 2.34 or later already installed for either way. Otherwise install the "Latest" release first.

## Go back to the online-update version

Do not count on the online update to offer an older version. Download the file of the "Latest" release and install it the same way (by upload or USB), or use the hoan.uk installer with **Update**.

## Report problems

Open an [issue](https://github.com/hoanb1/amberwave/issues) with the version and build shown on the **About** screen, the board, and the steps. Remove Wi-Fi names, addresses and serial numbers from screenshots and logs.
