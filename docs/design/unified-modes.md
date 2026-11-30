# One radio screen for every mode (V3S LCD and web)

Decoding is a mode, not a place. There are no decoder pages, menu entries or tab bars.

## Mode
`FM, AM, LSB, USB, CW, FT8, FT4, SSTV, CW text, RTTY`, picked in the Mode element, in place.
Picking a decoder mode starts its decoder; picking another mode (or FM band) stops it.

## Shared on every screen
Status bar (clock, IP, sleep moon, speaker, Wi-Fi, battery), Mode, Band and frequency edited in
place, seek on the dial scale, the knob focus ring, Scan, Menu and Memory.

## Same behaviour in every mode
| Function | Rule |
|---|---|
| Tune, seek | The decoder stays on |
| Band | The decoder stays on (FT8/FT4/SSTV move to the band's dial); the FM band ends it |
| Scan | The decoder pauses for the sweep and resumes after it |
| Memory | A memory stores the mode; recalling it starts that decoder, or stops the running one |
| Volume, mute | The status bar speaker; turning down to the bottom mutes in decoder modes |
| Power, Sleep Timer | Unchanged |

## Content area
Only this part differs: the FT8/FT4 table and waterfall, the SSTV image, the CW/RTTY text.
- A push on the content hands it the knob (FT8/FT4: view, SSTV: saved images, CW/RTTY: scroll);
  push, hold or 3 s idle gives it back.
- One `⋯` element on the content area holds the decoder's settings (View, Clear, My Station,
  PSK Report; Reverse, Clear text; saved images).

## Web
One page. The mode switch swaps only the content card; its settings sit behind the same `⋯`.

## Device screenshots (.37)
![FM](unified-fm.png) ![FT8](unified-ft8.png)
