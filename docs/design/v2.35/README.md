# v2.35 UI redesign mockups

Three directions for the V3S LCD (320×170) and the web page (desktop 1280 px, mobile 390 px). These are design mockups only: hand-built SVG with sample data (FM 91.00 MHz "VOV GT", FT8 14.074 MHz, Auto Cal against BPM 10000 kHz). No firmware or web code changed.

## Files

Each direction has seven PNGs, named `<direction>-<screen>.png`:

| Screen | Size (px) |
|---|---|
| `lcd-main`, `lcd-ft8`, `lcd-menu`, `lcd-calibration`, `lcd-main-light` | 640×340 (2× of 320×170) |
| `web-desktop` | 1280×880 |
| `web-mobile` | 390×1096 to 390×1200 |

Directions: `a-signal-deck`, `b-meridian`, `c-field-radio`.

## Shared rules

- Icon set: one 24×24 stroke-icon style modelled on Lucide, drawn by hand as SVG paths (no icon library is bundled).
- Icons come with a short visible label; status is icon + colour + short word; long help sits behind an info icon.
- LCD and web use the same colour tokens within a direction.
- Web keeps per-digit ▲▼ tuning and has no step-button row. It has Calibration, Firmware (LAN only), the audio player with NR and level meter, the waterfall and the source link.
- Dark theme first; one light (eInk-friendly) LCD screen per direction. Light web pages are not drawn.

## A. Signal Deck

[Open in opnai](https://opnai.net/design-editor?d=43137e718d664acb9badde9468eb11a4) · id `43137e718d664acb9badde9468eb11a4`

Zoned instrument panel: status bar, left info column (step, BW, volume, mini spectrum), mode badge, large seven-segment frequency, S bar, bottom dial with a red needle.

| Token | Dark | Light |
|---|---|---|
| background | `#0b0f14` | `#f4f6f3` |
| panel | `#141b23` | `#ffffff` |
| line | `#2a3644` | `#9fb0a8` |
| text | `#eef3f8` | `#14202b` |
| muted | `#8fa1b3` | `#55656f` |
| accent | `#2fd3c6` | `#0b7a74` |
| frequency / warning | `#ffc247` | `#14202b` (frequency) |
| good | `#4ade80` | `#17803d` |
| bad / needle | `#ff4d4d` | `#c62828` |
| other | good fill `#14301f`, waterfall `#08203a` `#134e6f` | off segment `#cdd6d0` |

Typography: Space Grotesk; frequency digits are seven-segment stroke paths.

Why: closest to a classic receiver, everything has a fixed place. Cost: the densest of the three, and the seven-segment digits need their own drawing routine.

## B. Meridian

[Open in opnai](https://opnai.net/design-editor?d=75b8e4642c934b95b0bf0b5ab514a69d) · id `75b8e4642c934b95b0bf0b5ab514a69d`

Flat and minimal: hairlines instead of boxes, a very large light-weight frequency, an LCD info rail (Step, BW, Vol, AGC). FT8 puts a full-width waterfall above a four-row decode list. The menu is one list with a value pane. Web desktop has a left icon-and-label rail; mobile has a bottom bar.

| Token | Dark | Light |
|---|---|---|
| background | `#000000` | `#ffffff` |
| surface | `#0a0a0a` | `#ffffff` |
| hairline | `#26323a` | `#b8c5cc` |
| text | `#f2f7fa` | `#0d1b24` |
| muted | `#7f929d` | `#546773` |
| accent | `#5bd1ff` | `#006a99` |
| good | `#7ee787` | `#14743a` |
| warning | `#ffb454` | `#a85a00` |
| bad / needle | `#ff5c7a` | `#c2183c` |
| other | selected `#072434`, waterfall `#031521` `#0d3d57` | track `#dbe3e7` |

Typography: Inter.

Why: the calmest and most legible frequency, cheap to draw (mostly lines and text). Cost: fewer items per LCD screen (menu shows 6 of 16).

## C. Field Radio

[Open in opnai](https://opnai.net/design-editor?d=4a80c848b2e54424a7d31a0bc7e539d9) · id `4a80c848b2e54424a7d31a0bc7e539d9`

High-contrast rugged tiles with a large lime frequency tile. A Tune / Mode / FT8 / Menu tab bar appears on web mobile and the LCD FT8 screen. The menu is a 4×4 grid showing all 16 items; calibration is a three-step wizard; FT8 puts the decode list first with a narrow vertical waterfall.

| Token | Dark | Light |
|---|---|---|
| background | `#11140c` | `#f2f4e9` |
| tile | `#1d2214` | `#ffffff` |
| line | `#3b4426` | `#b9c29c` |
| text | `#f4f6e8` | `#171b0e` |
| muted | `#a3ad88` | `#55603c` |
| accent | `#c6f432` | `#3f6212` |
| good | `#8ee04a` | `#2f6b12` |
| warning | `#ffb000` | `#9a5b00` |
| bad / needle | `#ff5436` | `#c22a10` |
| other | waterfall `#0a1a10` `#2b4d1e` | off segment `#d5dbbd`; frequency tile stays `#c6f432` |

Typography: Manrope 600 and 800.

Why: readable outdoors, large targets, whole menu visible at once. Cost: large filled areas, and the strongest visual character.

In the opnai design, use pages "Web desktop v2" and "Web mobile 390 v2". The two earlier web pages used text glyphs as icons and are superseded (kept, not copied here).

## Merged: Signal Field (build candidate)

[Open in opnai](https://opnai.net/design-editor?d=393b355d9a114ed095bd5b3017547fe3) · id `393b355d9a114ed095bd5b3017547fe3`

One mockup combining A, B and C (owner request). A, B and C are unchanged.

| File in `merged/` | Size (px) |
|---|---|
| `lcd-main.png`, `lcd-ft8.png` | 640×340 (2×) |
| `lcd-main-1x.png`, `lcd-ft8-1x.png` | 320×170 (1:1 legibility check) |
| `web-desktop.png` | 1280×880 (opnai page "Web desktop v2") |

Taken from each direction:

- **A (layout):** left info column with mini spectrum, amber seven-segment frequency, mode and band badges, bottom dial with a red needle.
- **B (readability):** larger digits, open spacing on black, Step / BW / Vol / AGC as icon + label + value rows.
- **C (outdoor contrast):** pure black and white with a lime accent, and the Tune / Mode / FT8 / Menu tab bar (icon + label; the current tab is a filled lime pill).

| Token | Value |
|---|---|
| background | `#000000` |
| panel | `#141b22` |
| line | `#3d4d5c` |
| text | `#ffffff` |
| muted | `#b9c6cf` |
| accent (selection) | `#c6f432` |
| frequency / warning | `#ffc22e` |
| good | `#7ee787` |
| bad / needle | `#ff5436` |

Typography: Manrope 700 and 800; frequency digits are seven-segment stroke paths. LCD text is 10 px or larger.

Limits:

- Sample data only. Checked on the 1:1 PNG, not on the physical LCD.
- The LCD tab bar shows the current section. How the encoder and buttons move between tabs is not designed.
- The tab bar takes 22 px, so the mockup has no room for a longer RadioText line on the main screen.
- The FT8 list drops the UTC column and shows five rows.
- The LCD Wi-Fi value is "-56" without the unit.
- Only the dark theme is drawn; no light, mobile, menu or calibration screens in this merged set.
- The opnai page "Web desktop" is an earlier draft with overlapping header status (kept, not copied here).

## Known limits

- Not checked on the physical 1.9" LCD, so small-text legibility is unconfirmed. The FT8 UTC and SNR columns in A are tight.
- A web pages still use text glyphs for a few small icons (footer links, carets, Start); replace them with the icon set if A is chosen.
- Web mobile does not show every secondary card. A omits Memories; B and C omit settings cards such as Station, PSKReporter, Display and Wi-Fi (B and C reach them through the Settings or Menu tab).
- The fonts shown are the mockup fonts. The LCD needs converted bitmap or smooth fonts, whose flash cost has not been measured.

## Menus and dialogs

Revision 2 below was approved and is implemented in the V3S firmware. opnai design `34447cca7e934e869e1341c3f992ad9d` ("ATS-Mini V3S v2.35 menus and dialogs"), <https://opnai.net/design-editor?d=34447cca7e934e869e1341c3f992ad9d>. It uses the "Signal Field" tokens above. LCD screens are drawn 1:1 at 320x170; PNGs are in `menus/`.

| PNG (`menus/`) | Screens |
| --- | --- |
| `lcd-1-menus.png` | Main menu (FM, FT8), Settings (top, end), Mode, Band, Step, Bandwidth, FT8 view |
| `lcd-2-values.png` | Volume, Volume muted, AGC, Attenuator, Squelch, SoftMute, AVC, Brightness, Sleep timeout |
| `lcd-3-choices.png` | UTC offset, FM region, Sleep mode, Wi-Fi mode, RDS, Theme, UI layout, PSK report, Zoom menu, Scroll direction |
| `lcd-4-calibration.png` | Calibration menu, PPM, USB offset (LSB alike), Auto Cal: reference, measuring, failed, result; PPM in FM |
| `lcd-5-operations.png` | Seek, Scan, Memory, Station editor, Station invalid, Digit tune, Clear log confirm, Loading SSB, Wi-Fi connecting, EiBi download and failed, Si4732 not detected |
| `lcd-6-about.png` | About pages: Info, Source code, Features, Credits, Manual, System |
| `web-1-settings-drawer.png` | Settings drawer: collapsed list; Station, PSKReporter, LCD display; Network, System, About |
| `web-2-dialogs.png` | Confirms (clear map, switch audio input, install firmware), Auto Cal states, USB/LSB offsets, firmware update states and login, Memories, map controls, help, select menu |

LCD pattern: 24 px header (icon, title, value or position), 24 px rows, lime fill for the focused item, lime outline for the current value, scroll bar on long lists, footer saying what turn, push and hold do. Long press goes back one level only in the calibration menus and saves in the Station editor; elsewhere it still toggles display sleep.

Proposed behaviour that today's firmware or web page does not have:

- LCD confirm before "Clear log".
- Web confirm dialogs replacing the browser `confirm()` boxes.
- Collapsed settings rows that show the current value.
- Auto Cal "Retry" button, and any layout of values (tiles, carousel, bandwidth curve) that differs from today's lists.

Limits:

- Sample data only (XV9AA OK30, 192.168.1.50, "HomeNet"). QR codes are placeholders; frequency glyphs are not redrawn (digit tune shows a placeholder).
- Checked on the PNG exports, not on the physical LCD or in a browser build.
- Not drawn: the FT8 transmit-only fields (source, drive, pin, enable, relay test), the FT8 decoder section and Options section expanded, mobile web.
- Some small web symbols are text glyphs; use the icon set when implementing.

### Menus and dialogs, revision 2: UX findings (approved, implemented)

Implemented for the LCD (`r2-1` to `r2-3`); for the web only the delete and duplicate dialogs were still missing (the rest of `r2-4` was already covered, except the `General` settings group and two-line memory names, which are not done). New opnai design `be4bd4d6a5fe4c60b2d1f997f6ddacef` ("ATS-Mini V3S v2.35 menus rev 2 (UX findings)"), <https://opnai.net/design-editor?d=be4bd4d6a5fe4c60b2d1f997f6ddacef>. The first round above is unchanged. Rev 2 redraws only what the findings touch; where the two differ, rev 2 is the proposal.

| PNG (`menus/`) | Screens |
| --- | --- |
| `r2-1-lcd-navigation.png` | Menu opening on Mode, Back row, menu end (Settings, Calibration, About), Settings (3 scroll positions), bottom tabs as status and as knob focus, exit rule |
| `r2-2-lcd-editors.png` | Volume (preview, cancelled, saved), Brightness, UTC offset, Step FM, SSB and AM, Station editor |
| `r2-3-lcd-calibration-about.png` | Calibration list, PPM and USB offset editors, Auto calibrate (choose, measuring, result, failed), About first and last page |
| `r2-4-web-dialogs.png` | Pending spinners, success and failure toasts, Memories list, delete confirm, duplicate warning, Settings drawer (General with Time zone, Calibration with info icons), product name ATS-Mini V3S |

| Finding | In the mockup |
| --- | --- |
| Value editor saves live, no cancel | Turn previews, push saves, hold cancels; the saved value stays visible and the footer says so |
| Exit level and opening row vary, no Back | Hold always goes one level back without saving; every list has a Back row; Menu opens on Mode, Settings on Brightness |
| Calibration and About too deep | Both move to the main menu after Settings; at most two levels |
| Step order | 10, 25, 50, 100, 500 Hz, 1k, 5k, 9k, 10k in a grid; no wrap |
| Settings icons | One distinct icon per row |
| Bottom tabs look clickable | Status-only style on the radio screen; pill focus and hint once the knob is on the tabs |
| Web: no feedback | Spinner on the pressed control, success toast, failure toast with Retry |
| Web: memory delete and names | Confirm with Cancel focused, 40 px buttons, full names, duplicate warning |
| Web: timezone, Cal/Auto | Time zone under General; PPM and Auto calibrate with info icons |

How this differed from the firmware and web page before it was implemented:

- Hold currently puts the display to sleep outside the calibration menus and saves in the Station editor. On the radio screen it would still sleep.
- The step tables in `Menu.cpp` are already ascending; the confusing order comes from the wrapping list.
- The tabs are already knob-selectable (push on the radio screen; the remote encoder skips this). Only their look changes.
- Auto Cal result replaces the Save/Cancel rows with push to save, hold to cancel. The Good/Fair quality word is not drawn and must be kept.
- Delete confirm, duplicate warning and the pending/toast states do not exist yet.

Limits:

- Sample data only; checked on PNG exports, not on the LCD or in a browser build. Frequency glyphs are untouched.
- Not covered: switching to FT8 and muting the speaker on a typed frequency or band change (UX finding 2), the slow band/mode response itself, Seek in SSB/FT8, page load time. Renaming the "FT8" tab when digital mode is off is not drawn.
