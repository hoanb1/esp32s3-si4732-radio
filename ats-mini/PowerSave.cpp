#include <Update.h>
#include "Common.h"
#include "RigCtl.h"
#include "Utils.h"
#include "Storage.h"
#include "Menu.h"
#include "Layout-FT8.h"
#include "Ota.h"
#include "OnlineUpdate.h"
#include "PowerSave.h"

#define WIFI_DELAY_MS 800     // lets a web reply leave before Wi-Fi goes away
#define FADE_MS       10000   // Sleep Timer volume fade
#define FADE_STEP_MS  200

static const uint16_t screenDelays[]  = { 10, 30, 60, 300 };
static const uint16_t wifiDelays[]    = { 60, 300, 900, 1800, 3600 };
static const uint16_t speakerDelays[] = { 900, 1800, 3600, 7200 };
static const uint16_t sleepDelays[]   = { 300, 900, 1800, 3600, 7200 };
static const struct { const uint16_t *s; uint8_t count; } delays[POWER_ITEMS] =
{
  { screenDelays, ITEM_COUNT(screenDelays) },
  { wifiDelays, ITEM_COUNT(wifiDelays) },
  { speakerDelays, ITEM_COUNT(speakerDelays) },
  { sleepDelays, ITEM_COUNT(sleepDelays) },
};

uint8_t powerCfg[POWER_ITEMS] = { POWER_ON, POWER_ON, POWER_ON, POWER_ON };
bool powerScreenOn = true;
bool powerWifiOn = true;
bool powerSpeakerOn = true;
const char *const powerName[POWER_ITEMS] = { "Screen", "Wi-Fi", "Speaker", "Sleep" };
const uint8_t sleepTimerChoice[SLEEP_TIMER_CHOICES] = { 0, 15, 30, 45, 60, 90, 120 };

static bool autoOff[POWER_SWITCHES];        // turned off by its timer
static volatile uint32_t since[POWER_ITEMS];   // start of each idle time
static bool sleepPending = false;           // Sleep > Off now
static bool wifiPending = false;
static uint32_t wifiPendingAt = 0;
static bool panelOff = false;               // the Screen state as last applied to the panel

static uint8_t timerMinutes = 0;            // bedtime Sleep Timer
static uint32_t timerStartMs = 0;
static uint32_t fadeStart = 0;
static bool fading = false;
static uint16_t fadeLevel = 256;            // 256 = full volume
static uint8_t timerShown = 0;

uint8_t powerChoices(uint8_t item)
{
  return item < POWER_ITEMS ? POWER_AFTER + delays[item].count : 0;
}

uint32_t powerDelay(uint8_t item, uint8_t choice)
{
  if(choice < POWER_AFTER || choice >= powerChoices(item)) return 0;
  return delays[item].s[choice - POWER_AFTER];
}

uint8_t powerNearestDelay(uint8_t item, uint32_t seconds)
{
  uint8_t choice = POWER_AFTER;
  while(choice + 1 < powerChoices(item) && powerDelay(item, choice) < seconds) choice++;
  return choice;
}

void powerValue(uint8_t item, uint8_t choice, char *s, size_t n)
{
  uint32_t d = powerDelay(item, choice);
  if(!d) strlcpy(s, choice == POWER_OFF_NOW ? "Off" : "On", n);
  else if(d < 60) snprintf(s, n, "Off %us", (unsigned)d);
  else if(d < 3600) snprintf(s, n, "Off %um", (unsigned)(d / 60));
  else snprintf(s, n, "Off %uh", (unsigned)(d / 3600));
}

static bool wanted(uint8_t sw)
{
  return powerCfg[sw] != POWER_OFF_NOW && !autoOff[sw];
}

// Brings the state in line with the settings. The panel and Wi-Fi follow from powerTick()
static void apply()
{
  for(int sw = 0; sw < POWER_SWITCHES; sw++)
  {
    bool on = wanted(sw);
    bool &now = sw == POWER_SCREEN ? powerScreenOn : sw == POWER_WIFI ? powerWifiOn : powerSpeakerOn;
    if(now == on) continue;
    now = on;
    Serial.printf("[POWER] %s %s%s\n", powerName[sw], on ? "on" : "off", autoOff[sw] ? " (timer)" : "");
    if(sw == POWER_WIFI)
    {
      wifiPending = true;
      wifiPendingAt = millis();
    }
    else if(sw == POWER_SPEAKER)
      ft8ApplyAudio();
  }
}

static void restartTimers()
{
  uint32_t now = millis();
  for(int i = 0; i < POWER_ITEMS; i++) since[i] = now;
}

void powerLoaded()
{
  for(int i = 0; i < POWER_ITEMS; i++)
    if(powerCfg[i] >= powerChoices(i) || (i == POWER_SLEEP && powerCfg[i] == POWER_OFF_NOW))
      powerCfg[i] = POWER_ON;

  powerScreenOn = wanted(POWER_SCREEN);
  powerWifiOn = wanted(POWER_WIFI);
  powerSpeakerOn = wanted(POWER_SPEAKER);
  restartTimers();
}

void powerSet(uint8_t item, uint8_t choice)
{
  if(item >= POWER_ITEMS || choice >= powerChoices(item)) return;

  if(item == POWER_SLEEP && choice == POWER_OFF_NOW)
  {
    sleepPending = true;
    return;
  }

  bool changed = powerCfg[item] != choice;
  powerCfg[item] = choice;
  since[item] = millis();
  if(item < POWER_SWITCHES)
  {
    autoOff[item] = false;
    apply();
  }
  if(changed) prefsRequestSave(SAVE_SETTINGS);
}

void powerKnob()
{
  restartTimers();
}

static void timersBackOn()
{
  for(int sw = 0; sw < POWER_SWITCHES; sw++) autoOff[sw] = false;
  restartTimers();
  apply();
}

bool powerKnobPush()
{
  bool dark = !powerScreenOn;
  if(powerCfg[POWER_SCREEN] == POWER_OFF_NOW) powerSet(POWER_SCREEN, POWER_ON);
  timersBackOn();
  return dark;
}

void powerNetActivity()
{
  since[POWER_WIFI] = millis();
}

void powerScreenForMessage()
{
  if(powerScreenOn) return;
  powerScreenOn = true;
  panelOff = false;
  displayOn();
}

void powerWake()
{
  fading = false;
  fadeLevel = 256;
  powerScreenOn = wanted(POWER_SCREEN);
  timersBackOn();
}

void powerNetRestarted()
{
  wifiPending = false;
}

void sleepTimerSet(uint8_t minutes)
{
  timerMinutes = min(minutes, (uint8_t)SLEEP_TIMER_MAX);
  timerStartMs = millis();
  if(fading)
  {
    fading = false;
    fadeLevel = 256;
    ft8ApplyAudio();
  }
  Serial.printf("[POWER] sleep timer %u min\n", (unsigned)timerMinutes);
}

uint8_t sleepTimerMinutes()
{
  return timerMinutes;
}

uint32_t sleepTimerLeftSeconds()
{
  if(!timerMinutes) return 0;
  int32_t left = (int32_t)(timerMinutes * 60000UL - (millis() - timerStartMs));
  return left > 0 ? (left + 999) / 1000 : 0;
}

uint8_t sleepTimerLeft()
{
  // The last minute, fade included, shows 1
  return timerMinutes ? max((sleepTimerLeftSeconds() + 59) / 60, (uint32_t)1) : 0;
}

uint8_t powerFadeVolume(uint8_t volume)
{
  return (uint32_t)volume * fadeLevel / 256;
}

static void goToSleep()
{
  timerMinutes = 0;
  if(sleepOn()) sleepOn(false);
  powerSleepNow();   // returns after the wake
}

static void tickSleepTimer()
{
  if(!timerMinutes || sleepTimerLeftSeconds() || Update.isRunning() || updBusy()) return;

  static uint32_t stepAt;
  uint32_t now = millis();
  if(!fading)
  {
    fading = true;
    fadeStart = stepAt = now;
    Serial.println("[POWER] sleep timer: fading out");
  }
  else if(now - fadeStart >= FADE_MS)
    goToSleep();
  else if(now - stepAt >= FADE_STEP_MS)
  {
    stepAt = now;
    fadeLevel = 256 - 256 * (now - fadeStart) / FADE_MS;
    ft8ApplyVolume();
  }
}

bool powerTick()
{
  bool redraw = false;

  if(sleepPending)
  {
    sleepPending = false;
    goToSleep();
    redraw = true;
  }

  uint32_t now = millis();

  // What holds a timer off: web clients for Wi-Fi, a running decoder for Sleep
  if(netWebClients() || rigCtlConnected() || ft8WebAudioActive() || otaUnconfirmed() || updBusy()) since[POWER_WIFI] = now;
  uint8_t dig = ft8GetDigitalMode();
  if(dig == FT8_DIG_FT8 || dig == FT8_DIG_FT4 || dig == FT8_DIG_SSTV || dig == FT8_DIG_WEFAX || otaUnconfirmed() || Update.isRunning() || updBusy())
    since[POWER_SLEEP] = now;

  bool due[POWER_ITEMS];
  for(int i = 0; i < POWER_ITEMS; i++)
  {
    uint32_t d = powerDelay(i, powerCfg[i]);
    // Signed: a web request may move the start past "now"
    due[i] = d && (int32_t)(now - since[i]) >= (int32_t)(d * 1000);
  }
  for(int sw = 0; sw < POWER_SWITCHES; sw++)
    if(due[sw] && !autoOff[sw])
    {
      autoOff[sw] = true;
      redraw = true;
    }
  apply();

  if(due[POWER_SLEEP])
  {
    goToSleep();
    redraw = true;
  }

  tickSleepTimer();
  if(timerShown != sleepTimerLeft())
  {
    timerShown = sleepTimerLeft();
    redraw = true;
  }

  // While the radio sleeps the panel is dark anyway and waking follows the state
  if(!sleepOn() && panelOff == powerScreenOn)
  {
    panelOff = !powerScreenOn;
    if(panelOff) displayOff(); else displayOn();
  }

  // A new firmware is confirmed over Wi-Fi: turning it off first would roll it back
  if(wifiPending && millis() - wifiPendingAt >= WIFI_DELAY_MS &&
     !(!powerWifiOn && (otaUnconfirmed() || updBusy())))
  {
    wifiPending = false;
    netInit(wifiModeIdx, false);   // stops Wi-Fi first; stays stopped while Wi-Fi is off
  }

  return redraw;
}
