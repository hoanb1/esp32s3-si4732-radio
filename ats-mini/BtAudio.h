#ifndef BTAUDIO_H
#define BTAUDIO_H

#include <Arduino.h>

//
// Bluetooth A2DP source: the radio's 6 kHz audio goes to a Bluetooth speaker (SBC, 48 kHz stereo).
// Built only with -DATS_BT_SPEAKER=1: the Bluetooth host takes about 44 KB of internal RAM even
// when the speaker is off, and WiFi needs that RAM. Without it every call here does nothing.
// Exclusive with WiFi: the speaker build starts in speaker mode at power-on and has no WiFi.
// To get WiFi back, flash the normal build.
//
#ifndef ATS_BT_SPEAKER
#define ATS_BT_SPEAKER 0
#endif
// The speaker a -DATS_BT_SPEAKER build connects to at power-on (WiFi cannot run beside it)
#ifndef ATS_BT_SPEAKER_NAME
#define ATS_BT_SPEAKER_NAME "hoan-Legion"
#endif

#if ATS_BT_SPEAKER

// setup(), before the Bluetooth controller memory is released: the speaker build keeps the controller
bool btAudioWantedAtBoot();
// loop task: start (on) or stop the speaker link; the name is the speaker's Bluetooth name
void btAudioSetEnabled(bool on, const char *speakerName);
// loop task: connect, encode and send
void btAudioService();
// FT8 ADC path (6 kHz): one sample, no-op while the speaker mode is off
void btAudioPush(float acc);
bool btAudioActive();
const char *btAudioState();   // "off", "searching", "connecting", "connected", "streaming"

#else

inline bool btAudioWantedAtBoot() { return false; }
inline void btAudioSetEnabled(bool, const char *) {}
inline void btAudioService() {}
inline void btAudioPush(float) {}
inline bool btAudioActive() { return false; }
inline const char *btAudioState() { return "not in this build"; }

#endif

#endif // BTAUDIO_H
