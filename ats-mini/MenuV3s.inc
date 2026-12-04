// V3S menu behaviour, included by Menu.cpp so it can reach the menu tables and handlers.
// Turn previews a value, push saves it, hold cancels and goes back one level.
#if defined(BOARD_V3S)

#define V3S_TOAST_MS 1500

static const char * const v3sViewDesc[] = { "Split", "Waterfall", "Log", "Map" };
static const char * const v3sUnitDesc[] = { "Auto", "kHz", "MHz" };  // FREQ_UNIT_*

//
// Menu tree (docs/source/manual.md): seven root groups, at most two levels,
// fixed rows. A row that does not apply is greyed with a short reason
//
enum { PG_ROOT, PG_RECEIVER, PG_FT8, PG_DISPLAY, PG_NETWORK, PG_SYSTEM, PG_DSP, PG_FM,
       PG_CLEAR, PG_CAL, PG_MEMACT, PG_PREACT, PG_MEMCAT, PG_GROUPSHOW,
       PG_DELOK, PG_REPOK, PG_RSTOK, PG_TEXT, PG_POWER,
       PG_SCANACT, PG_SCANSLOT, PG_SCANREP, PG_SSTV,
       PG_WEFAX, PG_COUNT };

enum { ACT_PAGE, ACT_EDIT, ACT_CLEAR, ACT_STATION, ACT_EIBI, ACT_ABOUT, ACT_CAL,
       ACT_MEMSAVE, ACT_MEMREN, ACT_MEMDEL, ACT_MEMRST, ACT_MEMCONFIRM, ACT_MEMCAT, ACT_MEMEDIT,
       ACT_TEXTREV, ACT_TEXTCLEAR, ACT_POWER,
       ACT_SCANSAVE, ACT_SCANNAME, ACT_SCANSLOT, ACT_SCANCLOSE,
       ACT_SSTVBROWSE, ACT_SSTVLIVE, ACT_UPDATE, ACT_RIGCTL,
       ACT_FAXSTART, ACT_FAXSTOP, ACT_FAXSLANT };

struct V3sItem
{
  const char *name;
  uint8_t icon;
  uint8_t act;
  uint16_t arg;              // page, editor command or calibration item
};

static const V3sItem v3sRootItems[] =
{
  {"Band", VI_BAND, ACT_EDIT, CMD_BAND},
  {"Mode", VI_MODE, ACT_EDIT, CMD_MODE},
  {"Sleep Timer", VI_MOON, ACT_EDIT, CMD_SLEEPTIMER},
  {"Receiver", VI_BANDWIDTH, ACT_PAGE, PG_RECEIVER},
  {"Display", VI_SUN, ACT_PAGE, PG_DISPLAY},
  {"Network and Time", VI_GLOBE, ACT_PAGE, PG_NETWORK},
  {"System", VI_GEAR, ACT_PAGE, PG_SYSTEM},
};
static const V3sItem v3sReceiverItems[] =
{
  {"Bandwidth", VI_BANDWIDTH, ACT_EDIT, CMD_BANDWIDTH},
  {"AGC/ATT", VI_AGC, ACT_EDIT, CMD_AGC},
  {"Squelch", VI_SQUELCH, ACT_EDIT, CMD_SQUELCH},
  {"Audio DSP", VI_AVC, ACT_PAGE, PG_DSP},
};
static const V3sItem v3sFt8Items[] =
{
  {"View", VI_VIEW, ACT_EDIT, CMD_FT8VIEW},
  {"Clear Log", VI_CLEAR, ACT_PAGE, PG_CLEAR},
  {"My Station", VI_PERSON, ACT_STATION, 0},
  {"PSK Report", VI_SEND, ACT_EDIT, CMD_PSKR},
};
static const V3sItem v3sTextItems[] =
{
  {"Reverse", VI_SEEK, ACT_TEXTREV, 0},
  {"Clear Text", VI_CLEAR, ACT_TEXTCLEAR, 0},
};
static const V3sItem v3sSstvItems[] =
{
  {"Browse images", VI_IMAGE14, ACT_SSTVBROWSE, 0},
  {"Live image", VI_PLAY, ACT_SSTVLIVE, 0},
};
static const V3sItem v3sWefaxItems[] =
{
  {"Start now", VI_PLAY, ACT_FAXSTART, 0},
  {"Stop", VI_CLEAR, ACT_FAXSTOP, 0},
  {"Slant +10 ppm", VI_UP, ACT_FAXSLANT, 1},
  {"Slant -10 ppm", VI_DOWN, ACT_FAXSLANT, 0},
};
static const V3sItem v3sDisplayItems[] =
{
  {"Brightness", VI_SUN, ACT_EDIT, CMD_BRT},
  {"Theme", VI_PALETTE, ACT_EDIT, CMD_THEME},
  {"Units", VI_VIEW, ACT_EDIT, CMD_FREQUNIT},
  {"Sleep Behaviour", VI_POWER, ACT_EDIT, CMD_SLEEPMODE},
  {"Scroll Direction", VI_SCROLL, ACT_EDIT, CMD_SCROLL},
};
static const V3sItem v3sNetworkItems[] =
{
  {"Wi-Fi", VI_WIFI, ACT_EDIT, CMD_WIFI},
  {"UTC Offset", VI_CLOCK, ACT_EDIT, CMD_UTCOFFSET},
  {"Load EiBi", VI_DOWNLOAD, ACT_EIBI, 0},
  {"PC Control", VI_SEND, ACT_RIGCTL, 0},
};
static const V3sItem v3sSystemItems[] =
{
  {"Power", VI_POWER, ACT_PAGE, PG_POWER},
  {"Memory groups", VI_MEMORY, ACT_PAGE, PG_GROUPSHOW},
  {"Calibration", VI_TARGET, ACT_PAGE, PG_CAL},
  {"FM", VI_RDS, ACT_PAGE, PG_FM},
  {"Update", VI_DOWNLOAD, ACT_UPDATE, 0},
  {"About", VI_INFO, ACT_ABOUT, 0},
};
static const V3sItem v3sPowerItems[] =
{
  {"Screen", VI_VIEW, ACT_POWER, POWER_SCREEN},
  {"Wi-Fi", VI_WIFI, ACT_POWER, POWER_WIFI},
  {"Speaker", VI_VOLUME, ACT_POWER, POWER_SPEAKER},
  {"Sleep", VI_MOON, ACT_POWER, POWER_SLEEP},
};
static const V3sItem v3sDspItems[] =
{
  {"AVC", VI_AVC, ACT_EDIT, CMD_AVC},
  {"Soft Mute", VI_SOFTMUTE, ACT_EDIT, CMD_SOFTMUTE},
};
static const V3sItem v3sFmItems[] =
{
  {"Region", VI_GLOBE, ACT_EDIT, CMD_FM_REGION},
  {"RDS", VI_RDS, ACT_EDIT, CMD_RDS},
};
static const V3sItem v3sClearItems[] =
{
  {"Clear log", VI_CLEAR, ACT_CLEAR, 0},
};
static const V3sItem v3sCalRows[] =
{
  {"Auto calibrate", VI_PLAY, ACT_CAL, CAL_AUTO},
  {"PPM correction", VI_PENCIL, ACT_CAL, CAL_PPM},
  {"USB offset", VI_UP, ACT_CAL, CAL_USB},
  {"LSB offset", VI_DOWN, ACT_CAL, CAL_LSB},
};
static const V3sItem v3sMemItems[] =
{
  {"Save station here", VI_SAVE12, ACT_MEMSAVE, 0},
  {"Rename", VI_PENCIL, ACT_MEMREN, 0},
  {"Delete", VI_CLEAR, ACT_MEMDEL, 0},
};
static const V3sItem v3sPresetItems[] =
{
  {"Replace with station", VI_SAVE12, ACT_MEMSAVE, 0},
  {"Rename", VI_PENCIL, ACT_MEMREN, 0},
  {"Delete", VI_CLEAR, ACT_MEMDEL, 0},
  {"Restore default", VI_BACK, ACT_MEMRST, 0},
};
static const V3sItem v3sMemCatItems[] =
{
  {"Memories", VI_MEMORY, ACT_MEMCAT, PRESET_MEMORY},
  {"FT8 - FT4", VI_DOWNLOAD, ACT_MEMCAT, PRESET_FT8},
  {"Ham CW", VI_PERSON, ACT_MEMCAT, PRESET_HAM_CW},
  {"Ham Digital", VI_WIFI, ACT_MEMCAT, PRESET_HAM_DIG},
  {"Ham SSTV/SSB", VI_VIEW, ACT_MEMCAT, PRESET_HAM_SSB},
  {"Time standard", VI_CLOCK, ACT_MEMCAT, PRESET_TIME},
  {"Broadcast VN", VI_RDS, ACT_MEMCAT, PRESET_FM_VN},
  {"VOV MW/SW", VI_VOLUME, ACT_MEMCAT, PRESET_VOV},
  {"International SW", VI_GLOBE, ACT_MEMCAT, PRESET_SWBC},
  {"VOLMET", VI_INFO, ACT_MEMCAT, PRESET_VOLMET},
  {"NCDXF beacon", VI_SEND, ACT_MEMCAT, PRESET_BEACON},
  {"Coast/Maritime", VI_SCAN, ACT_MEMCAT, PRESET_COAST},
  {"Weather fax", VI_IMAGE14, ACT_MEMCAT, PRESET_WEFAX},
  {"Edit entries", VI_PENCIL, ACT_MEMEDIT, 0},
};
static_assert(ITEM_COUNT(v3sMemCatItems) == PRESET_CATEGORIES + 1, "one row per category and the edit switch");
static_assert(PRESET_CATEGORIES <= 16, "v3sMemHidden has one bit per category");
static const V3sItem v3sDelItems[] = { {"Delete", VI_CLEAR, ACT_MEMCONFIRM, ACT_MEMDEL} };
static const V3sItem v3sRepItems[] = { {"Replace", VI_SAVE12, ACT_MEMCONFIRM, ACT_MEMSAVE} };
static const V3sItem v3sRstItems[] = { {"Restore", VI_BACK, ACT_MEMCONFIRM, ACT_MEMRST} };

// Actions on a station of the scan list; the slot page lists every memory
static const V3sItem v3sScanActItems[] =
{
  {"Save to Memory", VI_SAVE12, ACT_SCANSAVE,  0},
  {"Name it",        VI_PENCIL, ACT_SCANNAME,  0},
  {"Close",          VI_BACK,   ACT_SCANCLOSE, 0},
};

static const V3sItem v3sScanSlotItems[] = { {"", VI_MEMORY, ACT_SCANSLOT, 0} };
static const V3sItem v3sScanRepItems[] = { {"Replace", VI_SAVE12, ACT_MEMCONFIRM, ACT_SCANSLOT} };

#define V3S_PAGE(title, icon, parent, items) { title, icon, parent, items, ITEM_COUNT(items) }
static const struct
{
  const char *title;
  uint8_t icon, parent;
  const V3sItem *items;
  uint8_t count;
} v3sPages[] =
{
  V3S_PAGE("Menu", VI_MENU14, PG_ROOT, v3sRootItems),
  V3S_PAGE("Receiver", VI_BANDWIDTH, PG_ROOT, v3sReceiverItems),
  V3S_PAGE("FT8", VI_DOWNLOAD, PG_ROOT, v3sFt8Items),
  V3S_PAGE("Display", VI_SUN, PG_ROOT, v3sDisplayItems),
  V3S_PAGE("Network and Time", VI_GLOBE, PG_ROOT, v3sNetworkItems),
  V3S_PAGE("System", VI_GEAR, PG_ROOT, v3sSystemItems),
  V3S_PAGE("Audio DSP", VI_AVC, PG_RECEIVER, v3sDspItems),
  V3S_PAGE("FM", VI_RDS, PG_SYSTEM, v3sFmItems),
  V3S_PAGE("Clear FT8 log?", VI_CLEAR, PG_FT8, v3sClearItems),
  V3S_PAGE("Calibration", VI_TARGET, PG_SYSTEM, v3sCalRows),
  V3S_PAGE("Memory", VI_MEMORY, PG_ROOT, v3sMemItems),
  V3S_PAGE("Preset", VI_MEMORY, PG_ROOT, v3sPresetItems),
  V3S_PAGE("Groups", VI_MEMORY, PG_ROOT, v3sMemCatItems),
  // The same rows without the edit switch
  { "Memory groups", VI_MEMORY, PG_SYSTEM, v3sMemCatItems, PRESET_CATEGORIES },
  V3S_PAGE("Delete?", VI_CLEAR, PG_MEMACT, v3sDelItems),
  V3S_PAGE("Replace?", VI_SAVE12, PG_MEMACT, v3sRepItems),
  V3S_PAGE("Restore?", VI_BACK, PG_PREACT, v3sRstItems),
  V3S_PAGE("Text decoder", VI_DOWNLOAD, PG_ROOT, v3sTextItems),
  V3S_PAGE("Power", VI_POWER, PG_SYSTEM, v3sPowerItems),
  V3S_PAGE("Station", VI_MEMORY, PG_ROOT, v3sScanActItems),
  V3S_PAGE("Save to slot", VI_SAVE12, PG_SCANACT, v3sScanSlotItems),
  V3S_PAGE("Replace?", VI_SAVE12, PG_SCANSLOT, v3sScanRepItems),
  V3S_PAGE("SSTV", VI_IMAGE14, PG_ROOT, v3sSstvItems),
  V3S_PAGE("WEFAX", VI_IMAGE14, PG_ROOT, v3sWefaxItems),
};
static_assert(ITEM_COUNT(v3sPages) == PG_COUNT, "one entry per page");

static uint8_t v3sPage = PG_ROOT;      // page shown while currentCmd is CMD_GROUP
static int8_t v3sIdx[PG_COUNT];        // selected row of each page, -1 is the Back row
static bool v3sTile;                   // the open editor is an info tile of the main screen

//
// Editor session
//
struct V3sSnapshot
{
  Band bands[64];
  int bandIdx, lastHfBand;
  int8_t sam[3];             // SsbAvcIdx, AmAvcIdx
  int8_t softMute[2];
  uint8_t agc[3];
  uint8_t mode, digital, uiLayout;
  uint16_t frequency;
  int bfo;
  bool speakerMuted;
};

static struct
{
  uint16_t cmd;              // editor being tracked, CMD_NONE if none
  uint16_t parent;           // where push and hold return to
  int32_t saved;             // value when the editor opened
  int32_t shown;             // value last set by the knob
  bool ppmDirty;
} v3sEdit;

static V3sSnapshot v3sSnap;
static_assert(ITEM_COUNT(bands) <= ITEM_COUNT(V3sSnapshot::bands), "snapshot holds every band");
static uint16_t v3sLastCmd = CMD_NONE;
static bool v3sMemEdit;       // A push on a memory row opens its actions instead of tuning to it
static void v3sMemNearest();
static bool v3sPskrPreview;
static uint8_t v3sPowerItem, v3sPowerPreview;   // Power item being edited and its choice
static uint8_t v3sTimerPreview;                 // Sleep Timer choice under the knob
static char v3sToastMsg[40];
static bool v3sToastGood;
static uint32_t v3sToastAt;
static bool v3sToastOn;

static bool v3sIsEditor(uint16_t cmd)
{
  switch(cmd)
  {
    case CMD_MODE: case CMD_BAND: case CMD_AGC: case CMD_BANDWIDTH:
    case CMD_SOFTMUTE: case CMD_AVC: case CMD_SQUELCH: case CMD_FT8VIEW: case CMD_BRT: case CMD_CAL:
    case CMD_RDS: case CMD_UTCOFFSET: case CMD_FM_REGION: case CMD_THEME:
    case CMD_SCROLL: case CMD_SLEEP: case CMD_SLEEPMODE: case CMD_PSKR: case CMD_WIFIMODE: case CMD_PPM:
    case CMD_MEMORY: case CMD_FREQUNIT: case CMD_POWER: case CMD_SLEEPTIMER:
      return(true);
    default:
      return(false);
  }
}

// Editors that move the receiver: cancel restores the whole tuning state
static bool v3sMovesRadio(uint16_t cmd)
{
  return(cmd == CMD_MODE || cmd == CMD_BAND || cmd == CMD_MEMORY);
}

static int32_t v3sEditGet(uint16_t cmd)
{
  switch(cmd)
  {
    case CMD_MODE: case CMD_BAND: case CMD_MEMORY:
      return((int32_t)(currentFrequency ^ (bandIdx << 16) ^ (currentMode << 23) ^ (ft8GetDigitalMode() << 26)));
    case CMD_SQUELCH:   return(currentSquelch);
    case CMD_BRT:       return(currentBrt);
    case CMD_PPM:       return(ssbPpmCal10);
    case CMD_CAL:       return(calIdx == CAL_LSB ? lsbOffsetHz : usbOffsetHz);
    case CMD_BANDWIDTH: return(bands[bandIdx].bandwidthIdx);
    case CMD_AGC:       return(currentMode == FM ? FmAgcIdx : isSSB() ? SsbAgcIdx : AmAgcIdx);
    case CMD_AVC:       return(isSSB() ? SsbAvcIdx : AmAvcIdx);
    case CMD_SOFTMUTE:  return(isSSB() ? SsbSoftMuteIdx : AmSoftMuteIdx);
    case CMD_FM_REGION: return(FmRegionIdx);
    case CMD_RDS:       return(rdsModeIdx);
    case CMD_UTCOFFSET: return(utcOffsetIdx);
    case CMD_THEME:     return(themeIdx);
    case CMD_SCROLL:    return(scrollDirection);
    case CMD_SLEEP:     return(currentSleep);
    case CMD_SLEEPMODE: return(sleepModeIdx);
    case CMD_WIFIMODE:  return(wifiModeIdx);
    case CMD_FT8VIEW:   return(ft8GetViewMode());
    case CMD_PSKR:      return(v3sPskrPreview);
    case CMD_FREQUNIT:  return(freqUnitChoice(bandIdx));
    case CMD_POWER:     return(v3sPowerPreview);
    case CMD_SLEEPTIMER: return(v3sTimerPreview);
    default:            return(0);
  }
}

static void v3sSnapshotTake()
{
  memcpy(v3sSnap.bands, bands, getTotalBands() * sizeof(Band));
  v3sSnap.bandIdx = bandIdx;
  v3sSnap.lastHfBand = lastHfBand;
  v3sSnap.sam[0] = SsbAvcIdx; v3sSnap.sam[1] = AmAvcIdx;
  v3sSnap.softMute[0] = SsbSoftMuteIdx; v3sSnap.softMute[1] = AmSoftMuteIdx;
  v3sSnap.agc[0] = FmAgcIdx; v3sSnap.agc[1] = SsbAgcIdx; v3sSnap.agc[2] = AmAgcIdx;
  v3sSnap.mode = currentMode;
  v3sSnap.digital = ft8GetDigitalMode();
  v3sSnap.uiLayout = uiLayoutIdx;
  v3sSnap.frequency = currentFrequency;
  v3sSnap.bfo = currentBFO;
  v3sSnap.speakerMuted = ft8IsSpeakerMuted();
}

static void v3sSnapshotRestore()
{
  memcpy(bands, v3sSnap.bands, getTotalBands() * sizeof(Band));
  lastHfBand = v3sSnap.lastHfBand;
  SsbAvcIdx = v3sSnap.sam[0]; AmAvcIdx = v3sSnap.sam[1];
  SsbSoftMuteIdx = v3sSnap.softMute[0]; AmSoftMuteIdx = v3sSnap.softMute[1];
  FmAgcIdx = v3sSnap.agc[0]; SsbAgcIdx = v3sSnap.agc[1]; AmAgcIdx = v3sSnap.agc[2];
  bands[v3sSnap.bandIdx].currentFreq = v3sSnap.frequency + v3sSnap.bfo / 1000;
  bands[v3sSnap.bandIdx].bandMode = v3sSnap.mode;
  selectBand(v3sSnap.bandIdx);
  if(v3sSnap.bfo) updateBFO(v3sSnap.bfo);
  // Only undo a mute the preview caused (a digital mode): one set from the web stays
  bool modeMoved = ft8GetDigitalMode() != v3sSnap.digital;
  ft8SetDigitalMode(v3sSnap.digital);
  uiLayoutIdx = v3sSnap.uiLayout;
  if(modeMoved) ft8SetSpeakerMuted(v3sSnap.speakerMuted);
  ft8ApplyAudio();
}

// A mode picked while editing starts from the station the edit began on: scrolling
// past FT8/FT4/SSTV, which tune to their dial, does not lose it
static void v3sModeFromStart()
{
  if(v3sEdit.cmd == CMD_MODE && (bandIdx != v3sSnap.bandIdx || currentFrequency != v3sSnap.frequency))
    v3sSnapshotRestore();
}

static void v3sEditRestore(uint16_t cmd, int32_t v)
{
  if(v3sMovesRadio(cmd)) { v3sSnapshotRestore(); return; }

  switch(cmd)
  {
    case CMD_SQUELCH:   currentSquelch = v; break;
    case CMD_BRT:       currentBrt = v; doBrt(0); break;
    case CMD_PPM:       ssbPpmCal10 = v; doPpm(0); ssbPpmDirty = v3sEdit.ppmDirty; break;
    case CMD_CAL:       setSsbOffset(calIdx == CAL_LSB, v); break;
    case CMD_BANDWIDTH: bands[bandIdx].bandwidthIdx = v; doBandwidth(0); break;
    case CMD_AGC:
      if(currentMode == FM) FmAgcIdx = v; else if(isSSB()) SsbAgcIdx = v; else AmAgcIdx = v;
      doAgc(0);
      break;
    case CMD_AVC:       if(isSSB()) SsbAvcIdx = v; else AmAvcIdx = v; doAvc(0); break;
    case CMD_SOFTMUTE:  if(isSSB()) SsbSoftMuteIdx = v; else AmSoftMuteIdx = v; doSoftMute(0); break;
    case CMD_FM_REGION: FmRegionIdx = v; doFmRegion(0); break;
    case CMD_RDS:       rdsModeIdx = v; doRDSMode(0); break;
    case CMD_UTCOFFSET: utcOffsetIdx = v; doUTCOffset(0); break;
    case CMD_THEME:     themeIdx = v; break;
    case CMD_SCROLL:    scrollDirection = v; break;
    case CMD_SLEEP:     currentSleep = v; break;
    case CMD_SLEEPMODE: sleepModeIdx = v; break;
    case CMD_WIFIMODE:  wifiModeIdx = v; break;
    case CMD_FT8VIEW:   ft8SetViewMode(v); break;
    case CMD_PSKR:      v3sPskrPreview = v; break;
    case CMD_FREQUNIT:  freqUnitSet(bandIdx, v); break;
    case CMD_POWER:     v3sPowerPreview = v; break;
    case CMD_SLEEPTIMER: v3sTimerPreview = v; break;
  }
}

bool v3sEditing() { return(v3sEdit.cmd != CMD_NONE && v3sEdit.cmd == currentCmd); }

bool v3sEditDirty() { return(v3sEditing() && v3sEditGet(v3sEdit.cmd) != v3sEdit.saved); }

// Option list cursor: -1 the Back row, 0 a value, 1 the Exit row
static int8_t v3sOptCursor;

static void v3sEditCancel()
{
  uint16_t cmd = v3sEdit.cmd;
  v3sEdit.cmd = CMD_NONE;
  v3sOptCursor = 0;
  // A value changed by someone else (web, serial) since the last turn is not reverted
  if(cmd != CMD_NONE && v3sEditGet(cmd) != v3sEdit.saved && v3sEditGet(cmd) == v3sEdit.shown)
    v3sEditRestore(cmd, v3sEdit.saved);
}

// Web tuning wins over an open Mode, Band or Memory screen: it closes without
// restoring, or a later knob turn and Back would bring the old station (and its decoder) back
void v3sEditExternal()
{
  if(!v3sMovesRadio(v3sEdit.cmd)) return;
  if(currentCmd == v3sEdit.cmd) currentCmd = CMD_NONE;
  v3sEdit.cmd = CMD_NONE;
  v3sOptCursor = 0;
}

static bool v3sIsNav(uint16_t cmd)
{
  return(cmd == CMD_MENU || cmd == CMD_GROUP || cmd == CMD_CALMENU);
}

static void v3sMemPreview();
static void v3sNote(const char *msg, bool good);
static void v3sShowPage(uint8_t page);
// A page opened from the radio screen, whose Back leads there
static uint8_t v3sDirectPage = PG_COUNT;

// Band scan list: 0 Back, 1..n stations, n+1 Rescan, n+2 Exit
static int v3sScanPos = 0;

int v3sScanSel() { return(min(v3sScanPos, bandScanPeakCount() + 2)); }

static bool v3sScanTune(int point);
static void v3sOpenPage(uint8_t page);

// A station row is tuned at once; the other rows keep the last one
void v3sScanMove(int enc)
{
  if(bandScanRunning() || !enc) return;
  int count = bandScanPeakCount(), rows = count + 3;
  v3sScanPos = ((v3sScanSel() + enc) % rows + rows) % rows;
  if(v3sScanPos >= 1 && v3sScanPos <= count && bandScanCurrent())
    v3sScanTune(bandScanPeak(v3sScanPos - 1));
}

// How far below a CW signal the dial goes (LSB: above): the 0.5k and 1.0k SSB
// filters are band-pass around 500 and 1000 Hz, a signal at zero beat is not heard
int v3sScanPitch()
{
  if(!isSSB()) return(0);
  int bw = bands[bandIdx].bandwidthIdx;
  int pitch = bw == 0 ? 500 : bw == 1 ? 1000 : 0;
  return(currentMode == LSB ? -pitch : pitch);
}

// The first station gets the focus, or Rescan when none was found
void v3sScanDone()
{
  v3sScanPos = 1;
}

static void v3sScanStart()
{
  if(!bandScanRequest(0, 0, false)) v3sNote(bandScanBlocked() ? bandScanBlocked() : "Busy", false);
}

static void v3sScanOpen()
{
  currentCmd = CMD_SCAN;
  // Results of this band are shown again, the Rescan row measures anew
  if(bandScanCurrent() && !bandScanInfo().cancelled) v3sScanDone();
  else v3sScanStart();
}

// Back from the scan page leads to its tab
static void v3sScanLeave()
{
  v3sTabFocus = V3E_SCAN;
  currentCmd = CMD_TABS;
}

// Tune to a signal found by the sweep
static bool v3sScanTune(int point)
{
  uint32_t peak = bandScanFreq(point), hz = peak - v3sScanPitch();
  if(!updateFrequency(currentMode == FM ? hz / 10000 : hz / 1000, false))
  {
    // At the band edge the pitch offset may not fit
    hz = peak;
    if(!updateFrequency(currentMode == FM ? hz / 10000 : hz / 1000, false)) return(false);
  }
  if(isSSB()) updateBFO(hz % 1000, false);
  clearStationInfo();
  rssi = snr = 0;
  identifyFrequency(currentFrequency + currentBFO / 1000);
  prefsRequestSave(SAVE_CUR_BAND);
  return(true);
}

// Seek: next station below (dir < 0) or above the tuned frequency
void v3sSeek(int dir)
{
  if(isSSB() && seekMode() == SEEK_DEFAULT)
  {
    // The chip cannot seek in SSB: step through the signals of the last sweep
    int count = bandScanCurrent() ? bandScanPeakCount() : 0;
    if(!count) { v3sNote("Run Scan first", false); return; }
    uint32_t dial = bandScanTunedHz() + v3sScanPitch(), half = bandScanInfo().step / 2;
    int pick = dir > 0 ? 0 : count - 1;   // Wraps around the band
    for(int i = 0 ; i < count ; i++)
    {
      int k = dir > 0 ? i : count - 1 - i;
      uint32_t hz = bandScanFreq(bandScanPeak(k));
      if(dir > 0 ? hz > dial + half : hz + half < dial) { pick = k; break; }
    }
    v3sScanTune(bandScanPeak(pick));
    return;
  }

  seekStop = false;
  doSeek(dir, dir);
  // Knob turns that stopped the seek are dropped
  consumeEncoderCounts();
  seekStop = false;
  prefsRequestSave(SAVE_CUR_BAND);
}

// The knob in the content area: FT8/FT4 views, SSTV images, text and WEFAX scrolling
void v3sContentTurn(int dir)
{
  uint8_t dig = ft8GetDigitalMode();
  if(dig == FT8_DIG_SSTV) sstvBrowse(dir);
  else if(ft8IsTextDig(dig)) textRxScroll(-dir);
  else if(dig == FT8_DIG_WEFAX) wefaxScroll(-dir * 32);
  else if(dig != FT8_DIG_OFF) ft8SetViewMode(ft8GetViewMode() + (dir > 0 ? 1 : FT8_VIEW_COUNT - 1));
}

// Gives the knob back; the focus stays on the content area
void v3sContentDone()
{
  v3sTabFocus = V3E_CONTENT;
  currentCmd = sleepOn() ? CMD_NONE : CMD_TABS;
}

// Leaves the seek mode of the scale; the focus stays on it
void v3sSeekDone()
{
  v3sTabFocus = V3E_SCALE;
  currentCmd = sleepOn() ? CMD_NONE : CMD_TABS;
}

static void v3sScanClick()
{
  int sel = v3sScanSel(), count = bandScanPeakCount();

  if(sel == 0) v3sScanLeave();
  else if(sel == count + 2) currentCmd = CMD_NONE;
  else if(sel == count + 1) v3sScanStart();
  else if(!bandScanCurrent()) v3sNote("Band changed: rescan", false);
  else if(v3sScanTune(bandScanPeak(sel - 1))) v3sOpenPage(PG_SCANACT);
}

// The Sleep Timer choice that is running
static uint8_t v3sTimerIndex()
{
  uint8_t i = SLEEP_TIMER_CHOICES - 1;
  while(i && sleepTimerChoice[i] > sleepTimerMinutes()) i--;
  // A time set from the web can fall between two choices
  if(!i && sleepTimerMinutes()) i = 1;
  return(i);
}

void v3sEditSync()
{
  if(v3sEdit.cmd != CMD_NONE && currentCmd != v3sEdit.cmd) v3sEditCancel();

  if(v3sEdit.cmd == CMD_NONE && v3sIsEditor(currentCmd))
  {
    v3sEdit.cmd = currentCmd;
    v3sOptCursor = 0;
    v3sEdit.parent = v3sIsNav(v3sLastCmd) || v3sLastCmd == CMD_WIFI ? v3sLastCmd : CMD_NONE;
    v3sPskrPreview = pskrEnabled();
    v3sPowerPreview = powerCfg[v3sPowerItem];
    v3sTimerPreview = v3sTimerIndex();
    v3sEdit.ppmDirty = ssbPpmDirty;
    if(v3sMovesRadio(currentCmd)) v3sSnapshotTake();
    v3sEdit.saved = v3sEdit.shown = v3sEditGet(currentCmd);
    // Preview the selected row now that the station to go back to is noted
    if(currentCmd == CMD_MEMORY)
    {
      // Opened from the radio screen, not on the way back from its pages
      if(v3sLastCmd == CMD_NONE || v3sLastCmd == CMD_TABS) v3sMemNearest();
      v3sMemPreview();
      v3sEdit.shown = v3sEditGet(currentCmd);
    }
  }

  // The menu always opens on its first row
  if(currentCmd == CMD_MENU && (v3sLastCmd == CMD_NONE || v3sLastCmd == CMD_TABS || v3sLastCmd == CMD_FREQ))
    v3sIdx[PG_ROOT] = 0;
  if(currentCmd != CMD_BANDWIDTH && currentCmd != CMD_AGC &&
     currentCmd != CMD_MODE && currentCmd != CMD_BAND) v3sTile = false;

  if(currentCmd == CMD_NONE || currentCmd == CMD_TABS)
  {
    v3sMemEdit = false;
    v3sDirectPage = PG_COUNT;
  }

  v3sLastCmd = currentCmd;
}

void v3sEditTurned()
{
  if(v3sEdit.cmd != CMD_NONE && currentCmd == v3sEdit.cmd) v3sEdit.shown = v3sEditGet(v3sEdit.cmd);
}

//
// Toast
//
static void v3sShowToast(bool saved, uint16_t cmd)
{
  V3sNumber n;
  char what[28] = "";

  if(v3sNumberInfo(cmd, n))
    snprintf(what, sizeof(what), "%s %s%s%s", n.title, n.value, *n.unit ? " " : "", n.unit);
  else if(v3sIsList(cmd))
  {
    V3sRow row;
    v3sListRow(cmd, v3sListSel(cmd), row);
    strlcpy(what, row.name, sizeof(what));
  }

  snprintf(v3sToastMsg, sizeof(v3sToastMsg), "%s%s%s", saved ? "Saved" : "Cancelled", *what ? " - " : "", what);
  v3sToastGood = saved;
  v3sToastAt = millis();
  v3sToastOn = true;
}

const char *v3sToast(bool *saved)
{
  if(!v3sToastOn || millis() - v3sToastAt >= V3S_TOAST_MS) return(nullptr);
  *saved = v3sToastGood;
  return(v3sToastMsg);
}

bool v3sToastExpired()
{
  if(!v3sToastOn || millis() - v3sToastAt < V3S_TOAST_MS) return(false);
  v3sToastOn = false;
  return(true);
}

static void v3sNote(const char *msg, bool good);
static void v3sOpenPage(uint8_t page);

#include "MemMenuV3s.inc"

//
// Pages
//
// The Groups page leaves out the hidden groups; the slot page has a row per memory
static int v3sPageCount(uint8_t page)
{
  if(page == PG_SCANSLOT) return(getTotalMemories());
  return(page == PG_MEMCAT ? v3sGroupRows() : v3sPages[page].count);
}

static const V3sItem &v3sPageItem(uint8_t page, int i)
{
  if(page == PG_SCANSLOT)
  {
    static V3sItem slot;
    slot = v3sScanSlotItems[0];
    slot.arg = i;
    return(slot);
  }
  return(v3sPages[page].items[page == PG_MEMCAT ? v3sGroupAt(i) : i]);
}

static uint8_t v3sPageOf(uint16_t cmd)
{
  return(cmd == CMD_MENU ? PG_ROOT : cmd == CMD_CALMENU ? PG_CAL : v3sPage);
}

static void v3sShowPage(uint8_t page)
{
  v3sPage = page;
  currentCmd = page == PG_ROOT ? CMD_MENU : page == PG_CAL ? CMD_CALMENU : CMD_GROUP;
}

// Enter a page from its parent; confirmations start on the Back row
static void v3sOpenPage(uint8_t page)
{
  bool confirm = page == PG_CLEAR || page == PG_DELOK || page == PG_REPOK || page == PG_RSTOK || page == PG_SCANREP;
  v3sIdx[page] = (confirm || page == PG_MEMACT || page == PG_PREACT || page == PG_SCANACT) ? -1 : 0;
  v3sShowPage(page);
}

static void v3sOpenDirect(uint8_t page)
{
  v3sDirectPage = page;
  v3sOpenPage(page);
}

// The settings behind the "..." element of the decoder that runs
static void v3sMoreOpen()
{
  uint8_t dig = ft8GetDigitalMode();
  v3sOpenDirect(dig == FT8_DIG_SSTV ? PG_SSTV : dig == FT8_DIG_WEFAX ? PG_WEFAX : ft8IsTextDig(dig) ? PG_TEXT : PG_FT8);
}

// One level up; the parent keeps the row that opened the page
static void v3sPageUp(uint8_t page)
{
  if(page == v3sDirectPage) currentCmd = CMD_NONE;
  else if(page == PG_MEMACT || page == PG_PREACT || page == PG_MEMCAT) openMemory();
  else if(page == PG_DELOK || page == PG_REPOK || page == PG_RSTOK) v3sShowPage(v3sMemActPage());
  else if(page == PG_SCANACT) currentCmd = CMD_SCAN;
  else if(page == PG_ROOT) currentCmd = CMD_NONE;
  else v3sShowPage(v3sPages[page].parent);
}

// Why a row cannot be used now, nullptr if it can
static const char *v3sItemOff(const V3sItem &it)
{
  bool digital = isDigitalMode();
  bool edit = it.act == ACT_EDIT;

  if(edit && (it.arg == CMD_BANDWIDTH || it.arg == CMD_AGC || it.arg == CMD_SQUELCH))
    return(digital ? "decoder on" : nullptr);
  if(it.act == ACT_PAGE && it.arg == PG_DSP)
    return(digital ? "decoder on" : currentMode == FM ? "AM/SSB only" : nullptr);
  if((edit && it.arg == CMD_FT8VIEW) || (it.act == ACT_PAGE && it.arg == PG_CLEAR))
    return(digital && ft8GetDigitalMode() != FT8_DIG_SSTV && !ft8IsFreeDig(ft8GetDigitalMode())
      ? nullptr : "FT8/FT4 only");
  if(it.act == ACT_TEXTREV)
    return(ft8GetDigitalMode() == FT8_DIG_RTTY ? nullptr : "RTTY only");
  if(it.act == ACT_TEXTCLEAR)
    return(ft8IsTextDig(ft8GetDigitalMode()) ? nullptr : "text modes only");
  if(it.act == ACT_FAXSTART || it.act == ACT_FAXSTOP || it.act == ACT_FAXSLANT)
    return(ft8GetDigitalMode() == FT8_DIG_WEFAX ? nullptr : "WEFAX only");
  if(it.act == ACT_PAGE && it.arg == PG_FM)
    return(currentMode == FM ? nullptr : "FM only");
  return(v3sMemOff(it.act));
}

//
// Toast
//
static void v3sNote(const char *msg, bool good)
{
  strlcpy(v3sToastMsg, msg, sizeof(v3sToastMsg));
  v3sToastGood = good;
  v3sToastAt = millis();
  v3sToastOn = true;
}

static void v3sActivate()
{
  uint8_t page = v3sPageOf(currentCmd);
  int idx = v3sIdx[page];
  if(idx < 0) { v3sPageUp(page); return; }
  if(idx >= v3sPageCount(page)) { currentCmd = CMD_NONE; return; }

  const V3sItem &it = v3sPageItem(page, idx);
  if(page == PG_GROUPSHOW) { v3sGroupToggle(it.arg); return; }
  const char *off = v3sItemOff(it);
  if(off) { v3sNote(off, false); return; }

  switch(it.act)
  {
    case ACT_PAGE:    v3sOpenPage(it.arg); break;
    case ACT_EDIT:
      if(it.arg == CMD_WIFI) wifiPageOpen(CMD_GROUP);
      else currentCmd = it.arg;
      break;
    case ACT_CLEAR:
      ft8ClearTraffic();
      v3sShowPage(PG_FT8);
      v3sNote("Log cleared", true);
      break;
    case ACT_SSTVBROWSE:
      v3sTabFocus = V3E_CONTENT;
      v3sIdleLeft = 10;
      currentCmd = CMD_CONTENT;
      break;
    case ACT_SSTVLIVE:
      while(sstvViewIndex()) sstvBrowse(1);
      currentCmd = CMD_NONE;
      break;
    case ACT_TEXTREV: textRxSetReverse(!textRxReverse()); break;
    case ACT_RIGCTL:  optionSetRigCtl(!optionRigCtl()); break;
    case ACT_FAXSTART:
      wefaxStart();
      currentCmd = CMD_NONE;
      break;
    case ACT_FAXSTOP:
      wefaxStop();
      currentCmd = CMD_NONE;
      break;
    case ACT_FAXSLANT: wefaxSetPpm(wefaxPpm() + (it.arg ? 10 : -10)); break;
    case ACT_TEXTCLEAR:
      textRxClear();
      currentCmd = CMD_NONE;
      break;
    case ACT_STATION: currentCmd = CMD_STATION; stationEditStart(); break;
    case ACT_EIBI:    currentCmd = CMD_NONE; eibiLoadSchedule(); break;
    case ACT_ABOUT:   currentCmd = CMD_ABOUT; break;
    case ACT_UPDATE:  updPageOpen(); break;
    case ACT_CAL:
      calIdx = it.arg;
      if(calIdx == CAL_AUTO) { currentCmd = CMD_AUTOCAL; autoCalMenuOpen(); }
      else currentCmd = calIdx == CAL_PPM ? CMD_PPM : CMD_CAL;
      break;
    case ACT_POWER:
      v3sPowerItem = it.arg;
      currentCmd = CMD_POWER;
      break;
    default:          v3sMemAction(it); break;
  }
}

static bool v3sIsOpt(uint16_t cmd);

//
// Push in an editor or a page
//
static bool v3sEditClick(uint16_t cmd)
{
  if(v3sIsNav(cmd)) { v3sActivate(); return(true); }
  if(cmd == CMD_WIFI) { wifiPageClick(); return(true); }
  if(cmd == CMD_ABOUT) return(true);
  if(cmd == CMD_UPDATE) { if(!updPageClick()) v3sShowPage(PG_SYSTEM); return(true); }

  // Tune: a push opens the digit selector and confirms it
  if(cmd == CMD_FREQ) { v3sDigitSel = !v3sDigitSel; return(true); }
  if(cmd == CMD_SEEK) { v3sSeekDone(); return(true); }
  if(cmd == CMD_CONTENT) { v3sContentDone(); return(true); }
  if(cmd == CMD_SCAN) { v3sScanClick(); return(true); }

  // The volume applies at once; a push mutes or unmutes and the editor stays open
  // until a hold or the idle time ends it
  if(cmd == CMD_VOLUME) { clickVolume(true); return(true); }

  if(cmd == CMD_RENAME)
  {
    if(nameEditClick()) v3sMemRename();
    return(true);
  }

  if(!v3sIsEditor(cmd)) return(false);

  if(cmd == CMD_MEMORY) { v3sMemClick(); return(true); }

  // The Back and Exit rows of an option list
  if(v3sIsOpt(cmd) && v3sOptCursor < 0) { v3sBack(); return(true); }
  if(v3sIsOpt(cmd) && v3sOptCursor > 0)
  {
    v3sEditCancel();
    currentCmd = CMD_NONE;
    return(true);
  }

  uint16_t parent = (v3sEdit.cmd == cmd) ? v3sEdit.parent : CMD_NONE;
  if(cmd == CMD_PSKR && v3sPskrPreview != pskrEnabled()) pskrSetEnabled(v3sPskrPreview);
  if(cmd == CMD_POWER)
  {
    powerSet(v3sPowerItem, v3sPowerPreview);
    // With the screen off or asleep the knob goes back to tuning
    if(v3sPowerPreview == POWER_OFF_NOW && (v3sPowerItem == POWER_SCREEN || v3sPowerItem == POWER_SLEEP))
      parent = CMD_NONE;
  }
  // A push on the running choice leaves its countdown alone
  if(cmd == CMD_SLEEPTIMER && v3sTimerPreview != v3sEdit.saved)
    sleepTimerSet(sleepTimerChoice[v3sTimerPreview]);
  // Routine settings persist silently; only a calibration save is confirmed
  if(parent != CMD_NONE && (cmd == CMD_PPM || cmd == CMD_CAL)) v3sShowToast(true, cmd);
  v3sEdit.cmd = CMD_NONE;
  currentCmd = parent;
  if(cmd == CMD_WIFIMODE)
  {
    clickWiFiMode(wifiModeIdx, false);
    currentCmd = parent;
  }
  prefsRequestSave(SAVE_ALL);
  return(true);
}

//
// Hold: one level up, nothing saved
//
void v3sBack()
{
  uint16_t cmd = currentCmd;

  if(cmd == CMD_MEMORY) { v3sMemHold(); return; }

  if(v3sIsEditor(cmd))
  {
    uint16_t parent = (v3sEdit.cmd == cmd) ? v3sEdit.parent : CMD_NONE;
    if(cmd == CMD_PPM || cmd == CMD_CAL) parent = CMD_CALMENU;
    v3sEditCancel();
    currentCmd = parent;
    if(parent != CMD_NONE) v3sShowToast(false, cmd);
    else if(v3sTile) v3sNote("Cancelled", false);
    return;
  }

  if(v3sIsNav(cmd)) { v3sPageUp(v3sPageOf(cmd)); return; }

  switch(cmd)
  {
    case CMD_ABOUT:
    case CMD_UPDATE:   v3sShowPage(PG_SYSTEM); break;
    case CMD_WIFI:     wifiPageBack(); break;
    case CMD_SEEK:     v3sSeekDone(); break;
    case CMD_CONTENT:  v3sContentDone(); break;
    case CMD_SCAN:     v3sScanLeave(); break;
    case CMD_FREQ:
      if(v3sDigitSel) v3sDigitSel = false;
      else currentCmd = CMD_NONE;
      break;
    case CMD_RENAME:   v3sShowPage(v3sPage); break;   // The actions page that opened it
    case CMD_VOLUME:
      // The volume is set in place: hold hands the knob back to the screen
      v3sTabFocus = V3E_VOLUME;
      currentCmd = CMD_TABS;
      break;
    case CMD_AUTOCAL:
      if(autoCalInfo().state != AUTOCAL_IDLE) autoCalCancel();   // also drops an unsaved result
      currentCmd = CMD_CALMENU;
      break;
    case CMD_STATION:
      if(!stationEditBack()) v3sShowPage(PG_FT8);
      break;
    default:           currentCmd = CMD_NONE; break;
  }
}

bool v3sMemEditing()        { return(v3sMemEdit); }
bool v3sTileEditing()       { return(v3sTile && currentCmd != CMD_NONE); }
void v3sTileOpen(uint16_t cmd) { currentCmd = cmd; v3sTile = true; }
// Keeps the value, like a push
void v3sTileConfirm()       { v3sEditClick(currentCmd); }

// Mode and Band drop a list under their label
bool v3sDropOpen() { return(v3sTileEditing() && (currentCmd == CMD_MODE || currentCmd == CMD_BAND)); }

int v3sDropSize()
{
  return(currentCmd == CMD_MODE ? ITEM_COUNT(modeListOrder) : bandChoiceOf(getTotalBands()));
}

int v3sDropSel() { return(currentCmd == CMD_MODE ? modeListPos() : bandChoiceOf(bandIdx)); }

const char *v3sDropName(int i)
{
  return(currentCmd == CMD_MODE ? modeMenuDesc[modeListOrder[i]] : bands[bandOfChoice(i)].bandName);
}

//
// List model
//
// One knob step through a page; index -1 is the Back row, index count the Exit row
static void v3sNavTurn(uint16_t cmd, int enc)
{
  uint8_t page = v3sPageOf(cmd);
  int rows = v3sPageCount(page) + 2;
  v3sIdx[page] = ((v3sIdx[page] + 1 + enc) % rows + rows) % rows - 1;
}

static int v3sChoiceCount(uint16_t cmd)
{
  switch(cmd)
  {
    case CMD_MODE:      return(ITEM_COUNT(modeMenuDesc));
    case CMD_BAND:      return(bandChoiceOf(getTotalBands()));
    case CMD_AGC:       return((currentMode == FM ? FM_AGC_MAX : isSSB() ? SSB_AGC_MAX : AM_AGC_MAX) + 1);
    case CMD_BANDWIDTH: return(getLastBandwidth(currentMode) + 1);
    case CMD_FT8VIEW:   return(ITEM_COUNT(v3sViewDesc));
    case CMD_FREQUNIT:  return(ITEM_COUNT(v3sUnitDesc));
    case CMD_POWER:     return(powerChoices(v3sPowerItem));
    case CMD_SLEEPTIMER: return(SLEEP_TIMER_CHOICES);
    case CMD_RDS:       return(ITEM_COUNT(rdsMode));
    case CMD_UTCOFFSET: return(getTotalUTCOffsets());
    case CMD_FM_REGION: return(ITEM_COUNT(fmRegions));
    case CMD_THEME:     return(getTotalThemes());
    case CMD_SLEEPMODE: return(ITEM_COUNT(sleepModeDesc));
    case CMD_WIFIMODE:  return(ITEM_COUNT(wifiModeDesc));
    case CMD_SCROLL: case CMD_PSKR: return(2);
    default:            return(0);
  }
}

static int v3sChoiceIndex(uint16_t cmd, int32_t value)
{
  if(cmd == CMD_SCROLL) return(value < 0);
  if(cmd == CMD_MODE) return(getModeMenuIdx());
  if(cmd == CMD_BAND) return(bandChoiceOf(bandIdx));
  return(value);
}

static int v3sSavedChoice(uint16_t cmd)
{
  if(v3sEdit.cmd != cmd) return(v3sChoiceIndex(cmd, v3sEditGet(cmd)));
  if(cmd == CMD_BAND) return(bandChoiceOf(v3sSnap.bandIdx));
  if(cmd == CMD_MODE)
  {
    if(v3sSnap.mode == FM) return(LAST_ITEM(modeMenuDesc));
    if(v3sSnap.mode == USB) return(v3sSnap.digital == FT8_DIG_FT8 ? 3 : v3sSnap.digital == FT8_DIG_FT4 ? 4 :
                                  v3sSnap.digital == FT8_DIG_SSTV ? 5 :
                                  v3sSnap.digital == FT8_DIG_CW ? 7 : v3sSnap.digital == FT8_DIG_RTTY ? 8 :
                                  v3sSnap.digital == FT8_DIG_NAVTEX ? 9 :
                                  v3sSnap.digital == FT8_DIG_WEFAX ? 10 :
                                  v3sSnap.bands[v3sSnap.bandIdx].bandwidthIdx == 0 ? 6 : 1);
    return(v3sSnap.mode == AM ? 2 : 0);
  }
  return(cmd == CMD_SCROLL ? v3sEdit.saved < 0 : v3sEdit.saved);
}

static void v3sChoiceName(uint16_t cmd, int i, V3sRow &r)
{
  const char *name = "";
  switch(cmd)
  {
    case CMD_MODE:      name = modeMenuDesc[i]; break;
    case CMD_BAND:      name = bands[bandOfChoice(i)].bandName; break;
    case CMD_AGC:
      if(!i) name = "AGC on";
      else { snprintf(r.name, sizeof(r.name), "Att %02d", i - 1); return; }
      break;
    case CMD_BANDWIDTH: name = bandwidths[currentMode][i].desc; break;
    case CMD_FT8VIEW:   name = v3sViewDesc[i]; break;
    case CMD_FREQUNIT:  name = v3sUnitDesc[i]; break;
    case CMD_RDS:       name = rdsMode[i].desc; break;
    case CMD_UTCOFFSET:
      strlcpy(r.name, utcOffsets[i].desc, sizeof(r.name));
      strlcpy(r.value, utcOffsets[i].city, sizeof(r.value));
      return;
    case CMD_FM_REGION: name = fmRegions[i].desc; break;
    case CMD_THEME:     name = theme[i].name; break;
    case CMD_SLEEPMODE: name = sleepModeDesc[i]; break;
    case CMD_WIFIMODE:  name = wifiModeDesc[i]; break;
    case CMD_SCROLL:    name = i ? "Reverse" : "Normal"; break;
    case CMD_PSKR:      name = i ? "On" : "Off"; break;
    case CMD_POWER:
    {
      uint32_t d = powerDelay(v3sPowerItem, i);
      if(!d) name = i == POWER_OFF_NOW ? "Off now" : "On";
      else
      {
        snprintf(r.name, sizeof(r.name), "Off after %u %s", (unsigned)(d < 60 ? d : d < 3600 ? d / 60 : d / 3600),
                 d < 60 ? "s" : d < 3600 ? "min" : "h");
        return;
      }
      break;
    }
    case CMD_SLEEPTIMER:
      if(!sleepTimerChoice[i]) name = "Off";
      else { snprintf(r.name, sizeof(r.name), "%u min", sleepTimerChoice[i]); return; }
      break;
  }
  strlcpy(r.name, name, sizeof(r.name));
}

static void v3sPpmText(char *out, size_t size, int32_t v)
{
  snprintf(out, size, "%+.1f ppm", v / 10.0f);
}

static void v3sItemValue(const V3sItem &it, V3sRow &r)
{
  char *v = r.value;
  size_t n = sizeof(r.value);

  if(it.act == ACT_CAL)
  {
    if(it.arg == CAL_PPM) v3sPpmText(v, n, ssbPpmCal10);
    else if(it.arg == CAL_AUTO) strlcpy(v, autoCalChoiceName(autoCalChoice()), n);
    else snprintf(v, n, "%+d Hz", it.arg == CAL_LSB ? lsbOffsetHz : usbOffsetHz);
  }
  else if(it.act == ACT_POWER)
  {
    powerValue(it.arg, powerCfg[it.arg], v, n);
    if(powerCfg[it.arg] == POWER_ON) r.flags |= V3ROW_GOOD;
  }
  else if(it.act == ACT_TEXTREV) strlcpy(v, textRxReverse() ? "Reverse" : "Normal", n);
  else if(it.act == ACT_RIGCTL)
  {
    strlcpy(v, optionRigCtl() ? "On" : "Off", n);
    if(optionRigCtl()) r.flags |= V3ROW_GOOD;
  }
  else if(it.act == ACT_FAXSLANT) snprintf(v, n, "%+d ppm", wefaxPpm());
  else if(it.act == ACT_EIBI) strlcpy(v, eibiAvailable() ? "loaded" : "not loaded", n);
  else if(it.act == ACT_ABOUT) snprintf(v, n, "v%d.%02d", VER_APP / 100, VER_APP % 100);
  else if(it.act == ACT_STATION)
  {
    const char *call = ft8TxCallsign();
    if(call[0]) snprintf(v, n, "%s %s", call, ft8TxGrid()); else strlcpy(v, "not set", n);
  }
  else if(it.act == ACT_PAGE)
  {
    if(it.arg == PG_FM) strlcpy(v, fmRegions[FmRegionIdx].desc, n);
    else if(it.arg != PG_CLEAR) strlcpy(v, ">", n);
  }
  else if(it.act == ACT_MEMCONFIRM || it.act == ACT_MEMCAT || it.act == ACT_MEMEDIT) v3sMemItemValue(it, r);
  else if(it.act == ACT_EDIT) switch(it.arg)
  {
    case CMD_MODE:      strlcpy(v, modeMenuDesc[getModeMenuIdx()], n); break;
    case CMD_BAND:      strlcpy(v, bands[bandIdx].bandName, n); break;
    case CMD_FT8VIEW:   strlcpy(v, v3sViewDesc[min((int)ft8GetViewMode(), 3)], n); break;
    case CMD_BANDWIDTH: strlcpy(v, getCurrentBandwidth()->desc, n); break;
    case CMD_AGC:       if(!agcIdx) strlcpy(v, "AGC on", n); else snprintf(v, n, "Att %02d", agcNdx); break;
    case CMD_SQUELCH:
      if(currentSquelch) snprintf(v, n, "%d", currentSquelch); else strlcpy(v, "Off", n);
      break;
    case CMD_AVC:       snprintf(v, n, "%d dB", isSSB() ? SsbAvcIdx : AmAvcIdx); break;
    case CMD_SOFTMUTE:  snprintf(v, n, "%d dB", isSSB() ? SsbSoftMuteIdx : AmSoftMuteIdx); break;
    case CMD_PSKR:
      strlcpy(v, pskrEnabled() ? "On" : "Off", n);
      if(pskrEnabled()) r.flags |= V3ROW_GOOD;
      break;
    case CMD_BRT:       snprintf(v, n, "%d", currentBrt); break;
    case CMD_FREQUNIT:
      if(freqUnitChoice(bandIdx) == FREQ_UNIT_AUTO) snprintf(v, n, "Auto %s", freqUnitName());
      else strlcpy(v, freqUnitName(), n);
      break;
    case CMD_THEME:     strlcpy(v, theme[themeIdx].name, n); break;
    case CMD_SCROLL:    strlcpy(v, scrollDirection < 0 ? "Reverse" : "Normal", n); break;
    case CMD_SLEEP:
      if(currentSleep) snprintf(v, n, "%d s", currentSleep); else strlcpy(v, "Off", n);
      break;
    case CMD_SLEEPMODE: strlcpy(v, sleepModeDesc[sleepModeIdx], n); break;
    case CMD_SLEEPTIMER:
      if(!sleepTimerMinutes()) strlcpy(v, "Off", n);
      else snprintf(v, n, "%u min left", sleepTimerLeft());
      break;
    case CMD_WIFI:      strlcpy(v, wifiModeDesc[wifiModeIdx], n); break;
    case CMD_UTCOFFSET:
      snprintf(v, n, "%s %s", utcOffsets[utcOffsetIdx].desc, utcOffsets[utcOffsetIdx].city);
      break;
    case CMD_FM_REGION: strlcpy(v, fmRegions[FmRegionIdx].desc, n); break;
    case CMD_RDS:       strlcpy(v, rdsMode[rdsModeIdx].desc, n); break;
  }
}

// An option list has a Back row before the values and an Exit row after them
static bool v3sIsOpt(uint16_t cmd)
{
  return(!v3sTile && !v3sIsNav(cmd) && cmd != CMD_STATION && cmd != CMD_MEMORY && v3sChoiceCount(cmd));
}

// One knob step through an option list. True when the step ends on Back or Exit
// (or changes nothing); otherwise enc is rewritten to reach the new value.
static bool v3sOptTurn(uint16_t cmd, int &enc)
{
  if(!v3sIsOpt(cmd)) return(false);

  bool raw = cmd == CMD_AGC || cmd == CMD_SCROLL;   // these ignore the scroll direction
  int n = v3sChoiceCount(cmd);
  int idx = v3sChoiceIndex(cmd, v3sEditGet(cmd));
  int pos = v3sOptCursor < 0 ? 0 : v3sOptCursor > 0 ? n + 1 : idx + 1;

  pos += raw ? enc : scrollDirection * enc;
  if(cmd == CMD_FREQUNIT) pos = constrain(pos, 0, n + 1);
  else pos = (pos % (n + 2) + n + 2) % (n + 2);

  v3sOptCursor = !pos ? -1 : pos > n ? 1 : 0;
  if(v3sOptCursor) return(true);

  int diff = pos - 1 - idx;
  enc = cmd == CMD_AGC ? diff : scrollDirection * diff;
  return(!diff);
}

bool v3sIsList(uint16_t cmd)
{
  return(v3sIsNav(cmd) || v3sChoiceCount(cmd) || cmd == CMD_STATION || cmd == CMD_MEMORY);
}

int v3sListSize(uint16_t cmd)
{
  if(v3sIsNav(cmd)) return(v3sPageCount(v3sPageOf(cmd)) + 2);
  if(cmd == CMD_STATION) return(6);
  if(cmd == CMD_MEMORY) return(v3sMemSize());
  return(v3sChoiceCount(cmd) + (v3sIsOpt(cmd) ? 2 : 0));
}

int v3sListSel(uint16_t cmd)
{
  if(v3sIsNav(cmd)) return(v3sIdx[v3sPageOf(cmd)] + 1);
  if(cmd == CMD_STATION) return(stationEditListSel());
  if(cmd == CMD_MEMORY) return(v3sMemSel());
  if(!v3sIsOpt(cmd)) return(v3sChoiceIndex(cmd, v3sEditGet(cmd)));
  if(v3sOptCursor < 0) return(0);
  if(v3sOptCursor > 0) return(v3sChoiceCount(cmd) + 1);
  return(v3sChoiceIndex(cmd, v3sEditGet(cmd)) + 1);
}

static void v3sExitRow(V3sRow &r)
{
  r.icon = VI_TUNE14;
  strlcpy(r.name, "Exit", sizeof(r.name));
  strlcpy(r.value, "to radio", sizeof(r.value));
}

void v3sListRow(uint16_t cmd, int pos, V3sRow &r)
{
  r.name[0] = r.value[0] = '\0';
  r.icon = VI_BACK;
  r.flags = 0;

  if(cmd == CMD_STATION) { stationEditListRow(pos, r); return; }

  if(cmd == CMD_MEMORY)
  {
    if(!pos) strlcpy(r.name, "Back", sizeof(r.name));
    else if(pos == v3sMemSize() - 1) v3sExitRow(r);
    else v3sMemRow(pos - 1, r);
    return;
  }

  if(!v3sIsNav(cmd))
  {
    if(v3sIsOpt(cmd))
    {
      if(!pos) { strlcpy(r.name, "Back", sizeof(r.name)); return; }
      if(pos > v3sChoiceCount(cmd)) { v3sExitRow(r); return; }
      pos--;
    }
    uint8_t unused;
    char title[20];
    v3sListHeader(cmd, title, sizeof(title), &unused);
    r.icon = unused;
    v3sChoiceName(cmd, pos, r);
    if(pos == v3sSavedChoice(cmd)) r.flags |= V3ROW_SAVED;
    return;
  }

  uint8_t page = v3sPageOf(cmd);
  if(!pos) { strlcpy(r.name, "Back", sizeof(r.name)); return; }
  if(pos > v3sPageCount(page)) { v3sExitRow(r); return; }

  if(page == PG_SCANSLOT) { v3sMemSlotRow(pos - 1, r); return; }
  const V3sItem &it = v3sPageItem(page, pos - 1);
  bool replace = it.act == ACT_MEMSAVE && page == PG_MEMACT && memories[v3sMemTarget.slot].freq;
  strlcpy(r.name, replace ? "Replace with station" : it.name, sizeof(r.name));
  r.icon = it.icon;
  if(page == PG_GROUPSHOW) { v3sGroupShowValue(it.arg, r); return; }
  const char *off = v3sItemOff(it);
  if(off)
  {
    r.flags |= V3ROW_OFF;
    strlcpy(r.value, off, sizeof(r.value));
  }
  else v3sItemValue(it, r);
}

void v3sListHeader(uint16_t cmd, char *title, size_t size, uint8_t *icon)
{
  const char *t = "";
  *icon = VI_MENU14;

  if(v3sIsNav(cmd))
  {
    uint8_t page = v3sPageOf(cmd);
    *icon = v3sPages[page].icon;
    if(!v3sMemTitle(page, title, size)) strlcpy(title, v3sPages[page].title, size);
    return;
  }

  if(cmd == CMD_STATION) { t = "My Station"; *icon = VI_PERSON; }
  else if(cmd == CMD_POWER) { t = powerName[v3sPowerItem]; *icon = v3sPowerItems[v3sPowerItem].icon; }
  else if(cmd == CMD_MEMORY) { t = v3sMemCatName[v3sMemCat]; *icon = VI_MEMORY; }
  else if(cmd == CMD_WIFIMODE) { t = "Wi-Fi mode"; *icon = VI_WIFI; }
  else for(int page = 0; page < PG_COUNT; page++)
    for(int i = 0; i < v3sPages[page].count; i++)
    {
      const V3sItem &it = v3sPages[page].items[i];
      if(it.act == ACT_EDIT && it.arg == cmd) { t = it.name; *icon = it.icon; }
    }
  strlcpy(title, t, size);
}

//
// Numeric editors
//
bool v3sNumberInfo(uint16_t cmd, V3sNumber &n)
{
  int32_t now = v3sEditGet(cmd);
  int32_t old = v3sEdit.cmd == cmd ? v3sEdit.saved : now;
  int lo = 0, hi = 0;
  const char *title = "";

  n.unit = n.note = "";
  n.frac = n.savedFrac = -1;

  switch(cmd)
  {
    case CMD_SQUELCH:  title = "Squelch"; n.icon = VI_SQUELCH; hi = SQUELCH_MAX; n.note = "0 = off, short push clears"; break;
    case CMD_BRT:      title = "Brightness"; n.icon = VI_SUN; lo = BRT_MIN; hi = BRT_MAX; break;
    case CMD_SLEEP:    title = "Sleep"; n.icon = VI_MOON; hi = 255; n.unit = "s"; n.note = "0 = never sleep"; break;
    case CMD_AVC:      title = "AVC"; n.icon = VI_AVC; lo = AVC_MIN; hi = AVC_MAX; n.unit = "dB"; break;
    case CMD_SOFTMUTE: title = "SoftMute"; n.icon = VI_SOFTMUTE; hi = SOFTMUTE_MAX; break;
    case CMD_PPM:
      strlcpy(n.title, "PPM correction", sizeof(n.title));
      n.icon = VI_PENCIL; n.unit = "ppm"; n.note = "crystal correction for AM and SSB";
      snprintf(n.value, sizeof(n.value), "%+.1f", now / 10.0f);
      v3sPpmText(n.saved, sizeof(n.saved), old);
      return(true);
    case CMD_CAL:
    {
      bool lsb = calIdx == CAL_LSB;
      strlcpy(n.title, lsb ? "LSB offset" : "USB offset", sizeof(n.title));
      n.icon = lsb ? VI_DOWN : VI_UP; n.unit = "Hz";
      n.note = lsb ? "fine offset in Hz, LSB only" : "fine offset in Hz, USB only";
      snprintf(n.value, sizeof(n.value), "%+d", (int)now);
      snprintf(n.saved, sizeof(n.saved), "%+d Hz", (int)old);
      return(true);
    }
    default:
      return(false);
  }

  strlcpy(n.title, title, sizeof(n.title));
  snprintf(n.value, sizeof(n.value), "%d", (int)now);
  snprintf(n.saved, sizeof(n.saved), "%d%s%s", (int)old, *n.unit ? " " : "", n.unit);
  n.frac = constrain((now - lo) / (float)(hi - lo), 0.0f, 1.0f);
  n.savedFrac = constrain((old - lo) / (float)(hi - lo), 0.0f, 1.0f);
  return(true);
}

#endif // BOARD_V3S
