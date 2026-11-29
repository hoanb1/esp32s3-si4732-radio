#ifndef PRESETS_H
#define PRESETS_H

//
// The one list of tuning presets: the built-in table below and the user's memories.
// A memory keeps its 16 byte NVS record (older firmware reads it unchanged); the long
// name, step and bandwidth sit in a second record that is ignored once the slot changes.
//

#include "Common.h"
#include "Menu.h"   // MEMORY_COUNT

#define PRESET_NAME_LEN 32   // Bytes, with the final zero

enum PresetCategory { PRESET_MEMORY, PRESET_FT8, PRESET_HAM, PRESET_BROADCAST, PRESET_CALREF, PRESET_CATEGORIES };

struct Preset
{
  char     name[PRESET_NAME_LEN];
  uint32_t freqHz;
  uint8_t  band;
  uint8_t  mode;       // FM, LSB, USB, AM
  uint8_t  dig;        // FT8_DIG_*
  int8_t   stepIdx;    // -1: keep the band's
  int8_t   bwIdx;      // -1: keep the band's
  uint8_t  category;   // PresetCategory
};

// Second record of a memory slot (NVS "memories" / "MemX-N")
struct __attribute__((packed)) MemoryExtra
{
  uint32_t stamp;      // Hash of the Memory it belongs to
  int8_t   stepIdx;
  int8_t   bwIdx;
  char     name[PRESET_NAME_LEN];
};

// Standard time and frequency stations (BPM, WWV), also the Auto Cal choices
static constexpr uint16_t CAL_REF_KHZ[] = { 5000, 10000, 15000 };

extern const char *const presetCategoryName[PRESET_CATEGORIES];

int  builtinPresetCount();
// Built-ins come sorted by category, then frequency
void builtinPreset(int idx, Preset *preset);

// "40m FT8 7.074", "20m USB 14.200", "FM 99.9"
void presetFormatName(char *buf, size_t len, uint32_t freqHz, uint8_t mode, uint8_t band, uint8_t dig);

extern MemoryExtra memoryExtras[];

// Call after memories[slot] holds its new value
void memorySetExtra(int slot, const char *name, int8_t stepIdx, int8_t bwIdx);
void memoryClearExtra(int slot);
// The extra record of the slot, NULL when it has none
const MemoryExtra *memoryExtra(int slot);
// Long name, else the short one, else a generated one
void memoryName(int slot, char *buf, size_t len);
// Copy a name without cutting a UTF-8 character in half
void presetCopyName(char *dst, size_t len, const char *src);

#endif // PRESETS_H
