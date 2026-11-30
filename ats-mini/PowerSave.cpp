#include "Common.h"
#include "Utils.h"
#include "Menu.h"
#include "Storage.h"
#include "Layout-FT8.h"
#include "SstvRx.h"
#include "Ota.h"
#include "PowerSave.h"

#define SAVER_BRT     40
#define SAVER_SLEEP   20    // seconds
#define SAVER_CPU_MHZ 80    // lowest clock that keeps the 80 MHz peripheral bus
#define WIFI_DELAY_MS 800   // lets a web reply leave before Wi-Fi goes away

uint8_t powerModeIdx = POWER_NORMAL;
PowerSnapshot powerSaved = {};
const char *const powerModeDesc[POWER_MODES] = { "Normal", "Saver", "Custom" };

static bool wifiPending = false;
static uint32_t wifiPendingAt = 0;

void powerSet(uint8_t mode)
{
  if(mode >= POWER_MODES) return;
  uint8_t wifiBefore = wifiModeIdx;

  if(mode == POWER_SAVER)
  {
    // From Custom the values from before the first Saver stay
    if(!powerSaved.valid)
      powerSaved = { true, wifiModeIdx, sleepModeIdx, currentBrt, currentSleep };
    wifiModeIdx = NET_OFF;
    currentSleep = SAVER_SLEEP;
    sleepModeIdx = SLEEP_LIGHT;
    currentBrt = SAVER_BRT;
  }
  else if(mode == POWER_NORMAL && powerSaved.valid)
  {
    wifiModeIdx = powerSaved.wifi;
    currentSleep = powerSaved.sleep;
    sleepModeIdx = powerSaved.sleepMode;
    currentBrt = powerSaved.brt;
    powerSaved.valid = false;
  }

  powerModeIdx = mode;
  if(!sleepOn()) ledcWrite(PIN_LCD_BL, currentBrt);
  if(wifiModeIdx != wifiBefore)
  {
    wifiPending = true;
    wifiPendingAt = millis();
  }
  prefsRequestSave(SAVE_SETTINGS);
}

void powerTick()
{
  // An editor previews its value before it is accepted: judge afterwards
  bool editing = currentCmd == CMD_BRT || currentCmd == CMD_SLEEP ||
                 currentCmd == CMD_SLEEPMODE || currentCmd == CMD_WIFIMODE;

  if(powerModeIdx == POWER_SAVER && !editing &&
     (wifiModeIdx != NET_OFF || currentSleep != SAVER_SLEEP ||
      sleepModeIdx != SLEEP_LIGHT || currentBrt != SAVER_BRT))
  {
    powerModeIdx = POWER_CUSTOM;
    prefsRequestSave(SAVE_SETTINGS);
  }

  // A new firmware is confirmed over Wi-Fi: turning it off first would roll it back
  if(wifiPending && millis() - wifiPendingAt >= WIFI_DELAY_MS &&
     !(wifiModeIdx == NET_OFF && otaUnconfirmed()))
  {
    wifiPending = false;
    netStop();
    netInit(wifiModeIdx, false);
  }

  static uint32_t fullMhz = 0, mhz = 0;
  if(!fullMhz) fullMhz = mhz = getCpuFrequencyMhz();
  bool decoding = ft8GetDigitalMode() != FT8_DIG_OFF;
#if defined(BOARD_V3S)
  decoding = decoding || sstvIsActive();
#endif
  uint32_t want = powerModeIdx == POWER_SAVER && !decoding ? SAVER_CPU_MHZ : fullMhz;
  if(want != mhz && setCpuFrequencyMhz(want))
  {
    mhz = want;
    Serial.printf("[POWER] CPU %u MHz\n", (unsigned int)mhz);
  }
}
