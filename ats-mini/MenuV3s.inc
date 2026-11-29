// V3S menu behaviour, included by Menu.cpp so it can reach the menu tables and handlers.
// Turn previews a value, push saves it, hold cancels and goes back one level.
#if defined(BOARD_V3S)

#define V3S_TOAST_MS 1500

static const uint8_t v3sMenuIcons[] =
{ VI_MODE, VI_BAND, VI_VIEW, VI_CLEAR, VI_VOLUME, VI_STEPS, VI_SEEK, VI_SCAN, VI_MEMORY, VI_SQUELCH,
  VI_BANDWIDTH, VI_AGC, VI_AVC, VI_SOFTMUTE, VI_GEAR, VI_TARGET, VI_INFO };
static const uint8_t v3sSettingsIcons[] =
{ VI_SUN, VI_TARGET, VI_RDS, VI_CLOCK, VI_GLOBE, VI_PALETTE, VI_LAYOUT, VI_ZOOM, VI_SCROLL, VI_MOON,
  VI_POWER, VI_DOWNLOAD, VI_WIFI, VI_PERSON, VI_SEND, VI_INFO };
static const char * const v3sViewDesc[] = { "Split", "Waterfall", "Log" };

static_assert(ITEM_COUNT(v3sMenuIcons) == ITEM_COUNT(menu), "one icon per menu row");
static_assert(ITEM_COUNT(v3sSettingsIcons) == ITEM_COUNT(settings), "one icon per settings row");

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
static bool v3sPskrPreview;
static char v3sToastMsg[40];
static bool v3sToastGood;
static uint32_t v3sToastAt;
static bool v3sToastOn;

static bool v3sIsEditor(uint16_t cmd)
{
  switch(cmd)
  {
    case CMD_MODE: case CMD_BAND: case CMD_VOLUME: case CMD_AGC: case CMD_BANDWIDTH: case CMD_STEP:
    case CMD_SOFTMUTE: case CMD_AVC: case CMD_SQUELCH: case CMD_FT8VIEW: case CMD_BRT: case CMD_CAL:
    case CMD_RDS: case CMD_UTCOFFSET: case CMD_FM_REGION: case CMD_THEME: case CMD_UI: case CMD_ZOOM:
    case CMD_SCROLL: case CMD_SLEEP: case CMD_SLEEPMODE: case CMD_PSKR: case CMD_WIFIMODE: case CMD_PPM:
    case CMD_MEMORY:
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
    case CMD_VOLUME:
      if(isDigitalMode()) return(ft8GetAdcVolume() | (ft8GetAdcAuto() << 8) | (ft8IsSpeakerMuted() << 9) | 0x400);
      return(volume);
    case CMD_SQUELCH:   return(currentSquelch);
    case CMD_BRT:       return(currentBrt);
    case CMD_PPM:       return(ssbPpmCal10);
    case CMD_CAL:       return(calIdx == CAL_LSB ? lsbOffsetHz : usbOffsetHz);
    case CMD_STEP:      return(bands[bandIdx].currentStepIdx);
    case CMD_BANDWIDTH: return(bands[bandIdx].bandwidthIdx);
    case CMD_AGC:       return(currentMode == FM ? FmAgcIdx : isSSB() ? SsbAgcIdx : AmAgcIdx);
    case CMD_AVC:       return(isSSB() ? SsbAvcIdx : AmAvcIdx);
    case CMD_SOFTMUTE:  return(isSSB() ? SsbSoftMuteIdx : AmSoftMuteIdx);
    case CMD_FM_REGION: return(FmRegionIdx);
    case CMD_RDS:       return(rdsModeIdx);
    case CMD_UTCOFFSET: return(utcOffsetIdx);
    case CMD_THEME:     return(themeIdx);
    case CMD_UI:        return(uiLayoutIdx);
    case CMD_ZOOM:      return(zoomMenu);
    case CMD_SCROLL:    return(scrollDirection);
    case CMD_SLEEP:     return(currentSleep);
    case CMD_SLEEPMODE: return(sleepModeIdx);
    case CMD_WIFIMODE:  return(wifiModeIdx);
    case CMD_FT8VIEW:   return(ft8GetViewMode());
    case CMD_PSKR:      return(v3sPskrPreview);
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
  ft8SetDigitalMode(v3sSnap.digital);
  uiLayoutIdx = v3sSnap.uiLayout;
  ft8SetSpeakerMuted(v3sSnap.speakerMuted);
  ft8ApplyAudio();
}

static void v3sEditRestore(uint16_t cmd, int32_t v)
{
  if(v3sMovesRadio(cmd)) { v3sSnapshotRestore(); return; }

  switch(cmd)
  {
    case CMD_VOLUME:
      if(v & 0x400)
      {
        ft8SetAdcVolume(v & 0xFF);
        ft8SetAdcAuto(v & 0x100);
        ft8SetSpeakerMuted(v & 0x200);
        ft8ApplyAudio();
      }
      else doVolume(v - volume);
      break;
    case CMD_SQUELCH:   currentSquelch = v; break;
    case CMD_BRT:       currentBrt = v; doBrt(0); break;
    case CMD_PPM:       ssbPpmCal10 = v; doPpm(0); ssbPpmDirty = v3sEdit.ppmDirty; break;
    case CMD_CAL:       setSsbOffset(calIdx == CAL_LSB, v); break;
    case CMD_STEP:      bands[bandIdx].currentStepIdx = v; doStep(0); break;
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
    case CMD_UI:        uiLayoutIdx = v; break;
    case CMD_ZOOM:      zoomMenu = v; break;
    case CMD_SCROLL:    scrollDirection = v; break;
    case CMD_SLEEP:     currentSleep = v; break;
    case CMD_SLEEPMODE: sleepModeIdx = v; break;
    case CMD_WIFIMODE:  wifiModeIdx = v; break;
    case CMD_FT8VIEW:   ft8SetViewMode(v); break;
    case CMD_PSKR:      v3sPskrPreview = v; break;
  }
}

bool v3sEditing() { return(v3sEdit.cmd != CMD_NONE && v3sEdit.cmd == currentCmd); }

bool v3sEditDirty() { return(v3sEditing() && v3sEditGet(v3sEdit.cmd) != v3sEdit.saved); }

static void v3sEditCancel()
{
  uint16_t cmd = v3sEdit.cmd;
  v3sEdit.cmd = CMD_NONE;
  // A value changed by someone else (web, serial) since the last turn is not reverted
  if(cmd != CMD_NONE && v3sEditGet(cmd) != v3sEdit.saved && v3sEditGet(cmd) == v3sEdit.shown)
    v3sEditRestore(cmd, v3sEdit.saved);
}

void v3sEditSync()
{
  if(v3sEdit.cmd != CMD_NONE && currentCmd != v3sEdit.cmd) v3sEditCancel();

  if(v3sEdit.cmd == CMD_NONE && v3sIsEditor(currentCmd))
  {
    v3sEdit.cmd = currentCmd;
    v3sEdit.parent = (v3sLastCmd == CMD_MENU || v3sLastCmd == CMD_SETTINGS || v3sLastCmd == CMD_CALMENU) ?
      v3sLastCmd : CMD_NONE;
    v3sPskrPreview = pskrEnabled();
    v3sEdit.ppmDirty = ssbPpmDirty;
    if(v3sMovesRadio(currentCmd)) v3sSnapshotTake();
    v3sEdit.saved = v3sEdit.shown = v3sEditGet(currentCmd);
    // Preview the selected memory now that the station to go back to is noted
    if(currentCmd == CMD_MEMORY)
    {
      doMemory(0);
      v3sEdit.shown = v3sEditGet(currentCmd);
    }
  }

  // The menu always opens on Mode, Settings on Brightness
  if(currentCmd == CMD_MENU && (v3sLastCmd == CMD_NONE || v3sLastCmd == CMD_TABS || v3sLastCmd == CMD_FREQ))
    menuIdx = MENU_MODE;
  if(currentCmd == CMD_SETTINGS && v3sLastCmd == CMD_MENU) settingsIdx = MENU_BRIGHTNESS;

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

//
// Push in an editor: keep the value
//
static bool v3sEditClick(uint16_t cmd, bool shortPress)
{
  if(!v3sIsEditor(cmd)) return(false);
  // Short presses keep their extra action
  if(shortPress && (cmd == CMD_VOLUME || cmd == CMD_SQUELCH || cmd == CMD_MEMORY))
  {
    if(cmd == CMD_VOLUME) clickVolume(true);
    else if(cmd == CMD_SQUELCH) clickSquelch(true);
    else clickMemory(memoryIdx, true);
    v3sEditTurned();
    return(true);
  }

  uint16_t parent = (v3sEdit.cmd == cmd) ? v3sEdit.parent : CMD_NONE;
  if(cmd == CMD_PSKR && v3sPskrPreview != pskrEnabled()) pskrSetEnabled(v3sPskrPreview);
  if(parent != CMD_NONE && cmd != CMD_MEMORY) v3sShowToast(true, cmd);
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

  if(v3sIsEditor(cmd))
  {
    uint16_t parent = (v3sEdit.cmd == cmd) ? v3sEdit.parent : CMD_NONE;
    if(cmd == CMD_PPM || cmd == CMD_CAL) parent = CMD_CALMENU;
    v3sEditCancel();
    currentCmd = parent;
    if(parent != CMD_NONE) v3sShowToast(false, cmd);
    return;
  }

  switch(cmd)
  {
    case CMD_SETTINGS: currentCmd = CMD_MENU; menuIdx = MENU_SETTINGS; break;
    case CMD_CALMENU:  currentCmd = CMD_MENU; menuIdx = MENU_CALITEM; break;
    case CMD_ABOUT:    currentCmd = CMD_MENU; menuIdx = MENU_ABOUTITEM; break;
    case CMD_AUTOCAL:
      if(autoCalInfo().state != AUTOCAL_IDLE) autoCalCancel();   // also drops an unsaved result
      currentCmd = CMD_CALMENU;
      break;
    case CMD_STATION:
      if(!stationEditBack()) currentCmd = CMD_SETTINGS;
      break;
    default:           currentCmd = CMD_NONE; break;
  }
}

//
// List model
//
static bool v3sIsNav(uint16_t cmd)
{
  return(cmd == CMD_MENU || cmd == CMD_SETTINGS || cmd == CMD_CALMENU);
}

static int v3sNavCount(uint16_t cmd)
{
  return(cmd == CMD_MENU ? ITEM_COUNT(menu) : cmd == CMD_SETTINGS ? ITEM_COUNT(settings) : ITEM_COUNT(calItems));
}

static bool v3sNavAvailable(uint16_t cmd, int idx)
{
  return(cmd == CMD_MENU ? menuAvailable(idx) : cmd == CMD_SETTINGS ? settingsAvailable(idx) : true);
}

// One knob step through a navigation list; index -1 is the Back row
static int v3sNavStep(uint16_t cmd, int idx, int enc)
{
  int count = v3sNavCount(cmd);
  for(int dir = enc > 0 ? 1 : -1; enc; enc -= dir)
    do { idx += dir; if(idx >= count) idx = -1; else if(idx < -1) idx = count - 1; }
    while(idx >= 0 && !v3sNavAvailable(cmd, idx));
  return(idx);
}

static int v3sChoiceCount(uint16_t cmd)
{
  switch(cmd)
  {
    case CMD_MODE:      return(ITEM_COUNT(modeMenuDesc));
    case CMD_BAND:      return(getTotalBands());
    case CMD_AGC:       return((currentMode == FM ? FM_AGC_MAX : isSSB() ? SSB_AGC_MAX : AM_AGC_MAX) + 1);
    case CMD_BANDWIDTH: return(getLastBandwidth(currentMode) + 1);
    case CMD_STEP:      return(getLastStep(currentMode) + 1);
    case CMD_FT8VIEW:   return(ITEM_COUNT(v3sViewDesc));
    case CMD_RDS:       return(ITEM_COUNT(rdsMode));
    case CMD_UTCOFFSET: return(getTotalUTCOffsets());
    case CMD_FM_REGION: return(ITEM_COUNT(fmRegions));
    case CMD_THEME:     return(getTotalThemes());
    case CMD_UI:        return(ITEM_COUNT(uiLayoutDesc));
    case CMD_SLEEPMODE: return(ITEM_COUNT(sleepModeDesc));
    case CMD_WIFIMODE:  return(ITEM_COUNT(wifiModeDesc));
    case CMD_ZOOM: case CMD_SCROLL: case CMD_PSKR: return(2);
    default:            return(0);
  }
}

static int v3sChoiceIndex(uint16_t cmd, int32_t value)
{
  if(cmd == CMD_SCROLL) return(value < 0);
  if(cmd == CMD_MODE) return(getModeMenuIdx());
  if(cmd == CMD_BAND) return(bandIdx);
  return(value);
}

static int v3sSavedChoice(uint16_t cmd)
{
  if(v3sEdit.cmd != cmd) return(v3sChoiceIndex(cmd, v3sEditGet(cmd)));
  if(cmd == CMD_BAND) return(v3sSnap.bandIdx);
  if(cmd == CMD_MODE)
  {
    if(v3sSnap.mode == FM) return(5);
    if(v3sSnap.mode == USB) return(v3sSnap.digital == FT8_DIG_FT8 ? 3 : v3sSnap.digital == FT8_DIG_FT4 ? 4 : 1);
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
    case CMD_BAND:      name = bands[i].bandName; break;
    case CMD_AGC:
      if(!i) name = "AGC on";
      else { snprintf(r.name, sizeof(r.name), "Att %02d", i - 1); return; }
      break;
    case CMD_BANDWIDTH: name = bandwidths[currentMode][i].desc; break;
    case CMD_STEP:      name = steps[currentMode][i].desc; break;
    case CMD_FT8VIEW:   name = v3sViewDesc[i]; break;
    case CMD_RDS:       name = rdsMode[i].desc; break;
    case CMD_UTCOFFSET:
      strlcpy(r.name, utcOffsets[i].desc, sizeof(r.name));
      strlcpy(r.value, utcOffsets[i].city, sizeof(r.value));
      return;
    case CMD_FM_REGION: name = fmRegions[i].desc; break;
    case CMD_THEME:     name = theme[i].name; break;
    case CMD_UI:        name = uiLayoutDesc[i]; break;
    case CMD_SLEEPMODE: name = sleepModeDesc[i]; break;
    case CMD_WIFIMODE:  name = wifiModeDesc[i]; break;
    case CMD_ZOOM:      name = i ? "On" : "Off"; break;
    case CMD_SCROLL:    name = i ? "Reverse" : "Normal"; break;
    case CMD_PSKR:      name = i ? "On" : "Off"; break;
  }
  strlcpy(r.name, name, sizeof(r.name));
}

static void v3sPpmText(char *out, size_t size, int32_t v)
{
  snprintf(out, size, "%+.1f ppm", v / 10.0f);
}

static void v3sMenuValue(int idx, V3sRow &r)
{
  char *v = r.value;
  size_t n = sizeof(r.value);

  switch(idx)
  {
    case MENU_MODE:     strlcpy(v, modeMenuDesc[getModeMenuIdx()], n); break;
    case MENU_BAND:     strlcpy(v, bands[bandIdx].bandName, n); break;
    case MENU_FT8VIEW:  strlcpy(v, v3sViewDesc[min((int)ft8GetViewMode(), 2)], n); break;
    case MENU_FT8CLEAR: strlcpy(v, "messages", n); break;
    case MENU_VOLUME:
      if(isDigitalMode() ? ft8IsSpeakerMuted() : muteOn(MUTE_MAIN))
        snprintf(v, n, "%d muted", isDigitalMode() ? ft8GetAdcVolume() : volume);
      else snprintf(v, n, "%d", isDigitalMode() ? ft8GetAdcVolume() : volume);
      break;
    case MENU_STEP:     strlcpy(v, getCurrentStep()->desc, n); break;
    case MENU_SEEK:     strlcpy(v, seekMode() == SEEK_SCHEDULE ? "Schedule" : "Stations", n); break;
    case MENU_SCAN:     strlcpy(v, "start", n); break;
    case MENU_MEMORY:
    {
      int used = 0;
      for(int i = 0; i < getTotalMemories(); i++) used += memories[i].freq != 0;
      snprintf(v, n, "%d saved", used);
      break;
    }
    case MENU_SQUELCH:  if(currentSquelch) snprintf(v, n, "%d", currentSquelch); else strlcpy(v, "Off", n); break;
    case MENU_BW:       strlcpy(v, getCurrentBandwidth()->desc, n); break;
    case MENU_AGC_ATT:  if(!agcIdx) strlcpy(v, "AGC on", n); else snprintf(v, n, "Att %02d", agcNdx); break;
    case MENU_AVC:      snprintf(v, n, "%d dB", isSSB() ? SsbAvcIdx : AmAvcIdx); break;
    case MENU_SOFTMUTE: snprintf(v, n, "%d", isSSB() ? SsbSoftMuteIdx : AmSoftMuteIdx); break;
    case MENU_SETTINGS:
    {
      int count = 0;
      for(int i = 0; i < ITEM_COUNT(settings); i++) count += settingsAvailable(i);
      snprintf(v, n, "%d items", count);
      break;
    }
    case MENU_CALITEM:  v3sPpmText(v, n, ssbPpmCal10); break;
    case MENU_ABOUTITEM: snprintf(v, n, "v%d.%02d", VER_APP / 100, VER_APP % 100); break;
  }
}

static void v3sSettingsValue(int idx, V3sRow &r)
{
  char *v = r.value;
  size_t n = sizeof(r.value);

  switch(idx)
  {
    case MENU_BRIGHTNESS: snprintf(v, n, "%d", currentBrt); break;
    case MENU_RDS:        strlcpy(v, rdsMode[rdsModeIdx].desc, n); break;
    case MENU_UTCOFFSET:  snprintf(v, n, "%s %s", utcOffsets[utcOffsetIdx].desc, utcOffsets[utcOffsetIdx].city); break;
    case MENU_FM_REGION:  strlcpy(v, fmRegions[FmRegionIdx].desc, n); break;
    case MENU_THEME:      strlcpy(v, theme[themeIdx].name, n); break;
    case MENU_UI:         strlcpy(v, uiLayoutIdx < ITEM_COUNT(uiLayoutDesc) ? uiLayoutDesc[uiLayoutIdx] : "FT8", n); break;
    case MENU_ZOOM:       strlcpy(v, zoomMenu ? "On" : "Off", n); break;
    case MENU_SCROLL:     strlcpy(v, scrollDirection < 0 ? "Reverse" : "Normal", n); break;
    case MENU_SLEEP:      if(currentSleep) snprintf(v, n, "%d s", currentSleep); else strlcpy(v, "Off", n); break;
    case MENU_SLEEPMODE:  strlcpy(v, sleepModeDesc[sleepModeIdx], n); break;
    case MENU_LOADEIBI:   strlcpy(v, eibiAvailable() ? "loaded" : "not loaded", n); break;
    case MENU_WIFIMODE:   strlcpy(v, wifiModeDesc[wifiModeIdx], n); break;
    case MENU_STATION:
      if(!*ft8TxCallsign()) strlcpy(v, "not set", n);
      else snprintf(v, n, "%s %s", ft8TxCallsign(), ft8TxGrid());
      break;
    case MENU_PSKR:
      strlcpy(v, pskrEnabled() ? "On" : "Off", n);
      if(pskrEnabled()) r.flags |= V3ROW_GOOD;
      break;
  }
}

bool v3sIsList(uint16_t cmd) { return(v3sIsNav(cmd) || v3sChoiceCount(cmd) || cmd == CMD_STATION); }

int v3sListSize(uint16_t cmd)
{
  if(cmd == CMD_STATION) return(5);
  if(!v3sIsNav(cmd)) return(v3sChoiceCount(cmd));

  int size = 1;
  for(int i = 0; i < v3sNavCount(cmd); i++) size += v3sNavAvailable(cmd, i);
  return(size);
}

int v3sListSel(uint16_t cmd)
{
  if(cmd == CMD_STATION) return(stationEditListSel());
  if(!v3sIsNav(cmd)) return(v3sChoiceIndex(cmd, v3sEditGet(cmd)));

  int idx = cmd == CMD_MENU ? menuIdx : cmd == CMD_SETTINGS ? settingsIdx : calIdx;
  int pos = 0;
  for(int i = 0; i <= idx; i++) pos += v3sNavAvailable(cmd, i);
  return(pos);
}

void v3sListRow(uint16_t cmd, int pos, V3sRow &r)
{
  r.name[0] = r.value[0] = '\0';
  r.icon = VI_BACK;
  r.flags = 0;

  if(cmd == CMD_STATION) { stationEditListRow(pos, r); return; }

  if(!v3sIsNav(cmd))
  {
    uint8_t unused;
    char title[20];
    v3sListHeader(cmd, title, sizeof(title), &unused);
    r.icon = unused;
    v3sChoiceName(cmd, pos, r);
    if(pos == v3sSavedChoice(cmd)) r.flags |= V3ROW_SAVED;
    return;
  }

  if(!pos)
  {
    strlcpy(r.name, "Back", sizeof(r.name));
    if(v3sListSel(cmd) == 0)
      strlcpy(r.value, cmd == CMD_MENU ? "to radio" : "to menu", sizeof(r.value));
    return;
  }

  int idx = -1;
  for(int left = pos; left > 0; left--) do idx++; while(idx < v3sNavCount(cmd) - 1 && !v3sNavAvailable(cmd, idx));

  if(cmd == CMD_MENU)
  {
    strlcpy(r.name, menu[idx], sizeof(r.name));
    r.icon = v3sMenuIcons[idx];
    v3sMenuValue(idx, r);
  }
  else if(cmd == CMD_SETTINGS)
  {
    strlcpy(r.name, settings[idx], sizeof(r.name));
    r.icon = v3sSettingsIcons[idx];
    v3sSettingsValue(idx, r);
  }
  else
  {
    static const char * const names[] = { "PPM correction", "Auto calibrate", "USB offset", "LSB offset" };
    static const uint8_t icons[] = { VI_PENCIL, VI_PLAY, VI_UP, VI_DOWN };
    strlcpy(r.name, names[idx], sizeof(r.name));
    r.icon = icons[idx];
    if(idx == CAL_PPM) v3sPpmText(r.value, sizeof(r.value), ssbPpmCal10);
    else if(idx == CAL_AUTO) strlcpy(r.value, autoCalChoiceName(autoCalChoice()), sizeof(r.value));
    else snprintf(r.value, sizeof(r.value), "%+d Hz", idx == CAL_LSB ? lsbOffsetHz : usbOffsetHz);
  }
}

void v3sListHeader(uint16_t cmd, char *title, size_t size, uint8_t *icon)
{
  const char *t = "";
  *icon = VI_MENU14;
  switch(cmd)
  {
    case CMD_MENU:      t = "Menu"; break;
    case CMD_SETTINGS:  t = "Settings"; *icon = VI_GEAR; break;
    case CMD_CALMENU:   t = "Calibration"; *icon = VI_TARGET; break;
    case CMD_STATION:   t = "Station"; *icon = VI_PERSON; break;
    case CMD_STEP:
      snprintf(title, size, "Step - %s%s", currentMode == FM ? "FM" : isSSB() ? "SSB" : "AM", isSSB() ? " (Hz)" : "");
      *icon = VI_STEPS;
      return;
    case CMD_MODE:      t = menu[MENU_MODE]; *icon = v3sMenuIcons[MENU_MODE]; break;
    case CMD_BAND:      t = menu[MENU_BAND]; *icon = v3sMenuIcons[MENU_BAND]; break;
    case CMD_AGC:       t = menu[MENU_AGC_ATT]; *icon = v3sMenuIcons[MENU_AGC_ATT]; break;
    case CMD_BANDWIDTH: t = menu[MENU_BW]; *icon = v3sMenuIcons[MENU_BW]; break;
    case CMD_FT8VIEW:   t = menu[MENU_FT8VIEW]; *icon = v3sMenuIcons[MENU_FT8VIEW]; break;
    default:
    {
      int idx = cmd == CMD_RDS ? MENU_RDS : cmd == CMD_UTCOFFSET ? MENU_UTCOFFSET :
        cmd == CMD_FM_REGION ? MENU_FM_REGION : cmd == CMD_THEME ? MENU_THEME : cmd == CMD_UI ? MENU_UI :
        cmd == CMD_ZOOM ? MENU_ZOOM : cmd == CMD_SCROLL ? MENU_SCROLL : cmd == CMD_SLEEPMODE ? MENU_SLEEPMODE :
        cmd == CMD_WIFIMODE ? MENU_WIFIMODE : cmd == CMD_PSKR ? MENU_PSKR : -1;
      if(idx >= 0) { t = settings[idx]; *icon = v3sSettingsIcons[idx]; }
    }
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
    case CMD_VOLUME:
      title = "Volume"; n.icon = VI_VOLUME;
      if(isDigitalMode())
      {
        title = "Decoder level"; lo = 36; hi = 63;
        now &= 0xFF;
        if(old & 0x400) old &= 0xFF;
        if(ft8IsSpeakerMuted()) n.note = "speaker muted";
      }
      else { hi = 63; if(muteOn(MUTE_MAIN)) n.note = "muted"; }
      break;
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
