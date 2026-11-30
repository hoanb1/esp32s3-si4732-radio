#include "Common.h"
#include "Utils.h"
#include "Storage.h"
#include "Layout-FT8.h"
#include "Ota.h"
#include "PowerSave.h"

#define WIFI_DELAY_MS 800   // lets a web reply leave before Wi-Fi goes away

bool powerScreenOn = true;
bool powerWifiOn = true;
bool powerSpeakerOn = true;
const char *const powerName[POWER_SWITCHES] = { "Screen", "Wi-Fi", "Speaker" };

static bool wifiPending = false;
static uint32_t wifiPendingAt = 0;
static bool panelOff = false;   // the Screen switch as last applied to the panel

bool powerGet(uint8_t sw)
{
  return sw == POWER_SCREEN ? powerScreenOn : sw == POWER_WIFI ? powerWifiOn : powerSpeakerOn;
}

void powerSet(uint8_t sw, bool on)
{
  if(sw >= POWER_SWITCHES || powerGet(sw) == on) return;

  if(sw == POWER_SCREEN)
    powerScreenOn = on;
  else if(sw == POWER_WIFI)
  {
    powerWifiOn = on;
    wifiPending = true;
    wifiPendingAt = millis();
  }
  else
  {
    powerSpeakerOn = on;
    ft8ApplyAudio();
  }

  Serial.printf("[POWER] %s %s\n", powerName[sw], on ? "on" : "off");
  prefsRequestSave(SAVE_SETTINGS);
}

void powerTick()
{
  // While the radio sleeps the panel is dark anyway and waking follows the switch
  if(!sleepOn() && panelOff == powerScreenOn)
  {
    panelOff = !powerScreenOn;
    if(panelOff) displayOff(); else displayOn();
  }

  // A new firmware is confirmed over Wi-Fi: turning it off first would roll it back
  if(wifiPending && millis() - wifiPendingAt >= WIFI_DELAY_MS &&
     !(!powerWifiOn && otaUnconfirmed()))
  {
    wifiPending = false;
    netInit(wifiModeIdx, false);   // stops Wi-Fi first; stays stopped while the switch is off
  }
}
