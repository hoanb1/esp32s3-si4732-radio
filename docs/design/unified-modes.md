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

## Folded radio controls (LCD)
In a decoder mode the content area has the screen: under the status bar only a slim line stays
(`▼ Radio`, Mode, Band, frequency). Scan, Memory, Menu and the dial scale are folded away.
- A push on Mode, Band or the frequency, or the knob resting 3 s on one of them, unfolds the
  controls (the push also opens the editor).
- They fold again when the knob returns to the content area or `⋯`, after 10 s unused, or when
  the decoder mode changes. Leaving the decoder modes gives the normal radio screen.
- Folded: FT8/FT4 list 7 messages (5 unfolded), CW/RTTY 7 lines, the SSTV image is 127 px high.

## Knob order (V3S LCD)
Turning right walks the ring below and wraps; turning left from Mode reaches Back and the status
bar first. Hidden elements are skipped.

| Screen | Order |
|---|---|
| Radio | Mode, Band, Frequency, Scale (seek), BW, AGC, Signal row, Stereo, Scan, Station (Memory), Menu, Clock, IP, Sleep moon, Speaker, Wi-Fi, Battery, Back |
| Decoder | Mode, Band, Frequency, Scale (seek), Scan, Memory, Menu, Content, `⋯`, Clock, IP, Sleep moon, Speaker, Wi-Fi, Battery, Back |

- **Station** (Mode, Band, Frequency, Scale): the most used, in reading order; the mode leads
  because it decides which bands are offered. The scale is the other way to tune, so it follows
  the frequency.
- **Reception** (BW, AGC, Signal row, Stereo): how the tuned station sounds; the signal row opens
  AGC/ATT and Stereo (only with a pilot) the FM settings.
- **Finding** (Scan, Memory): going to another station.
- **Menu**: everything rarer, right after the daily controls.
- **Decoder content** (Content, `⋯`): takes the place after Menu, not after Frequency, because
  reaching it folds the controls; folded, the ring runs Mode, Band, Frequency, Content, `⋯`.
- **Status bar** (Clock to Battery): left to right as drawn, rarely changed.
- **Back**: last, one detent left of Mode.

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
![FT8 folded](unified-ft8-folded.png)
