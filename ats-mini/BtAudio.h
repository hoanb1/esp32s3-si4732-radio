#ifndef BTAUDIO_H
#define BTAUDIO_H

#include <Arduino.h>

//
// Bluetooth A2DP source: the radio's 6 kHz audio goes to a Bluetooth speaker (SBC, 48 kHz stereo).
// Exclusive with WiFi: while it is on, netInit() leaves WiFi off. Saved in NVS ("options").
// To get WiFi back, hold the encoder button while the radio powers on.
//

// setup(), before the Bluetooth controller memory is released: true if the speaker mode was saved
bool btAudioWantedAtBoot();
// loop task: start (on) or stop the speaker link; the name is the speaker's Bluetooth name
void btAudioSetEnabled(bool on, const char *speakerName);
// loop task: connect, encode and send
void btAudioService();
// FT8 ADC path (6 kHz): one sample, no-op while the speaker mode is off
void btAudioPush(float acc);
bool btAudioActive();
const char *btAudioState();   // "off", "searching", "connecting", "connected", "streaming"

#endif // BTAUDIO_H
