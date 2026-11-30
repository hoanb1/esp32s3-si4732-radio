# Notes and caution

## ⚖️ Transmitting needs a licence

* The **V3S** build receives only.
* The **classic** build can transmit FT8/WSPR with an external Si5351, power amplifier, filter and relay. Transmit only with a valid **amateur radio licence**, inside the amateur bands, with your call sign in every transmission.
* Transmit on the classic hardware is not verified for the current releases.

## 📡 Antenna and power (transmit hardware)

* Always fit the **low-pass filter** for the band.
* Never transmit without a **50 Ω dummy load** or a resonant antenna. Use the dummy load for all first tests.
* Feed the power amplifier from a **separate, fused supply**, apart from the ESP32 and SI4732.
* Details: [FT8 transmit design](https://github.com/hoanb1/amberwave/blob/main/docs/ft8-transmit-si5351.md).

## 🔧 Opening and soldering

* Disconnect **USB and the battery** before soldering.
* A modification is at your own risk. Check your board revision against the [photos](mods.md#v3s-audio-wire-to-io11) first.

## USB flashing: BOOT and RESET

* To enter download mode, hold **BOOT** while plugging in USB (or hold BOOT, tap **RESET**, release BOOT).
* If the screen stays dark after flashing, the chip may still be in download mode: press **RESET**, or switch the radio off and on.
* No BOOT button on your board: see [Hardware mods](mods.md#boot-and-reset-buttons) and [Recovery](recovery.md#recovery).
* A wrong board file or address can stop the radio from starting.

## Back up before a full USB flash

Flashing the **merged** file, **First install** in the hoan.uk installer, or erasing the flash **removes all settings**.

1. ★ Web page, Memory card: **Export** saves the memories to a file (**Import** adds them back).
2. 📝 Write down what the export does not hold: PPM and USB/LSB offsets, call sign, grid, antenna text, Wi-Fi networks, web login.
3. 💾 Optional: read the whole flash to a file, see [Backup](recovery.md#backup). That file contains your Wi-Fi passwords: keep it private.

## Web page security

* There is **no password by default**: anyone on your network can open the page and control the radio (on the classic board this includes the transmit controls).
* Without a saved network, or when Wi-Fi is lost, the radio can open the hotspot `Amberwave-Radio`, which has **no Wi-Fi password**. Without a web login, anyone in range can change the Wi-Fi and login settings there. While the hotspot is on, firmware updates are refused until a login is set.
* A web login (`Config` link) protects the settings, Wi-Fi changes and firmware update. It does not lock the receiver controls, and it travels unencrypted.
* Firmware files are **not signed**.
* Keep the radio on a network you trust. Never expose it to the Internet or forward a port to it.
