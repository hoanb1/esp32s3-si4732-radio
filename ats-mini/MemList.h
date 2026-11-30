#ifndef MEMLIST_H
#define MEMLIST_H

//
// The memory and preset list as both the LCD and the web page show and change it.
// All of it reads and writes the one store in Presets.h.
//

#include "Presets.h"

// Changes with anything the list shows: a slot, a preset edit, the frequency units
uint32_t memListRevision();

// An unchanged built-in that is also a memory is listed once, as the memory
bool presetShadowed(const Preset &preset);
// Listed built-ins of a category, deleted ones included, in builtinPreset() order
int presetListCount(uint8_t category);
// The builtinPreset() index of one of them, -1 past the end
int presetListAt(uint8_t category, int pos);

// Frequency text in the unit chosen for its band, and that unit's name
void memListFreq(char *out, size_t size, uint32_t freqHz, uint8_t mode, uint8_t band);
const char *memListUnit(uint32_t freqHz, uint8_t band);

// Memory slots. Each change is saved
// dig: the FT8_DIG_* the recall starts, -1: not stored
void memoryPut(int slot, Memory m, const char *name, int8_t stepIdx, int8_t bwIdx, int dig = -1);
// The current station; the slot keeps its name while frequency and mode stay
void memorySaveStation(int slot);
void memoryRename(int slot, const char *name);
void memoryDelete(int slot);

// Built-in presets, by builtinPreset() index. A change becomes a user override
bool presetTune(int idx);      // Recall, with the digital mode of an FT8/FT4 dial
bool presetPreview(int idx);   // Receiver only
// freqHz 0: the current station. An empty name keeps the one it has
bool presetSave(int idx, const char *name, uint32_t freqHz, uint8_t mode, int stepIdx, int bwIdx);
void presetRename(int idx, const char *name);
void presetDelete(int idx);    // presetOverrideReset() brings it back

#endif // MEMLIST_H
