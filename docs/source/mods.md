# Hardware mods

## V3S audio wire to IO11

The `v3s` firmware samples the receiver audio with the ESP32-S3 ADC. FT8/FT4 decoding, the SSTV, CW, RTTY, NAVTEX and WEFAX decoders, web audio and the web waterfall need this one wire:

| From | To |
|------|----|
| SI4732-A10 `LOUT` (pin 1) | ESP32-S3-WROOM-1 `IO11` (module pin 19, otherwise unused) |

Solder it with the power and the battery disconnected. Tuning and the speaker do not depend on it. The standalone sketch `tools/v3s-probe` prints the DC level and signal swing measured on IO11, which tells whether the wire carries audio.

### V3S board with the wire fitted

![Opened V3S receiver with the red audio wire](../hardware/v3s-open.jpg)

*The author's V3S unit, opened: board (top), battery and speaker (bottom). The loose red wire on the board is the audio mod. QR codes and serial numbers are covered.*

![Close view of the wire from SI4732 pin 1 to IO11](../hardware/v3s-io11-wire.jpg)

*The same unit: SI4732 `LOUT` (pin 1) to ESP32-S3 `IO11`. Use a thin insulated wire and check for solder bridges to the neighbouring pads.*

### V3.2 board (unconfirmed)

![V3.2 board with the IO11 pad and the SI4732 marked](../hardware/v32-board.jpg)

*A board marked V3.2: where the IO11 pad and the SI4732 are.*

```{warning}
**Unconfirmed.** It is not verified that a V3.2 board needs this wire, that adding it is safe, or that Amberwave works on V3.2. The print under the module mentions GPIO11, so the board may already connect it. Measure first (`tools/v3s-probe`) and do not solder on the strength of this photo.
```

## BOOT and RESET buttons

Some of the ESP32-SI4732 receivers do not have the BOOT and RESET buttons soldered in. You will need these buttons if you want to recover a receiver that was bricked because of a failed flashing process.

You can use a pair of precision tweezers like this to short the button contacts:

![](_static/precision-tweezers.jpg)

Or solder the missing buttons:

![](_static/button.jpg) ![](_static/boot-reset-buttons-missing.jpg) ![](_static/boot-reset-buttons-soldered.jpg)

## Speaker

Some of the units have a smaller speaker. You can install a bigger one (1511) that is used in the original project ([aliexpress.com](https://www.aliexpress.com/item/1005006309723573.html), [aliexpress.ru](https://aliexpress.ru/item/1005005725740853.html)):

![](_static/speaker.jpg)

## Hi-Z match circuit

[ Micro Pocket SSB Receiver - NEW FIRMWARE + Hi-Z CIRCUIT Mod](https://youtu.be/BzrOE9BFpyU?feature=shared&t=916)

## Headphone amplifier

* <https://t.me/talkradio/174172/184530>

Note: a new hardware revision with the LM4809 headphone amplifier has been spotted, see <https://forum.vcfm.ru/viewtopic.php?f=9&t=2395&start=60#p187797>

## 3D-printed cases

* <https://www.printables.com/model/1295639-ats-mini-receiver-housing>

## Other interesting mods

* [Si4732 MiniRX Modifications](https://peterneufeld.wordpress.com/2025/06/13/si4732a-minirx-modifications/) (also see [#73](https://github.com/esp32-si4732/ats-mini/discussions/73))
* [Si4732 Mini & ATS-20+ Hybrid Radio](https://www.youtube.com/watch?v=OyrTHNhbh58)
