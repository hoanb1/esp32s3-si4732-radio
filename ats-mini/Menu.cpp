#include "math.h"
#include "Common.h"
#include "Themes.h"
#include "Utils.h"
#include "Menu.h"
#include "Presets.h"
#include "MemList.h"
#include "Draw.h"
#include "EIBI.h"
#include "Layout-FT8.h"
#include "DigitalFreqs.h"
#include "PskReporter.h"
#include "StationEdit.h"
#include "AutoCal.h"
#include "V3sUi.h"
#include "MenuScreen.h"
#include "WifiPage.h"
#include "Ft8Tx.h"
#include "Storage.h"
#include "PerfMon.h"
#include "FreqUnit.h"
#include "BandScan.h"
#include "DecodeRx.h"
#include "PowerSave.h"
#if defined(BOARD_V3S)
#include "SstvRx.h"
#endif

//
// Bands Menu
//
// TO CONFIGURE YOUR OWN BAND PLAN:
// Add new bands by inserting new lines in the table below. Remove
// bands by deleting lines. Change bands by editing lines below.
//
// NOTE:
// You have to RESET PREFERENCES after adding or removing lines in this
// table. Turn your receiver on with the encoder push button pressed
// at first time to RESET the preferences.
//

int bandIdx = 0;

// Band limits are expanded to align with the nearest tuning scale mark
// Do not forget to update the bands table in the manual.md
Band bands[] =
{
  {"VHF",  FM_BAND_TYPE, FM,   6400, 10800, 10390, 2, 0},
  // All band. LW, MW and SW (from 150kHz to 30MHz)
  {"ALL",  SW_BAND_TYPE, AM,    150, 30000, 15000, 1, 4},
  {"11M",  SW_BAND_TYPE, AM,  25600, 26100, 25850, 1, 4},
  {"13M",  SW_BAND_TYPE, AM,  21500, 21900, 21650, 1, 4},
  {"15M",  SW_BAND_TYPE, AM,  18900, 19100, 18950, 1, 4},
  {"16M",  SW_BAND_TYPE, AM,  17400, 18100, 17650, 1, 4},
  {"19M",  SW_BAND_TYPE, AM,  15100, 15900, 15450, 1, 4},
  {"22M",  SW_BAND_TYPE, AM,  13500, 13900, 13650, 1, 4},
  {"25M",  SW_BAND_TYPE, AM,  11000, 13000, 11850, 1, 4},
  {"31M",  SW_BAND_TYPE, AM,   9000, 11000,  9650, 1, 4},
  {"41M",  SW_BAND_TYPE, AM,   7000,  9000,  7300, 1, 4},
  {"49M",  SW_BAND_TYPE, AM,   5000,  7000,  6000, 1, 4},
  {"60M",  SW_BAND_TYPE, AM,   4000,  5100,  4950, 1, 4},
  {"75M",  SW_BAND_TYPE, AM,   3500,  4000,  3950, 1, 4},
  {"90M",  SW_BAND_TYPE, AM,   3000,  3500,  3300, 1, 4},
  {"MW3",  MW_BAND_TYPE, AM,   1700,  3500,  2500, 1, 4},
  {"MW2",  MW_BAND_TYPE, AM,    495,  1701,   783, 2, 4},
  {"MW1",  MW_BAND_TYPE, AM,    150,  1800,   810, 3, 4},
  {"160M", MW_BAND_TYPE, USB,  1800,  2000,  1840, 5, 5},
  {"80M",  SW_BAND_TYPE, USB,  3500,  4000,  3573, 5, 5},
  {"40M",  SW_BAND_TYPE, USB,  7000,  7300,  7074, 5, 5},
  {"30M",  SW_BAND_TYPE, USB, 10000, 10200, 10136, 5, 5},
  {"20M",  SW_BAND_TYPE, USB, 14000, 14400, 14074, 5, 5},
  {"17M",  SW_BAND_TYPE, USB, 18000, 18200, 18100, 5, 5},
  {"15M",  SW_BAND_TYPE, USB, 21000, 21500, 21074, 5, 5},
  {"12M",  SW_BAND_TYPE, USB, 24800, 25000, 24915, 5, 5},
  {"10M",  SW_BAND_TYPE, USB, 28000, 29700, 28074, 5, 5},
  // https://www.hfunderground.com/wiki/CB
  // Also see MIN_CB_FREQUENCY and MAX_CB_FREQUENCY
  {"CB",   SW_BAND_TYPE, AM,  25000, 28000, 27135, 0, 4},
};

int getTotalBands() { return(ITEM_COUNT(bands)); }
Band *getCurrentBand() { return(&bands[bandIdx]); }

//
// Main Menu
//

#define MENU_MODE         0
#define MENU_BAND         1
#define MENU_FT8VIEW      2
#define MENU_FT8CLEAR     3
#define MENU_VOLUME       4
#define MENU_STEP         5
#define MENU_SEEK         6
#define MENU_SCAN         7
#define MENU_MEMORY       8
#define MENU_SQUELCH      9
#define MENU_BW          10
#define MENU_AGC_ATT     11
#define MENU_AVC         12
#define MENU_SOFTMUTE    13
#define MENU_SETTINGS    14

int8_t menuIdx = MENU_VOLUME;

static const char *menu[] =
{
  "Mode",
  "Band",
  "View",
  "Clear Log",
  "Volume",
  "Step",
  "Seek",
  "Scan",
  "Memory",
  "Squelch",
  "Bandwidth",
  "AGC/ATTN",
  "AVC",
  "SoftMute",
  "Settings",
};

static inline bool isDigitalMode() { return(ft8GetDigitalMode() != FT8_DIG_OFF); }

// Only offer what works in the current mode: FT8/FT4 run with fixed receiver
// settings, FM has no AVC/SoftMute
static bool menuAvailable(int idx)
{
  switch(idx)
  {
    case MENU_FT8VIEW:
    case MENU_FT8CLEAR: return(isDigitalMode() && ft8GetDigitalMode() != FT8_DIG_SSTV &&
                               !ft8IsTextDig(ft8GetDigitalMode()));
    case MENU_STEP:
    case MENU_SEEK:
    case MENU_SCAN:
    case MENU_SQUELCH:
    case MENU_BW:
    case MENU_AGC_ATT:  return(!isDigitalMode());
    case MENU_AVC:
    case MENU_SOFTMUTE: return(!isDigitalMode() && currentMode != FM);
    default:            return(true);
  }
}

//
// Settings Menu
//

#define MENU_BRIGHTNESS   0
#define MENU_CALIBRATION  1
#define MENU_RDS          2
#define MENU_UTCOFFSET    3
#define MENU_FM_REGION    4
#define MENU_THEME        5
#define MENU_UI           6
#define MENU_ZOOM         7
#define MENU_SCROLL       8
#define MENU_SLEEP        9
#define MENU_SLEEPMODE    10
#define MENU_POWER        11
#define MENU_LOADEIBI     12
#define MENU_WIFIMODE     13
#define MENU_STATION      14
#define MENU_PSKR         15
#define MENU_ABOUT        16


int8_t settingsIdx = MENU_BRIGHTNESS;

static const char *settings[] =
{
  "Brightness",
  "Calibration",
  "RDS",
  "UTC Offset",
  "FM Region",
  "Theme",
  "UI Layout",
  "Zoom Menu",
  "Scroll Dir.",
  "Sleep",
  "Sleep Mode",
  "Power",
  "Load EiBi",
  "Wi-Fi",
  "Station",
  "PSK Report",
  "About",
};

static bool settingsAvailable(int idx)
{
  switch(idx)
  {
#if defined(BOARD_V3S)
    case MENU_CALIBRATION:
    case MENU_ABOUT:       return(false);
#endif
    case MENU_FM_REGION:   return(currentMode == FM);
    default:               return(true);
  }
}

//
// Calibration Submenu
//

#define CAL_PPM     0
#define CAL_AUTO    1
#define CAL_USB     2
#define CAL_LSB     3

static int8_t calIdx = CAL_PPM;

static const char *calItems[] = { "PPM", "Auto", "USB offset", "LSB offset" };

// For lists with nothing to hide, such as bands: changeBand() adjusts the mode
static bool allAvailable(int idx) { return(true); }

// Index of the |enc|-th available item from idx in direction of enc, wrapping around;
// enc = 0 moves to the nearest available item if idx itself is unavailable
static int stepAvailable(int idx, int enc, int count, bool (*available)(int))
{
  while(!available(idx)) idx = (idx + 1) % count;
  int dir = enc < 0 ? -1 : 1;
  for(int n = abs(enc); n > 0; n--)
    do idx = (idx + dir + count) % count; while(!available(idx));
  return(idx);
}

//
// FM Region Menu
//
const FMRegion fmRegions[] = {
  // 50uS de-emphasis
  { 0x1, "EU/JP/AU" },
  // 75uS de-emphasis
  { 0x2, "US" },
};

//
// Mode Menu
//

const char *bandModeDesc[] = { "FM", "LSB", "USB", "AM" };

int getTotalModes() { return(ITEM_COUNT(bandModeDesc)); }

//
// Memory Menu
//

uint8_t memoryIdx = 0;
Memory memories[MEMORY_COUNT] = {
  { 100000000UL,  0, FM,  "VOV FM"  },
  {  14074000UL, 22, USB, "20M FT8" },
  {   7074000UL, 20, USB, "40M FT8" },
  {  21074000UL, 24, USB, "15M FT8" },
  {  28074000UL, 26, USB, "10M FT8" },
  {  10136000UL, 21, USB, "30M FT8" },
  {   3573000UL, 19, USB, "80M FT8" },
  {  18100000UL, 23, USB, "17M FT8" },
  {   1840000UL, 18, USB, "160M FT8" },
  {  24915000UL, 25, USB, "12M FT8" },
};
Memory newMemory;

int getTotalMemories() { return(ITEM_COUNT(memories)); }

//
// RDS Menu
//

uint8_t rdsModeIdx = 0;
static const RDSMode rdsMode[] =
{
  { RDS_PS, "PS"},
  { RDS_PS | RDS_CT, "PS+CT" },
  { RDS_PS | RDS_PI, "PS+PI" },
  { RDS_PS | RDS_PI | RDS_CT, "PS+PI+CT" },
  { RDS_PS | RDS_PI | RDS_RT | RDS_PT, "ALL-CT (EU)" },
  { RDS_PS | RDS_PI | RDS_RT | RDS_PT | RDS_RBDS, "ALL-CT (US)" },
  { RDS_PS | RDS_PI | RDS_RT | RDS_PT | RDS_CT, "ALL (EU)" },
  { RDS_PS | RDS_PI | RDS_RT | RDS_PT | RDS_CT | RDS_RBDS, "ALL (US)" },
};

uint8_t getRDSMode() { return(rdsMode[rdsModeIdx].mode); }

//
// Sleep Mode Menu
//

uint8_t sleepModeIdx = SLEEP_LOCKED;
static const char *sleepModeDesc[] =
{ "Locked", "Unlocked", "CPU Sleep" };

//
// UTC Offset Menu
//
uint8_t utcOffsetIdx = 26; // Default UTC+7
// Offsets are in 15 minute units; NVS stores the offset, not the index
const UTCOffset utcOffsets[] =
{
  { -48, "UTC-12", "Baker Island" },
  { -44, "UTC-11", "Pago Pago" },
  { -40, "UTC-10", "Honolulu" },
  { -38, "UTC-9:30", "Marquesas" },
  { -36, "UTC-9", "Anchorage" },
  { -32, "UTC-8", "Fairbanks" },
  { -28, "UTC-7", "San Francisco" },
  { -24, "UTC-6", "Denver" },
  { -20, "UTC-5", "Houston" },
  { -16, "UTC-4", "New York" },
  { -14, "UTC-3:30", "St. John's" },
  { -12, "UTC-3", "Rio de Janeiro" },
  { -8, "UTC-2", "Sandwich Islands" },
  { -4, "UTC-1", "Nuuk" },
  { 0, "UTC+0", "Reykjavik" },
  { 4, "UTC+1", "London" },
  { 8, "UTC+2", "Berlin" },
  { 12, "UTC+3", "Moscow" },
  { 14, "UTC+3:30", "Tehran" },
  { 16, "UTC+4", "Yerevan" },
  { 18, "UTC+4:30", "Kabul" },
  { 20, "UTC+5", "Astana" },
  { 22, "UTC+5:30", "Kolkata" },
  { 23, "UTC+5:45", "Kathmandu" },
  { 24, "UTC+6", "Omsk" },
  { 26, "UTC+6:30", "Yangon" },
  { 28, "UTC+7", "Ha Noi" },
  { 32, "UTC+8", "Beijing" },
  { 35, "UTC+8:45", "Eucla" },
  { 36, "UTC+9", "Yakutsk" },
  { 38, "UTC+9:30", "Adelaide" },
  { 40, "UTC+10", "Vladivostok" },
  { 42, "UTC+10:30", "Lord Howe" },
  { 44, "UTC+11", "Noumea" },
  { 48, "UTC+12", "Auckland" },
  { 51, "UTC+12:45", "Chatham" },
  { 52, "UTC+13", "Apia" },
  { 56, "UTC+14", "Kiritimati" },
};

int getCurrentUTCOffset() { return(utcOffsets[utcOffsetIdx].offset); }
int getTotalUTCOffsets() { return(ITEM_COUNT(utcOffsets)); }

bool setUTCOffset(int quarters)
{
  for(int i=0 ; i<getTotalUTCOffsets() ; i++)
    if(utcOffsets[i].offset == quarters)
    {
      utcOffsetIdx = i;
      clockRefreshTime();
      return(true);
    }
  return(false);
}

//
// UI Layout Menu
//
uint8_t uiLayoutIdx = UI_DEFAULT;
static const char *uiLayoutDesc[] =
{ "Default", "S-Meter" };

//
// WiFi Mode Menu
//

uint8_t wifiModeIdx = NET_AP_CONNECT;
static const char *wifiModeDesc[] =
{ "Off", "AP Only", "AP+Connect", "Connect", "Sync Only" };

//
// Step Menu
//

// FM (kHz * 10)
static const Step fmSteps[] =
{
  {   1, "10k",   1 },
  {   5, "50k",   5 },
  {  10, "100k", 10 },
  {  20, "200k", 20 },
  { 100, "1M",   10 },
};

// SSB (Hz)
static const Step ssbSteps[] =
{
  {    10, "10",  1  },
  {    25, "25",  1  },
  {    50, "50",  1  },
  {   100, "100", 1  },
  {   500, "500", 1  },
  {  1000, "1k",  1  },
  {  5000, "5k",  5  },
  {  9000, "9k",  9  },
  { 10000, "10k", 10 },
};

// AM (kHz)
static const Step amSteps[] =
{
  {    1, "1k",    1 },
  {    5, "5k",    5 },
  {    9, "9k",    9 },
  {   10, "10k",  10 },
  {   50, "50k",  10 },
  {  100, "100k", 10 },
  { 1000, "1M",   10 },
};

static const Step *steps[4] = { fmSteps, ssbSteps, ssbSteps, amSteps };
static const uint8_t defaultStepIdx[4] = { 2, 5, 5, 1 };

static int getLastStep(int mode)
{
  switch(mode)
  {
    case FM:  return(LAST_ITEM(fmSteps));
    case LSB: return(LAST_ITEM(ssbSteps));
    case USB: return(LAST_ITEM(ssbSteps));
    case AM:  return(LAST_ITEM(amSteps));
  }

  return(0);
}

const Step *getCurrentStep()
{
  uint8_t idx = bands[bandIdx].currentStepIdx > getLastStep(currentMode) ? defaultStepIdx[currentMode] : bands[bandIdx].currentStepIdx;
  return(&steps[currentMode][idx]);
}

static uint8_t freqInputPos = 0;

static uint8_t getDefaultFreqInputPos(int mode, int step)
{
  return (uint8_t)(log10(step) * 2) + (mode == AM ? 6 : 0);
}

void resetFreqInputPos()
{
  freqInputPos = getDefaultFreqInputPos(currentMode, getCurrentStep()->step);
}

uint8_t getFreqInputPos()
{
  return freqInputPos;
}

int getFreqInputStep()
{
  return freqInputPos % 2 ?
    5 * pow(10, (freqInputPos - (currentMode == AM ? 6 : 0) - 1) / 2) :
            pow(10, (freqInputPos - (currentMode == AM ? 6 : 0)) / 2);
}

static uint8_t getMinFreqInputPos()
{
  return getDefaultFreqInputPos(currentMode, steps[currentMode][0].step);
}

static uint8_t getMaxFreqInputPos()
{
  return (uint8_t)log10(getCurrentBand()->maximumFreq) * 2 + (currentMode != FM ? 6 : -2);
}

//
// Bandwidth Menu
//

static const Bandwidth fmBandwidths[] =
{
  { 0, "Auto" }, // Automatic - default
  { 1, "110k" }, // Force wide (110 kHz) channel filter.
  { 2, "84k"  },
  { 3, "60k"  },
  { 4, "40k"  }
};

static const Bandwidth ssbBandwidths[] =
{
  { 4, "0.5k" },
  { 5, "1.0k" },
  { 0, "1.2k" },
  { 1, "2.2k" },
  { 2, "3.0k" },
  { 3, "4.0k" }
};

static const Bandwidth amBandwidths[] =
{
  { 4, "1.0k" },
  { 5, "1.8k" },
  { 3, "2.0k" },
  { 6, "2.5k" },
  { 2, "3.0k" },
  { 1, "4.0k" },
  { 0, "6.0k" }
};

static const Bandwidth *bandwidths[4] =
{
  fmBandwidths, ssbBandwidths, ssbBandwidths, amBandwidths
};

static const uint8_t defaultBwIdx[4] = { 0, 4, 4, 4 };
uint8_t getDefaultBwIdx(uint8_t mode) { return(defaultBwIdx[mode]); }

static int getLastBandwidth(int mode)
{
  switch(mode)
  {
    case FM:  return(LAST_ITEM(fmBandwidths));
    case LSB: return(LAST_ITEM(ssbBandwidths));
    case USB: return(LAST_ITEM(ssbBandwidths));
    case AM:  return(LAST_ITEM(amBandwidths));
  }

  return(0);
}

const Bandwidth *getCurrentBandwidth()
{
  return(&bandwidths[currentMode][bands[bandIdx].bandwidthIdx > getLastBandwidth(currentMode) ? defaultBwIdx[currentMode] : bands[bandIdx].bandwidthIdx]);
}

void setBandwidth()
{
  uint8_t idx = getCurrentBandwidth()->idx;

  switch(currentMode)
  {
    case FM:
      rx.setFmBandwidth(idx);
      break;
    case AM:
      rx.setBandwidth(idx, 1);
      break;
    case LSB:
    case USB:
      // Set Audio
      rx.setSSBAudioBandwidth(idx);
      // If audio bandwidth selected is about 2 kHz or below, it is
      // recommended to set Sideband Cutoff Filter to 0.
      rx.setSSBSidebandCutoffFilter(idx==0 || idx==4 || idx==5? 0 : 1);
      break;
  }
}

// Seek mode. Pass true to toggle, false to return the current one
uint8_t seekMode(bool toggle)
{
  static uint8_t mode = SEEK_DEFAULT;

  mode = toggle ? (mode == SEEK_DEFAULT ? SEEK_SCHEDULE : SEEK_DEFAULT) : mode;

  // Use normal seek on FM or if there is no schedule loaded
  if(currentMode == FM || !eibiAvailable() || !clockAvailable())
    return(SEEK_DEFAULT);

  return(mode);
}

//
// Utility functions to change menu values
//

static inline int min(int x, int y) { return(x<y? x:y); }

static inline int wrap_range(int v, int enc, int vMin, int vMax)
{
  v += enc;
  v  = v>vMax? vMin + (v - vMax - 1) : v<vMin? vMax - (vMin - v - 1) : v;
  return(v);
}

static inline int clamp_range(int v, int enc, int vMin, int vMax)
{
  v += enc;
  v  = v>vMax? vMax : v<vMin? vMin : v;
  return(v);
}

//
// Encoder input handlers
//

void doSelectDigit(int16_t enc)
{
  freqInputPos = clamp_range(freqInputPos, -enc, getMinFreqInputPos(), getMaxFreqInputPos());
}

void doVolume(int16_t enc)
{
  // In FT8/FT4 the knob sets the decoder level on GPIO34 (the same value the web slider shows);
  // turning it up also switches the speaker on, the speaker is otherwise off by default
  if(isDigitalMode()) {
    ft8SetAdcManual(clamp_range(ft8GetAdcVolume(), enc, 36, 63));
    if(enc > 0) ft8SetSpeakerMuted(false);
    return;
  }
  volume = clamp_range(volume, enc, 0, 63);
#if defined(BOARD_V3S)
  // A push no longer mutes: turning up brings the sound back
  if(enc > 0)
  {
    if(muteOn(MUTE_MAIN)) muteOn(MUTE_MAIN, false);
    ft8SetSpeakerMuted(false);
  }
#endif
  ft8ApplyAudio();
}

static void clickVolume(bool shortPress)
{
  if(!shortPress) currentCmd = CMD_NONE;
#if defined(BOARD_V3S)
  // One mute, shared with the web page: the speaker only, so decoders and web audio go on
  else if(muteOn(MUTE_MAIN)) muteOn(MUTE_MAIN, false);
  else ft8ToggleSpeakerMute();
#else
  // In FT8/FT4 only the speaker is switched, the decoder keeps its audio
  else if(isDigitalMode()) ft8ToggleSpeakerMute();
  else muteOn(MUTE_MAIN, !muteOn(MUTE_MAIN));
#endif
}

static void clickSquelch(bool shortPress)
{
  if(shortPress) currentSquelch = 0; else currentCmd = CMD_NONE;
}

static void clickSeek(bool shortPress)
{
  if(shortPress) seekMode(true); else currentCmd = CMD_NONE;
}

static void clickScan(bool shortPress)
{
  if(shortPress)
  {
    // Clear stale parameters
    clearStationInfo();
    rssi = snr = 0;
    drawScreen();
    drawMessage("Scanning...");
    scanRun(currentFrequency, 10);
  }
  else currentCmd = CMD_NONE;
}

static void doTheme(int16_t enc)
{
  themeIdx = wrap_range(themeIdx, enc, 0, getTotalThemes() - 1);
}

static void doUILayout(int16_t enc)
{
  uiLayoutIdx = uiLayoutIdx > LAST_ITEM(uiLayoutDesc) ? UI_DEFAULT : wrap_range(uiLayoutIdx, enc, 0, LAST_ITEM(uiLayoutDesc));
}

void doAvc(int16_t enc)
{
  // Only allow for AM and SSB modes
  if(currentMode==FM) return;

  // wrap_range expects to wrap a range of incremental numbers. avc instead is a range of all even numbers
  int8_t newAvcIdx = wrap_range((isSSB() ? SsbAvcIdx : AmAvcIdx) / 2, enc, AVC_MIN / 2, AVC_MAX / 2) * 2;
  if(isSSB())
  {
    SsbAvcIdx = newAvcIdx;
  }
  else
  {
    AmAvcIdx = newAvcIdx;
  }
  rx.setAvcAmMaxGain(newAvcIdx);
}

void doFmRegion(int16_t enc)
{
  // Only allow for FM mode
  if(currentMode!=FM) return;

  FmRegionIdx = wrap_range(FmRegionIdx, enc, 0, LAST_ITEM(fmRegions));
  rx.setFMDeEmphasis(fmRegions[FmRegionIdx].value);
}

// Global SSB offset picked in the Calibration submenu, applied while turning
static void doCalOffset(int16_t enc)
{
  bool lsb = calIdx == CAL_LSB;
  setSsbOffset(lsb, (lsb ? lsbOffsetHz : usbOffsetHz) + 10*enc);
}

// Remote 'I'/'i' keys: the offset of the current sideband
void doCal(int16_t enc)
{
  if(isSSB()) setSsbOffset(currentMode == LSB, ssbOffsetHz() + 10*enc);
}

// Crystal correction in 0.1 ppm steps, applied while turning; loop() saves it after leaving the menu
static void doPpm(int16_t enc)
{
  ssbPpmCal10 = clamp_range(ssbPpmCal10, enc, -SSB_PPM_MAX*10, SSB_PPM_MAX*10);
  ssbPpmDirty = true;
  if(currentMode != FM) rxSetFrequency(currentFrequency);
  if(isSSB()) applySSBBfo();
}

void doBrt(int16_t enc)
{
  currentBrt = clamp_range(currentBrt, 5*enc, BRT_MIN, BRT_MAX);
  if(!screenDark()) ledcWrite(PIN_LCD_BL, currentBrt);
}

static void doSleep(int16_t enc)
{
  currentSleep = clamp_range(currentSleep, 5*enc, 0, 255);
}

static void doSleepMode(int16_t enc)
{
  sleepModeIdx = wrap_range(sleepModeIdx, enc, 0, LAST_ITEM(sleepModeDesc));
}

static void doWiFiMode(int16_t enc)
{
  wifiModeIdx = wrap_range(wifiModeIdx, enc, 0, LAST_ITEM(wifiModeDesc));
}

#if defined(BOARD_V3S)
const char *wifiModeName() { return(wifiModeDesc[wifiModeIdx]); }
#endif

static void clickWiFiMode(uint8_t mode, bool shortPress)
{
  currentCmd = CMD_NONE;
  netInit(mode);
}

// Classic Power list: a push moves the highlighted item to its next choice, Sleep sleeps at once
static uint8_t powerRow;

static void doPower(int16_t enc)
{
  powerRow = wrap_range(powerRow, enc, 0, POWER_ITEMS - 1);
}

static void clickPower()
{
  currentCmd = CMD_NONE;
  if(powerRow < POWER_SWITCHES) powerSet(powerRow, (powerCfg[powerRow] + 1) % powerChoices(powerRow));
  else powerSleepNow();
}

static void doRDSMode(int16_t enc)
{
  rdsModeIdx = wrap_range(rdsModeIdx, enc, 0, LAST_ITEM(rdsMode));
  if(!(getRDSMode() & RDS_CT)) clockReset();
}

static void doUTCOffset(int16_t enc)
{
  utcOffsetIdx = wrap_range(utcOffsetIdx, enc, 0, LAST_ITEM(utcOffsets));
  clockRefreshTime();
}

static void doZoom(int16_t enc)
{
  zoomMenu = !zoomMenu;
}

static void doScrollDir(int16_t enc)
{
  scrollDirection = (scrollDirection == 1) ? -1 : 1;
}

uint8_t doAbout(int16_t enc)
{
  static uint8_t aboutScreen = 0;
  aboutScreen = clamp_range(aboutScreen, enc, 0, 5);
  return aboutScreen;
}

bool tuneToMemory(const Memory *memory, int step, int bw)
{
  uint16_t freq = freqFromHz(memory->freq, memory->mode);
  int bfo = bfoFromHz(memory->freq);

  // Must have frequency
  if(!memory->freq) return(false);

  // Must have valid band index
  if(memory->band>=getTotalBands()) return(false);

  // Band must contain frequency and modulation
  if(!isMemoryInBand(&bands[memory->band], memory)) return(false);

  // Step and bandwidth saved with a memory slot, else the caller's (a preset)
  const MemoryExtra *extra = memory >= memories && memory <= &memories[LAST_ITEM(memories)] ?
    memoryExtra(memory - memories) : NULL;
  if(extra) { step = extra->stepIdx; bw = extra->bwIdx; }
  int stepIdx = step >= 0 && step <= getLastStep(memory->mode) ? step : -1;
  int bwIdx = bw >= 0 && bw <= getLastBandwidth(memory->mode) ? bw : -1;

  // Must differ from the current band, frequency and modulation
  // FIXME: bands should store frequency in Hz (otherwise sub-kHz
  // digits are lost after a power cycle)
  if(memory->band==bandIdx && freq==bands[bandIdx].currentFreq && memory->mode==bands[bandIdx].bandMode &&
     (stepIdx<0 || stepIdx==bands[bandIdx].currentStepIdx) && (bwIdx<0 || bwIdx==bands[bandIdx].bandwidthIdx))
    return(true);

  // Save current band settings
  bands[bandIdx].currentFreq = currentFrequency + currentBFO / 1000;

  // Use default step when changing modes
  if(bands[memory->band].bandMode != memory->mode)
    bands[memory->band].currentStepIdx = defaultStepIdx[memory->mode];

  // Load frequency and modulation from memory slot
  bands[memory->band].currentFreq = freq;
  bands[memory->band].bandMode    = memory->mode;
  if(stepIdx>=0) bands[memory->band].currentStepIdx = stepIdx;
  if(bwIdx>=0) bands[memory->band].bandwidthIdx = bwIdx;

  // Enable the new band
  selectBand(memory->band);

  // Update BFO if present in memory slot
  if(bfo) updateBFO(bfo);

  // Synchronize digital mode (FT8/FT4 vs Voice) and LCD layout with Web UI
  ft8CheckFrequencyDigitalMode(freq, memory->mode);

  return(true);
}

// Occupied slot waiting for the second push that deletes it
static int memoryDeleteArmed = -1;
bool memoryDeletePending(uint8_t idx) { return memoryDeleteArmed == idx; }

static void doMemory(int16_t enc)
{
  memoryDeleteArmed = -1;
  memoryIdx = wrap_range(memoryIdx, enc, 0, LAST_ITEM(memories));
  if(!tuneToMemory(&memories[memoryIdx])) tuneToMemory(&newMemory);
}

static void clickMemory(uint8_t idx, bool shortPress)
{
  // Must have a valid index
  if(idx>LAST_ITEM(memories)) return;

  if(shortPress)
  {
    // If clicking on an empty memory slot, save to it
    if(!memories[idx].freq) memories[idx] = newMemory;
    // Otherwise, delete the slot on the second push; turning the knob cancels
    else if(memoryDeleteArmed == idx) memories[idx].freq = 0;
    else { memoryDeleteArmed = idx; return; }
    memoryDeleteArmed = -1;
  }
  // On a click, do nothing, slot already activated in doMemory()
  else { memoryDeleteArmed = -1; currentCmd = CMD_NONE; }
}

// Open the memory list; an empty slot offers to save the current station
static void openMemory()
{
  currentCmd = CMD_MEMORY;
  newMemory.freq  = freqToHz(currentFrequency, currentMode) + currentBFO;
  newMemory.mode  = currentMode;
  newMemory.band  = bandIdx;
#if !defined(BOARD_V3S)
  // The V3S previews the slot only after noting what to restore on cancel
  doMemory(0);
#endif
}

void doStep(int16_t enc)
{
  uint8_t idx = bands[bandIdx].currentStepIdx;

  idx = wrap_range(idx, enc, 0, getLastStep(currentMode));
  bands[bandIdx].currentStepIdx = idx;

  rx.setFrequencyStep(steps[currentMode][idx].step);

  // Set seek spacing
  if(currentMode==FM)
    rx.setSeekFmSpacing(steps[currentMode][idx].spacing);
  else
    rx.setSeekAmSpacing(steps[currentMode][idx].spacing);
}

void doAgc(int16_t enc)
{
  if(currentMode==FM)
    agcIdx = FmAgcIdx = wrap_range(FmAgcIdx, enc, 0, FM_AGC_MAX);
  else if(isSSB())
    agcIdx = SsbAgcIdx = wrap_range(SsbAgcIdx, enc, 0, SSB_AGC_MAX);
  else
    agcIdx = AmAgcIdx = wrap_range(AmAgcIdx, enc, 0, AM_AGC_MAX);

  // Process agcIdx to generate disableAgc and agcIdx
  // agcIdx     0 1 2 3 4 5 6  ..... n    (n:    FM = 27, AM = 37, SSB = 1)
  // agcNdx     0 0 1 2 3 4 5  ..... n -1 (n -1: FM = 26, AM = 36, SSB = 0)
  // disableAgc 0 1 1 1 1 1 1  ..... 1

  // if true, disable AGC; else, AGC is enabled
  disableAgc = agcIdx>0? 1 : 0;
  agcNdx     = agcIdx>1? agcIdx - 1 : 0;

  // Configure SI4732/5 (if agcNdx = 0, no attenuation)
  rx.setAutomaticGainControl(disableAgc, agcNdx);
}

// LCD Mode menu: 0=LSB, 1=USB, 2=AM, 3=FT8, 4=FT4, (V3S: SSTV, CW, CW text, RTTY,) FM last
#ifdef BOARD_V3S
static const char * const modeMenuDesc[] = { "LSB", "USB", "AM", "FT8", "FT4", "SSTV", "CW", "CW text", "RTTY", "FM" };
#else
static const char * const modeMenuDesc[] = { "LSB", "USB", "AM", "FT8", "FT4", "FM" };
#endif

static int getModeMenuIdx()
{
  if (currentMode == FM) return LAST_ITEM(modeMenuDesc);
  if (currentMode == USB) {
    if (ft8GetDigitalMode() == FT8_DIG_FT8) return 3;
    if (ft8GetDigitalMode() == FT8_DIG_FT4) return 4;
    if (ft8GetDigitalMode() == FT8_DIG_SSTV) return 5;
#ifdef BOARD_V3S
    if (ft8GetDigitalMode() == FT8_DIG_CW) return 7;
    if (ft8GetDigitalMode() == FT8_DIG_RTTY) return 8;
    if (bands[bandIdx].bandwidthIdx == 0) return 6; // CW
#endif
    return 1;
  }
  if (currentMode == AM) return 2;
  return 0; // LSB
}

//
// Band and mode switching rules, shared by the encoder, serial and web controls.
// FM exists only on the VHF band and all other modes only outside it: picking a band
// switches to a mode it allows, picking a mode moves to a band that allows it.
//
static const int VHF_BAND_IDX = 0;
static const int ALL_BAND_IDX = 1;
static int lastHfBand = -1;   // Band to return to when leaving FM

static bool isHamBand(int idx) { return(idx >= FT8_FIRST_BAND && idx <= FT8_LAST_BAND); }

// A band the digital mode has a dial frequency on
static bool hasDigitalDial(int idx, uint8_t dig)
{
  // The CW/RTTY decoders have none: they run where the radio is tuned
  return isHamBand(idx) && !ft8IsTextDig(dig) &&
         (dig != FT8_DIG_SSTV || sstvDialKhz(idx - FT8_FIRST_BAND));
}

static void saveBandState()
{
  bands[bandIdx].currentFreq = currentFrequency + currentBFO / 1000;
  bands[bandIdx].bandMode = currentMode;
  if (bandIdx != VHF_BAND_IDX) lastHfBand = bandIdx;
}

static void digitalOff()
{
  ft8SetDigitalMode(FT8_DIG_OFF);
  if (uiLayoutIdx == UI_FT8) uiLayoutIdx = UI_DEFAULT;
}

static void setBandMode(int idx, uint8_t mode)
{
  if (bands[idx].bandMode == mode) return;
  bands[idx].bandMode = mode;
  bands[idx].currentStepIdx = defaultStepIdx[mode];
  bands[idx].bandwidthIdx = defaultBwIdx[mode];
}

void changeBand(int idx, bool drawLoadingSSB, bool autoDigital)
{
  if (idx < 0 || idx >= getTotalBands()) return;

  uint8_t dig = ft8GetDigitalMode();
  uint8_t mode = currentMode;
  bool cw = mode == USB && bands[bandIdx].bandwidthIdx == 0;
  saveBandState();

  // Digital modes are kept between the bands they are used on and switched off elsewhere
  if (dig != FT8_DIG_OFF) {
    if (hasDigitalDial(idx, dig)) {
      ft8TuneBandDigitalFreq(idx, dig);
      return;
    }
    digitalOff();
  }

  // The all-band receiver keeps the current mode; FM is not valid there
  if (idx == ALL_BAND_IDX) {
    setBandMode(idx, mode == FM ? AM : mode);
    if (cw) bands[idx].bandwidthIdx = 0;
  }

  selectBand(idx, drawLoadingSSB);
  if (autoDigital) ft8CheckFrequencyDigitalMode(currentFrequency, currentMode);
  else ft8SetDigitalMode(FT8_DIG_OFF);
}

void changeMode(uint8_t mode, bool cw, bool drawLoadingSSB)
{
  if (mode > AM) return;
  if (cw) mode = USB;

  digitalOff();
  saveBandState();

  int idx = bandIdx;
  if (mode == FM)
    idx = VHF_BAND_IDX;
  else if (idx == VHF_BAND_IDX)
    idx = lastHfBand >= 0 ? lastHfBand : cw ? 20 : mode == AM ? 16 : 22; // 40M, MW2, 20M

  setBandMode(idx, mode);
  if (cw)
    bands[idx].bandwidthIdx = 0;   // CW = USB with the narrowest (0.5k) filter
  else if ((mode == LSB || mode == USB) && bands[idx].bandwidthIdx == 0)
    bands[idx].bandwidthIdx = defaultBwIdx[mode];

  selectBand(idx, drawLoadingSSB);
}

void changeDigitalMode(uint8_t dig)
{
#ifdef BOARD_V3S
  bool sstv = dig == FT8_DIG_SSTV;
  if (ft8IsTextDig(dig)) {
    // USB where the radio is tuned; from FM, back to the last HF band
    changeMode(USB, false, true);
    ft8StartTextMode(dig);
    return;
  }
#else
  bool sstv = false;
#endif
  if (dig != FT8_DIG_FT8 && dig != FT8_DIG_FT4 && !sstv) {
    digitalOff();
    return;
  }

  // Off the amateur bands there is no FT8/FT4 traffic: go to a nearby amateur band
  int idx = bandIdx;
  if (sstv) {
    if (!hasDigitalDial(idx, dig)) idx = hasDigitalDial(lastHfBand, dig) ? lastHfBand : 22; // 20M
  } else if (idx == VHF_BAND_IDX)
    idx = isHamBand(lastHfBand) ? lastHfBand : 22; // 20M
  else if (!isHamBand(idx))
    idx = ft8NearestBand(currentFrequency + currentBFO / 1000);

  saveBandState();
  ft8TuneBandDigitalFreq(idx, dig);
}

void doMode(int16_t enc)
{
  int mIdx = wrap_range(getModeMenuIdx(), enc, 0, LAST_ITEM(modeMenuDesc));

  if (mIdx == 3 || mIdx == 4)
    changeDigitalMode(mIdx == 4 ? FT8_DIG_FT4 : FT8_DIG_FT8);
#ifdef BOARD_V3S
  else if (mIdx == 5)
    changeDigitalMode(FT8_DIG_SSTV);
  else if (mIdx == 6)
    changeMode(USB, true, true);
  else if (mIdx == 7 || mIdx == 8)
    changeDigitalMode(mIdx == 7 ? FT8_DIG_CW : FT8_DIG_RTTY);
#endif
  else
    changeMode(mIdx == 0 ? LSB : mIdx == 1 ? USB : mIdx == 2 ? AM : FM, false, true);
}

#if defined(BOARD_V3S)
// Mode on the radio screen itself: the receiver modes only. The decoders, which
// have screens of their own, stay in Menu > Mode
static void doModeInPlace(int16_t enc)
{
  // On a decoder screen the badge steps through the decoders; Off is the radio screen
  uint8_t dig = ft8GetDigitalMode();
  if(dig != FT8_DIG_OFF)
  {
    static const uint8_t digs[] = { FT8_DIG_FT8, FT8_DIG_FT4, FT8_DIG_SSTV, FT8_DIG_CW, FT8_DIG_RTTY, FT8_DIG_OFF };
    int d = 0;
    while(d < LAST_ITEM(digs) && digs[d] != dig) d++;
    changeDigitalMode(digs[wrap_range(d, enc, 0, LAST_ITEM(digs))]);
    return;
  }
  static const uint8_t order[] = { FM, AM, LSB, USB, USB };   // The last one is CW
  bool cw = currentMode == USB && bands[bandIdx].bandwidthIdx == 0;
  int i = currentMode == FM ? 0 : currentMode == AM ? 1 : currentMode == LSB ? 2 : cw ? 4 : 3;
  i = wrap_range(i, enc, 0, LAST_ITEM(order));
  changeMode(order[i], i == LAST_ITEM(order), true);
}
#endif

void doSquelch(int16_t enc)
{
  currentSquelch = clamp_range(currentSquelch, enc, 0, SQUELCH_MAX);
}

void doSoftMute(int16_t enc)
{
  // Nothing to do if FM mode
  if(currentMode==FM) return;

  if(isSSB())
    softMuteMaxAttIdx = SsbSoftMuteIdx = wrap_range(SsbSoftMuteIdx, enc, 0, SOFTMUTE_MAX);
  else
    softMuteMaxAttIdx = AmSoftMuteIdx = wrap_range(AmSoftMuteIdx, enc, 0, SOFTMUTE_MAX);

  rx.setAmSoftMuteMaxAttenuation(softMuteMaxAttIdx);
}

void doBand(int16_t enc)
{
  changeBand(wrap_range(bandIdx, enc, 0, LAST_ITEM(bands)), true);
}

void doBandwidth(int16_t enc)
{
  uint8_t idx = bands[bandIdx].bandwidthIdx;

  idx = wrap_range(idx, enc, 0, getLastBandwidth(currentMode));
  bands[bandIdx].bandwidthIdx = idx;
  setBandwidth();
}

//
// Handle encoder input in menu
//

static void doMenu(int16_t enc)
{
  menuIdx = stepAvailable(menuIdx, enc, ITEM_COUNT(menu), menuAvailable);
}

static void doFt8View(int16_t enc)
{
  ft8SetViewMode(wrap_range(ft8GetViewMode(), enc, FT8_VIEW_SPLIT, FT8_VIEW_MAP));
}

static void clickMenu(int cmd, bool shortPress)
{
  // No command yet
  currentCmd = CMD_NONE;

  switch(stepAvailable(cmd, 0, ITEM_COUNT(menu), menuAvailable))
  {
    case MENU_FT8VIEW:  currentCmd = CMD_FT8VIEW;   break;
    case MENU_FT8CLEAR: ft8ClearTraffic();          break;
    case MENU_STEP:     currentCmd = CMD_STEP;      break;
    case MENU_SEEK:     currentCmd = CMD_SEEK;      break;
    case MENU_MODE:     currentCmd = CMD_MODE;      break;
    case MENU_BW:       currentCmd = CMD_BANDWIDTH; break;
    case MENU_AGC_ATT:  currentCmd = CMD_AGC;       break;
    case MENU_BAND:     currentCmd = CMD_BAND;      break;
    case MENU_SETTINGS: currentCmd = CMD_SETTINGS;  break;
    case MENU_SQUELCH:  currentCmd = CMD_SQUELCH;   break;
    case MENU_VOLUME:   currentCmd = CMD_VOLUME;    break;

    case MENU_MEMORY:   openMemory();               break;

    case MENU_SOFTMUTE:
      // No soft mute in FM mode
      if(currentMode!=FM) currentCmd = CMD_SOFTMUTE;
      break;

    case MENU_AVC:
      // No AVC in FM mode
      if(currentMode!=FM) currentCmd = CMD_AVC;
      break;

    case MENU_SCAN:
      // Run a band scan around current frequency with the same
      // step as scale resolution (10kHz for AM, 100kHz for FM)
      currentCmd = CMD_SCAN;
      clickScan(true);
      break;
  }
}

static void doSettings(int16_t enc)
{
  settingsIdx = stepAvailable(settingsIdx, enc, ITEM_COUNT(settings), settingsAvailable);
}

static void clickCalibration()
{
  switch(calIdx)
  {
    case CAL_PPM:    currentCmd = CMD_PPM; break;
    case CAL_AUTO:   currentCmd = CMD_AUTOCAL; autoCalMenuOpen(); break;
    case CAL_USB:
    case CAL_LSB:    currentCmd = CMD_CAL; break;
  }
}

bool calibrationBack()
{
  switch(currentCmd)
  {
    case CMD_CALMENU: currentCmd = CMD_SETTINGS; break;
    // Going back stops a measurement but keeps an unsaved result
    case CMD_AUTOCAL: if(autoCalActive()) autoCalCancel(); // fall through
    case CMD_PPM:
    case CMD_CAL:     currentCmd = CMD_CALMENU; break;
    default:          return(false);
  }
  return(true);
}

static void clickSettings(int cmd, bool shortPress)
{
  // No command yet
  currentCmd = CMD_NONE;

  switch(stepAvailable(cmd, 0, ITEM_COUNT(settings), settingsAvailable))
  {
    case MENU_BRIGHTNESS: currentCmd = CMD_BRT; break;
    case MENU_CALIBRATION: currentCmd = CMD_CALMENU; calIdx = CAL_PPM; break;
    case MENU_THEME:      currentCmd = CMD_THEME;     break;
    case MENU_UI:         currentCmd = CMD_UI;        break;
    case MENU_RDS:        currentCmd = CMD_RDS;       break;
    case MENU_ZOOM:       currentCmd = CMD_ZOOM;      break;
    case MENU_SCROLL:     currentCmd = CMD_SCROLL;    break;
    case MENU_SLEEP:      currentCmd = CMD_SLEEP;     break;
    case MENU_SLEEPMODE:  currentCmd = CMD_SLEEPMODE; break;
    case MENU_UTCOFFSET:  currentCmd = CMD_UTCOFFSET; break;
    case MENU_WIFIMODE:   currentCmd = CMD_WIFIMODE;  break;
    case MENU_FM_REGION:
      // Only in FM mode
      if(currentMode==FM) currentCmd = CMD_FM_REGION;
      break;
    case MENU_STATION:    currentCmd = CMD_STATION; stationEditStart(); break;
    case MENU_PSKR:       currentCmd = CMD_PSKR;      break;
    case MENU_POWER:      currentCmd = CMD_POWER; powerRow = 0; break;
    case MENU_ABOUT:      currentCmd = CMD_ABOUT;     break;

    case MENU_LOADEIBI:
      eibiLoadSchedule();
      break;
  }
}

uint32_t consumeEncoderCounts();
#include "MenuV3s.inc"

bool doSideBar(uint16_t cmd, int16_t enc, int16_t enca)
{
  // Ignore idle encoder
  if(!enc) return(false);

#if defined(BOARD_V3S)
  if(v3sIsNav(cmd))
  {
    v3sNavTurn(cmd, scrollDirection * enc);
    return(true);
  }
  // Option lists also stop on Back and Exit
  if(v3sIsOpt(cmd))
  {
    int step = enc;
    if(v3sOptTurn(cmd, step)) return(true);
    enc = enca = step;
  }
  // The step list does not wrap
  if(cmd == CMD_STEP)
  {
    int idx = bands[bandIdx].currentStepIdx;
    doStep(clamp_range(idx, scrollDirection * enc, 0, getLastStep(currentMode)) - idx);
    return(true);
  }
  // Auto, kHz or MHz for the current band
  if(cmd == CMD_FREQUNIT)
  {
    freqUnitSet(bandIdx, clamp_range(freqUnitChoice(bandIdx), scrollDirection * enc, 0, FREQ_UNIT_MHZ));
    return(true);
  }
  // The preview is only applied when pushed
  if(cmd == CMD_PSKR) { v3sPskrPreview = !v3sPskrPreview; return(true); }
  if(cmd == CMD_POWER)
  {
    v3sPowerPreview = wrap_range(v3sPowerPreview, scrollDirection * enc, 0, powerChoices(v3sPowerItem) - 1);
    return(true);
  }
  if(cmd == CMD_SLEEPTIMER)
  {
    v3sTimerPreview = wrap_range(v3sTimerPreview, scrollDirection * enc, 0, SLEEP_TIMER_CHOICES - 1);
    return(true);
  }
#endif

  switch(cmd)
  {
    // Menus and list-based options must take scrollDirection into account
    case CMD_MENU:      doMenu(scrollDirection * enc);break;
#if defined(BOARD_V3S)
    case CMD_MODE:
      if(v3sTileEditing()) doModeInPlace(scrollDirection * enc);
      else doMode(scrollDirection * enc);
      break;
#else
    case CMD_MODE:      doMode(scrollDirection * enc);break;
#endif
    case CMD_STEP:      doStep(scrollDirection * enc);break;
    case CMD_AGC:       doAgc(enc);break;
    case CMD_BANDWIDTH: doBandwidth(scrollDirection * enc);break;
    case CMD_VOLUME:    doVolume(enca);break;
    case CMD_SOFTMUTE:  doSoftMute(enc);break;
#if defined(BOARD_V3S)
    case CMD_BAND:
      // On the radio screen a band never starts a decoder under the knob
      if(v3sTileEditing()) changeBand(wrap_range(bandIdx, scrollDirection * enc, 0, LAST_ITEM(bands)), true, false);
      else doBand(scrollDirection * enc);
      break;
#else
    case CMD_BAND:      doBand(scrollDirection * enc);break;
#endif
    case CMD_AVC:       doAvc(enc);break;
    case CMD_FM_REGION: doFmRegion(scrollDirection * enc);break;
    case CMD_SETTINGS:  doSettings(scrollDirection * enc);break;
    case CMD_BRT:       doBrt(enca);break;
    case CMD_CALMENU:   calIdx = stepAvailable(calIdx, scrollDirection * enc, ITEM_COUNT(calItems), allAvailable);break;
    case CMD_CAL:       doCalOffset(enca);break;
    case CMD_PPM:       doPpm(enca);break;
    case CMD_AUTOCAL:   autoCalMenuRotate(scrollDirection * enc);break;
    case CMD_THEME:     doTheme(scrollDirection * enc);break;
    case CMD_UI:        doUILayout(scrollDirection * enc);break;
    case CMD_RDS:       doRDSMode(scrollDirection * enc);break;
#if defined(BOARD_V3S)
    case CMD_MEMORY:    v3sMemTurn(scrollDirection * enca);break;
    case CMD_RENAME:    nameEditRotate(enc);break;
#else
    case CMD_MEMORY:    doMemory(scrollDirection * enca);break;
#endif
    case CMD_SLEEP:     doSleep(enca);break;
    case CMD_SLEEPMODE: doSleepMode(scrollDirection * enc);break;
    case CMD_WIFIMODE:  doWiFiMode(scrollDirection * enc);break;
#if defined(BOARD_V3S)
    case CMD_WIFI:      wifiPageTurn(scrollDirection * enc, scrollDirection * enca);break;
#endif
    case CMD_ZOOM:      doZoom(enc);break;
    case CMD_SCROLL:    doScrollDir(enc);break;
    case CMD_UTCOFFSET: doUTCOffset(scrollDirection * enc);break;
    case CMD_SQUELCH:   doSquelch(enca);break;
    case CMD_ABOUT:     doAbout(enc);break;
    case CMD_STATION:   stationEditRotate(enc);break;
    case CMD_PSKR:      pskrSetEnabled(!pskrEnabled());break;
    case CMD_POWER:     doPower(scrollDirection * enc);break;
    case CMD_FT8VIEW:   doFt8View(scrollDirection * enc);break;
    default:            return(false);
  }

  // Encoder input handled
  return(true);
}

#if defined(BOARD_V3S)
// Open the function behind the focused element
// Tune and seek leave the FT8/FT4/SSTV dial frequencies. The CW/RTTY decoders
// stay on and go on decoding while the radio is tuned
static void leaveDialDecoder()
{
  if(ft8GetDigitalMode() != FT8_DIG_OFF && !ft8IsTextDig(ft8GetDigitalMode()))
  {
    digitalOff();
    prefsRequestSave(SAVE_ALL);
  }
}

static void keepFocus(uint8_t element)
{
  v3sTabFocus = element;
  if(!sleepOn()) currentCmd = CMD_TABS;
}

static void clickTabs(uint8_t element)
{
  currentCmd = CMD_NONE;

  if(element != V3E_BACK && element != v3sTabSel)
  {
    v3sTabSel = element;
    prefsRequestSave(SAVE_SETTINGS);
  }

  switch(element)
  {
    case V3E_CLOCK:   currentCmd = CMD_UTCOFFSET; break;
    case V3E_IP:      v3sOpenDirect(PG_NETWORK); break;
    case V3E_TIMER:   currentCmd = CMD_SLEEPTIMER; break;
    case V3E_VOLUME:  currentCmd = CMD_VOLUME; break;
    case V3E_WIFI:    wifiPageOpen(CMD_NONE); break;
    case V3E_BATTERY: v3sOpenDirect(PG_POWER); break;
    // The knob then seeks, a station per detent. Leaves FT8/FT4/SSTV like Tune
    case V3E_SCALE:
      leaveDialDecoder();
      v3sIdleLeft = 10;
      currentCmd = CMD_SEEK;
      break;
    case V3E_FREQ:
      // Leaves FT8/FT4/SSTV; the knob then tunes, digit by digit. The CW/RTTY
      // decoders stay on and go on decoding while the radio is tuned
      leaveDialDecoder();
      currentCmd = CMD_FREQ;
      break;
    // Single values are edited where they are
    case V3E_MODE:    v3sTileOpen(CMD_MODE); break;
    case V3E_BAND:    v3sTileOpen(CMD_BAND); break;
    case V3E_STEREO:  v3sOpenDirect(PG_FM); break;
    case V3E_STEP:    v3sTileOpen(CMD_STEP); break;
    case V3E_BW:      v3sTileOpen(CMD_BANDWIDTH); break;
    case V3E_AGC:
    case V3E_SIGNAL:  v3sTileOpen(CMD_AGC); break;
    case V3E_STATION:
    case V3E_MEMORY:  openMemory(); break;
    case V3E_SCAN:    v3sScanOpen(); break;
    case V3E_MENU:    currentCmd = CMD_MENU; break;
    case V3E_DECODER: v3sOpenDirect(PG_FT8); break;
    // The buttons of the decoder screens act at once and keep the focus
    case V3E_VIEW:
      if(ft8GetDigitalMode() == FT8_DIG_SSTV) sstvBrowse(1);
      else
      {
        ft8SetViewMode(ft8GetViewMode() + 1);
        prefsRequestSave(SAVE_SETTINGS);
      }
      keepFocus(element);
      break;
    case V3E_PSK:     currentCmd = CMD_PSKR; break;
    case V3E_REVERSE:
      textRxSetReverse(!textRxReverse());
      keepFocus(element);
      break;
    case V3E_CLEAR:
      if(ft8IsTextDig(ft8GetDigitalMode()))
      {
        textRxClear();
        keepFocus(element);
      }
      else v3sOpenDirect(PG_CLEAR);   // The FT8 log asks first
      break;
  }
}

void v3sTabsFocus()
{
  // Tune and seek leave the FT8/SSTV screens, Scan ends any decoder and Clear
  // loses the text: never start there, so that two quick pushes cannot do it
  uint8_t dig = ft8GetDigitalMode();
  bool leaves = dig != FT8_DIG_OFF &&
                (v3sTabSel == V3E_SCAN || v3sTabSel == V3E_CLEAR ||
                 ((v3sTabSel == V3E_FREQ || v3sTabSel == V3E_SCALE) && !ft8IsTextDig(dig)));
  v3sTabFocus = leaves ? (uint8_t)V3E_MENU : v3sFocusVisible(v3sTabSel);
  currentCmd = CMD_TABS;
}
#endif

bool clickHandler(uint16_t cmd, bool shortPress)
{
#if defined(BOARD_V3S)
  if(v3sEditClick(cmd)) return(true);
#endif

  switch(cmd)
  {
    case CMD_MENU:     clickMenu(menuIdx, shortPress);break;
    case CMD_SETTINGS: clickSettings(settingsIdx, shortPress);break;
    case CMD_MEMORY:   clickMemory(memoryIdx, shortPress);break;
    case CMD_WIFIMODE: clickWiFiMode(wifiModeIdx, shortPress);break;
    case CMD_STATION:  stationEditClick();break;
    case CMD_POWER:    clickPower(); break;
    case CMD_AUTOCAL:  autoCalMenuClick();break;
    case CMD_CALMENU:  clickCalibration();break;
    case CMD_PPM:
    case CMD_CAL:      currentCmd = CMD_CALMENU;break;
    case CMD_VOLUME:   clickVolume(shortPress);break;
    case CMD_SQUELCH:  clickSquelch(shortPress);break;
    case CMD_SEEK:     clickSeek(shortPress);break;
    case CMD_SCAN:     clickScan(shortPress);break;
    case CMD_FREQ:     return(clickFreq(shortPress));
#if defined(BOARD_V3S)
    case CMD_TABS:     clickTabs(v3sTabFocus);   break;
#endif
    default:           return(false);
  }

  // Encoder input handled
  return(true);
}

//
// Selecting given band
//

// Band to switch to for an AM/SSB frequency: the last non-FM band containing it,
// else the ALL band (bands[1])
int findBandForKhz(uint16_t khz)
{
  for(int i = getTotalBands() - 1; i >= 2; i--)
    if(bands[i].bandMode != FM && isFreqInBand(&bands[i], khz)) return(i);
  return(1);
}

void selectBand(uint8_t idx, bool drawLoadingSSB)
{
  uint32_t perfStart = micros();
  g_si4732Busy = true;
  // Silence click on some hardware versions
  // https://github.com/esp32-si4732/ats-mini/discussions/103
  muteOn(MUTE_TEMP, true);

  // Set band and mode
  bandIdx = min(idx, LAST_ITEM(bands));
  currentMode = bands[bandIdx].bandMode;

  // Load SSB patch as needed
  if(isSSB())
    loadSSB(getCurrentBandwidth()->idx, drawLoadingSSB);
  else
    unloadSSB();

  // Switch radio to the selected band
  useBand(&bands[bandIdx]);

  // Set bandwidth for the current mode
  setBandwidth();

  // Clear current station info (RDS/CB)
  clearStationInfo();

  // Check for named frequencies
  identifyFrequency(currentFrequency + currentBFO / 1000);

  // Set default digit position based on the current step
  resetFreqInputPos();

  // Unmute the sound
  muteOn(MUTE_TEMP, false);
  g_si4732Busy = false;
  perfAdd(PERF_BAND, micros() - perfStart);
}

//
// Draw functions
//

// Centered font 2 label; the Calibration entry gets a ruler icon in front of it
static void drawLabel(const char *label, int cx, int cy, uint16_t color)
{
  if(label == settings[MENU_CALIBRATION])
  {
    cx += 6;
    int x = cx - spr.textWidth(label, 2) / 2 - 13;
    spr.drawRect(x, cy-4, 11, 8, color);
    for(int i=2 ; i<10 ; i+=2) spr.drawFastVLine(x+i, cy-4, i==4 || i==8 ? 5 : 3, color);
  }
  spr.drawString(label, cx, cy, 2);
}

static void drawCommon(const char *title, int x, int y, int sx, bool cursor = false)
{
  spr.setTextDatum(MC_DATUM);

  spr.setTextColor(TH.menu_hdr);
  spr.fillSmoothRoundRect(1+x, 1+y, 76+sx, 110, 4, TH.menu_border);
  spr.fillSmoothRoundRect(2+x, 2+y, 74+sx, 108, 4, TH.menu_bg);

  drawLabel(title, 40+x+(sx/2), 12+y, TH.menu_hdr);
  spr.drawLine(1+x, 23+y, 76+sx, 23+y, TH.menu_border);

  spr.setTextFont(0);
  spr.setTextColor(TH.menu_item);
  if(cursor)
    spr.fillRoundRect(6+x, 24+y+(2*16), 66+sx, 16, 2, TH.menu_hl_bg);
}

// Scrolling list of the available items around the selected one
static void drawList(const char *title, const char *(*name)(int), int idx, int count, bool (*available)(int), int x, int y, int sx)
{
  drawCommon(title, x, y, sx, true);
  idx = stepAvailable(idx, 0, count, available);

  for(int i=-2 ; i<3 ; i++)
  {
    const char *label = name(i ? stepAvailable(idx, i, count, available) : idx);
    if(i==0) {
      drawZoomedMenu(label);
      spr.setTextColor(TH.menu_hl_text, TH.menu_hl_bg);
    } else {
      spr.setTextColor(TH.menu_item);
    }
    spr.setTextDatum(MC_DATUM);
    drawLabel(label, 40+x+(sx/2), 64+y+(i*16), i ? TH.menu_item : TH.menu_hl_text);
  }
}

static const char *menuName(int i) { return(menu[i]); }
static const char *settingsName(int i) { return(settings[i]); }
static const char *bandName(int i) { return(bands[i].bandName); }

static void drawMenu(int x, int y, int sx)
{
  drawList("Menu", menuName, menuIdx, ITEM_COUNT(menu), menuAvailable, x, y, sx);
}

static void drawSettings(int x, int y, int sx)
{
  drawList("Settings", settingsName, settingsIdx, ITEM_COUNT(settings), settingsAvailable, x, y, sx);
}

static void drawFt8View(int x, int y, int sx)
{
  static const char *viewDesc[] = { "Split", "Waterfall", "Log", "Map" };
  int idx = ft8GetViewMode();

  drawCommon(menu[MENU_FT8VIEW], x, y, sx, true);
  for(int i=-1 ; i<2 ; i++)
  {
    int v = idx + i;
    if(v < 0 || v > LAST_ITEM(viewDesc)) continue;
    if(i==0) {
      drawZoomedMenu(viewDesc[v]);
      spr.setTextColor(TH.menu_hl_text, TH.menu_hl_bg);
    } else {
      spr.setTextColor(TH.menu_item);
    }
    spr.setTextDatum(MC_DATUM);
    spr.drawString(viewDesc[v], 40+x+(sx/2), 64+y+(i*16), 2);
  }
}

static void drawMode(int x, int y, int sx)
{
  drawCommon(menu[MENU_MODE], x, y, sx, true);

  int count = ITEM_COUNT(modeMenuDesc);
  int mIdx = getModeMenuIdx();
  for(int i=-2 ; i<3 ; i++)
  {
    const char *label = modeMenuDesc[abs((mIdx+count+i)%count)];
    if(i==0) {
      drawZoomedMenu(label);
      spr.setTextColor(TH.menu_hl_text, TH.menu_hl_bg);
    } else {
      spr.setTextColor(TH.menu_item);
    }

    spr.setTextDatum(MC_DATUM);
    spr.drawString(label, 40+x+(sx/2), 64+y+(i*16), 2);
  }
}

static void drawStep(int x, int y, int sx)
{
  int count = getLastStep(currentMode) + 1;
  int idx   = bands[bandIdx].currentStepIdx + count;

  drawCommon(menu[MENU_STEP], x, y, sx, true);

  for(int i=-2 ; i<3 ; i++)
  {
    if(i==0) {
      drawZoomedMenu(steps[currentMode][abs((idx+i)%count)].desc);
      spr.setTextColor(TH.menu_hl_text, TH.menu_hl_bg);
    } else {
      spr.setTextColor(TH.menu_item);
    }

    spr.setTextDatum(MC_DATUM);
    spr.drawString(steps[currentMode][abs((idx+i)%count)].desc, 40+x+(sx/2), 64+y+(i*16), 2);
  }
}

static void drawSeek(int x, int y, int sx)
{
  drawCommon(menu[MENU_SEEK], x, y, sx);
  spr.drawSmoothArc(40+x+(sx/2), 66+y, 30, 27, 45, 180, TH.menu_param, TH.menu_bg);
  spr.fillTriangle(40+x+(sx/2)-5, 66+y-32, 40+x+(sx/2)+5, 66+y-27, 40+x+(sx/2)-5, 66+y-22, TH.menu_param);
  spr.drawSmoothArc(40+x+(sx/2), 66+y, 30, 27, 225, 360, TH.menu_param, TH.menu_bg);
  spr.fillTriangle(40+x+(sx/2)+5, 66+y+32, 40+x+(sx/2)-5, 66+y+27, 40+x+(sx/2)+5, 66+y+22, TH.menu_param);

  if(seekMode()==SEEK_SCHEDULE)
  {
    spr.drawCircle(40+x+(sx/2), 66+y, 10, TH.menu_param);
    spr.drawLine(40+x+(sx/2), 66+y, 40+x+(sx/2), 66+y-7, TH.menu_param);
    spr.drawLine(40+x+(sx/2), 66+y, 40+x+(sx/2)+4, 66+y+4, TH.menu_param);
  }
}

static void drawScan(int x, int y, int sx)
{
  drawCommon(menu[MENU_SCAN], x, y, sx);
  spr.setTextDatum(MC_DATUM);
  spr.setTextColor(TH.scan_rssi);
  spr.drawString("S", 40+x+(sx/2)-30, 66+y+30, 2);
  spr.setTextColor(TH.scan_snr);
  spr.drawString("N", 40+x+(sx/2)+30, 66+y+30, 2);

  spr.drawSmoothArc(40+x+(sx/2), 66+y, 30, 27, 45, 180, TH.menu_param, TH.menu_bg);
  spr.fillTriangle(40+x+(sx/2)-5, 66+y-32, 40+x+(sx/2)+5, 66+y-27, 40+x+(sx/2)-5, 66+y-22, TH.menu_param);
  spr.drawSmoothArc(40+x+(sx/2), 66+y, 30, 27, 225, 360, TH.menu_param, TH.menu_bg);
  spr.fillTriangle(40+x+(sx/2)+5, 66+y+32, 40+x+(sx/2)-5, 66+y+27, 40+x+(sx/2)+5, 66+y+22, TH.menu_param);

  spr.drawLine(40+x+(sx/2)-17, 66+y+5, 40+x+(sx/2)-4, 66+y+5, TH.menu_param);
  spr.drawLine(40+x+(sx/2)-4, 66+y+5, 40+x+(sx/2), 66+y-16+5, TH.menu_param);
  spr.drawLine(40+x+(sx/2), 66+y-16+5, 40+x+(sx/2)+4, 66+y+5, TH.menu_param);
  spr.drawLine(40+x+(sx/2)+4, 66+y+5, 40+x+(sx/2)+17, 66+y+5, TH.menu_param);
}

static void drawBand(int x, int y, int sx)
{
  drawList(menu[MENU_BAND], bandName, bandIdx, getTotalBands(), allAvailable, x, y, sx);
}

static void drawBandwidth(int x, int y, int sx)
{
  int count = getLastBandwidth(currentMode) + 1;
  int idx   = bands[bandIdx].bandwidthIdx + count;

  drawCommon(menu[MENU_BW], x, y, sx, true);

  for(int i=-2 ; i<3 ; i++)
  {
    if(i==0) {
      drawZoomedMenu(bandwidths[currentMode][abs((idx+i)%count)].desc);
      spr.setTextColor(TH.menu_hl_text, TH.menu_hl_bg);
    } else {
      spr.setTextColor(TH.menu_item);
    }

    spr.setTextDatum(MC_DATUM);
    spr.drawString(bandwidths[currentMode][abs((idx+i)%count)].desc, 40+x+(sx/2), 64+y+(i*16), 2);
  }
}

static void drawSleepMode(int x, int y, int sx)
{
  drawCommon(settings[MENU_SLEEPMODE], x, y, sx, true);

  int count = ITEM_COUNT(sleepModeDesc);
  for(int i=-2 ; i<3 ; i++)
  {
    if(i==0) {
      drawZoomedMenu(sleepModeDesc[abs((sleepModeIdx+count+i)%count)]);
      spr.setTextColor(TH.menu_hl_text, TH.menu_hl_bg);
    } else {
      spr.setTextColor(TH.menu_item);
    }

    spr.setTextDatum(MC_DATUM);
    spr.drawString(sleepModeDesc[abs((sleepModeIdx+count+i)%count)], 40+x+(sx/2), 64+y+(i*16), 2);
  }
}

static void drawWiFiMode(int x, int y, int sx)
{
  drawCommon(settings[MENU_WIFIMODE], x, y, sx, true);

  int count = ITEM_COUNT(wifiModeDesc);
  for(int i=-2 ; i<3 ; i++)
  {
    if(i==0) {
      drawZoomedMenu(wifiModeDesc[abs((wifiModeIdx+count+i)%count)]);
      spr.setTextColor(TH.menu_hl_text, TH.menu_hl_bg);
    } else {
      spr.setTextColor(TH.menu_item);
    }

    spr.setTextDatum(MC_DATUM);
    spr.drawString(wifiModeDesc[abs((wifiModeIdx+count+i)%count)], 40+x+(sx/2), 64+y+(i*16), 2);
  }
}

static void drawPower(int x, int y, int sx)
{
  drawCommon(settings[MENU_POWER], x, y, sx, true);

  for(int i=-1 ; i<2 ; i++)
  {
    int row = (powerRow + POWER_ITEMS + i) % POWER_ITEMS;
    char s[24], v[12];
    powerValue(row, powerCfg[row], v, sizeof(v));
    snprintf(s, sizeof(s), "%s: %s", powerName[row], v);
    if(i==0) {
      drawZoomedMenu(s);
      spr.setTextColor(TH.menu_hl_text, TH.menu_hl_bg);
    } else {
      spr.setTextColor(TH.menu_item);
    }

    spr.setTextDatum(MC_DATUM);
    spr.drawString(s, 40+x+(sx/2), 64+y+(i*16), 2);
  }
}

static void drawPskr(int x, int y, int sx)
{
  drawCommon(settings[MENU_PSKR], x, y, sx, true);

  static const char *const desc[] = { "Off", "On" };
  int sel = pskrEnabled() ? 1 : 0;
  for(int i=-1 ; i<2 ; i++)
  {
    const char *s = desc[(sel + 2 + i) % 2];
    if(i==0) {
      drawZoomedMenu(s);
      spr.setTextColor(TH.menu_hl_text, TH.menu_hl_bg);
    } else {
      spr.setTextColor(TH.menu_item);
    }

    spr.setTextDatum(MC_DATUM);
    spr.drawString(s, 40+x+(sx/2), 64+y+(i*16), 2);
  }
}

static void drawTheme(int x, int y, int sx)
{
  drawCommon(settings[MENU_THEME], x, y, sx, true);

  int count = getTotalThemes();
  for(int i=-2 ; i<3 ; i++)
  {
    if(i==0) {
      drawZoomedMenu(theme[abs((themeIdx+count+i)%count)].name);
      spr.setTextColor(TH.menu_hl_text, TH.menu_hl_bg);
    } else {
      spr.setTextColor(TH.menu_item);
    }

    spr.setTextDatum(MC_DATUM);
    spr.drawString(theme[abs((themeIdx+count+i)%count)].name, 40+x+(sx/2), 64+y+(i*16), 2);
  }
}

static void drawUILayout(int x, int y, int sx)
{
  drawCommon(settings[MENU_UI], x, y, sx, true);

  int count = ITEM_COUNT(uiLayoutDesc);
  for(int i=-2 ; i<3 ; i++)
  {
    if(i==0) {
      drawZoomedMenu(uiLayoutDesc[abs((uiLayoutIdx+count+i)%count)]);
      spr.setTextColor(TH.menu_hl_text, TH.menu_hl_bg);
    } else {
      spr.setTextColor(TH.menu_item);
    }

    // Prevent repeats for short menus
    if (count < 5 && ((uiLayoutIdx+i) < 0 || (uiLayoutIdx+i) >= count)) {
      continue;
    }

    spr.setTextDatum(MC_DATUM);
    spr.drawString(uiLayoutDesc[abs((uiLayoutIdx+count+i)%count)], 40+x+(sx/2), 64+y+(i*16), 2);
  }
}

static void drawRDSMode(int x, int y, int sx)
{
  drawCommon(settings[MENU_RDS], x, y, sx, true);

  int count = ITEM_COUNT(rdsMode);
  for(int i=-2 ; i<3 ; i++)
  {
    if(i==0) {
      drawZoomedMenu(rdsMode[abs((rdsModeIdx+count+i)%count)].desc);
      spr.setTextColor(TH.menu_hl_text, TH.menu_hl_bg);
    } else {
      spr.setTextColor(TH.menu_item);
    }

    spr.setTextDatum(MC_DATUM);
    spr.drawString(rdsMode[abs((rdsModeIdx+count+i)%count)].desc, 40+x+(sx/2), 64+y+(i*16), 2);
  }
}

static void drawUTCOffset(int x, int y, int sx)
{
  drawCommon(settings[MENU_UTCOFFSET], x, y, sx, true);

  int count = ITEM_COUNT(utcOffsets);
  uint8_t idx = utcOffsetIdx;

  for(int i=-2 ; i<3 ; i++)
  {
    if(i==0)
    {
      drawZoomedMenu(utcOffsets[abs((idx+count+i)%count)].desc);
      spr.setTextColor(TH.menu_hl_text, TH.menu_hl_bg);
    }
    else
    {
      spr.setTextColor(TH.menu_item);
    }

    spr.setTextDatum(MC_DATUM);
    spr.drawString(utcOffsets[abs((idx+count+i)%count)].desc, 40+x+(sx/2), 64+y+(i*16), 2);
  }
}

static void drawMemory(int x, int y, int sx)
{
  char label_memory[16];
  sprintf(label_memory, "%s %2.2d", menu[MENU_MEMORY], memoryIdx + 1);
  drawCommon(label_memory, x, y, sx, true);

  int count = ITEM_COUNT(memories);
  for(int i=-2 ; i<3 ; i++)
  {
    int j = abs((memoryIdx+count+i)%count);
    char buf[16];
    const char *text = buf;

    if(i==0 && memoryDeletePending(j))
      text = "Delete?";
    else if(!memories[j].freq)
      text = "- - -";
    else
    {
      char freq[12];
      bool mhz = freqUnitIsMhz(memories[j].band, memories[j].freq / 1000);
      freqUnitFormat(freq, sizeof(freq), memories[j].freq, memories[j].mode==FM, mhz);
      snprintf(buf, sizeof(buf), "%5s %s", freq, bandModeDesc[memories[j].mode]);
    }

    if(i==0) {
      drawZoomedMenu(text);
      spr.setTextColor(TH.menu_hl_text, TH.menu_hl_bg);
    } else {
      spr.setTextColor(TH.menu_item);
    }

    spr.setTextDatum(MC_DATUM);
    spr.drawString(text, 40+x+(sx/2), 64+y+(i*16), 2);
  }
}

static void drawVolume(int x, int y, int sx)
{
  drawCommon(menu[MENU_VOLUME], x, y, sx);
  drawZoomedMenu(menu[MENU_VOLUME]);
  spr.setTextDatum(MC_DATUM);

  spr.setTextColor(TH.menu_param);
  spr.drawNumber(volume, 40+x+(sx/2), 66+y, 7);

  if(muteOn(MUTE_MAIN) || (isDigitalMode() && ft8IsSpeakerMuted()))
  {
    for(int i=-3; i<4; i++)
    {
      spr.drawLine(40+x+(sx/2) + 30 + i, 66 + y - 30 + i, 40+x+(sx/2) - 30 + i, 66 + y + 30 + i, TH.menu_param);
    }
  }
}

static void drawAgc(int x, int y, int sx)
{
  drawCommon(menu[MENU_AGC_ATT], x, y, sx);
  drawZoomedMenu(menu[MENU_AGC_ATT]);
  spr.setTextDatum(MC_DATUM);
  spr.setTextColor(TH.menu_param);

  if(!agcNdx && !agcIdx)
  {
    spr.setFreeFont(&Orbitron_Light_24);
    spr.drawString("AGC", 40+x+(sx/2), 48+y);
    spr.drawString("On", 40+x+(sx/2), 72+y);
    spr.setTextFont(0);
  }
  else
  {
    char text[16];
    sprintf(text, "%2.2d", agcNdx);
    spr.drawString(text, 40+x+(sx/2), 60+y, 7);
  }
}

static void drawSquelch(int x, int y, int sx)
{
  drawCommon(menu[MENU_SQUELCH], x, y, sx);
  drawZoomedMenu(menu[MENU_SQUELCH]);
  spr.setTextDatum(MC_DATUM);

  if(currentSquelch)
  {
    spr.drawNumber(currentSquelch, 40+x+(sx/2), 60+y, 4);
    spr.drawString("dBuV", 40+x+(sx/2), 90+y, 4);
  }
  else
  {
    spr.drawString("Off", 40+x+(sx/2), 60+y, 4);
  }
}

static void drawSoftMuteMaxAtt(int x, int y, int sx)
{
  drawCommon(menu[MENU_SOFTMUTE], x, y, sx);
  drawZoomedMenu(menu[MENU_SOFTMUTE]);
  spr.setTextDatum(MC_DATUM);

  spr.setTextColor(TH.menu_param);
  spr.drawString("Max Attn", 40+x+(sx/2), 32+y, 2);
  spr.drawNumber(softMuteMaxAttIdx, 40+x+(sx/2), 60+y, 4);
  spr.drawString("dB", 40+x+(sx/2), 90+y, 4);
}

static void drawCalMenu(int x, int y, int sx)
{
  drawCommon(settings[MENU_CALIBRATION], x, y, sx);
  drawZoomedMenu(calItems[calIdx]);
  spr.setTextDatum(MC_DATUM);

  for(int i=0 ; i<ITEM_COUNT(calItems) ; i++)
  {
    int cy = 36+y+i*20;
    if(i == calIdx) spr.fillRoundRect(6+x, cy-9, 66+sx, 18, 2, TH.menu_hl_bg);
    spr.setTextColor(i == calIdx ? TH.menu_hl_text : TH.menu_item);
    spr.drawString(calItems[i], 40+x+(sx/2), cy, 2);
  }
}

static void drawPpm(int x, int y, int sx)
{
  drawCommon(calItems[CAL_PPM], x, y, sx);
  drawZoomedMenu(calItems[CAL_PPM]);
  spr.setTextDatum(MC_DATUM);

  char value[12];
  snprintf(value, sizeof(value), "%+.1f", ssbPpmCal10 / 10.0f);
  spr.setTextColor(TH.menu_param);
  spr.drawString(currentMode == FM ? "Not FM" : "AM/SSB", 40+x+(sx/2), 35+y, 2);
  spr.drawString(value, 40+x+(sx/2), 65+y, 4);
  spr.drawString("ppm", 40+x+(sx/2), 90+y, 2);
}

static void drawAutoCal(int x, int y, int sx)
{
  AutoCalInfo i = autoCalInfo();
  if(i.state == AUTOCAL_IDLE)
  {
    drawList("Auto Cal", autoCalChoiceName, autoCalChoice(), AUTOCAL_CHOICES, allAvailable, x, y, sx);
    return;
  }

  drawCommon("Auto Cal", x, y, sx);
  spr.setTextDatum(MC_DATUM);
  spr.setTextColor(TH.menu_param);
  int cx = 40+x+(sx/2);
  char text[16];

  if(i.state == AUTOCAL_RUNNING)
  {
    drawZoomedMenu("Measuring");
    snprintf(text, sizeof(text), "%u kHz", i.refKhz);
    spr.drawString(text, cx, 35+y, 2);
    snprintf(text, sizeof(text), "%d%%", i.progress);
    spr.drawString(text, cx, 65+y, 4);
    spr.drawString("Click: stop", cx, 94+y, 2);
  }
  else if(i.state == AUTOCAL_FAILED)
  {
    drawZoomedMenu("Failed");
    spr.drawString("Failed", cx, 45+y, 4);
    spr.drawString(i.error, cx, 75+y, 2);
    spr.drawString("Click: exit", cx, 96+y, 2);
  }
  else
  {
    snprintf(text, sizeof(text), "%+.1f", i.newPpm10 / 10.0f);
    drawZoomedMenu(text);
    spr.drawString(i.good ? "Good, ppm" : "Fair, ppm", cx, 33+y, 2);
    spr.drawString(text, cx, 55+y, 4);
    for(int row = 0 ; row < 2 ; row++)
    {
      bool selected = (row == 0) == autoCalSaveSelected();
      if(selected) spr.fillRoundRect(6+x, 70+y+row*18, 66+sx, 17, 2, TH.menu_hl_bg);
      spr.setTextColor(selected ? TH.menu_hl_text : TH.menu_item);
      spr.drawString(row == 0 ? "Save" : "Cancel", cx, 79+y+row*18, 2);
    }
  }
}

static void drawCal(int x, int y, int sx)
{
  bool lsb = calIdx == CAL_LSB;
  drawCommon(calItems[calIdx], x, y, sx);
  drawZoomedMenu(calItems[calIdx]);
  spr.setTextDatum(MC_DATUM);

  char value[12];
  snprintf(value, sizeof(value), "%+d", lsb ? lsbOffsetHz : usbOffsetHz);
  spr.setTextColor(TH.menu_param);
  spr.drawString(lsb ? "LSB" : "USB", 40+x+(sx/2), 35+y, 2);
  spr.drawString(value, 40+x+(sx/2), 65+y, 4);
  spr.drawString("Hz", 40+x+(sx/2), 95+y, 4);
}

static void drawAvc(int x, int y, int sx)
{
  drawCommon(menu[MENU_AVC], x, y, sx);
  drawZoomedMenu(menu[MENU_AVC]);
  spr.setTextDatum(MC_DATUM);

  spr.setTextColor(TH.menu_param);
  spr.drawString("Max Gain", 40+x+(sx/2), 32+y, 2);

  // Only show AVC for AM and SSB modes
  if(currentMode!=FM)
  {
    int currentAvc = isSSB()? SsbAvcIdx : AmAvcIdx;
    spr.drawNumber(currentAvc, 40+x+(sx/2), 60+y, 4);
    spr.drawString("dB", 40+x+(sx/2), 90+y, 4);
  }
}

static void drawFmRegion(int x, int y, int sx)
{
  drawCommon(settings[MENU_FM_REGION], x, y, sx, true);

  int count = ITEM_COUNT(fmRegions);
  for(int i=-2 ; i<3 ; i++)
  {
    if(i==0) {
      drawZoomedMenu(fmRegions[abs((FmRegionIdx+count+i)%count)].desc);
      spr.setTextColor(TH.menu_hl_text, TH.menu_hl_bg);
    } else {
      spr.setTextColor(TH.menu_item);
    }

    // Prevent repeats for short menus
    if (count < 5 && ((FmRegionIdx+i) < 0 || (FmRegionIdx+i) >= count)) {
      continue;
    }

    spr.setTextDatum(MC_DATUM);
    spr.drawString(fmRegions[abs((FmRegionIdx+count+i)%count)].desc, 40+x+(sx/2), 64+y+(i*16), 2);
  }
}

static void drawBrt(int x, int y, int sx)
{
  drawCommon(settings[MENU_BRIGHTNESS], x, y, sx);
  drawZoomedMenu(settings[MENU_BRIGHTNESS]);
  spr.setTextDatum(MC_DATUM);

  spr.setTextColor(TH.menu_param);
  spr.drawNumber(currentBrt, 40+x+(sx/2), 60+y, 4);
}

static void drawSleep(int x, int y, int sx)
{
  drawCommon(settings[MENU_SLEEP], x, y, sx);
  drawZoomedMenu(settings[MENU_SLEEP]);
  spr.setTextDatum(MC_DATUM);

  spr.setTextColor(TH.menu_param);
  spr.drawNumber(currentSleep, 40+x+(sx/2), 60+y, 4);
}

static void drawZoom(int x, int y, int sx)
{
  drawCommon(settings[MENU_ZOOM], x, y, sx);
  drawZoomedMenu(settings[MENU_ZOOM]);
  spr.setTextDatum(MC_DATUM);

  spr.setTextColor(TH.menu_param);
  spr.drawString(zoomMenu ? "On" : "Off", 40+x+(sx/2), 60+y, 4);
}

static void drawScrollDir(int x, int y, int sx)
{
  drawCommon(settings[MENU_SCROLL], x, y, sx);
  drawZoomedMenu(settings[MENU_SCROLL]);

  spr.fillRect(37+x+(sx/2), 45+y, 5, 40, TH.menu_param);
  if(scrollDirection>0)
    spr.fillTriangle(39+x+(sx/2)-5, 45+y, 39+x+(sx/2)+5, 45+y, 39+x+(sx/2), 45+y-5, TH.menu_param);
  else
    spr.fillTriangle(39+x+(sx/2)-5, 85+y, 39+x+(sx/2)+5, 85+y, 39+x+(sx/2), 85+y+5, TH.menu_param);
}

static void drawInfo(int x, int y, int sx)
{
  char text[16];

  // Info box
  spr.setTextDatum(ML_DATUM);
  spr.setTextColor(TH.box_text);
  spr.fillSmoothRoundRect(1+x, 1+y, 76+sx, 110, 4, TH.box_border);
  spr.fillSmoothRoundRect(2+x, 2+y, 74+sx, 108, 4, TH.box_bg);

  spr.drawString("Step:", 6+x, 64+y+(-3*16), 2);
  spr.drawString(getCurrentStep()->desc, 48+x, 64+y+(-3*16), 2);

  spr.drawString("BW:", 6+x, 64+y+(-2*16), 2);
  spr.drawString(getCurrentBandwidth()->desc, 48+x, 64+y+(-2*16), 2);

  if(!agcNdx && !agcIdx)
  {
    spr.drawString("AGC:", 6+x, 64+y+(-1*16), 2);
    spr.drawString("On", 48+x, 64+y+(-1*16), 2);
  }
  else
  {
    sprintf(text, "%2.2d", agcNdx);
    spr.drawString("Att:", 6+x, 64+y+(-1*16), 2);
    spr.drawString(text, 48+x, 64+y+(-1*16), 2);
  }

  spr.drawString("Vol:", 6+x, 64+y+(0*16), 2);
  if(muteOn(MUTE_MAIN) || muteOn(MUTE_SQUELCH))
  {
    spr.setTextColor(TH.box_off_text, TH.box_off_bg);
    sprintf(text, muteOn(MUTE_MAIN) ? "Muted" : "%d/sq", volume);
    spr.drawString(text, 48+x, 64+y+(0*16), 2);
    spr.setTextColor(TH.box_text);
  }
  else
  {
    spr.setTextColor(TH.box_text);
    spr.drawNumber(volume, 48+x, 64+y+(0*16), 2);
  }

  // Draw RDS PI code, if present
  uint16_t piCode = getRdsPiCode();
  if(piCode && currentMode == FM)
  {
    sprintf(text, "%04X", piCode);
    spr.drawString("PI:", 6+x, 64+y + (1*16), 2);
    spr.drawString(text, 48+x, 64+y + (1*16), 2);
  }
  else
  {
    spr.drawString("AVC:", 6+x, 64+y + (1*16), 2);

    if(currentMode==FM)
      sprintf(text, "n/a");
    else if(isSSB())
      sprintf(text, "%2.2ddB", SsbAvcIdx);
    else
      sprintf(text, "%2.2ddB", AmAvcIdx);

    spr.drawString(text, 48+x, 64+y + (1*16), 2);
  }

  // Draw current time
  if(clockGet())
  {
    spr.drawString("Time:", 6+x, 64+y+(2*16), 2);
    spr.drawString(clockGet(), 48+x, 64+y+(2*16), 2);
  }
}

//
// Draw side bar (menu or information)
//
void drawSideBar(uint16_t cmd, int x, int y, int sx)
{
  if(screenDark()) return;

  switch(cmd)
  {
    case CMD_MENU:      drawMenu(x, y, sx);      break;
    case CMD_SETTINGS:  drawSettings(x, y, sx);  break;
    case CMD_MODE:      drawMode(x, y, sx);      break;
    case CMD_STEP:      drawStep(x, y, sx);      break;
    case CMD_SEEK:      drawSeek(x, y, sx);      break;
    case CMD_SCAN:      drawScan(x, y, sx);      break;
    case CMD_BAND:      drawBand(x, y, sx);      break;
    case CMD_BANDWIDTH: drawBandwidth(x, y, sx); break;
    case CMD_THEME:     drawTheme(x, y, sx);     break;
    case CMD_UI:        drawUILayout(x, y, sx);  break;
    case CMD_VOLUME:    drawVolume(x, y, sx);    break;
    case CMD_AGC:       drawAgc(x, y, sx);       break;
    case CMD_SOFTMUTE:  drawSoftMuteMaxAtt(x, y, sx);break;
    case CMD_CALMENU:   drawCalMenu(x, y, sx);   break;
    case CMD_CAL:       drawCal(x, y, sx);       break;
    case CMD_PPM:       drawPpm(x, y, sx);       break;
    case CMD_AUTOCAL:   drawAutoCal(x, y, sx);   break;
    case CMD_AVC:       drawAvc(x, y, sx);       break;
    case CMD_FM_REGION: drawFmRegion(x, y, sx);  break;
    case CMD_BRT:       drawBrt(x, y, sx);       break;
    case CMD_RDS:       drawRDSMode(x, y, sx);   break;
    case CMD_MEMORY:    drawMemory(x, y, sx);    break;
    case CMD_SLEEP:     drawSleep(x, y, sx);     break;
    case CMD_SLEEPMODE: drawSleepMode(x, y, sx); break;
    case CMD_WIFIMODE:  drawWiFiMode(x, y, sx);  break;
    case CMD_PSKR:      drawPskr(x, y, sx);      break;
    case CMD_POWER:     drawPower(x, y, sx);     break;
    case CMD_ZOOM:      drawZoom(x, y, sx);      break;
    case CMD_SCROLL:    drawScrollDir(x, y, sx); break;
    case CMD_UTCOFFSET: drawUTCOffset(x, y, sx); break;
    case CMD_SQUELCH:   drawSquelch(x, y, sx);   break;
    case CMD_FT8VIEW:   drawFt8View(x, y, sx);   break;
    default:            drawInfo(x, y, sx);      break;
  }
}
