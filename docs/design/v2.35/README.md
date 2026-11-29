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
