# User Manual

## Quick guide (V3S)

All versions are [beta](versions.md). This guide describes **v2.41-beta.2**, the latest beta the radio installs online (not fully tested). Items marked 🧪 are new in 2.41 and not in v2.40. Read [Notes and caution](cautions.md) first.

![V3S radio screen](_static/v3s-main.png)

*The radio screen. In the screenshots the IP address is replaced by "radio IP".*

### 🎛️ Knob and touch

| | Knob | Web page |
|---|---|---|
| Pick | Turn: a focus ring moves over the elements | |
| Open | Click (under 0.8 s) | Click or tap the element |
| Back | Hold (0.8 s) | Close the panel |

There is no tab bar on the radio screen: every element you see opens its own function.

### 📻 Mode, then Band

1. Click **Mode**. A list drops under it.
2. Turn: the receiver follows. Click to keep it. Hold, or wait 5 s, to cancel.
3. Click **Band** and choose the same way.

The mode leads: **Band** offers only the bands the current mode can use (VHF only in FM) and never changes the mode. Modes: FM, AM, LSB, USB, CW, FT8, FT4, SSTV, CW text, RTTY, NAVTEX, WEFAX.

![Mode and Band drop lists](_static/v3s-lists.png)

### 🔢 Tune and seek

* Click the **frequency**, pick the digit, turn. It closes after 2 s idle.
* Click the **dial scale** at the bottom, then turn to seek the next station.

### 🔊 Speaker

| | v2.40 | 🧪 2.41 beta |
|---|---|---|
| Click the speaker, turn | Change the volume | Change the volume |
| Mute | Turn down to 0 | Click again (every mode, FT8 too), or turn down to 0 |
| Unmute | Turn up | Click again, or turn up |
| Close | Click, hold or 2 s idle | Hold or 2 s idle |

On the web page the **Radio speaker** button mutes and unmutes. Muting stops only the speaker: web audio and the decoders keep running.

![Speaker edit: sounding and muted](_static/v3s-speaker.png)

*🧪 Beta: the speaker open (left) and muted by a click (right).*

### 🔍 Scan

1. Click **Scan**. The current band is swept with the speaker muted.
2. Turn through the stations found: the radio tunes to each one.
3. Click a station: **Save to Memory**, **Name it** or **Close**. **Rescan** measures again.
4. **Back**, **Exit** or hold: leave, staying on that station.

Web page: **Band scan** card, click a peak to tune.

### ★ Memory

1. Click the **station name** (it reads **Memory** when there is none).
2. Turn to preview, click to recall. A memory also stores the mode, so an FT8 memory starts FT8.
3. Save, rename, delete: click the category row, switch **Edit entries** on, click a row.

Web page: **Export** and **Import** back up and restore the memories as a file.

### 📡 FT8 and FT4

V3S needs the [audio wire to IO11](mods.md#v3s-audio-wire-to-io11) (see there for which boards).

1. Click **Mode**, choose **FT8** or **FT4**. The radio tunes the dial frequency of the band.
2. Click the decode area, turn to change the view (list, waterfall, map). **⋯** holds the settings.

| Time source | v2.40 | 🧪 2.41 beta |
|---|---|---|
| Network (NTP) | Needed: connect to Wi-Fi | Used when there |
| No network time | Web page: **Set UTC from browser**, or **Sync slot to :00** at the start of a slot | The slot grid is found from the signals |

🧪 In the beta the FT8 screen shows the state and the correction in seconds: **Scan** (searching: empty slots shift the grid by a quarter slot until stations decode), **Sync** (locked to the signals) or **NTP**. Without NTP it needs stations on the band, and it can take several slots.

![FT8 screen with the decode list](_static/v3s-ft8.png)

*🧪 Beta FT8 screen, searching the slot grid (**Scan +0.0**). Call signs and grid locators are masked.*

### 🚢 NAVTEX (V3S)

Navigation and weather warnings to ships (SITOR-B, 100 baud, 170 Hz shift). V3S needs the [audio wire to IO11](mods.md#v3s-audio-wire-to-io11). Receive only.

1. Open a preset of the **Coast** group: **NAVTEX 518 kHz** (international, English), **490 kHz** (national languages) or **4209.5 kHz**. Or tune USB 1 kHz below the frequency and click **Mode**, choose **NAVTEX**.
2. The status row shows **Search** until the signal is found, then **Sync**; after a message header, the station letter, the subject and the message number. Click the text area and turn to scroll.

* The dial of the presets is 517.0, 489.0 and 4208.5 kHz: the two tones then sit around 1000 Hz. The decoder follows them up to 300 Hz off, ignores signals further away, and finds the tone sense itself.
* `*` marks a character that was lost in both of its two transmissions.
* A station transmits only in its time slots (some minutes every four hours). 518 and 490 kHz need an antenna that receives medium wave; a short whip receives little there.
* Tested with generated audio (`tools/navtex_test.cpp`); not yet confirmed with an on-air message.

### 🗺️ Weather fax (V3S)

HF radiofax (WEFAX): weather charts and satellite pictures, 120 lines per minute, IOC 576, FM on a 1900 Hz subcarrier (black 1500 Hz, white 2300 Hz). V3S needs the [audio wire to IO11](mods.md#v3s-audio-wire-to-io11). Receive only.

1. Open a preset of the **Weather fax** group, or tune **USB 1.9 kHz below** the listed frequency and click **Mode**, choose **WEFAX**.
2. Wait. The start tone (300 Hz) and the phasing lines align the picture, and it grows line by line; the stop tone (450 Hz) ends it. Joining in the middle: **⋯ → Start now** (there is then no phasing, so move the left edge on the web page).
3. Web page: the full 904-pixel picture, **Save PNG**, **Start** and **Stop**. Click a column to make it the left edge.
4. Upright lines that lean mean the two clocks differ: set **Slant** (**⋯ → Slant ±10 ppm**, or the box on the web page; **Use measured** takes the value found on the phasing lines). It applies to the lines still to come and is saved.

* The radio shows the newest picture at a quarter of its size; click it and turn to scroll back.
* The radio keeps the last 1200 rows (20 minutes) in RAM until restart. Leave the web page open to collect a long picture, and save it before switching the radio off.
* A start tone is needed, or at least phasing lines. A chart takes 8 to 20 minutes; stations send them on fixed time tables.
* Tested with generated audio (`tools/wefax_test.py`); not yet confirmed with an on-air chart.

Preset frequencies, from the US National Weather Service list [Worldwide Marine Radiofacsimile Broadcast Schedules](https://www.weather.gov/media/marine/rfax.pdf), edition of 7 March 2025. The list gives the assigned frequency; the USB dial of the preset is 1.9 kHz lower. The list is not a promise that a station is on the air or audible where you are; some of its entries are many years old.

| Station | Listed (kHz) | USB dial of the preset (kHz) |
|---------|--------------|------------------------------|
| JMH Tokyo | 3622.5, 7795, 13988.5 | 3620.6, 7793.1, 13986.6 |
| HLL2 Seoul | 5857.5, 7433.5, 9165 | 5855.6, 7431.6, 9163.1 |
| XSQ Guangzhou | 4199.75, 8412.5, 12629.25 | 4197.85, 8410.6, 12627.35 |
| HSW64 Bangkok | 7395 (the list marks it as possibly the carrier: try 7395 too) | 7393.1 |
| VMC Charleville, Australia | 11030, 13920 | 11028.1, 13918.1 |
| NMC Point Reyes | 8682, 12786 | 8680.1, 12784.1 |
| KVM70 Honolulu | 9982.5 | 9980.6 |
| DDK3 Hamburg (shift ±425 Hz instead of ±400, greys a little off) | 7880 | 7878.1 |

### 🔄 Online update

Needs Wi-Fi with Internet access. It installs only the release GitHub marks **Latest**, not pre-releases.

* Radio: **Menu → System → Update → Check**, then **Install** and push again to confirm.
* Web: **Menu → System → Firmware → Online → Check → Install**.

![Radio Update page](_static/v3s-update.png)

*The radio's **Update** page before a check.*

Keep the power on until the radio has restarted and for 30 s more. Details, file upload and problems: [Updating over Wi-Fi](flash.md#updating-over-wi-fi-v3s).

### 🌐 Web page

Open the radio's IP address (shown on the radio screen) in a browser on the same network.

![Web page: tuning, volume and memories](_static/web-main.png)

*Top of the web page on a computer; the IP address is replaced by "radio IP".*

### ⬇️ First install

Use <https://hoan.uk/hardware/amberwave>: see [Installer on hoan.uk](flash.md#installer-on-hoanuk).

## Main screen (classic board)

![](_static/screenshot-main.png)

* **RSSI meter** (top left corner), also serves as a mono/stereo indicator in FM mode (one/two rows).
* **Settings save icon** (right after the RSSI meter). The settings are saved to non-volatile memory after 10 seconds of inactivity. The V3S saves them silently, without an icon.
* **Wi-Fi icon** (top right area near the battery). Different colors indicate the connection status.
* **Battery status** (top right corner). It doesn't show the voltage when charged, see [#36](https://github.com/esp32-si4732/ats-mini/issues/36#issuecomment-2778356143). The only indication that the battery is charging is the hardware LED on the bottom of the receiver, which turns ON during charging.
* **Band name and modulation** (VHF & FM, top center). See the [Bands table](#bands-table) for more details.
* **Info panel** (the box on the left side), also **Menu**. The parameters are explained in the [Menu](#menu) section.
* **Frequency** (center of the screen).
* **FM station name** (RDS PS) or **frequency name** (right below the frequency). A frequency name appears for some popular frequencies like FT8, SSTV, CB channels, or a shortwave [schedule](#schedule). On the classic board it can also display the current **menu option** using a bigger font when the Zoom Menu setting is enabled.
* **Tuning scale** (bottom of the screen). Can be replaced with additional RDS fields (RT, PTY) when extended RDS is enabled.

## Alternative UI

![](_static/screenshot-smeter.png)

The differences are:

* **Stereo indicator** is on the right side of the band and mode (VHF & FM).
* **Tuning scale** (right under the station name). Numbers on the left & right sides are the band limits.
* **S/N Meter** (in dB). The range is 0...127 and the visual indicator linearly displays this range.
* **RSSI & S-Meter** (the number is in dBµV, the meter is in S-points). Please note that the RSSI range is also 0...127 (no negative values) and according to [these tables](https://dl4zao.de/_downloads/Dezibel.pdf) any values below S4 on HF (rssi < 4) and below S7 on VHF (rssi < 2) are bogus. Thus it is very far from being precise, and also depends on the antenna impedance.

Both meters can be replaced with additional RDS fields (RT, PTY) when extended RDS is enabled.

## Controls

Controls are implemented through the encoder knob:

| Gesture                | Result                                                                |
|------------------------|-----------------------------------------------------------------------|
| Rotate                 | Tunes frequency, navigates menu, adjusts parameters.                  |
| Click (<0.5 sec)       | Opens menu, selects.                                                  |
| Short press (>0.5 sec) | Volume shortcut in VFO mode, context-dependent action in other modes. |
| Long press (>2 sec)    | Sleep on/off.                                                         |
| Press and rotate       | Direct frequency input mode, fine tuning in Seek mode.                |

On the V3S the encoder differs from the table: a **click** (any press under 0.8 s) opens, selects or confirms and never leaves; a **hold** (0.8 s) goes back one level. There is no sleep gesture: sleep is set in **Menu → System → Power** or by the **Sleep Timer**, and any push wakes the radio. It only changes what is highlighted, and tunes only while **Tune** is open (digit highlighted) or on the Scan page. On the radio screen the knob moves a focus ring over the elements on it (see [V3S menu](#v3s-menu)): rotate to pick one and click to open it, hold to come back. In **Tune** (click the frequency) a click opens the digit selector (turn picks the digit, click confirms it); in **Volume** (click the speaker) a click keeps the level; and on the **Scan** page a turn tunes to the station and a click runs the selected row. On the FT8/FT4/SSTV screens the knob changes the view and a click shows the focus ring. A click or turn sent from the web page or the serial port works like the knob. **Volume** changes the level and **Memory** opens the memory list (recall, save, rename and delete); Mode, FT8/FT4 and everything else are in **Menu**. The web page has the **Volume**, **Memory** and **Menu** tabs too: Volume and Memory open a panel over the page, and Menu opens a drawer with the groups **Receiver**, **FT8**, **Display**, **Network and Time**, **Stations**, **System** and **About**. See [V3S menu](#v3s-menu).

### Direct frequency input mode

* Press and rotate the encoder to select the digit.
* Rotate the encoder to adjust the frequency.
* Use short press to align frequency to the selected digit.
* To exit the mode, click the encoder or wait for a couple of seconds.

## Menu

The menu can be invoked by clicking the encoder button and is closed automatically after a couple of seconds.

* **Mode** - FM (only available on the VHF band); LSB, USB, AM (available on other bands). The receiver doesn't support the NFM mode (on any band, including the CB) due to limitations of the SI4732 chip. The Mode list also has **CW** (USB with the 0.5 kHz filter) on the V3S; there is no automatic pitch offset, so tune a few hundred Hz below the signal. The mode leads: **Band** offers only the bands the current mode can use and never changes the mode (in FM only VHF; in the other modes every band but VHF). Changing the mode keeps the band and frequency, unless the band cannot use it: FM moves to VHF, and leaving FM returns to the last HF band. FT8, FT4 and SSTV in the mode list tune to their dial frequency; on the V3S, turning further in the same edit returns to the station you came from.
* **Band** - List of [Bands](#bands-table).
* **Volume** - 0 (silent) ... 63 (max). The headphone volume level can be low (compared to the built-in speaker) due to limitation of the initial hardware design. Use short press to mute/unmute. On the V3S this mutes only the speaker (the same switch as the web page): web audio and the decoders keep running, and so does a headphone output fed before the amplifier switch.
* **Seek** - Seek up or down on AM/FM, normal tuning on LSB/USB (hardware seek function is not supported by SI4732 on SSB). Rotate or click the encoder to stop the seek. Use short press to switch between the seek and [schedule](#schedule) modes. Use press and rotate for manual fine tuning.
* **Scan** - Scan a frequency range and plot the RSSI (S) and SNR (N) graphs (unfortunately, these metrics are almost meaningless in SSB modes due to SI4732 patch limitations). Both graphs are normalized to 0.0 - 1.0 range. While the Scan mode is active, short press the encoder for 0.5 seconds to rescan. To abort a running scan process click or rotate the encoder.
  On the V3S, **Scan** is a button of the radio screen, under the BW and AGC tiles. Opening the page sweeps the whole current band once (at most 450 steps around the tuned frequency) with the speaker muted, then lists up to 8 strongest stations (signals in SSB and CW): turning onto a row tunes there so you hear it (CW: the dial sits 500 Hz, or 1 kHz with the 1.0k filter, to the side so the tone is audible); **Back**, **Exit** or a hold leave the page and stay on the last station turned to. A click on a station opens its actions: **Save to Memory** (pick a slot; an occupied one asks to replace it), **Name it** (the name editor: a saved station is renamed, a new one is named and then saved in the slot you pick) and **Close**. **Rescan** measures anew. A click or hold during the sweep cancels it, returns to the starting frequency and lists what was found so far. It works in FM (100 kHz steps), AM (9 or 10 kHz on MW/LW, 5 kHz on SW), SSB and CW (1 kHz steps, up to 450 kHz per sweep). In SSB and CW the radio switches to the AM detector with its 1 kHz filter for the sweep, because the SI4732 signal reading in SSB barely follows the tuning, then reloads SSB (a short extra wait at the end). The web page has a **Band scan** card above the waterfall: optional range, signal bars, click a peak to tune. Scanning on the radio, and from the web page, pauses a running decoder (FT8, FT4, SSTV, CW, RTTY) for the sweep and resumes it afterwards. The web interface on the local network has no password.
* **Memory** - 99 slots to store favorite frequencies. Short press on an empty slot to store the current frequency, short press twice to erase a slot (turning the knob cancels), switch between stored slots by rotating the encoder, click to exit the menu. It is also possible to edit the memory slots via [serial port](#serial-interface) or via the [web based tool](memory.md) in Google Chrome.
* **Squelch** - mute the speaker when the RSSI level is lower than the defined threshold. Unlikely to work in SSB mode. To turn it off quickly, short press the encoder button while in the Squelch menu mode.
* **Bandwidth** - Selects the bandwidth of the channel filter.
* **AGC/ATTN** - Automatic Gain Control (on/off) or Attenuation level. The attenuator is not applicable to SSB mode.
* **AVC** - Sets the maximum gain for automatic volume control (not applicable to FM mode).
* **SoftMute** - Sets softmute max attenuation (only applicable to AM/SSB).
* **Settings** - Settings submenu.

## Settings menu

* **Brightness** - Display brightness level (10...255). The minimal one draws about 80mA of the battery power, the default one about 100mA, the max level about 120mA.
* **Calibration** (ruler icon) - Submenu. Rotate to select, click to open or confirm, long press to go back one level (while sleep is on, a long press keeps its usual function).
  * **PPM** - Receiver crystal error in 0.1 ppm steps (-1500...1500, + = receiver tunes high). Applied to AM and SSB tuning, so the dial frequency used for FT8/FT4 and PSK Reporter spots is corrected; FM is not changed.
  * **Auto** - Sets **PPM** from a reference carrier. Choose 5, 10 or 15 MHz (time signal stations) or **Current** (the tuned AM or SSB frequency) and click. Click again to stop while it measures. When it finishes, choose **Save** or **Cancel**; the radio then returns to the previous frequency. It needs a clean carrier close to the dial frequency.
  * **USB offset** - Hz added to the BFO in USB on all bands (-2000...2000, 10 Hz steps, default 0).
  * **LSB offset** - The same for LSB.

  The web page has the same four controls under **System** in the menu drawer.
* **RDS** - Radio Data System options: PS - radio station name, CT - time, RT - text, PTY - genre, ALL (EU/US) - everything. Note that the time can be transmitted either in UTC or in local timezone, as well as be completely bogus. The clock is synchronized only once, so you can pick the right time source (switch the receiver power off and on to resync it again).
* **UTC Offset** - Affects the displayed time, whether it was received via RDS or NTP.
* **FM Region** - FM de-emphasis time constant by region (50µs for EU/JP/AU and 70µs for the US).
* **Theme** - Color theme. The V3S has five (Amber, Lime, Ocean, Night red, Mono), used by every screen and by the web page.
* **UI Layout** (classic board) - Alternative UI layouts. For now there is just one alternative UI with large S-meter and S/N-meter.
* **Zoom Menu** (classic board) - Display the currently selected menu item using a larger font (accessibility option).
* **Scroll Dir.** - Menu scroll direction for clockwise encoder turn.
* **Sleep** - Automatic sleep interval in seconds (0 - disabled).
* **Sleep Mode** - Locked - lock the encoder rotation during sleep; Unlocked - allow tuning the frequency in sleep mode; CPU Sleep - the maximum power saving mode. With the display being on, default brightness, and Wi-Fi the power consumption is about 170mA, without Wi-Fi 100mA, Locked/Unlocked modes draw about 70mA, CPU sleep mode draws about 40mA.
* **Load EiBi** - download the EiBi [schedule](#schedule) (requires Wi-Fi internet connection).
* **PC Control** - Let WSJT-X and logging programs read and set the radio over the network (off by default). See [PC control](#pc-control-wsjt-x-and-loggers).
* **Wi-Fi** - Wi-Fi mode: Off (default), Access Point, Access Point + Connect, Connect, Sync Only. More details on that below.
* **Station** - Callsign, grid locator and antenna text, entered with the encoder: rotate to pick a character, press to advance (`~` ends the text), long press to save. A second long press on an invalid entry discards it. The same values are on the web page.
* **PSK Report** - Send FT8/FT4 decodes to [PSK Reporter](https://pskreporter.info) about every 5 minutes (off by default). Needs Wi-Fi, a callsign and a grid locator. Your callsign, locator and antenna text become public.
* **About** - Informational screens; turn the knob to page through Info (board, radio chip, build, callsign/grid, IP), Source (QR code of the repository), Features, Credits, Help and System. The web page shows the same information in its **About** card.

## Power and Sleep Timer (V3S)

**Menu → System → Power** has four independent settings. Each is **On** (never turns off by itself), **Off** (now) or **Off after** an idle time, and is saved.

| Item | Delays | Timer restarts on | When off |
|---|---|---|---|
| Screen | 10 s, 30 s, 1 m, 5 m | knob or button | Backlight and drawing stop; radio, audio, Wi-Fi and decoders keep running. A push shows the screen |
| Wi-Fi | 1 m, 5 m, 15 m, 30 m, 1 h | knob, web or API activity; held while a web client or web audio is connected | Network stops |
| Speaker | 15 m, 30 m, 1 h, 2 h | knob | Amplifier off |
| Sleep | 5 m, 15 m, 30 m, 1 h, 2 h | knob; held while FT8, FT4, SSTV or WEFAX receive | Everything off, only a knob push wakes |

A knob push turns back on whatever a timer turned off. Wi-Fi or Speaker set to **Off** stays off until changed in the menu. Sleep **Off** sleeps at once (radio menu only) after showing "Push knob to wake".

**Menu → Sleep Timer** is a bedtime countdown (15, 30, 45, 60, 90 or 120 minutes). The knob does not restart it; a moon and the minutes left show in the status bar. At zero the volume fades out over 10 s and the radio sleeps, even while decoding. It is not kept across a restart.

## V3S menu

The LCD **Menu** starts with **Band** and **Mode**, then four groups (two levels, at most seven rows each). Rows that do not apply are greyed out and keep their place.

| Group | Rows |
|---|---|
| Receiver | Bandwidth, AGC/ATT, Squelch, Audio DSP (AVC, Soft Mute) |
| Display | Brightness, Theme, Units (kHz or MHz), Sleep Behaviour, Scroll Direction |
| Network and Time | Wi-Fi, UTC Offset, Load EiBi, PC Control |
| System | Power, Memory groups, Calibration, FM (Region, RDS), About |

Holding the encoder goes back one level without saving. Every list starts with a **Back** row, and **Memory** and **Menu** lists end with **Exit**, which returns to the radio screen. Editors preview while you turn, push confirms and hold cancels. **Sleep Timer** (below **Mode**) and **Power** (in **System**) are described in [Power and Sleep Timer](#power-and-sleep-timer-v3s). A click on the About page does nothing. There is no Zoom Menu on the V3S.

On the radio screen the knob moves a focus ring over the elements: turn to move, click to open the one under the ring. Every element that shows information leads to its function. The web page (both boards) does the same: click the board name (About), the Wi-Fi badge or IP address (Wi-Fi), the clock or sync badge (Time zone), the battery (Power), the memory badge (System), the mode badge (mode buttons), the S-meter, RSSI and SNR (AGC), the stereo pill or the **BW** tile (Bandwidth), the station name (Memory sheet, or it starts FT8 when it says so), the BFO chip (BFO) and the spectrum (Waterfall card). Turning right goes through the station (Mode, Band, frequency, scale), how it is received, **Scan**, **Memory** and **Menu**, then the status bar, and wraps; turning left from Mode reaches the status bar. The order is:

| Element | Opens |
|---------|-------|
| Mode (e.g. FM) | A list under the label: FM, AM, LSB, USB, CW, FT8, FT4, SSTV, CW text, RTTY, NAVTEX, WEFAX |
| Band (e.g. VHF) | A list under the label |
| Frequency | **Tune** |
| Dial scale (bottom edge) | Seek |
| BW, AGC tiles | Edited in place |
| S-meter, RSSI, SNR | **AGC / attenuator** |
| Stereo (only with a stereo pilot) | **FM** page |
| **Scan** button (under the tiles) | Its page |
| Station name / RDS text, else the name of the memory or preset on this frequency, else "Memory" | **Memory** (recall or save) |
| **Menu** button (beside **Scan**) | The menu |
| Clock | **UTC Offset** |
| IP address | **Network** page |
| Sleep Timer moon (only while it runs) | **Sleep Timer** |
| Speaker | **Volume** |
| Wi-Fi icon and signal / "AP" | **Wi-Fi** mode |
| Battery | **Power** page |

The radio screen has no tab bar; the dial scale is at the bottom edge. The signal meter (S units, bar, RSSI in dBuV, SNR) sits beside Mode and Band; the two rows under the frequency belong to the station name, shown large or on two lines when long, with the RDS radio text under it. **Stereo** is shown above the frequency unit. The signal history graph only shows information; the theme name and save icon of the theme editor are not focusable. The FT8, FT4, SSTV, CW text, RTTY, NAVTEX and WEFAX modes use the same screen: the status bar, Mode, Band, frequency, **Scan**, **Menu** and **Memory** stay, and only the area below them changes (the decode table or waterfall, the received image, or the decoded text). The knob order is the same: Mode, Band, frequency, scale, **Scan**, **Memory**, **Menu**, then the content area and **⋯** (in place of BW to Stereo) and the status bar. Picking such a mode starts its decoder and picking another mode stops it; tuning, seek and band changes keep it running (the FM band ends it). A memory stores the mode, so recalling it lands straight in that decoder. On the radio itself these modes give the screen to the content area: only the status bar and a slim line (Mode, Band, frequency) stay. A click on that line, or the knob resting 3 s on it, shows **Scan**, **Memory**, **Menu** and the dial scale again; they fold when the knob returns to the content, after 10 s unused, or in another decoder mode. A click on the content area gives it the knob (FT8/FT4: view, SSTV: saved images, CW/RTTY/WEFAX: scroll); a click, a hold or 3 s idle gives it back. The **⋯** button on the content area holds the decoder's settings.

Open the frequency to tune (click, or press and rotate, to select the digit; hold goes back, and so does 2 s idle, keeping the frequency). A click on the dial scale starts seek mode (amber frame): each turn of the knob seeks the next station up or down (AM and FM use the chip's seek; SSB and CW step through the signals of the last band scan; a click or turn stops a running seek), and a click, a hold or 3 s idle leaves it with the focus still on the scale. For a few seconds after the knob is used a hint over the signal history says what a click opens; after 3 s idle the focus returns to the last used element, which is remembered. A page opened straight from the radio screen (**Power**, **Network**, **FM**, **FT8**) goes back to it. In unlocked sleep a turn does not tune. **Mode** and **Band** drop a list under their label (five rows, the choice marked): turning scrolls it and the receiver follows, a click keeps the choice, and a hold or 5 s idle restores the old one. **BW**, **AGC** and **Volume** are changed where they are: the element turns amber and the receiver follows each turn. For **BW** and **AGC** a click or 2 s idle keeps the value with the focus still on the element (a hold restores the old value). In **Volume** (🧪 2.41 beta) a click mutes or unmutes the speaker, in every mode (also when the **Power** menu had switched it off), and the status bar shows **Mute** with a struck speaker; a hold or 2 s idle closes it, keeping the value. In v2.40 a click closes it. Turning to 0 also mutes, and turning up unmutes. In **Memory** a click recalls, and **Back**, **Exit** or a hold leave; to save, rename or delete, click the category row above the list, switch **Edit entries** on, and a click on a row opens its actions (an empty row always does). Deleting asks for confirmation. A group opens on the entry nearest the current frequency. **Menu → System → Memory groups** hides the groups you do not use from the list (the **Memories** group always stays; the web page still shows every group).

On the web page the drawer groups follow the same order. The web page is one page for every mode: the mode buttons swap only the card under the receiver card (decode list, SSTV image, weather fax or CW/RTTY/NAVTEX text), and that card’s settings sit behind its **⋯** button. QSO/Transmit, WSPR, Heard me, the stations map and the waterfall palette stay on the page and have a link row in the drawer. Power and the Sleep Timer are in the **Display** group; Load EiBi is only in the radio menu.

## PC control (WSJT-X and loggers)

The radio can act as a [Hamlib](https://hamlib.github.io/) `rigctld` network server, so WSJT-X and logging programs read and set its frequency and mode. It is off by default. Switch it on with **PC Control** (V3S: **Menu > Network and Time**; classic board: **Settings**) or on the web page under **Advanced options > PC control**.

In the program choose rig **Hamlib NET rigctl** (model 2) and the network server `<radio IP>:4532`. In WSJT-X (**Settings > Radio**) set **PTT Method** to **VOX**, **Split Operation** to **None** and **Mode** to **USB** or **Data/Pkt**. To try it from a terminal:

```shell
rigctl -m 2 -r <radio IP>:4532 F 7074000 M USB 3000
```

* **Frequency and mode** can be read and set: 150 kHz - 30 MHz in LSB, USB, CW and AM, and 64 - 108 MHz FM. The mode leads: a frequency outside the current band switches to a band that fits and keeps the mode. PKTUSB and PKTLSB work as USB and LSB. A passband picks the narrowest filter at least that wide (AM, LSB, USB).
* **No transmit.** The radio cannot send the computer's audio, so PTT on is refused. There is one VFO (VFOA) and no split.
* **One program at a time.** A second connection is refused. A program silent for 30 s loses its place: the next attempt closes it and the one after that connects.
* While a program is connected and talking, the Wi-Fi off timer does not run.
* The port has **no password**, even when the web page has a login. Switch it on only in a network you trust and never forward the port to the Internet.

## Wi-Fi

The Wi-Fi mode (2.4GHz only) can be used for the following purposes (for now):

* Time synchronization via NTP (Network Time Protocol).
* Download the EiBi shortwave schedule.
* Viewing the receiver status (frequency, RSSI/SNR, volume, battery voltage, etc).
* Viewing, editing and deleting the Memory slots and the built-in presets. An edited or deleted preset can be reset to its default, one by one or all at once; firmware and EiBi updates keep your changes.
* Manage the receiver settings.

There are a couple of modes:

* **Off** (default)
* **AP Only** - Access Point mode. The receiver creates its own access point called `Amberwave-Radio` and starts the web server on <http://10.1.1.1>.
* **AP+Connect** - Access Point mode + try to connect to one of the three configured access points. If the connection succeeds, the receiver will synchronize the time every 5 minutes and start the web server on both <http://10.1.1.1> and a dynamic IP address it got from the configured access point.
* **Connect** - try to connect to one of the three configured access points, start the web server on a dynamic IP, then synchronize the time every 5 minutes.
* **Sync Only** - same as Connect, but Wi-Fi will be disabled after a successful time synchronization.

Initial configuration:

* Enable the **AP Only** mode (the receiver will briefly display its 10.1.1.1 IP address).
* Connect to the `Amberwave-Radio` access point from your phone or computer. There is no internet connection available on this access point. When connecting from a phone, it might be necessary to switch off the mobile data connection and any VPN/firewall software.
* Open a browser and visit the following URL: <http://10.1.1.1>. The status web page should open.
* Click the `Config` link. Here you can configure up to eight access points the receiver will try to connect to, add an optional login and password (they protect the settings, Wi-Fi changes and firmware update, not the receiver controls), and set a time zone and other settings. Clocks on the LCD and the web page use this time zone (**UTC Offset** in the menu, default UTC+7); FT8 timing and PSK Reporter stay in UTC. Saved passwords are never sent back to the browser: leave a password field blank to keep the stored one. To remove a saved Wi-Fi password, clear its SSID and save; to remove the login, clear the username.
* After that, switch the Wi-Fi mode to **AP+Connect** or **Connect** (the receiver will briefly show its new dynamic IP address it got from a configured access point).
* Now connect your phone/computer to the same access point and open the new URL to check whether the receiver connected to the internet.

From now on you can switch the modes as you want and connect to your receiver either via the `Amberwave-Radio` internal access point (if enabled, mostly useful when there are no access points around), or via an external access point and a dynamic IP address.

```{hint}
When on the go, you can set up a mobile Wi-Fi hotspot on your smartphone and use it to connect the receiver to the internet.
```

<!-- ### Receiver settings available via Wi-Fi only -->

## Web page tuning

Each digit of the large frequency on the web page has a ▲ above it and a ▼ below it (shown on hover, and always on touch screens). Click an arrow, use the mouse wheel over a digit, or focus a digit and press the up and down arrow keys to step that place; the value carries into the higher digits and stops at the band limits. Click the number itself to type a frequency.

## Schedule

The receiver can download the [EiBi](http://eibispace.de/dx/sked-b26.csv) shortwave schedule and use it to display broadcasting stations, allowing you to quickly tune to them. Here’s how it works:

* The schedule only needs to be downloaded once via [Wi-Fi](#wi-fi). It will be stored in the receiver's flash memory so it doesn't need to be fetched every time the device powers on.
* To display scheduled stations correctly, the receiver’s clock must be set. The simplest and most battery-preserving way is to configure a Wi-Fi internet connection and then switch it to Sync Only mode. The UTC offset setting doesn’t matter, as the receiver syncs via NTP in UTC. A less reliable alternative is to use RDS CT, but this requires finding a station that broadcasts UTC time (not local time).
* Once set up, the receiver will display station names currently broadcasting on specific frequencies (only scheduled times are considered; days of the week are ignored for now).
* You can quickly jump between stations using the Seek mode (marked by a clock icon). To switch between modes, short press the encoder while in Seek mode (not on the V3S, where the **◀ ▶** buttons always search for signals).

## Reset

To reset the receiver settings (current band, frequency, favorite stations, downloaded schedule, etc):

1. Switch off the receiver
2. Press and hold the encoder
3. Turn on the receiver
4. Release the encoder after the `Resetting Preferences` message appears

## Bands table

| Name | Min frequency | Max frequency | Default mode |
|------|---------------|---------------|--------------|
| VHF  | 64 MHz        | 108 MHz       | FM           |
| ALL  | 150 kHz       | 30000 kHz     | AM           |
| 11M  | 25600 kHz     | 26100 kHz     | AM           |
| 13M  | 21500 kHz     | 21900 kHz     | AM           |
| 15M  | 18900 kHz     | 19100 kHz     | AM           |
| 16M  | 17400 kHz     | 18100 kHz     | AM           |
| 19M  | 15100 kHz     | 15900 kHz     | AM           |
| 22M  | 13500 kHz     | 13900 kHz     | AM           |
| 25M  | 11000 kHz     | 13000 kHz     | AM           |
| 31M  | 9000 kHz      | 11000 kHz     | AM           |
| 41M  | 7000 kHz      | 9000 kHz      | AM           |
| 49M  | 5000 kHz      | 7000 kHz      | AM           |
| 60M  | 4000 kHz      | 5100 kHz      | AM           |
| 75M  | 3500 kHz      | 4000 kHz      | AM           |
| 90M  | 3000 kHz      | 3500 kHz      | AM           |
| MW3  | 1700 kHz      | 3500 kHz      | AM           |
| MW2  | 495 kHz       | 1701 kHz      | AM           |
| MW1  | 150 kHz       | 1800 kHz      | AM           |
| 160M | 1800 kHz      | 2000 kHz      | LSB          |
| 80M  | 3500 kHz      | 4000 kHz      | LSB          |
| 40M  | 7000 kHz      | 7300 kHz      | LSB          |
| 30M  | 10000 kHz     | 10200 kHz     | LSB          |
| 20M  | 14000 kHz     | 14400 kHz     | USB          |
| 17M  | 18000 kHz     | 18200 kHz     | USB          |
| 15M  | 21000 kHz     | 21500 kHz     | USB          |
| 12M  | 24800 kHz     | 25000 kHz     | USB          |
| 10M  | 28000 kHz     | 29700 kHz     | USB          |
| CB   | 25000 kHz     | 28000 kHz     | AM           |

## Web audio

**Web audio** plays the radio in the browser (6 kHz sample rate, up to about 2.7 kHz of audio). The page upsamples it to 48 kHz, cuts rumble below 150 Hz, lifts speech slightly, adds gain and limits peaks. The row under the button shows the received level and a **Clip** lamp; **NR** quietens the gaps between signals and is remembered by the browser.

Outside FT8/FT4, while the speaker is muted from the web page (or the FT8 speaker switch), the SI4732 runs at a high fixed level for a cleaner signal and steps down if the input clips. Switching the speaker on restores your volume. A headphone output fed before the amplifier switch gets the same high level.

## Public access

Requests that arrive through a reverse proxy or a Cloudflare tunnel (they carry a `Cf-Connecting-IP`, `Cf-Ray` or `X-Forwarded-For` header, or come from the one LAN tunnel host set in the firmware, `TUNNEL_HOST` in `Network.cpp`) are **listen-only**: the visitor can watch, listen and change what is received (tuning, band, mode, filters, volume, mute, scan, recalling a memory). Everything else, such as saving or deleting, Wi-Fi, login, firmware update and transmit, gets `403`; use the radio's local address for that. The public view still shows the call sign and grid locator. The radio recognises remote visitors only by these headers and that address, so a plain port forward is **not** protected. See [Notes and caution](cautions.md#web-page-security).

## Web page URL parameters
The page applies these query parameters once on load (in this order); unknown or invalid values are ignored. TX, enable, send and auto are never available through the URL.

| param | meaning |
|---|---|
| `band` | band name before the bracket, case-insensitive, e.g. `20m ham` (`band=20m+ham`), `40m ham`, `vhf fm` |
| `mode` | `usb`, `lsb`, `am`, `fm`, `cw`, `ft8`, `ft4` |
| `freq` | frequency: plain number below 1000000 = kHz (`14074`, `15680.4`), 1000000 or more = Hz (`15680400`); or with a suffix `k`/`khz`, `m`/`mhz`, `hz` (`15.6804m`). The band is switched automatically. AM/FM round to whole kHz, SSB keeps the fraction |
| `bw` | bandwidth index (0..) or label of the current mode, e.g. `2.2k` |
| `vol` | 0..63 |
| `audio` | `1` starts web audio; browsers keep it paused until the first click on the page |

Example: `http://<radio-ip>/?band=20m+ham&mode=usb&freq=14074&vol=40&audio=1`

Behind an HTTPS reverse proxy the page opens its WebSocket as `wss://`. There is no login by default: do not expose the radio to the Internet without access control.

## Serial interface

A USB-serial interface is available to control and monitor the receiver. Use [PuTTY](https://www.chiark.greenend.org.uk/~sgtatham/putty/latest.html) or Picocom to connect to the serial port.
Alternatively, open the following web terminal in Google Chrome: <https://www.serialterminal.com/>. A list of commands:
[ESP32 documentation](https://docs.espressif.com/projects/esp-idf/en/v5.0/esp32/get-started/establish-serial-connection.html#verify-serial-connection) notes that the default serial settings are 115200 8N1, though 9600 8N1 may be a bit more reliable.

| Button       | Function            | Comments                                                                                     |
|--------------|---------------------|----------------------------------------------------------------------------------------------|
| <kbd>R</kbd> | Rotate Encoder Up   | Tune the frequency up, scroll the menu, etc                                                  |
| <kbd>r</kbd> | Rotate Encoder Down | Tune the frequency down, scroll the menu, etc                                                |
| <kbd>e</kbd> | Encoder Button      | The <kbd>e</kbd> emulates a single push and can not be used for preferences reset or long press   |
| <kbd>V</kbd> | Volume Up           |                                                                                              |
| <kbd>v</kbd> | Volume Down         |                                                                                              |
| <kbd>B</kbd> | Next Band           |                                                                                              |
| <kbd>b</kbd> | Previous Band       |                                                                                              |
| <kbd>M</kbd> | Next Mode           | Next modulation                                                                              |
| <kbd>m</kbd> | Previous Mode       | Previous modulation                                                                          |
| <kbd>W</kbd> | Next Bandwidth      |                                                                                              |
| <kbd>w</kbd> | Previous Bandwidth  |                                                                                              |
| <kbd>A</kbd> | AGC/Att Up          | Automatic Gain Control or Attenuator up                                                      |
| <kbd>a</kbd> | AGC/Att Down        | Automatic Gain Control or Attenuator down                                                    |
| <kbd>L</kbd> | Backlight Up        |                                                                                              |
| <kbd>l</kbd> | Backlight Down      |                                                                                              |
| <kbd>I</kbd> | SSB offset Up       | USB or LSB offset of the current mode, 10 Hz                                                 |
| <kbd>i</kbd> | SSB offset Down     | USB or LSB offset of the current mode, 10 Hz                                                 |
| <kbd>O</kbd><kbd>^</kbd> | Sleep On | Two characters, so that a stray serial byte does not blank the screen |
| <kbd>o</kbd> | Sleep Off           |                                                                                              |
| <kbd>t</kbd> | Toggle Log          | Toggle the receiver monitor (log) on and off                                                 |
| <kbd>C</kbd> | Screenshot          | Capture a screenshot and print it as a BMP image in HEX format                               |
| <kbd>$</kbd> | Show Memory Slots   | Show memory slots in a format suitable for restoring them after the reset                    |
| <kbd>#</kbd> | Set Memory Slot     | Example `#01,VHF,107900000,FM` (slot, band, frequency, mode). Set freq to 0 to clear a slot. |
| <kbd>T</kbd> | Theme Editor        | Toggle the [theme editor](development.md#theme-editor) on and off                            |
| <kbd>@</kbd> | Get Theme           | Print the current color theme                                                                |
| <kbd>!</kbd> | Set Theme           | Set the current color theme as a list of HEX numbers (effective until a power cycle)         |

```{hint}
To edit/backup/restore the Memory slots, you can open this [web based tool](memory.md) in Google Chrome.
```

The following comma separated information is sent out on the serial interface when the monitor (log) mode is enabled:

| Position | Parameter        | Function          | Comments                            |
|----------|------------------|-------------------|-------------------------------------|
| 1        | APP_VERSION      | F/W version       | Example 201, F/W = v2.01            |
| 2        | currentFrequency | Frequency         | FM = 10 kHz, AM/SSB = 1 kHz         |
| 3        | currentBFO       | BFO               | SSB = Hz                            |
| 4        | ssbOffset        | BFO               | USB/LSB offset, Hz                  |
| 5        | bandName         | Band              | See the [bands table](#bands-table) |
| 6        | currentMode      | Mode              | FM/LSB/USB/AM                       |
| 7        | step             | Fixed (1k, FM 10k) |                                     |
| 8        | bandwidthIdx     | Bandwidth         |                                     |
| 9        | agcIdx           | AGC/Attn          |                                     |
| 10       | volume           | Volume            | 0 to 63 (0 = Mute)                  |
| 11       | remoteRssi       | RSSI              | 0 to 127 dBuV                       |
| 12       | remoteSnr        | SNR               | 0 to 127 dB                         |
| 13       | tuningCapacitor  | Antenna Capacitor | 0 - 6143                            |
| 14       | remoteVoltage    | ADC average value | Voltage = Value x 1.702 / 1000      |
| 15       | remoteSeqnum     | Sequence number   | 0 to 255 repeating sequence         |

In SSB mode, the "Display" frequency (Hz) = (currentFrequency x 1000) + currentBFO

### Making screenshots

The screenshot function is intended for interface and theme designers, as well as for the documentation writers. It dumps the screen to the serial console as a BMP image in the HEX format. To convert it to an image file, you need to convert the HEX string to binary format.

A quick one-liner for macOS and Linux (change the `/dev/cu.usbmodem14401` serial port name as needed):

```shell
echo -n C | socat stdio /dev/cu.usbmodem14401,echo=0,raw | xxd -r -p > /tmp/screenshot.bmp
```
