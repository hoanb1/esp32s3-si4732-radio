# Changelog

The user manual is [here](https://github.com/hoanb1/amberwave/blob/main/docs/source/manual.md). The firmware flashing instructions are [here](https://github.com/hoanb1/amberwave/blob/main/docs/source/flash.md).

<!-- towncrier release notes start -->

## 2.41-beta.2 (beta, not fully tested)

Beta. This is the version radios install with the online update and the hoan.uk installer. All Amberwave versions are beta; there is no official release yet. See [Versions and beta](https://github.com/hoanb1/amberwave/blob/main/docs/source/versions.md).

### Added

- V3S: WEFAX receive mode (HF weather fax, 120 LPM, IOC 576) with start, phasing and stop handling, slant correction, a preview on the radio screen, the growing picture with Save PNG on the web page, and a Weather fax preset group. Needs the audio wire to IO11. Tested with generated audio, not yet confirmed on air.
- V3S: NAVTEX receive mode (SITOR-B with its error correction, 518 / 490 / 4209.5 kHz presets in the Coast group) on the radio screen and the web page, with the station letter, subject and number of the message. Needs the audio wire to IO11. Tested with generated audio, not yet confirmed on air.
- PC control: a Hamlib rigctld-compatible server on port 4532 lets WSJT-X and logging programs read and set frequency and mode (rig "NET rigctl"). Off by default: Menu > Network and Time > PC Control (classic: Settings), or the web page under Advanced options. Receive only; PTT is refused.
- Boot splash: an antenna icon, amber waves and a progress bar show while the radio starts.
- Classic: PA safety for FT8/FT4 transmit. GPIO12 is the PA enable (fit a pull-down: it is a flash-voltage strap), the PA and relay are forced off at boot and on every stop, abort and early return, and one transmission is limited to 30 s. The `KA` command stores the attenuator you built and the firmware warns when the estimated PA input is above 0 dBm.
- Battery: the battery voltage is polled periodically, so the radio notices USB charging being connected or removed.

### Changed

- Behaviour change (classic): after every boot nothing transmits until the PA is confirmed, by `KY1` on the serial port or by answering the prompt when ticking Enable TX on the web page. `Kc<tone> y` also needs the explicit `y` each time.
- The speaker is no longer muted automatically when switching to FT8 or other digital modes.
- The backlight comes on right after the display is initialised, so the start-up no longer flickers.
- V3S: the WEFAX, SSTV and text decoder (CW, RTTY, NAVTEX) tasks keep their stacks in PSRAM, which frees 20 KB of internal RAM for the web server and Wi-Fi.

### Fixed

- NAVTEX decoding fixes.
- Web: when the internal RAM runs low the radio refuses new connections, and restarts if it stays low, instead of freezing.

## 2.41-beta.1 (beta, not fully tested)

Beta for testing, offered by the online update and the hoan.uk installer. See [Versions and beta](https://github.com/hoanb1/amberwave/blob/main/docs/source/versions.md).

### Added

- FT8/FT4 work without network time: the decoder finds the slot grid from the signals (empty slots rotate it by a quarter slot, then the median DT of the decodes steers it) and the transmitter uses the same grid. The FT8 screen shows Scan, Sync or NTP with the offset. On a quiet band the correction also works with one decode per slot.
- V3S: `/api/update` reports the free internal RAM of an install.

### Changed

- V3S: during an online install the radio switches everything else off (decoders and audio stop, speaker muted, other web requests are refused) and shows the progress; a failed install restarts the radio and keeps the reason.

### Fixed

- V3S: online update download: memory for the secure connection is set aside first and broken connections are retried (the download could fail or restart the radio). This applies to updates started from this version on.
- V3S: in the Volume editor a knob push mutes or unmutes the speaker in every mode (FT8 too); a hold or 2 s idle closes it. The web speaker button turns the speaker on when the Power menu or its timer had switched it off, and recalling a memory no longer mutes a speaker you had switched on in the same decoder.
- The clock shows the time as soon as it is synchronised, instead of up to a minute later.

## 2.40 (2026-11-30)

### Changed

- V3S: a click on Mode or Band on the radio screen drops a scrolling list under the label. The receiver follows the knob, a click keeps the choice, and a hold or 5 s idle cancels.
- V3S: the signal meter moved beside Mode and Band, so the station name gets two rows and is rarely cut; the speaker, Wi-Fi and battery items of the status bar are smaller, leaving room for the full IP address.

### Fixed

- V3S: the FT8/FT4 map view shows the slot time, Rx count and audio level row like the other views, with the map filling the area below it.
- V3S: leaving the Memory list of a decoder mode without recalling keeps the radio controls open and the knob on Memory.

## 2.39 (2026-11-30)

### Changed

- V3S: the knob now walks the main screen in a logical order: Mode, Band, frequency, dial scale, the reception settings (or the decoder content), Scan, Memory, Menu, then the status bar and Back.

### Fixed

- The mode leads: Band offers only the bands the current mode can use (no VHF outside FM) and never changes the mode or starts FT8/FT4, so USB stays USB on every HF band. V3S: scrolling the mode list past FT8, FT4 or SSTV no longer leaves the radio on their dial frequency.

## 2.38 (2026-11-30)

### Changed

- The tuning Step setting is gone (radio menu, screen tile, web page, serial `S`/`s`). Tuning is always 1 kHz (FM 10 kHz; SSB 1 kHz with digits down to 10 Hz), the digit selector has no half-digit (5) positions, and seek and band scan keep their channel spacing.

### Fixed

- ATS-Mini V3S: the online update over HTTPS works: the check no longer fails with "No connection" (the secure connection ran out of memory) and the download no longer restarts the radio.

## 2.37 (2026-11-30)

### Added

- V3S: the Ham group is split into Ham CW, Ham Digital and Ham SSTV/SSB; a memory group opens on the entry nearest the current frequency; **Menu → System → Memory groups** hides unused groups.
- Online firmware update (V3S): Menu → System → Update on the radio and Settings → Firmware on the web page check the latest GitHub release and install it after verifying size, SHA-256 and board; the file upload stays.
- Settings > Power: Normal, Saver (Wi-Fi off, 20 s CPU sleep, dim screen, slower CPU while no decoder runs) and Custom; also in the web settings.
- ATS-Mini V3S: band scan sweeps the current band (or a chosen range) with the speaker muted, shows signal bars and the strongest stations (SSB and CW: signals, in 1 kHz steps using the AM detector) on the LCD (Scan tab) and above the web waterfall, and tunes a station with one click.
- ATS-Mini V3S: Screen, Wi-Fi, Speaker and Sleep are separate battery settings (On, Off, or Off after a delay) in Menu → System → Power and on the web page, and a bedtime Sleep Timer in the main menu fades the volume out and sleeps.

### Changed

- Memory list: the 17 Vietnam coast radio entries on 7906 kHz are now one, "VN Coast Radio 7906", with every station's weather time in its note (web).
- The CW QRP, slow CW and NCDXF beacon presets now use CW (USB with the 0.5 kHz filter) and are labelled CW on the LCD and web.
- V3S Memory list: the unexplained "Show" row is now a group row with the group icon, name and station count; a push opens the Groups page.
- Memory list: built-in presets reviewed. Removed CHU (off the air on shortwave), merged the Guangzhou and Beijing VOLMET entries (now USB), corrected the 30 m WSPR dial to 10138.7 kHz and shortened long names.
- ATS-Mini V3S: routine settings (mode, band, step, volume, frequency and the like) are stored without a save icon, "Saved" message or "not saved" label; saving a memory, preset or calibration is still confirmed.
- ATS-Mini V3S: Tune closes by itself after 2 s idle, like Volume: the frequency is kept and the focus stays on the Tune tab.
- V3S: without a station name, the station line of the radio screen shows the name of the saved memory or preset on the tuned frequency.
- ATS-Mini V3S: the LCD Mode list now includes CW (USB with the 0.5 kHz filter), matching the web page.
- V3S: the knob moves a focus ring over the radio screen and every element opens its function (clock, IP, speaker, Wi-Fi, battery, frequency, mode, band, tiles, station, signal). The Tune and Volume tabs are gone from it; the web status chips open the matching controls.
- V3S: Mode and Band are changed in place on the radio screen, like Step, BW, AGC and Volume: turn to change, a click or 2 s idle keeps the value, hold restores it (Volume keeps it). A click no longer mutes in Volume; turning up unmutes.
- V3S: the radio screen has no bottom tab bar. Scan and Menu are icon buttons under the Step/BW/AGC tiles, Memory is the station line, and the signal history spans the screen above the dial.
- V3S: the seek buttons are gone. The dial scale is a focus stop: a click starts seek mode, each knob turn seeks the next station, and a click, a hold or 3 s idle leaves it.
- ATS-Mini V3S: Scan is a tab of the radio screen, next to Memory. Seek is two buttons, ◀ and ▶, beside the frequency: a click seeks once down or up (SSB and CW: the next signal of the last scan). Seek and Scan left Menu → Receiver. Scanning stops a running decoder by itself, from the LCD or the web page.
- V3S: FT8, FT4, SSTV, CW and RTTY are modes of the one radio screen, picked in the Mode element. Memories store the mode, scan pauses and resumes the decoder, and its settings sit behind one "⋯" button. The content area takes the screen, with the radio controls folded into one slim line until it is clicked.

### Fixed

- Remote listeners can tune to a saved memory and use the SSB fine tune buttons (they were refused with "not allowed for remote listeners"). Saving and deleting stay local network only.
- V3S: the radio restarts by itself when it stops responding for two minutes; a new firmware that hangs this way is rolled back.
- ATS-Mini V3S: muting from the web page now shows on the screen, and the knob and the web page share one speaker mute (web audio and decoders keep running).
- ATS-Mini V3S Scan page: turning onto a station now tunes to it, and Back, Exit or a hold leave the page on that station. A click opens its actions: Save to Memory (pick a slot), Name it, and Close. With the CW filters the dial is offset so the signal is audible.
- SSB/CW band scan finds weaker signals: it switches off fast tuning, reads each point twice, counts the SNR where the signal level reads zero and uses a lower threshold over the noise floor.
- ATS-Mini V3S: SSTV pictures are now received when the signal is mistuned by up to about 300 Hz (the measured offset is shown), and a 6 kHz WAV can be sent from the local network to `/api/sstv/test` to test reception without a signal on air.
- Hold in Seek goes back to Receiver, SSB Seek points to Scan, saving a station twice is refused, FT8/SSTV calling frequencies read "dial" when no decoder runs, and the System sleep row is named "Sleep now".
- V3S: tuning from the web page now closes an open Mode, Band or Memory screen, so the knob can no longer bring the old station and its decoder back.

## 2.36 (2026-11-29)

### Removed

- The old `/status` and `/memory` web pages (the main page shows both; `/config` stays), the unused Zoom menu option on the V3S, and unused code including the NTPClient library.

### Added

- FT8 LCD map: each decoded station appears at its Maidenhead grid, with SNR colour, fading and distance (FT8 view: Map)
- V3S: SSTV receive (Martin M1, Scottie S1 and Robot36) on an LCD screen and a web tab, which keeps the last four images for download. Not yet tried with signals on air.
- Frequencies can be shown in kHz or MHz, chosen per band and remembered (default: FM and shortwave/ham in MHz, long and medium wave in kHz). Shortwave shows 7.906 with the last Hz digits in smaller type; in kHz the thousands are set apart (7 906.01). Click the unit next to the number on the web page to switch, or use Menu → Display → Units on the V3S; frequency entry accepts 7.074, 7074k and 7.074M.

### Changed

- The firmware is now called Amberwave (based on ATS-Mini). New name on the LCD About screen and web page, access point `Amberwave-Radio`, release archives `amberwave-v<version>-<board>.zip`, source at <https://github.com/hoanb1/amberwave>. Saved settings are unchanged; devices that remember the old access point must join the new one.
- V3S menus: holding the encoder now goes back one level without saving, every list has a Back row, every row shows its value and its own icon, rows that do not apply are greyed out, and the main menu is Band, Mode, Receiver, FT8, Display, Network and Time and System (Calibration, FM and About are in System; Zoom Menu is gone). Editors preview while you turn, save on push and cancel on hold; the step list is a grid in order. The bottom tabs are now Tune, Volume, Memory and Menu (LCD and web) and show focus when the knob is on them; Step, BW, Vol and AGC tiles are edited in place. On the web page the menu drawer has the same groups (Receiver, FT8, Display, Network and Time, Stations, System, About), Calibration and firmware update moved into System, and deleting a memory or preset asks first in the page's own dialog. The classic LCD menu is unchanged.
- New frequency digits (Barlow Condensed) on the V3S LCD and the web page, with fixed size and positions so the number no longer moves while tuning. The V3S has a single screen layout (the UI Layout option remains on the classic board).
- Built-in presets cover time standards, ham calling frequencies, Vietnamese FM and MW/SW, international shortwave, VOLMET, NCDXF beacons and coast radio; every preset and memory can be edited or deleted and presets reset to default. "Load EiBi" reads the B26 season file.
- V3S: the knob only changes what is highlighted. The radio screen rests on the bottom tabs (turn to pick, click to open; a hint covers the dial just after use) and the frequency changes only while Tune is open, or in Seek and Scan; after 3 s idle the focus returns to the last used tab, also remembered after a restart. Press and rotate no longer tunes from the idle or FT8 screens, a turn in unlocked sleep no longer tunes, and a hold on the tab bar does not switch the display off. The volume returns to the tabs after 2 s. Holding the Tune tab no longer seeks; Seek stays in the menu.
- V3S encoder: a click (under 0.8 s) selects, enters or confirms; holding 0.8 s goes back one level. Every list, including the tab bar, starts with Back, and lists below the tab bar end with Exit to the radio screen. Sleep has no gesture: it is the Sleep row in Menu > System, and any push wakes. In Tune a click opens the step selector, in Volume it toggles mute, and the old short press (snap to step, volume shortcut, squelch off) is gone. In Memory Back, Exit or a hold leave, and saving, renaming and deleting move behind the new Edit entries switch in the category list.
- V3S: five colour themes made for the new screens (Amber, Lime for outdoors, Ocean, Night red, Mono black-on-white) replace the old nine; every screen, including menus, FT8 and SSTV, follows the chosen theme and the web page takes the same colours. A previously saved theme is moved to the nearest new one. The classic ESP32 build keeps its theme list.
- V3S: the volume is set on the main screen (knob changes the level, click mutes) instead of on a separate Volume screen.

### Fixed

- The Memory list on the LCD and on the web is the same list: slot numbers, order, names, frequency units, categories and the edited marker. A change on one shows on the other. Save, replace, delete and rename work on both, with a question first.
- V3S: an update that hangs or cannot be reached now rolls back by itself, and the fallback hotspot retries the saved Wi-Fi networks.
- An out-of-range frequency no longer wraps into another band, a web memory save without a slot no longer overwrites memory 1, and muting with the knob shows on the web page.
- Web page: actions show a spinner and a done or error message, and loading shows a placeholder. Entering a frequency or choosing a band no longer turns the FT8/FT4 decoder on (and mutes the speaker) by itself; a preset that does so says it and offers to turn it off. Memories ask before delete or a duplicate save, never overwrite when full and get short names. Clearer seek, speaker, browser audio and calibration labels, time zone under Station, larger touch targets on phones.

## 2.35 (2026-11-29)

### Added

- V3S: the battery percentage is shown on the LCD.
- `/api/perf` reports band switch timing.

### Changed

- Redesigned web page: dark layout with a seven-segment frequency, icon tiles, two columns on desktop and a bottom tab bar on phones. Calibration moved out of the settings drawer. Both boards.
- V3S: new LCD main and FT8 screens with a bottom tab bar (Tune, Mode, FT8, Menu) driven by the encoder. From the main screen the menu is now two clicks away.
- V3S: one click from the web page or the serial port opens the menu directly.

## 2.34 (2026-11-29)

Source: <https://github.com/hoanb1/esp32s3-si4732-radio>


### Added

- V3S board profile (ESP32-S3 N16R8, receive only): SI4732 audio capture on GPIO11 (needs one wire from SI4732 `LOUT`, see [hardware mods](https://github.com/hoanb1/esp32s3-si4732-radio/blob/main/docs/source/mods.md#v3s-audio-wire-to-io11)) with spike filtering, FT8/FT4 decoding, audio streaming to the web page, and capture diagnostics at `/api/audio_diag`.
- Callsign, grid locator, antenna text and PSK Reporter upload (off by default) can be set on the device (Settings menu) and on the web page.
- Receiver crystal error (**PPM**) can be set on the device (it was web and serial only).
- **Auto** calibration: sets the PPM value from a reference carrier at 5, 10 or 15 MHz or the current frequency, on the device and on the web page.
- One **Calibration** entry (LCD submenu and web card) holds PPM, Auto, USB offset and LSB offset.
- The per-band SSB calibration is replaced by one USB and one LSB offset for all bands. On first start they are set to the average of the non-zero per-band values. The web action `save_cal` is replaced by `cal_offset`.
- Local time with a configurable time zone, and the clock and IP address on the LCD.
- Per-digit tuning on the web page: arrows, mouse wheel or arrow keys step each digit of the frequency. It replaces the row of kHz and MHz step buttons; only the SSB fine-tune buttons remain.
- Firmware update over Wi-Fi on the V3S: the **Firmware** card of the web page, with a progress bar and automatic roll back to the previous version if the new one does not stay up. **The first V3S install of this version must be done over USB with `ats-mini.ino.merged.bin`** (new partition table; this resets the settings); later updates can go over Wi-Fi ([instructions](https://github.com/hoanb1/esp32s3-si4732-radio/blob/main/docs/source/flash.md#updating-over-wi-fi-v3s)). The classic build has no updates over Wi-Fi.
- Requests that come through a public proxy or Cloudflare tunnel are refused (403) by the firmware update, Wi-Fi settings and login settings pages.
- Run-time statistics at `/api/perf`.
- A refreshed **About** screen (board and radio chip, build, station, IP, features, credits) and an **About** card on the web page, fed by `/api/about`; a source code link on every web page and a QR code of it on the device. Makefile and CI builds show the git commit next to the build date.
- New LCD screens (radio and FT8/FT4) on the V3S, and a compact receive-first web page in the same theme that fits a 390 px phone screen.


### Changed

- Web audio sounds cleaner: proper upsampling to 48 kHz, rumble filter, speech lift, gain with limiter, optional **NR** gate, level and clip meter, and a higher SI4732 level while the speaker is muted.
- Build profiles are now `classic` (ESP32, receive and transmit) and `v3s` (receive only). The upstream ESP32-S3 OSPI/QSPI profiles were removed.
- The firmware no longer ships default Wi-Fi credentials.
- Faster response: the V3S LCD is refreshed one stripe at a time, settings are saved in small steps, and band and mode switches stall for less time (loading the SSB patch still takes about 1.4 s).


### Fixed

- Fix a settings race between the web page and the main loop, an Auto Cal crash when a run ends, garbled `/api/status` replies under parallel requests, and invalid JSON for Wi-Fi names or log lines containing backslashes or control characters. The SSB calibration migration is retried if the old values cannot be read.
- V3S: FM (and the other bands) tuned about 1000 ppm low (about 94 kHz at 91 MHz) because the reference clock carried the classic board's crystal trim. Redo **Auto** calibration if you saved a PPM value measured before this fix.
- The web waterfall keeps one look from page load on: the history now has the same resolution, colours and level scaling as the live rows (on the V3S a full page of history appears within about 2 s), and the automatic level changes smoothly.
- Choosing a band or a mode now adjusts the other one instead of locking it.
- 80 m FT4 dial frequency, FT4 on 1840 kHz, and PSK Reporter spot frequencies now include the BFO.
- A web socket race in the network task, unescaped text in JSON replies, an empty digital mode request, and short screenshot timeouts.
- FT4 decoding, and crashes when decoding FT4 and at boot.
- Volume and brightness are saved, the screen wakes correctly from sleep, and screenshots are current.
- The web interface no longer sends saved Wi-Fi or login passwords to the browser.


### Removed

- The non-functional Bluetooth setting and other unused code.

## 2.33 (2025-09-22)


### Changed

- Adjust gamma for display ID 0x04858552 so the themes look closer to how they were designed (at least Orange now doesn't look like a lemon).

## 2.32 (2025-09-16)


### Removed

- Remove the dynamic CPU frequecy feature introduced in v2.31 (it caused sound artifacts when rotating the encoder). [#244](https://github.com/esp32-si4732/ats-mini/issues/244)
- Do not show the "Add" hint on an empty memory slot to prevent confusion with click vs short press.


### Changed

- Avoid drawing background color when drawing text. This dramatically helps UI customization modding efforts (like setting a background image instead of a plain color, [for example](https://github.com/esp32-si4732/ats-mini/discussions/240)). [#239](https://github.com/esp32-si4732/ats-mini/issues/239)
- Move the Web UI credentials form fields below the Wi-Fi settings. [#241](https://github.com/esp32-si4732/ats-mini/issues/241)


### Fixed

- Fix Wi-Fi connection issue to 2nd or 3rd access point configured on the settings web page. [#244](https://github.com/esp32-si4732/ats-mini/issues/244)

## 2.31 (2025-09-13)


### Removed

- Remove faster tuning in Seek mode on SSB and in Scan mode via press & rotate in favor of the new accelerated encoder control.
- Remove the ENABLE_HOLDOFF compile-time option.


### Added

- Encoder acceleration.
- Encoder click now cancels the EiBi schedule download process.


### Changed

- Reduce the upper CB band limit to 28MHz. [#205](https://github.com/esp32-si4732/ats-mini/issues/205)
- Independent USB/LSB calibration values. WARNING: this change will reset the bands settings. [#220](https://github.com/esp32-si4732/ats-mini/issues/220)
- Render partial frequency numbers on the tuning scale around screen edges. [#235](https://github.com/esp32-si4732/ats-mini/issues/235)
- Disable the Memory menu timeout (it is a surfing mode like Seek or Scan). Short press (0.5 sec) saves/clears a slot, click closes the menu.
- EXPERIMENTAL: overclock the I2C bus to 800kHz (affects Si4732).
- Set CPU freq to 240 MHz on encoder rotation, drop back to 80 MHz after 10 seconds of no activity. This results in snappier UI.


### Fixed

- Fix AVC wrapping to avoid selecting odd AVC values. [#207](https://github.com/esp32-si4732/ats-mini/issues/207)
- Add 100ms delay after Si4732 POWER_ON to fix the "Si4732 not detected" issue [#213](https://github.com/esp32-si4732/ats-mini/issues/213)
- Fix misbehaving squelch when changing bands.

## 2.30 (2025-08-07)


### Added

- Add Scan mode. Press the encoder for 0.5 seconds to rescan, press & rotate to tune using a larger step. The scan process can be aborted by clicking or rotating the encoder.


### Changed

- Switch from EEPROM to Preferences library to store the receiver settings. This change removes some old limitations and enables more flexible settings management. WARNING: upgrading to this firmware version from an older one will reset the settings. Also a forced reset might be required (hold the encoder and power on the receiver). [#94](https://github.com/esp32-si4732/ats-mini/issues/94)
- Mute audio amp during seek action to prevent audible artifacts. [#190](https://github.com/esp32-si4732/ats-mini/issues/190)
- Display "Loading SSB" message in the zoomed menu area.
- Extend the 16m broadcast band a bit to include CRI on 17490.
- Increase the number of memory slots to 99.


### Fixed

- Do not lose SSB sub kHz digits when storing Memory slots. [#109](https://github.com/esp32-si4732/ats-mini/issues/109)
- Restore saved bandwidth.
- Use default step when switching modes or memories.

## 2.28 (2025-07-01)


### Added

- Add UTC+5:30 offset for India (Asia/Kolkata). Users with offsets greater than 5:30 might need to readjust their timezone settings (menu indexes have been shifted).
- Enable PSRAM using different build artifacts for OSPI and QSPI ESP32-S3 modules. For more info see <https://esp32-si4732.github.io/ats-mini/flash.html#firmware-files>.


### Changed

- Much better seek sensitivity (SI4735 library patch by @zhang-chong). [#129](https://github.com/esp32-si4732/ats-mini/issues/129)
- 200kHz FM step now uses odd frequencies (99.1, 99.3, etc). [#161](https://github.com/esp32-si4732/ats-mini/issues/161)

### Fixed

- Fix loud clicks when changing bands/modes on the PCB version without the mute circuit. [#103](https://github.com/esp32-si4732/ats-mini/issues/103)
- Do not shadow station names by zoomed menu in the seek mode. [#157](https://github.com/esp32-si4732/ats-mini/issues/157)

## 2.27 (2025-06-07)


### Added

- Allow connecting to the receiver's web UI using the atsmini.local mDNS name in addition to an IP address. [#145](https://github.com/esp32-si4732/ats-mini/issues/145)


### Changed

- Disable Seek mode (menu) timeout.


### Fixed

- Clear RSSI, SNR, and station name when doing normal Seek. [#146](https://github.com/esp32-si4732/ats-mini/issues/146)
- Fix backwards EiBi seek from 30000kHz.

## 2.26 (2025-06-02)


### Added

- Show DHCP-assigned IP address on the About system screen.


### Fixed

- Fix crash when trying download the EiBi schedule in offline mode. [#132](https://github.com/esp32-si4732/ats-mini/issues/132)
- Fix timeout when connecting to Wi-Fi access points.

## 2.25 (2025-05-31)


### Removed

- Disable EEPROM backup/restore option on the settings web page. If you used this feature to restore the EEPROM and now see strange bugs when switching bands, please reset the receiver settings.


### Fixed

- Fix blinking RDS and static frequency name.

## 2.24 (2025-05-30)


### Added

- EiBi schedule support, see https://esp32-si4732.github.io/ats-mini/manual.html#schedule


### Fixed

- Reapply Squelch after waking up from CPU Sleep mode. [#127](https://github.com/esp32-si4732/ats-mini/issues/127)

## 2.23 (2025-05-26)


### Added

- Ability to select FM de-emphasis setting based on region. [#85](https://github.com/esp32-si4732/ats-mini/issues/85)
- Show MAC-address on the receiver status web page. [#114](https://github.com/esp32-si4732/ats-mini/issues/114)
- Add ALL-CT RDS options for those who prefer precise time over WiFi.
- EEPROM backup/restore via the receiver web interface. Restore only works on compatible firmware versions.
- New optional UI layout with large S-meter and S/N-meter.


### Fixed

- Escape quotes in web form fields (like SSIDs & passwords). [#113](https://github.com/esp32-si4732/ats-mini/issues/113)
- Fix the AVC bug, huge thanks to Dave (G8PTN)! [#117](https://github.com/esp32-si4732/ats-mini/issues/117)

## 2.22 (2025-05-23)


### Removed

- Removed the Mute menu option. Use short press instead while in the volume adjustment mode.


### Added

- Experimental Squelch option based on RSSI threshold. Unlikely to work in SSB mode. To turn it off quickly, short press (>0.5 sec) the encoder button in the Squelch menu mode. [#32](https://github.com/esp32-si4732/ats-mini/issues/32)
- Help screen and system info screen (see `Settings->About`). The help screen is also displayed on first start.


### Changed

- Use short press to delete a memory slot.


### Fixed

- Fix restoring memory slots that belong to the bands with the same names. [#100](https://github.com/esp32-si4732/ats-mini/issues/100)

## 2.21 (2025-05-21)


### Changed

- Make the Wi-Fi icon a bit more lightweight.


### Fixed

- Disable the automatic tuning capacitor. [#97](https://github.com/esp32-si4732/ats-mini/issues/97)
- NTP time synchronization no longer ignores seconds.

## 2.20 (2025-05-18)


### Added

- Direct frequency input mode. Press and rotate the encoder to select the step (digit or "half-digit"), rotate the encoder to adjust the frequency, use short press to align frequency to the current step. To exit the mode, click the encoder or wait for a couple of seconds. [#26](https://github.com/esp32-si4732/ats-mini/issues/26)
- `Settings->UTC Offset` now affects the displayed time (whether it was received from RDS or NTP). [#44](https://github.com/esp32-si4732/ats-mini/issues/44)
- `Settings->Scroll Dir.` option to reverse the menu scroll direction. [#79](https://github.com/esp32-si4732/ats-mini/issues/79)
- Add SNR to the serial console log.
- Stop the automatic seek process by clicking the encoder button (exit by rotating it still works).
- Use press+rotate for manual fine tuning in Seek mode.
- Wi-Fi mode to sync time over NTP, view the receiver status and Memory slots.


### Changed

- Experimental: re-enable automatic antenna capacitor on FM, MW and 160M bands (as it was in 1.06 and earlier), plus reset it when switching between AM bands. [#13](https://github.com/esp32-si4732/ats-mini/issues/13)
- The short press (volume) shortcut is no longer global (now works only in VFO mode) and can be used by menus and other modal modes. [#26](https://github.com/esp32-si4732/ats-mini/issues/26)
- SSB tuning is now aligned to the current step. [#76](https://github.com/esp32-si4732/ats-mini/issues/76)
- Completely silence speaker output on mute. [#78](https://github.com/esp32-si4732/ats-mini/issues/78)
- Decrease RSSI & SNR thresholds in FM/AM seek modes.
- Theme editor can be enabled or disabled via the `T` terminal command, without recompiling the firmware.


### Fixed

- Set seek step according to the current step. [#5](https://github.com/esp32-si4732/ats-mini/issues/5)
- SSB memory slots now store frequencies with 100Hz precision. Serial commands that work with memory slots now expect frequencies in Hz. [#79](https://github.com/esp32-si4732/ats-mini/issues/79)
- Fixed wrong menu titles. [#80](https://github.com/esp32-si4732/ats-mini/issues/80)
- Fix audible clicks when scrolling over empty memory slots.


### Improved Documentation

- Add web-based Memory slot edit/backup/restore tool: <https://esp32-si4732.github.io/ats-mini/memory.html>

## 2.14 (2025-05-06)


### Added

- Zoomed menu mode for accessibility purposes (enabled via Settings->Zoom menu). [#71](https://github.com/esp32-si4732/ats-mini/issues/71)
- Serial commands `$` and `#` to backup and restore memory slots.


### Changed

- Extended 75M and 90M band boundaries.

## 2.13 (2025-05-01)


### Added

- Add Seek menu - automatic scan on AM/FM, faster tuning step on SSB. [#26](https://github.com/esp32-si4732/ats-mini/issues/26)
- CPU sleep mode (light sleep) to reduce the power consumption even more.


### Changed

- Increase seek timeout from 8 seconds to 10 minutes.


### Fixed

- Get rid of the short display blink that shows some visual garbage at power on.

## 2.12 (2025-04-29)


### Removed

- Remove the main menu counter.


### Added

- Added RDS radio text, program type, and PI code. Can be enabled via Settings->RDS. [#9](https://github.com/esp32-si4732/ats-mini/issues/9)
- Memory menu to store favorite stations. Press the encoder on an empty slot to store the current frequency and mode, rotate the encoder to select a slot. WARNING: this firmware version resets the receiver settings. [#56](https://github.com/esp32-si4732/ats-mini/issues/56)
- Add `I` and `i` hotkeys to tweak the calibration value. Add separate BFO and calibration fields to the remote log. [#60](https://github.com/esp32-si4732/ats-mini/issues/60)
- Add 10kHz step for WFM mode
- Add `Settings->Sleep Mode`. Controls whether the encoder is locked or not during sleep. Unlocked mode allows tuning (and setting the volume) with less self-induced noise.


### Changed

- Remote encoder keys changed. Use `R` and `r` to rotate it and `e` to click.


### Fixed

- Get rid of 1M and other AM steps in LSB/USB steps menu [#15](https://github.com/esp32-si4732/ats-mini/issues/15)
- Extend the 25, 31, 41, 49, and 60 meter bands. [#50](https://github.com/esp32-si4732/ats-mini/issues/50)

## 2.11 (2025-04-22)


### Added

- Added named frequencies database with FT8 and SSTV frequencies as samples.
- New Magenta color theme


### Changed

- Make RDS clock optional, move it to the info panel. To enable it, set `Settings->RDS` to `PS+CT`. Also clock is synchronized only once until the receiver or RDS CT is turned on and off (this helps to avoid getting wrong time from incorrectly configured FM stations).  WARNING: this firmware resets the receiver settings! [#39](https://github.com/esp32-si4732/ats-mini/issues/39)
- Added DID/DST registers display to About screen.
- Added RGB color bar to About screen.
- Set the default sleep timeout to 0 (disabled)


### Fixed

- Use BGR color order on the GC9307 display type [#41](https://github.com/esp32-si4732/ats-mini/issues/41)
- Fixed display of CB channels. [#51](https://github.com/esp32-si4732/ats-mini/issues/51)
- SSB calibration wasn't applied when changing bands or modes. Now it is. [#53](https://github.com/esp32-si4732/ats-mini/issues/53)

## 2.10 (2025-04-18)


### Changed

- Move Calibration to the Settings menu
- New bands list: more bands, different names and limits, sorted by modulation type for faster switching. WARNING: this change resets the receiver settings!
- Pixel-wise tuning scale scrolling
- Simplify remote serial output, change encoder keybindings. Use `E` and `e` to simulate the encoder rotation, `p` to push the button.


### Fixed

- Fix the screenshot palette. You can use the following oneliner to make a screenshot: `echo -n C | socat stdio /dev/cu.usbmodem14401,echo=0,raw | xxd -r -p > /tmp/screenshot.bmp` [#40](https://github.com/esp32-si4732/ats-mini/issues/40)
- Autodetect the display type and invert/mirror the picture if needed [#41](https://github.com/esp32-si4732/ats-mini/issues/41)
- Fix SSB band limits checks [#46](https://github.com/esp32-si4732/ats-mini/issues/46)
- Hopefully fix the SSB noise tone issue [#46](https://github.com/esp32-si4732/ats-mini/issues/46)
- The "EEPROM Resetting" screen is not hidden

## 2.00 (2025-04-15)


### Added

- New Space theme.


### Changed

- Major code refactoring: split code into modules, get rid of global variables, etc. Huge thanks to Marat Fayzullin for doing the heavy lifting. [#35](https://github.com/esp32-si4732/ats-mini/issues/35)
- Bump ESP32 Arduino core to 3.2.0
- Disable delayed screen update by default
- Remove the Z timezone marker from RDS clock.

## 1.09 (2025-04-03)


### Added

- + Now aligning frequency to the step when tuning in AM and FM modes. [#30](https://github.com/esp32-si4732/ats-mini/issues/30)
- **RDS Time Synchronization**: Added support for displaying the current time synchronized via RDS (Radio Data System) when tuned to FM stations broadcasting time information. The time is displayed below the battery icon and includes a "Z" suffix to indicate UTC time. The time display is only visible after successful synchronization with an RDS signal. [#34](https://github.com/esp32-si4732/ats-mini/issues/34)


### Changed

- Make the Night color theme less bright, fix theme length

## 1.08 (2025-03-25)


### Added

- Support press+rotate for faster SSB tuning [#4](https://github.com/esp32-si4732/ats-mini/issues/4)
- Add channel information for CB. Support European and Russian channel lists from A to H. [#21](https://github.com/esp32-si4732/ats-mini/issues/21)


### Changed

- The default CB channel has been changed to the most popular frequency in Russia 27135 kHz (C15E). [#21](https://github.com/esp32-si4732/ats-mini/issues/21)
- Remove some delays and extra screen repaints (might or might not make the tuning process a bit faster)


### Fixed

- Fix getLastStep for LW/MW [#18](https://github.com/esp32-si4732/ats-mini/issues/18)
- Fix the volume shortcut bug with active menu [#20](https://github.com/esp32-si4732/ats-mini/issues/20)

## 1.07 (2025-03-21)


### Fixed

- Reenable USB Serial [#12](https://github.com/esp32-si4732/ats-mini/issues/12)
- Fix ANTCAP value readings [#13](https://github.com/esp32-si4732/ats-mini/issues/13)
- Disable automatic antenna capacitor [#13](https://github.com/esp32-si4732/ats-mini/issues/13)

## 1.06 (2025-03-20)


### Changed

- Unmute the audio on volume middle press shortcut [#1](https://github.com/esp32-si4732/ats-mini/issues/1)
- Lock encoder rotation during sleep, [#8](https://github.com/esp32-si4732/ats-mini/issues/8)
- Redraw the battery indicator in iOS style [#11](https://github.com/esp32-si4732/ats-mini/issues/11)
- Print tuning capacitor value to Serial port

## 1.05 (2025-03-16)


### Added

- Add EEPROM write icon
- New color themes: Bluesky, eInk, Pager, Orange, Night, Phosphor
- Support for color themes
- Theme editor. To enable it, recompile the firmware with THEME_EDITOR=1 and connect via USB serial port. Press @ to print the current theme, change it using any text editor (see themes.h for details), then press ! and paste the updated theme (effective until the receiver is powered off). Once you are happy, add the resulting colors to themes.h. Check out a useful color picker as well https://chrishewett.com/blog/true-rgb565-colour-picker/


### Changed

- Add repo URL to the About screen, hide battery


### Fixed

- Fix tuner scale height on MW1 & MW2 bands

## 1.04 (2025-03-12)


### Changed

- Refactor the code to make it more DRY
- Return the Volos Project UI with some changes. The new s-meter also serves as a stereo indicator on FM.

## 1.03 (2025-03-11)


### Added

- Add screenshot feature, new command to toggle serial log. Send "C" over the serial port to make a screenshot, then feed the resulting HEX dump to the "xxd -r -p" command to get a BMP image. Use the "t" command to toggle the serial log.


### Changed

- Center and underline the menu headers. Thanks to R8ADR for the patch


### Fixed

- Fix "P" (button press) serial command

## 1.02 (2025-03-11)


### Added

- * Display timeout has been added (Settings > Sleep), a value of zero disables the timeout
  * Turning the display off/on by long pressing the encoder (2 seconds). This reduces QRM from the display
  * Added "O" and "o" commands (display off and on) to the serial port protocol
- AM/FM station search by scrolling with the encoder pressed (the search can also be stopped by rotating the encoder)
- Pressing the encoder for more than 0.5 seconds triggers volume adjustment (this compensates the Volume menu option no longer being highlighted by default)


### Changed

- * The menu has been reorganized, and the Spare items have been removed
  * A Settings menu has been added, and the display brightness adjustment option has been moved there
  * The position in the main menu and settings menu is remembered (until power is turned off)
  * The startup splash screen has been moved to Settings > About (but the reset of settings by turning on the receiver with the encoder pressed still works)
  * The Seek Up/Down menu items have been removed
- Changed the charging indicator (lightning icon instead of the EXT text)


### Fixed

- Fixed the duplication of the MW2 band name

## 1.01 (2025-03-11)

Identical to 1.01 by Dave (G8PTN), just recompiled for `esp32:esp32@3.1.3` Arduino core.

### Added

- Added "MODE" configuration per band (FM, AM, LSB, USB)


### Changed

- Improved tuning speed by delaying the display updates

## 1.00 (2025-03-11)

Identical to 1.00 by Dave (G8PTN), just recompiled for `esp32:esp32@3.1.3` Arduino core.

### Added

- Added "Brightness" menu option

  * This controls the PWM from 32 to 255 (full on) in steps of steps of 32
  * When the brightness is set lower than 255, PSU or RFI noise may be present
- Added "Calibration" menu option

  This allows the SI4732 reference clock offset to be compensated per band
- Added Automatic Volume Control (AVC) menu option. This allows the maximum audio gain to be adjusted.
- Added GPIO1 (Output) control (0=FM, 1 = AM/SSB)
- Added a REMOTE serial interface for debug control and monitoring
- User interface modified:

  * Removed the frequency scale
  * Set "Volume" as the default adjustment parameter
  * Modifed the S-Meter size and added labels
  * All actions now use a single press of the rotary encoder button, with a 10s timeout
  * Added status bar with indicators for Display and EEPROM write activity
  * Added unit labels for "Step" and "BW"
  * Added SSB tuning step options 10Hz, 25Hz, 50Hz, 0.1k and 0.5k
  * Added background refresh of main screen
- VFO/BFO tuning mechanism added based on Goshante ATS_EX firmware

  * This provides "chuff" free tuning over a 28kHz span (+/- 14kHz)
  * Compile option "BFO_MENU_EN" for debug purposes, manual BFO is not required


### Changed

- Modified FM steps options (50k, 100k, 200k, 1M)
- Modified the audio mute behaviour

  * Previously the rx.setAudioMute() appeared to unmute when changing band
  * The "Mute" option now toggles the volume level between 0 and previous value
- Modified the battery monitoring function

  * Uses set voltages for 25%, 50% and 75% with a configurable hysteresis voltage
  * Added voltage reading to status bar
- Settings for AGC/ATTN, SoftMute and AVC stored in EEPROM per mode

  AGC/ATTN (FM, AM, SSB), SoftMute (AM, SSB), AVC (AM, SSB)


### Fixed

- Fix compilation errors related to ledc* calls

  https://docs.espressif.com/projects/arduino-esp32/en/latest/migration_guides/2.x_to_3.0.html#ledc
