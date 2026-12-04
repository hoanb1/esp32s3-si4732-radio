#ifndef PRESETS_H
#define PRESETS_H

//
// The one list of tuning presets: the built-in table below and the user's memories.
// The built-in table is the default layer and is never written. A user's edit or
// delete of a built-in is kept in NVS as an override (the user layer), keyed by the
// row's id, so firmware updates and schedule imports leave it alone.
// A memory keeps its 16 byte NVS record (older firmware reads it unchanged); the long
// name, step and bandwidth sit in a second record that is ignored once the slot changes.
//

#include "Common.h"
#include "Menu.h"   // MEMORY_COUNT

#define PRESET_NAME_LEN 32   // Bytes, with the final zero

enum PresetCategory
{
  PRESET_MEMORY, PRESET_FT8, PRESET_HAM_CW, PRESET_HAM_DIG, PRESET_HAM_SSB, PRESET_TIME,
  PRESET_FM_VN, PRESET_VOV, PRESET_SWBC, PRESET_VOLMET, PRESET_BEACON, PRESET_COAST, PRESET_WEFAX, PRESET_CATEGORIES
};

#define PRESET_EDITED   1    // Override flags
#define PRESET_DELETED  2

struct Preset
{
  char     name[PRESET_NAME_LEN];
  uint32_t freqHz;
  uint8_t  band;
  uint8_t  mode;       // FM, LSB, USB, AM
  uint8_t  dig;        // FT8_DIG_*
  int8_t   bwIdx;      // -1: keep the band's
  uint8_t  category;   // PresetCategory
  uint16_t id;         // Built-ins only: stable across firmware versions
  uint8_t  flags;      // Built-ins only: PRESET_EDITED, PRESET_DELETED
  const char *note;    // Built-ins only: schedule or caution, may be NULL
};

// User override of a built-in (NVS "presets" / "P<id>")
struct __attribute__((packed)) PresetOverride
{
  uint8_t  flags;
  uint8_t  mode;
  int8_t   unusedStep;  // Was the tuning step: kept for the record layout
  int8_t   bwIdx;
  uint32_t freqHz;
  char     name[PRESET_NAME_LEN];
};

// Second record of a memory slot (NVS "memories" / "MemX-N")
struct __attribute__((packed)) MemoryExtra
{
  uint32_t stamp;      // Hash of the Memory it belongs to
  int8_t   unusedStep;  // Was the tuning step: kept for the record layout
  int8_t   bwIdx;
  char     name[PRESET_NAME_LEN];
  uint8_t  dig;        // FT8_DIG_* + 1, 0: not stored. Last: older records end before it
};

// Auto Cal choices (BPM, WWV)
static constexpr uint16_t CAL_REF_KHZ[] = { 5000, 10000, 15000 };

extern const char *const presetCategoryName[PRESET_CATEGORIES];

int  builtinPresetCount();
// Built-ins come sorted by category, then frequency. Overrides are applied
void builtinPreset(int idx, Preset *preset);
// Index of the built-in with this id, -1 when there is none
int  builtinPresetFind(uint16_t id);
// The band a preset on this frequency tunes in
uint8_t presetBand(uint32_t freqHz, uint8_t mode, uint8_t category);

// The user layer. Setting and resetting also write NVS
void presetOverrideSet(uint16_t id, const PresetOverride &o);
void presetOverrideReset(uint16_t id);
void presetOverrideResetAll();
void presetOverridesLoad();
// Mixes every override in effect into h (FNV-1a)
uint32_t presetOverridesHash(uint32_t h);

// "40m FT8 7.074", "20m USB 14.200", "FM 99.9"
void presetFormatName(char *buf, size_t len, uint32_t freqHz, uint8_t mode, uint8_t band, uint8_t dig);

extern MemoryExtra memoryExtras[];

// Call after memories[slot] holds its new value
void memorySetExtra(int slot, const char *name, int8_t bwIdx, int dig = -1);
void memoryClearExtra(int slot);
// The extra record of the slot, NULL when it has none
const MemoryExtra *memoryExtra(int slot);
// Long name, else the short one, else a generated one
void memoryName(int slot, char *buf, size_t len);
// Copy a name without cutting a UTF-8 character in half
void presetCopyName(char *dst, size_t len, const char *src);

#endif // PRESETS_H
