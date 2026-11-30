#include "Common.h"
#include "SsbCal.h"
#include "Storage.h"
#include "Themes.h"
#include "Menu.h"
#include "Presets.h"
#include <LittleFS.h>
#include "nvs_flash.h"
#include "AutoCal.h"
#include "FreqUnit.h"
#include "V3sUi.h"
#include "PowerSave.h"

// Time of inactivity to start writing preferences
#define STORE_TIME    10000

// Preferences saved here
Preferences prefs;

static uint32_t itIsTimeToSave = 0;       // Preferences to save, or 0 for none
static bool savingPrefsFlag    = false;   // TRUE: Saving preferences
static uint32_t storeTime      = millis();

// A deferred save in progress: what is left to write and the next band or memory to write
static uint32_t writing = 0;
static int writeIdx     = 0;

// To store any change to preferences, we need at least STORE_TIME
// milliseconds of inactivity.
void prefsRequestSave(uint32_t what, bool now)
{
  // Underflow is ok here, see prefsTickTime()
  storeTime = millis() - (now? STORE_TIME : 0);
  itIsTimeToSave |= what;
}

static void prefsSaveStep();

void prefsTickTime()
{
  // The radio is borrowed during Auto Cal: save afterwards
  if(autoCalActive()) return;

  // Save configuration if requested
  if(!writing && itIsTimeToSave && ((millis() - storeTime) >= STORE_TIME))
  {
    writing = itIsTimeToSave;
    writeIdx = 0;
    storeTime = millis();
    itIsTimeToSave = 0;
  }

  if(writing) prefsSaveStep();
}

// Write one piece of a deferred save per main loop pass: writing everything at once stalls the
// user interface for up to 600 ms
static void prefsSaveStep()
{
  if(writing & SAVE_SETTINGS)
  {
    prefsSave(SAVE_SETTINGS);
    writing &= ~SAVE_SETTINGS;
  }
  else if(writing & SAVE_BANDS)
  {
    prefs.begin("bands", false, STORAGE_PARTITION);
    if(!writeIdx) prefs.putUChar("Version", VER_BANDS);
    prefsSaveBand(writeIdx++, false);
    prefs.end();
    if(writeIdx >= getTotalBands())
    {
      writing &= ~(SAVE_BANDS | SAVE_CUR_BAND);
      writeIdx = 0;
    }
  }
  else if(writing & SAVE_CUR_BAND)
  {
    prefsSave(SAVE_CUR_BAND);
    writing &= ~SAVE_CUR_BAND;
  }
  else if(writing & SAVE_MEMORIES)
  {
    prefs.begin("memories", false, STORAGE_PARTITION);
    if(!writeIdx) prefs.putUChar("Version", VER_MEMORIES);
    prefsSaveMemory(writeIdx++, false);
    prefs.end();
    if(writeIdx >= getTotalMemories())
    {
      writing &= ~SAVE_MEMORIES;
      writeIdx = 0;
    }
  }
  else
    writing = 0;

  savingPrefsFlag = true;
}

// Return true if preferences have been written
bool prefsAreWritten()
{
  bool result = savingPrefsFlag;
  savingPrefsFlag = false;
  return(result);
}

// Invlaidate all currently saved preferences
struct SavedBand
{
  uint8_t bandMode;       // Band mode (FM, AM, LSB, or USB)
  uint16_t currentFreq;   // Current frequency
  int8_t currentStepIdx;  // Current frequency step
  int8_t bandwidthIdx;    // Index of the table bandwidthFM, bandwidthAM or bandwidthSSB;
  int16_t usbCal;         // Per-band calibration of 2.33 and older: kept as stored,
  int16_t lsbCal;         // only read once by prefsMigrateSsbCal()
};

void prefsSaveBand(uint8_t idx, bool openPrefs)
{
  SavedBand value;
  char name[32];

  // Will be saving to bands
  if(openPrefs) prefs.begin("bands", false, STORAGE_PARTITION);

  // Compose preference name and value
  sprintf(name, "Band-%d", idx);
  // Carry the old calibration fields over unchanged
  if(!prefs.isKey(name) || prefs.getBytes(name, &value, sizeof(value)) != sizeof(value))
    value.usbCal = value.lsbCal = 0;
  value.currentFreq    = bands[idx].currentFreq;     // Frequency
  value.bandMode       = bands[idx].bandMode;        // Modulation
  value.currentStepIdx = bands[idx].currentStepIdx;  // Step
  value.bandwidthIdx   = bands[idx].bandwidthIdx;    // Bandwidth

  // Write a preference
  prefs.putBytes(name, &value, sizeof(value));

  // Done with band preferences
  if(openPrefs) prefs.end();
}

bool prefsLoadBand(uint8_t idx, bool openPrefs)
{
  SavedBand value;
  char name[32];

  // Will be loading from bands
  if(openPrefs) prefs.begin("bands", true, STORAGE_PARTITION);

  // Compose preference name
  sprintf(name, "Band-%d", idx);

  // Read preference
  bool result = !!prefs.getBytes(name, &value, sizeof(value));
  if(result)
  {
    bands[idx].currentFreq    = value.currentFreq;    // Frequency
    bands[idx].bandMode       = value.bandMode;       // Modulation
    bands[idx].currentStepIdx = value.currentStepIdx; // Step
    bands[idx].bandwidthIdx   = value.bandwidthIdx;   // Bandwidth
  }

  // Done with band preferences
  if(openPrefs) prefs.end();

  // Done
  return(result);
}

//
// Set the global USB/LSB offsets to the average of the non-zero per-band values stored by older
// firmware. The "SsbCalMig" key marks it done; it is only set once the old values have been read.
//
void prefsMigrateSsbCal()
{
  prefs.begin("settings", true, STORAGE_PARTITION);
  bool done = prefs.isKey("SsbCalMig");
  prefs.end();
  if(done) return;

  SsbCalAverage usb, lsb;
  prefs.begin("bands", true, STORAGE_PARTITION);
  if(prefs.getUChar("Version", 0) != VER_BANDS)
  {
    // Not readable now: leave the offsets alone and try again on the next boot
    prefs.end();
    return;
  }
  for(int i=0 ; i<getTotalBands() ; i++)
  {
    SavedBand value;
    char name[32];
    sprintf(name, "Band-%d", i);
    if(prefs.getBytes(name, &value, sizeof(value)) != sizeof(value)) continue;
    usb.add(value.usbCal);
    lsb.add(value.lsbCal);
  }
  prefs.end();

  // A late migration must not overwrite offsets the user has set meanwhile
  if(!usbOffsetHz) usbOffsetHz = constrain(usb.value(), -MAX_CAL, MAX_CAL);
  if(!lsbOffsetHz) lsbOffsetHz = constrain(lsb.value(), -MAX_CAL, MAX_CAL);

  prefs.begin("settings", false, STORAGE_PARTITION);
  prefs.putShort("UsbOfs", usbOffsetHz);
  prefs.putShort("LsbOfs", lsbOffsetHz);
  prefs.putBool("SsbCalMig", true);
  prefs.end();
  Serial.printf("[Prefs] SSB offsets migrated: USB %d Hz, LSB %d Hz\r\n", usbOffsetHz, lsbOffsetHz);
}

void prefsSaveMemory(uint8_t idx, bool openPrefs)
{
  char name[32];

  // Will be saving to memories
  if(openPrefs) prefs.begin("memories", false, STORAGE_PARTITION);

  // Compose preference name
  sprintf(name, "Memory-%d", idx);

  // Write a preference
  prefs.putBytes(name, &memories[idx], sizeof(memories[idx]));

  // Long name, step and bandwidth, only while they belong to this record
  sprintf(name, "MemX-%d", idx);
  const MemoryExtra *extra = memoryExtra(idx);
  if(extra) prefs.putBytes(name, extra, sizeof(*extra));
  else if(prefs.isKey(name)) prefs.remove(name);

  // Done with memory preferences
  if(openPrefs) prefs.end();
}

bool prefsLoadMemory(uint8_t idx, bool openPrefs)
{
  char name[32];

  // Will be loading from memories
  if(openPrefs) prefs.begin("memories", true, STORAGE_PARTITION);

  // Compose preference name
  sprintf(name, "Memory-%d", idx);

  // Write a preference
  bool result = !!prefs.getBytes(name, &memories[idx], sizeof(memories[idx]));

  memoryClearExtra(idx);
  sprintf(name, "MemX-%d", idx);
  if(prefs.isKey(name))
  {
    // A record written before the mode was stored is one byte shorter
    size_t n = prefs.getBytes(name, &memoryExtras[idx], sizeof(memoryExtras[idx]));
    if(n != sizeof(memoryExtras[idx]) && n != sizeof(memoryExtras[idx]) - 1) memoryClearExtra(idx);
  }

  // Done with memory preferences
  if(openPrefs) prefs.end();

  // Done
  return(result);
}

//
// User overrides of the built-in presets, one record per changed row
//
void prefsSavePresetOverride(uint16_t id, const PresetOverride &o)
{
  char name[16];
  snprintf(name, sizeof(name), "P%u", id);
  prefs.begin("presets", false, STORAGE_PARTITION);
  prefs.putBytes(name, &o, sizeof(o));
  prefs.end();
}

bool prefsLoadPresetOverride(uint16_t id, PresetOverride *o)
{
  char name[16];
  snprintf(name, sizeof(name), "P%u", id);
  // The namespace does not exist until the first override
  if(!prefs.begin("presets", true, STORAGE_PARTITION)) return(false);
  bool result = prefs.isKey(name) && prefs.getBytes(name, o, sizeof(*o)) == sizeof(*o);
  prefs.end();
  return(result);
}

void prefsRemovePresetOverride(uint16_t id)
{
  char name[16];
  snprintf(name, sizeof(name), "P%u", id);
  prefs.begin("presets", false, STORAGE_PARTITION);
  if(prefs.isKey(name)) prefs.remove(name);
  prefs.end();
}

void prefsClearPresetOverrides()
{
  prefs.begin("presets", false, STORAGE_PARTITION);
  prefs.clear();
  prefs.end();
}

void prefsSave(uint32_t items)
{
  if(items & SAVE_SETTINGS)
  {
    // Will be saving to settings
    prefs.begin("settings", false, STORAGE_PARTITION);

    // Save main global settings
    prefs.putUChar("Version",  VER_SETTINGS);      // Settings version
    prefs.putUShort("App",     VER_APP);           // Application version
    prefs.putUChar("Volume",   volume);            // Current volume
    prefs.putUChar("Band",     bandIdx);           // Current band
    prefs.putUChar("WiFiMode", wifiModeIdx);       // WiFi connection mode

    // Save additional global settings
    prefs.putUShort("Brightness", currentBrt);     // Brightness
    prefs.putUChar("FmAGC",       FmAgcIdx);       // FM AGC/ATTN
    prefs.putUChar("AmAGC",       AmAgcIdx);       // AM AGC/ATTN
    prefs.putUChar("SsbAGC",      SsbAgcIdx);      // SSB AGC/ATTN
    prefs.putUChar("AmAVC",       AmAvcIdx);       // AM AVC
    prefs.putUChar("SsbAVC",      SsbAvcIdx);      // SSB AVC
    prefs.putUChar("AmSoftMute",  AmSoftMuteIdx);  // AM soft mute
    prefs.putUChar("SsbSoftMute", SsbSoftMuteIdx); // SSB soft mute
    prefs.putUShort("Sleep",      currentSleep);   // Sleep delay
    prefs.putUChar("Theme",       themeIdx);       // Color theme
#if defined(BOARD_V3S)
    prefs.putUChar("ThemeSet",    THEME_SET);      // List the theme index refers to
    prefs.putUChar("Focus",       v3sTabSel);      // Last used screen element
    prefs.putUShort("MemHide",    v3sMemHidden);   // Hidden memory groups
#endif
    prefs.putUChar("RDSMode",     rdsModeIdx);     // RDS mode
    prefs.putUChar("SleepMode",   sleepModeIdx);   // Sleep mode
    prefs.putUChar("ZoomMenu",    zoomMenu);       // TRUE: Zoom menu
    prefs.putBool("ScrollDir", scrollDirection<0); // TRUE: Reverse scroll
    prefs.putChar("UTCQuarter", getCurrentUTCOffset()); // UTC Offset, 15 min units
    prefs.putUChar("Squelch",     currentSquelch); // Squelch
    prefs.putUChar("FmRegion",    FmRegionIdx);    // FM region
    prefs.putUChar("UILayout",    uiLayoutIdx);    // UI Layout
    prefs.putShort("UsbOfs",      usbOffsetHz);    // USB offset, Hz
    prefs.putShort("LsbOfs",      lsbOffsetHz);    // LSB offset, Hz
    prefs.putULong64("FreqUnit",  freqUnits);      // kHz/MHz choice per band
    prefs.putUChar("PwScr",       powerCfg[POWER_SCREEN]);   // Power items
    prefs.putUChar("PwNet",       powerCfg[POWER_WIFI]);
    prefs.putUChar("PwAmp",       powerCfg[POWER_SPEAKER]);
    prefs.putUChar("PwSlp",       powerCfg[POWER_SLEEP]);
    // Keys of the Normal/Saver/Custom power modes, replaced by the switches
    for(const char *key : { "PowerMode", "PsValid", "PsWiFi", "PsBrt", "PsSleep", "PsSlpMode",
                            "PwScreen", "PwWiFi", "PwSpk" })
      if(prefs.isKey(key)) prefs.remove(key);

    // Done with global settings
    prefs.end();
  }

  if(items & SAVE_BANDS)
  {
    // Will be saving to bands
    prefs.begin("bands", false, STORAGE_PARTITION);
    prefs.putUChar("Version", VER_BANDS);
    // Save band settings
    for(int i=0 ; i<getTotalBands() ; i++) prefsSaveBand(i, false);
    // Done with bands
    prefs.end();
  }
  else if(items & SAVE_CUR_BAND)
  {
    // Save current band only
    prefsSaveBand(bandIdx);
  }

  if(items & SAVE_MEMORIES)
  {
    // Will be saving to memories
    prefs.begin("memories", false, STORAGE_PARTITION);
    prefs.putUChar("Version", VER_MEMORIES);
    // Save current memories
    for(int i=0 ; i<getTotalMemories() ; i++) prefsSaveMemory(i, false);
    // Done with memories
    prefs.end();
  }

  // Preferences have been saved
  savingPrefsFlag = true;
}

bool prefsLoad(uint32_t items)
{
  if(items & SAVE_SETTINGS)
  {
    // Will be loading from settings
    prefs.begin("settings", true, STORAGE_PARTITION);

    // Check currently saved version
    if((items & SAVE_VERIFY) && (prefs.getUChar("Version", 0) != VER_SETTINGS))
    {
      prefs.end();
      return(false);
    }

    // Load main global settings
    volume         = prefs.getUChar("Volume", volume);          // Current volume
    bandIdx        = prefs.getUChar("Band", bandIdx);           // Current band
    wifiModeIdx    = prefs.getUChar("WiFiMode", wifiModeIdx);   // WiFi connection mode
    currentBrt     = prefs.getUShort("Brightness", currentBrt); // Brightness
    FmAgcIdx       = prefs.getUChar("FmAGC", FmAgcIdx);         // FM AGC/ATTN
    AmAgcIdx       = prefs.getUChar("AmAGC", AmAgcIdx);         // AM AGC/ATTN
    SsbAgcIdx      = prefs.getUChar("SsbAGC", SsbAgcIdx);       // SSB AGC/ATTN
    AmAvcIdx       = prefs.getUChar("AmAVC", AmAvcIdx);         // AM AVC
    SsbAvcIdx      = prefs.getUChar("SsbAVC", SsbAvcIdx);       // SSB AVC
    AmSoftMuteIdx  = prefs.getUChar("AmSoftMute", AmSoftMuteIdx);   // AM soft mute
    SsbSoftMuteIdx = prefs.getUChar("SsbSoftMute", SsbSoftMuteIdx); // SSB soft mute
    currentSleep   = prefs.getUShort("Sleep", currentSleep);    // Sleep delay
    themeIdx       = prefs.getUChar("Theme", themeIdx);         // Color theme
#if defined(BOARD_V3S)
    if(prefs.isKey("Theme") && !prefs.isKey("ThemeSet"))
      themeIdx = themeFromOldList(themeIdx);
    // "Tab5" is from the five-tab bar, "TabSel" from the four-tab one, where 3 was Menu
    static const uint8_t fromTab[] = { V3E_FREQ, V3E_VOLUME, V3E_MEMORY, V3E_SCAN, V3E_MENU };
    uint8_t oldTab = prefs.getUChar("TabSel", 0xFF);
    if(oldTab == 3) oldTab = 4;
    oldTab = prefs.getUChar("Tab5", oldTab);
    if(oldTab < ITEM_COUNT(fromTab)) v3sTabSel = fromTab[oldTab];
    v3sTabSel      = prefs.getUChar("Focus", v3sTabSel);        // Last used screen element
    if(v3sTabSel == V3E_BACK || v3sTabSel >= V3E_COUNT) v3sTabSel = V3E_MENU;
    v3sMemHidden   = prefs.getUShort("MemHide", v3sMemHidden);  // Hidden memory groups
#endif
    if(themeIdx >= getTotalThemes()) themeIdx = 0;
    rdsModeIdx     = prefs.getUChar("RDSMode", rdsModeIdx);     // RDS mode
    sleepModeIdx   = prefs.getUChar("SleepMode", sleepModeIdx); // Sleep mode
    zoomMenu       = prefs.getUChar("ZoomMenu", zoomMenu);      // TRUE: Zoom menu
    scrollDirection = prefs.getBool("ScrollDir", scrollDirection<0)? -1:1; // TRUE: Reverse scroll
    if(prefs.isKey("UTCQuarter"))
      setUTCOffset(prefs.getChar("UTCQuarter"));               // UTC Offset
    else if(prefs.isKey("UTCOffset"))
    {
      // Index into the old list: whole hours from UTC-8, with UTC+5:30 at 14
      int i = prefs.getUChar("UTCOffset");
      setUTCOffset(i < 14? (i - 8) * 4 : i == 14? 22 : (i - 9) * 4);
    }
    currentSquelch = prefs.getUChar("Squelch", currentSquelch); // Squelch
    FmRegionIdx    = prefs.getUChar("FmRegion", FmRegionIdx);   // FM region
#if defined(BOARD_V3S)
    uiLayoutIdx    = UI_DEFAULT; // One layout: any layout saved by older firmware maps to it
#else
    uiLayoutIdx    = prefs.getUChar("UILayout", uiLayoutIdx);   // UI Layout
#endif
    usbOffsetHz    = prefs.getShort("UsbOfs", usbOffsetHz);     // USB offset, Hz
    lsbOffsetHz    = prefs.getShort("LsbOfs", lsbOffsetHz);     // LSB offset, Hz
    freqUnits      = prefs.getULong64("FreqUnit", freqUnits);   // kHz/MHz choice per band
    // Older firmware had Normal (0), Saver (1) and Custom (2) modes. What Saver changed and the
    // user has not changed since goes back to the earlier value; all switches stay on.
    // The next save removes the old keys
    if(prefs.isKey("PowerMode"))
    {
      if(prefs.getUChar("PowerMode", 0) && prefs.getBool("PsValid", false))
      {
        // 40, 20 and Wi-Fi off are what Saver set
        if(wifiModeIdx == NET_OFF) wifiModeIdx = prefs.getUChar("PsWiFi", wifiModeIdx);
        if(currentBrt == 40) currentBrt = prefs.getUShort("PsBrt", currentBrt);
        if(currentSleep == 20) currentSleep = prefs.getUShort("PsSleep", currentSleep);
        if(sleepModeIdx == SLEEP_LIGHT) sleepModeIdx = prefs.getUChar("PsSlpMode", sleepModeIdx);
      }
      prefsRequestSave(SAVE_SETTINGS);
    }

    // Power items. Older firmware had on/off switches and, on every board, the screen timer
    if(prefs.isKey("PwScr"))
    {
      powerCfg[POWER_SCREEN]  = prefs.getUChar("PwScr", POWER_ON);
      powerCfg[POWER_WIFI]    = prefs.getUChar("PwNet", POWER_ON);
      powerCfg[POWER_SPEAKER] = prefs.getUChar("PwAmp", POWER_ON);
      powerCfg[POWER_SLEEP]   = prefs.getUChar("PwSlp", POWER_ON);
    }
    else if(prefs.isKey("Version"))
    {
      if(!prefs.getBool("PwWiFi", true)) powerCfg[POWER_WIFI] = POWER_OFF_NOW;
      if(!prefs.getBool("PwSpk", true)) powerCfg[POWER_SPEAKER] = POWER_OFF_NOW;
      if(!prefs.getBool("PwScreen", true)) powerCfg[POWER_SCREEN] = POWER_OFF_NOW;
#if defined(BOARD_V3S)
      else if(currentSleep) powerCfg[POWER_SCREEN] = powerNearestDelay(POWER_SCREEN, currentSleep);
#endif
      prefsRequestSave(SAVE_SETTINGS);
    }
#if defined(BOARD_V3S)
    currentSleep = 0;   // the screen timer is part of Power > Screen
#endif
    powerLoaded();

    // Done with global settings
    prefs.end();
  }

  if(items & SAVE_BANDS)
  {
    // Will be loading from bands
    prefs.begin("bands", true, STORAGE_PARTITION);

    // Check currently saved version
    if((items & SAVE_VERIFY) && (prefs.getUChar("Version", 0) != VER_BANDS))
    {
      prefs.end();
      return(false);
    }

    // Read band settings
    for(int i=0 ; i<getTotalBands() ; i++) prefsLoadBand(i, false);

    // Done with bands
    prefs.end();
  }
  else if(items & SAVE_CUR_BAND)
  {
    // Load current band only
    prefsLoadBand(bandIdx);
  }

  if(items & SAVE_MEMORIES)
  {
    // Will be loading from memories
    prefs.begin("memories", true, STORAGE_PARTITION);

    // Check currently saved version
    if((items & SAVE_VERIFY) && (prefs.getUChar("Version", 0) != VER_MEMORIES))
    {
      prefs.end();
      return(false);
    }

    // Read all memories
    for(int i=0 ; i<getTotalMemories() ; i++) prefsLoadMemory(i, false);

    // Done with memories
    prefs.end();
  }

  return(true);
}

bool diskInit(bool force)
{
  esp_err_t err = nvs_flash_init_partition(STORAGE_PARTITION);
  if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    nvs_flash_erase_partition(STORAGE_PARTITION);
    nvs_flash_init_partition(STORAGE_PARTITION);
  }

  if(force)
  {
    LittleFS.end();
    LittleFS.format();
  }

  bool mounted = LittleFS.begin(false, "/littlefs", 2, "littlefs");

  if(!mounted)
  {
    if(!LittleFS.format())
    {
      return(false);
    }

    mounted = LittleFS.begin(false, "/littlefs", 2, "littlefs");
    if(!mounted)
    {
      return(false);
    }
  }

  return(true);
}

bool nvsErase()
{
  return(nvs_flash_erase() == ESP_OK &&
         nvs_flash_init() == ESP_OK &&
         nvs_flash_erase_partition(STORAGE_PARTITION) == ESP_OK &&
         nvs_flash_init_partition(STORAGE_PARTITION) == ESP_OK);
}
