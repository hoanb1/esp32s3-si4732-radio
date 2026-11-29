#include "Common.h"
#include "Presets.h"
#include "Menu.h"
#include "DigitalFreqs.h"
#include "Layout-FT8.h"

const char *const presetCategoryName[PRESET_CATEGORIES] = { "memory", "ft8", "ham", "broadcast", "cal" };

MemoryExtra memoryExtras[MEMORY_COUNT];

// Built-in presets that are not FT8/FT4 dials; name NULL: generated
struct FixedPreset { const char *name; uint32_t freqHz; uint8_t band; uint8_t mode; uint8_t category; };

static const FixedPreset fixedPresets[] =
{
  { NULL,                  7100000, 20, LSB, PRESET_HAM },
  { "VOV GT FM 91.0",     91000000,  0, FM,  PRESET_BROADCAST },
  { "VOV1 FM 100.0",     100000000,  0, FM,  PRESET_BROADCAST },
  { "VOV3 FM 102.7",     102700000,  0, FM,  PRESET_BROADCAST },
  { "BPM/WWV AM 5.000",    CAL_REF_KHZ[0] * 1000UL, 12, AM, PRESET_CALREF },
  { "BPM/WWV AM 10.000",   CAL_REF_KHZ[1] * 1000UL,  9, AM, PRESET_CALREF },
  { "BPM/WWV AM 15.000",   CAL_REF_KHZ[2] * 1000UL,  1, AM, PRESET_CALREF },
};

#define DIAL_ROWS ((int)ITEM_COUNT(DIGITAL_FREQS))

int builtinPresetCount() { return(2 * DIAL_ROWS + (int)ITEM_COUNT(fixedPresets)); }

void builtinPreset(int idx, Preset *p)
{
  p->stepIdx = p->bwIdx = -1;

  if(idx < 2 * DIAL_ROWS)
  {
    // FT8 and FT4 of each band, from the dial table
    int row = idx / 2;
    bool ft4 = (idx & 1) != 0;
    const DigitalFreq &d = DIGITAL_FREQS[row];
    // 160M uses one dial for both and 40M has FT4 below FT8: keep the frequency order
    if(d.ft4Khz < d.ft8Khz) ft4 = !ft4;
    p->freqHz   = ft4 ? d.ft4Khz * 1000UL + d.ft4Bfo : d.ft8Khz * 1000UL;
    p->band     = FT8_FIRST_BAND + row;
    p->mode     = USB;
    p->dig      = ft4 ? FT8_DIG_FT4 : FT8_DIG_FT8;
    p->category = PRESET_FT8;
    presetFormatName(p->name, sizeof(p->name), p->freqHz, p->mode, p->band, p->dig);
    return;
  }

  const FixedPreset &f = fixedPresets[idx - 2 * DIAL_ROWS];
  p->freqHz   = f.freqHz;
  p->band     = f.band;
  p->mode     = f.mode;
  p->dig      = FT8_DIG_OFF;
  p->category = f.category;
  if(f.name) presetCopyName(p->name, sizeof(p->name), f.name);
  else presetFormatName(p->name, sizeof(p->name), f.freqHz, f.mode, f.band, FT8_DIG_OFF);
}

void presetFormatName(char *buf, size_t len, uint32_t freqHz, uint8_t mode, uint8_t band, uint8_t dig)
{
  const char *modeName = dig == FT8_DIG_FT8 ? "FT8" : dig == FT8_DIG_FT4 ? "FT4" :
                         mode < getTotalModes() ? bandModeDesc[mode] : "?";

  if(mode == FM)
  {
    snprintf(buf, len, "FM %lu.%lu", (unsigned long)(freqHz / 1000000), (unsigned long)(freqHz % 1000000 / 100000));
    return;
  }

  // MHz with three decimals, four when the frequency has a half kHz or finer
  char mhz[16];
  unsigned long khz = freqHz / 1000, frac = freqHz % 1000;
  if(frac >= 100) snprintf(mhz, sizeof(mhz), "%lu.%03lu%lu", khz / 1000, khz % 1000, frac / 100);
  else snprintf(mhz, sizeof(mhz), "%lu.%03lu", khz / 1000, khz % 1000);

  // Amateur bands in lower case ("40m"); broadcast bands have no useful short name
  if(band >= FT8_FIRST_BAND && band < FT8_FIRST_BAND + DIAL_ROWS && band < getTotalBands())
  {
    char bandName[8];
    snprintf(bandName, sizeof(bandName), "%s", bands[band].bandName);
    for(char *c = bandName; *c; c++) *c = tolower((unsigned char)*c);
    snprintf(buf, len, "%s %s %s", bandName, modeName, mhz);
  }
  else snprintf(buf, len, "%s %s", modeName, mhz);
}

void presetCopyName(char *dst, size_t len, const char *src)
{
  size_t n = strlen(src);
  if(n >= len)
  {
    n = len - 1;
    while(n && ((uint8_t)src[n] & 0xC0) == 0x80) n--;
  }
  memcpy(dst, src, n);
  dst[n] = '\0';
}

// FNV-1a over the whole record
static uint32_t memoryStamp(const Memory &m)
{
  uint32_t h = 2166136261u;
  const uint8_t *p = (const uint8_t *)&m;
  for(size_t i = 0; i < sizeof(m); i++) h = (h ^ p[i]) * 16777619u;
  return(h);
}

void memorySetExtra(int slot, const char *name, int8_t stepIdx, int8_t bwIdx)
{
  if(slot < 0 || slot >= MEMORY_COUNT) return;
  MemoryExtra &x = memoryExtras[slot];
  memset(&x, 0, sizeof(x));
  x.stamp   = memoryStamp(memories[slot]);
  x.stepIdx = stepIdx;
  x.bwIdx   = bwIdx;
  presetCopyName(x.name, sizeof(x.name), name);
}

void memoryClearExtra(int slot)
{
  if(slot >= 0 && slot < MEMORY_COUNT) memset(&memoryExtras[slot], 0, sizeof(MemoryExtra));
}

const MemoryExtra *memoryExtra(int slot)
{
  if(slot < 0 || slot >= MEMORY_COUNT || !memories[slot].freq) return(NULL);
  return(memoryExtras[slot].stamp == memoryStamp(memories[slot]) ? &memoryExtras[slot] : NULL);
}

void memoryName(int slot, char *buf, size_t len)
{
  if(slot < 0 || slot >= MEMORY_COUNT) { buf[0] = '\0'; return; }
  const MemoryExtra *x = memoryExtra(slot);
  const Memory &m = memories[slot];

  if(x && x->name[0])
    snprintf(buf, len, "%.*s", PRESET_NAME_LEN - 1, x->name);
  else if(m.name[0])
    snprintf(buf, len, "%.*s", (int)sizeof(m.name) - 1, m.name);
  else
    presetFormatName(buf, len, m.freq, m.mode, m.band, FT8_DIG_OFF);
}
