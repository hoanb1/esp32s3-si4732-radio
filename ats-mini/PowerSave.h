#ifndef POWERSAVE_H
#define POWERSAVE_H

#include <stdint.h>

//
// Settings > Power: independent switches, each saved, none changes another.
// Screen off stops the backlight and LCD drawing (a knob press turns it on again),
// Wi-Fi off stops the network, Speaker off powers down the amplifier. Sleep is an
// action (powerSleepNow, Utils.h) that leaves the switches as they are.
//
enum { POWER_SCREEN, POWER_WIFI, POWER_SPEAKER, POWER_SWITCHES };

extern bool powerScreenOn, powerWifiOn, powerSpeakerOn;
extern const char *const powerName[POWER_SWITCHES];

bool powerGet(uint8_t sw);
// Sets a switch and saves it. The panel and Wi-Fi follow from powerTick()
void powerSet(uint8_t sw, bool on);
// Call from loop()
void powerTick();

#endif // POWERSAVE_H
