#ifndef POWERSAVE_H
#define POWERSAVE_H

#include <stdint.h>

//
// Settings > Power. "Saver" turns Wi-Fi off, sleeps after 20 s in CPU sleep, dims the
// screen and slows the CPU while no decoder runs. "Normal" puts back the values in use
// before Saver; changing any of them by hand makes the mode "Custom".
//
#define POWER_NORMAL 0
#define POWER_SAVER  1
#define POWER_CUSTOM 2
#define POWER_MODES  3

// The values Normal restores
struct PowerSnapshot
{
  bool valid;
  uint8_t wifi, sleepMode;
  uint16_t brt, sleep;
};

extern uint8_t powerModeIdx;
extern PowerSnapshot powerSaved;
extern const char *const powerModeDesc[POWER_MODES];

// Applies a mode and saves it. Wi-Fi follows shortly after, from powerTick()
void powerSet(uint8_t mode);
// Call from loop()
void powerTick();

#endif // POWERSAVE_H
