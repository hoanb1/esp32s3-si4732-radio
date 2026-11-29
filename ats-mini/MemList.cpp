#include "Common.h"
#include "MemList.h"
#include "Storage.h"
#include "Utils.h"
#include "Menu.h"
#include "Layout-FT8.h"
#include "FreqUnit.h"
#include "Json.h"

static uint32_t hashBytes(uint32_t h, const void *data, size_t len)
{
  const uint8_t *p = (const uint8_t *)data;
  for(size_t i = 0; i < len; i++) h = (h ^ p[i]) * 16777619u;
  return(h);
}

uint32_t memListRevision()
{
  uint32_t h = hashBytes(2166136261u, memories, getTotalMemories() * sizeof(Memory));
  h = hashBytes(h, memoryExtras, getTotalMemories() * sizeof(MemoryExtra));
  uint64_t units = freqUnits;
  h = hashBytes(h, &units, sizeof(units));
  return(presetOverridesHash(h));
}

bool presetShadowed(const Preset &p)
{
  if(p.flags) return(false);
  for(int i = 0; i < getTotalMemories(); i++)
  {
    if(memories[i].freq != p.freqHz || memories[i].mode != p.mode) continue;
    char name[PRESET_NAME_LEN];
    memoryName(i, name, sizeof(name));
    if(!strcmp(name, p.name)) return(true);
  }
  return(false);
}

int presetListCount(uint8_t category)
{
  Preset p;
  int n = 0;
  for(int i = 0; i < builtinPresetCount(); i++)
  {
    builtinPreset(i, &p);
    if(p.category == category && !presetShadowed(p)) n++;
  }
  return(n);
}

int presetListAt(uint8_t category, int pos)
{
  Preset p;
  for(int i = 0; i < builtinPresetCount(); i++)
  {
    builtinPreset(i, &p);
    if(p.category == category && !presetShadowed(p) && !pos--) return(i);
  }
  return(-1);
}

void memListFreq(char *out, size_t size, uint32_t freqHz, uint8_t mode, uint8_t band)
{
  if(band >= getTotalBands()) band = 1;
  bool mhz = freqUnitIsMhz(band, freqHz / 1000);
  freqUnitFormat(out, size, freqHz, mode == FM, mhz);
  // Keep half-kHz channels such as 7047.5
  uint32_t rest = freqHz % 1000;
  if(mode == FM || !rest) return;
  char sub[4];
  snprintf(sub, sizeof(sub), "%03lu", (unsigned long)rest);
  for(int i = 2; i > 0 && sub[i] == '0'; i--) sub[i] = '\0';
  size_t len = strlen(out);
  snprintf(out + len, size - len, "%c%s", mhz ? ' ' : '.', sub);
}

const char *memListUnit(uint32_t freqHz, uint8_t band)
{
  if(band >= getTotalBands()) band = 1;
  return(freqUnitIsMhz(band, freqHz / 1000) ? "MHz" : "kHz");
}

void memoryPut(int slot, Memory m, const char *name, int8_t stepIdx, int8_t bwIdx)
{
  if(slot < 0 || slot >= getTotalMemories()) return;
  char longName[PRESET_NAME_LEN];
  presetCopyName(longName, sizeof(longName), name);
  jsonBlank(longName);
  presetCopyName(m.name, sizeof(m.name), longName);
  memories[slot] = m;
  memorySetExtra(slot, longName, stepIdx, bwIdx);
  prefsRequestSave(SAVE_MEMORIES, true);
}

void memorySaveStation(int slot)
{
  if(slot < 0 || slot >= getTotalMemories()) return;
  Memory m = {};
  m.freq = freqToHz(currentFrequency, currentMode) + currentBFO;
  m.band = bandIdx;
  m.mode = currentMode;
  char name[PRESET_NAME_LEN];
  if(memories[slot].freq == m.freq && memories[slot].mode == m.mode)
    memoryName(slot, name, sizeof(name));
  else
    presetFormatName(name, sizeof(name), m.freq, m.mode, m.band, ft8GetDigitalMode());
  memoryPut(slot, m, name, bands[bandIdx].currentStepIdx, bands[bandIdx].bandwidthIdx);
}

void memoryRename(int slot, const char *name)
{
  if(slot < 0 || slot >= getTotalMemories() || !memories[slot].freq || !name[0]) return;
  const MemoryExtra *x = memoryExtra(slot);
  int8_t stepIdx = x ? x->stepIdx : -1;
  int8_t bwIdx = x ? x->bwIdx : -1;
  memoryPut(slot, memories[slot], name, stepIdx, bwIdx);
}

void memoryDelete(int slot)
{
  if(slot < 0 || slot >= getTotalMemories()) return;
  memories[slot].freq = 0;
  memories[slot].name[0] = '\0';
  memoryClearExtra(slot);
  prefsRequestSave(SAVE_MEMORIES, true);
}

static bool presetRecall(int idx, bool digital)
{
  if(idx < 0 || idx >= builtinPresetCount()) return(false);
  Preset p;
  builtinPreset(idx, &p);
  if(p.flags & PRESET_DELETED) return(false);
  bool textDig = false;
#if defined(BOARD_V3S)
  textDig = ft8IsTextDig(p.dig);     // Tuned as stored, then the decoder starts
#endif
  // An unedited FT8/FT4 dial also starts its decoder
  if(digital && p.dig != FT8_DIG_OFF && !textDig && p.stepIdx < 0 && p.bwIdx < 0)
  {
    ft8TuneBandDigitalFreq(p.band, p.dig);
    return(true);
  }
  Memory m = {};
  m.freq = p.freqHz;
  m.band = p.band;
  m.mode = p.mode;
  int bwIdx = p.bwIdx;
  // A voice preset does not keep the CW filter the band was left on
  if(bwIdx < 0 && (p.mode == LSB || p.mode == USB) && !bands[p.band].bandwidthIdx)
    bwIdx = getDefaultBwIdx(p.mode);
  bool ok = tuneToMemory(&m, p.stepIdx, bwIdx);
#if defined(BOARD_V3S)
  if(ok && digital && textDig) ft8StartTextMode(p.dig);
#endif
  return(ok);
}

bool presetTune(int idx) { return(presetRecall(idx, true)); }
bool presetPreview(int idx) { return(presetRecall(idx, false)); }

static void presetStore(const Preset &p, uint8_t flags, const char *name,
                        uint32_t freqHz, uint8_t mode, int stepIdx, int bwIdx)
{
  PresetOverride o = {};
  o.flags   = flags;
  o.mode    = mode;
  o.stepIdx = stepIdx;
  o.bwIdx   = bwIdx;
  o.freqHz  = freqHz;
  char longName[PRESET_NAME_LEN];
  presetCopyName(longName, sizeof(longName), name);
  jsonBlank(longName);
  memcpy(o.name, longName, sizeof(o.name));
  presetOverrideSet(p.id, o);
}

bool presetSave(int idx, const char *name, uint32_t freqHz, uint8_t mode, int stepIdx, int bwIdx)
{
  if(idx < 0 || idx >= builtinPresetCount()) return(false);
  Preset p;
  builtinPreset(idx, &p);
  if(!freqHz)
  {
    freqHz  = freqToHz(currentFrequency, currentMode) + currentBFO;
    mode    = currentMode;
    stepIdx = bands[bandIdx].currentStepIdx;
    bwIdx   = bands[bandIdx].bandwidthIdx;
  }
  if(!freqHz || mode >= getTotalModes()) return(false);
  Memory m = {};
  m.freq = freqHz;
  m.mode = mode;
  m.band = presetBand(freqHz, mode, p.category);
  if(!isMemoryInBand(&bands[m.band], &m)) return(false);
  presetStore(p, PRESET_EDITED, name[0] ? name : p.name, freqHz, mode, stepIdx, bwIdx);
  return(true);
}

void presetRename(int idx, const char *name)
{
  if(idx < 0 || idx >= builtinPresetCount() || !name[0]) return;
  Preset p;
  builtinPreset(idx, &p);
  if(p.flags & PRESET_DELETED) return;
  presetStore(p, PRESET_EDITED, name, p.freqHz, p.mode, p.stepIdx, p.bwIdx);
}

void presetDelete(int idx)
{
  if(idx < 0 || idx >= builtinPresetCount()) return;
  Preset p;
  builtinPreset(idx, &p);
  presetStore(p, p.flags | PRESET_DELETED, p.name, p.freqHz, p.mode, p.stepIdx, p.bwIdx);
}
