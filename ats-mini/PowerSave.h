#ifndef POWERSAVE_H
#define POWERSAVE_H

#include <stddef.h>
#include <stdint.h>

//
// Settings > Power: Screen, Wi-Fi, Speaker and Sleep, one saved setting each and none
// changes another: On (never turns off by itself), Off now, or Off after an idle time.
//  - Screen off stops the backlight and LCD drawing; a knob push brings it back
//  - Wi-Fi off stops the network; web activity holds its timer off
//  - Speaker off powers down the amplifier
//  - Sleep turns everything off until the knob is pushed. "Off now" is done at once
//    and not saved; the timed one waits while FT8, FT4, SSTV or WEFAX receive
// A knob push turns back on whatever a timer turned off.
//
// The bedtime Sleep Timer is separate: a fixed countdown, not saved, that fades the
// volume out and sleeps.
//
enum { POWER_SCREEN, POWER_WIFI, POWER_SPEAKER, POWER_SLEEP, POWER_ITEMS };
#define POWER_SWITCHES POWER_SLEEP   // the items that stay on or off
enum { POWER_ON, POWER_OFF_NOW, POWER_AFTER };   // POWER_AFTER + n = n-th delay

extern uint8_t powerCfg[POWER_ITEMS];                       // the saved choices
extern bool powerScreenOn, powerWifiOn, powerSpeakerOn;     // the state now
extern const char *const powerName[POWER_ITEMS];

uint8_t powerChoices(uint8_t item);                          // number of choices
uint32_t powerDelay(uint8_t item, uint8_t choice);           // seconds, 0 if not timed
uint8_t powerNearestDelay(uint8_t item, uint32_t seconds);   // timed choice for a delay
void powerValue(uint8_t item, uint8_t choice, char *s, size_t n);   // "On", "Off", "Off 5m"

void powerLoaded();                              // after the settings were read
void powerSet(uint8_t item, uint8_t choice);     // sets a choice and saves it
void powerKnob();                                // knob or button used: timers restart
bool powerKnobPush();                            // push: true if it only brought the screen back
void powerNetActivity();                         // a web, API or WebSocket request
void powerScreenForMessage();                    // lights the panel for a last message
void powerWake();                                // leaving sleep
void powerNetRestarted();                        // Wi-Fi was just set up after sleep
bool powerTick();                                // call from loop(): true to redraw

#define SLEEP_TIMER_CHOICES 7
#define SLEEP_TIMER_MAX     120                  // minutes
extern const uint8_t sleepTimerChoice[SLEEP_TIMER_CHOICES];   // minutes, first is off

void sleepTimerSet(uint8_t minutes);             // 0 = off
uint8_t sleepTimerMinutes();                     // as set, 0 = off
uint8_t sleepTimerLeft();                        // minutes left, rounded up
uint32_t sleepTimerLeftSeconds();
uint8_t powerFadeVolume(uint8_t volume);         // the volume as faded by the Sleep Timer

#endif // POWERSAVE_H
