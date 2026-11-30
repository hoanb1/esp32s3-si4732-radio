// V3S memory list: the memories and built-in presets of MemList.h, as the web page shows them.
// Included by MenuV3s.inc.
//
// Rows: Back, the group, the entries, Exit. Turn previews a row, push recalls it.

static const char *const v3sMemCatName[PRESET_CATEGORIES] =
{
  "Memories", "FT8 - FT4", "Ham CW", "Ham Digital", "Ham SSTV/SSB", "Time standard", "Broadcast VN",
  "VOV MW/SW", "International SW", "VOLMET", "NCDXF beacon", "Coast/Maritime",
};

static uint8_t v3sMemCat = PRESET_MEMORY;
enum { MEM_BACK, MEM_FILTER, MEM_ENTRY, MEM_EXIT };
static int8_t v3sMemCursor = MEM_ENTRY;
static uint16_t v3sMemId;      // selected preset
static int v3sMemPos;          // and its place, used when it is no longer listed

// The row the actions page works on, noted when the page opens
static struct { bool preset; int slot; uint16_t id; } v3sMemTarget;

// Place of the selected preset in its category
static int v3sMemPresetPos()
{
  int count = presetListCount(v3sMemCat);
  for(int i = 0 ; i < count ; i++)
  {
    Preset p;
    builtinPreset(presetListAt(v3sMemCat, i), &p);
    if(p.id == v3sMemId) return(i);
  }
  return(constrain(v3sMemPos, 0, max(0, count - 1)));
}

static int v3sMemCount()
{
  return(v3sMemCat == PRESET_MEMORY ? getTotalMemories() : presetListCount(v3sMemCat));
}

// Stations in a group: the filled memories, or the presets of a category
static int v3sMemGroupCount(uint8_t cat)
{
  if(cat != PRESET_MEMORY) return(presetListCount(cat));
  int n = 0;
  for(int i = 0 ; i < getTotalMemories() ; i++) n += memories[i].freq != 0;
  return(n);
}

static int v3sMemSize() { return(v3sMemCount() + 3); }

static bool v3sGroupShown(uint8_t cat) { return(cat == PRESET_MEMORY || !(v3sMemHidden & (1 << cat))); }

// How far an entry is from the station on air; mode and decoder break a tie
static uint32_t v3sMemDistance(uint32_t hz, uint32_t freqHz, uint8_t mode, uint8_t dig)
{
  uint32_t diff = hz > freqHz ? hz - freqHz : freqHz - hz;
  return(diff * 4 + (mode != currentMode) * 2 + (dig != ft8GetDigitalMode()));
}

// Put the cursor of the group on the entry nearest the current frequency
static void v3sMemNearest()
{
  uint32_t hz = freqToHz(currentFrequency, currentMode) + currentBFO;
  uint32_t best = UINT32_MAX;

  if(v3sMemCat == PRESET_MEMORY)
  {
    for(int i = 0 ; i < getTotalMemories() ; i++)
    {
      const Memory &m = memories[i];
      if(!m.freq) continue;
      uint32_t d = v3sMemDistance(hz, m.freq, m.mode, ft8GetDigitalMode());
      if(d < best) { best = d; memoryIdx = i; }
    }
    return;
  }

  v3sMemPos = 0;
  v3sMemId = 0;
  int count = presetListCount(v3sMemCat);
  for(int i = 0 ; i < count ; i++)
  {
    Preset p;
    builtinPreset(presetListAt(v3sMemCat, i), &p);
    if(p.flags & PRESET_DELETED) continue;
    uint32_t d = v3sMemDistance(hz, p.freqHz, p.mode, p.dig);
    if(d < best) { best = d; v3sMemPos = i; v3sMemId = p.id; }
  }
}

// The Groups page lists the shown groups, then the edit switch
static int v3sGroupRows()
{
  int n = 1;
  for(int i = 0 ; i < PRESET_CATEGORIES ; i++) n += v3sGroupShown(i);
  return(n);
}

// Item of one of those rows, and the row of a group
static int v3sGroupAt(int row)
{
  for(int i = 0 ; i < PRESET_CATEGORIES ; i++)
    if(v3sGroupShown(i) && !row--) return(i);
  return(PRESET_CATEGORIES);
}

static int v3sGroupRow(uint8_t cat)
{
  int row = 0;
  for(int i = 0 ; i < cat ; i++) row += v3sGroupShown(i);
  return(row);
}

// Settings: show or hide a group; the memories cannot be hidden
static void v3sGroupToggle(uint8_t cat)
{
  if(cat == PRESET_MEMORY) { v3sNote("always shown", false); return; }
  v3sMemHidden ^= 1 << cat;
  if(v3sMemCat == cat && !v3sGroupShown(cat))
  {
    v3sMemCat = PRESET_MEMORY;
    v3sMemCursor = MEM_ENTRY;
  }
  prefsRequestSave(SAVE_ALL);
}

static void v3sGroupShowValue(uint8_t cat, V3sRow &r)
{
  bool shown = v3sGroupShown(cat);
  strlcpy(r.value, cat == PRESET_MEMORY ? "always shown" : shown ? "Shown" : "Hidden", sizeof(r.value));
  if(cat == PRESET_MEMORY || !shown) r.flags |= V3ROW_OFF;
  else r.flags |= V3ROW_GOOD;
}

static int v3sMemSel()
{
  if(v3sMemCursor == MEM_BACK) return(0);
  if(v3sMemCursor == MEM_EXIT) return(v3sMemSize() - 1);
  if(v3sMemCursor == MEM_FILTER || !v3sMemCount()) return(1);
  return(2 + (v3sMemCat == PRESET_MEMORY ? memoryIdx : v3sMemPresetPos()));
}

// The selected entry, -1 when the cursor is on another row
static int v3sMemEntry() { return(v3sMemSel() >= 2 && v3sMemCursor == MEM_ENTRY ? v3sMemSel() - 2 : -1); }

// Receiver on the selected row; a row without a station keeps the one it came from
static void v3sMemPreview()
{
  int entry = v3sMemEntry();
  bool tuned = false;

  if(entry >= 0 && v3sMemCat == PRESET_MEMORY) tuned = tuneToMemory(&memories[memoryIdx]);
  else if(entry >= 0) tuned = presetPreview(presetListAt(v3sMemCat, entry));
  // Back on the station the list was opened on, with its filter (a CW preset narrows it)
  if(!tuned) tuneToMemory(&newMemory, v3sSnap.bands[newMemory.band].bandwidthIdx);
}

static void v3sMemTurn(int enc)
{
  int size = v3sMemSize();
  int pos = ((v3sMemSel() + enc) % size + size) % size;

  v3sMemCursor = !pos ? MEM_BACK : pos == 1 ? MEM_FILTER : pos == size - 1 ? MEM_EXIT : MEM_ENTRY;
  if(v3sMemCursor == MEM_ENTRY && v3sMemCat == PRESET_MEMORY) memoryIdx = pos - 2;
  else if(v3sMemCursor == MEM_ENTRY)
  {
    Preset p;
    builtinPreset(presetListAt(v3sMemCat, pos - 2), &p);
    v3sMemId = p.id;
    v3sMemPos = pos - 2;
  }
  v3sMemPreview();
}

static uint8_t v3sMemActPage() { return(v3sMemTarget.preset ? PG_PREACT : PG_MEMACT); }

static void v3sMemOpenActions()
{
  int entry = v3sMemEntry();
  if(entry < 0) return;
  v3sMemTarget.preset = v3sMemCat != PRESET_MEMORY;
  v3sMemTarget.slot = memoryIdx;
  if(v3sMemTarget.preset)
  {
    Preset p;
    builtinPreset(presetListAt(v3sMemCat, entry), &p);
    v3sMemTarget.id = p.id;
    v3sMemId = p.id;
    v3sMemPos = entry;
  }
  v3sOpenPage(v3sMemActPage());
}

// The target preset; false when it is gone
static bool v3sMemTargetPreset(Preset &p)
{
  int idx = builtinPresetFind(v3sMemTarget.id);
  if(idx < 0) return(false);
  builtinPreset(idx, &p);
  return(true);
}

static void v3sMemTargetName(char *out, size_t size)
{
  out[0] = '\0';
  if(v3sMemTarget.preset)
  {
    Preset p;
    if(v3sMemTargetPreset(p)) strlcpy(out, p.name, size);
  }
  else if(memories[v3sMemTarget.slot].freq) memoryName(v3sMemTarget.slot, out, size);
}

// Why an action cannot be used on the target, nullptr if it can
static const char *v3sMemOff(uint8_t act)
{
  if(act != ACT_MEMSAVE && act != ACT_MEMREN && act != ACT_MEMDEL && act != ACT_MEMRST) return(nullptr);
  if(!v3sMemTarget.preset)
    return(act != ACT_MEMSAVE && !memories[v3sMemTarget.slot].freq ? "empty" : nullptr);

  Preset p;
  if(!v3sMemTargetPreset(p)) return("gone");
  if(act == ACT_MEMRST) return(p.flags ? nullptr : "unchanged");
  return((p.flags & PRESET_DELETED) ? "deleted" : nullptr);
}

// Back to the list after an action
static void v3sMemDone(const char *msg, bool good)
{
  openMemory();
  v3sNote(msg, good);
}

// The memory holding the station on air, -1 if none
static int v3sMemFind()
{
  uint32_t freq = freqToHz(currentFrequency, currentMode) + currentBFO;
  for(int i = 0 ; i < getTotalMemories() ; i++)
    if(memories[i].freq == freq && memories[i].mode == currentMode) return(i);
  return(-1);
}

// Note naming the memory that already holds the current station, nullptr if none
static const char *v3sMemDuplicate()
{
  static char msg[32];
  int slot = v3sMemFind();
  if(slot < 0) return(nullptr);
  snprintf(msg, sizeof(msg), "Already saved in slot %d", slot + 1);
  return(msg);
}

// Scan list actions: the name typed for a station that is not saved yet
static char v3sScanName[PRESET_NAME_LEN];

// Back to the scan list after saving or renaming
static void v3sScanDoneWith(const char *msg)
{
  currentCmd = CMD_SCAN;
  v3sNote(msg, true);
}

static void v3sScanStore()
{
  int slot = v3sMemTarget.slot;
  memorySaveStation(slot);
  if(v3sScanName[0]) memoryRename(slot, v3sScanName);
  char msg[24];
  snprintf(msg, sizeof(msg), "Saved to memory %02d", slot + 1);
  v3sScanDoneWith(msg);
}

// The slot page starts on the first empty memory
static void v3sScanPickSlot()
{
  int slot = 0;
  while(slot < getTotalMemories() - 1 && memories[slot].freq) slot++;
  v3sOpenPage(PG_SCANSLOT);
  v3sIdx[PG_SCANSLOT] = slot;
}

// A saved station is renamed in place, a new one is named before its slot is picked
static void v3sScanNameStart()
{
  char name[PRESET_NAME_LEN];
  int slot = v3sMemFind();
  if(slot >= 0) memoryName(slot, name, sizeof(name));
  else presetFormatName(name, sizeof(name), freqToHz(currentFrequency, currentMode) + currentBFO,
                        currentMode, bandIdx, ft8GetDigitalMode());
  nameEditStart(name);
  currentCmd = CMD_RENAME;
}

static void v3sScanNamed()
{
  char name[PRESET_NAME_LEN];
  bool changed = nameEditResult(name, sizeof(name));
  int slot = v3sMemFind();
  if(slot >= 0)
  {
    if(!changed) { currentCmd = CMD_SCAN; return; }
    memoryRename(slot, name);
    v3sScanDoneWith("Renamed");
    return;
  }
  strlcpy(v3sScanName, changed ? name : "", sizeof(v3sScanName));
  v3sScanPickSlot();
}

static void v3sMemAction(const V3sItem &it)
{
  int idx = v3sMemTarget.preset ? builtinPresetFind(v3sMemTarget.id) : -1;

  switch(it.act)
  {
    case ACT_MEMSAVE:
      // Only an empty slot is filled without asking
      if(v3sMemTarget.preset || memories[v3sMemTarget.slot].freq) v3sOpenPage(PG_REPOK);
      else if(const char *dup = v3sMemDuplicate()) v3sNote(dup, false);
      else
      {
        memorySaveStation(v3sMemTarget.slot);
        v3sMemDone("Memory saved", true);
      }
      break;
    case ACT_MEMDEL: v3sOpenPage(PG_DELOK); break;
    case ACT_MEMRST: v3sOpenPage(PG_RSTOK); break;
    case ACT_MEMREN:
    {
      char name[PRESET_NAME_LEN];
      v3sMemTargetName(name, sizeof(name));
      nameEditStart(name);
      currentCmd = CMD_RENAME;
      break;
    }
    case ACT_MEMCONFIRM:
      if(it.arg == ACT_MEMDEL)
      {
        if(v3sMemTarget.preset) presetDelete(idx); else memoryDelete(v3sMemTarget.slot);
        v3sMemDone("Deleted", false);
      }
      else if(it.arg == ACT_MEMRST)
      {
        presetOverrideReset(v3sMemTarget.id);
        v3sMemDone("Default restored", true);
      }
      else if(it.arg == ACT_SCANSLOT) v3sScanStore();
      else if(!v3sMemTarget.preset)
      {
        memorySaveStation(v3sMemTarget.slot);
        v3sMemDone("Memory saved", true);
      }
      else if(presetSave(idx, "", 0, 0, -1)) v3sMemDone("Preset saved", true);
      else v3sMemDone("Not allowed here", false);
      break;
    case ACT_SCANSAVE:
      v3sScanName[0] = '\0';
      v3sScanPickSlot();
      break;
    case ACT_SCANNAME: v3sScanNameStart(); break;
    case ACT_SCANSLOT:
      v3sMemTarget.preset = false;
      v3sMemTarget.slot = it.arg;
      // Only an empty slot is filled without asking
      if(memories[it.arg].freq) v3sOpenPage(PG_SCANREP);
      else if(const char *dup = v3sMemDuplicate()) v3sNote(dup, false);
      else v3sScanStore();
      break;
    case ACT_SCANCLOSE: currentCmd = CMD_SCAN; break;
    case ACT_MEMCAT:
      v3sMemCat = it.arg;
      v3sMemCursor = MEM_ENTRY;
      v3sMemNearest();
      openMemory();
      break;
    case ACT_MEMEDIT:
      v3sMemEdit = !v3sMemEdit;
      openMemory();
      break;
  }
}

static void v3sMemHold();

// Push in the list
static void v3sMemClick()
{
  // Back and Exit both lead to the main screen: the list is one level deep
  if(v3sMemCursor == MEM_BACK || v3sMemCursor == MEM_EXIT) { v3sMemHold(); return; }

  int entry = v3sMemEntry();

  if(entry < 0)
  {
    v3sEditCancel();
    v3sOpenPage(PG_MEMCAT);
    v3sIdx[PG_MEMCAT] = v3sGroupRow(v3sMemCat);
    return;
  }

  if(v3sMemEdit)
  {
    v3sEditCancel();
    v3sMemOpenActions();
    return;
  }

  bool recalled = v3sMemCat == PRESET_MEMORY ? memories[memoryIdx].freq != 0 :
                  presetTune(presetListAt(v3sMemCat, entry));
  if(recalled)
  {
    v3sEdit.cmd = CMD_NONE;
    currentCmd = CMD_NONE;
    prefsRequestSave(SAVE_ALL);
  }
  else
  {
    v3sEditCancel();
    v3sMemOpenActions();
  }
}

// Hold in the list: back, leaving the memory
static void v3sMemHold()
{
  v3sEditCancel();
  v3sMemCursor = MEM_ENTRY;
  currentCmd = CMD_NONE;
}

static void v3sMemRename()
{
  if(v3sPage == PG_SCANACT) { v3sScanNamed(); return; }
  char name[PRESET_NAME_LEN];
  if(!nameEditResult(name, sizeof(name))) { openMemory(); return; }
  if(v3sMemTarget.preset) presetRename(builtinPresetFind(v3sMemTarget.id), name);
  else memoryRename(v3sMemTarget.slot, name);
  v3sMemDone("Renamed", true);
}

static void v3sMemStation(V3sRow &r, uint32_t freqHz, uint8_t mode, uint8_t band, uint8_t dig, int bwIdx, int slot)
{
  char freq[16], number[4] = "";
  memListFreq(freq, sizeof(freq), freqHz, mode, band);
  if(slot >= 0) snprintf(number, sizeof(number), "%02d ", slot + 1);
  const char *what = dig == FT8_DIG_FT8 ? "FT8" : dig == FT8_DIG_FT4 ? "FT4" : dig == FT8_DIG_SSTV ? "SSTV" :
                     dig == FT8_DIG_CW ? "CW" : dig == FT8_DIG_RTTY ? "RTTY" :
                     dig == FT8_DIG_NAVTEX ? "NAVTEX" : dig == FT8_DIG_WEFAX ? "WEFAX" :
                     mode == USB && !bwIdx ? "CW" : mode < getTotalModes() ? bandModeDesc[mode] : "?";
  snprintf(r.name, sizeof(r.name), "%s%s %s %s", number, freq, memListUnit(freqHz, band), what);
}

// One memory slot: station and name, or empty
static void v3sMemSlotRow(int slot, V3sRow &r)
{
  const Memory &m = memories[slot];
  r.icon = VI_MEMORY;
  if(!m.freq) { snprintf(r.name, sizeof(r.name), "%02d - - - empty", slot + 1); return; }
  const MemoryExtra *x = memoryExtra(slot);
  v3sMemStation(r, m.freq, m.mode, m.band, x && x->dig ? x->dig - 1 : FT8_DIG_OFF, x ? x->bwIdx : -1, slot);
  memoryName(slot, r.value, sizeof(r.value));
}

static void v3sMemRow(int pos, V3sRow &r)
{
  if(!pos)
  {
    // The group listed below: a push opens the group list
    r.icon = v3sMemCatItems[v3sMemCat].icon;
    strlcpy(r.name, v3sMemCatName[v3sMemCat], sizeof(r.name));
    snprintf(r.value, sizeof(r.value), "%d  >", v3sMemGroupCount(v3sMemCat));
    return;
  }

  r.icon = VI_MEMORY;
  if(v3sMemCat == PRESET_MEMORY) { v3sMemSlotRow(pos - 1, r); return; }

  int idx = presetListAt(v3sMemCat, pos - 1);
  if(idx < 0) return;
  Preset p;
  builtinPreset(idx, &p);
  v3sMemStation(r, p.freqHz, p.mode, p.band, p.dig, p.bwIdx, -1);
  if(p.flags & PRESET_DELETED)
  {
    r.icon = VI_CLEAR;
    r.flags |= V3ROW_OFF;
    strlcpy(r.value, "deleted", sizeof(r.value));
    return;
  }
  if(p.flags & PRESET_EDITED) r.flags |= V3ROW_EDITED;
  strlcpy(r.value, p.name, sizeof(r.value));
}

const char *v3sMemStatus(char *right, size_t size)
{
  int entry = v3sMemEntry();
  right[0] = '\0';
  if(entry >= 0) snprintf(right, size, "%d/%d", entry + 1, v3sMemCount());
  if(v3sMemCursor == MEM_BACK) return("back");
  if(v3sMemCursor == MEM_EXIT) return("exit");
  if(entry < 0) return("groups");
  return(v3sMemEdit ? "edit" : "recall");
}

// Title of the action and confirmation pages, false for the other pages
static bool v3sMemTitle(uint8_t page, char *title, size_t size)
{
  char what[12];
  if(v3sMemTarget.preset) strlcpy(what, "preset", sizeof(what));
  else snprintf(what, sizeof(what), "memory %02d", v3sMemTarget.slot + 1);

  if(page == PG_MEMACT || page == PG_PREACT)
  {
    what[0] = toupper(what[0]);
    strlcpy(title, what, size);
  }
  else if(page == PG_DELOK) snprintf(title, size, "Delete %s?", what);
  else if(page == PG_REPOK || page == PG_SCANREP) snprintf(title, size, "Replace %s?", what);
  else if(page == PG_SCANACT)
  {
    // The station on air
    uint32_t hz = freqToHz(currentFrequency, currentMode) + currentBFO;
    char freq[16];
    memListFreq(freq, sizeof(freq), hz, currentMode, bandIdx);
    snprintf(title, size, "%s %s", freq, memListUnit(hz, bandIdx));
  }
  else if(page == PG_RSTOK) snprintf(title, size, "Restore %s?", what);
  else return(false);
  return(true);
}

static void v3sMemItemValue(const V3sItem &it, V3sRow &r)
{
  if(it.act == ACT_MEMCONFIRM) v3sMemTargetName(r.value, sizeof(r.value));
  else if(it.act == ACT_MEMEDIT) strlcpy(r.value, v3sMemEdit ? "On" : "Off", sizeof(r.value));
  else if(it.act == ACT_MEMCAT)
  {
    snprintf(r.value, sizeof(r.value), "%d", v3sMemGroupCount(it.arg));
    if(it.arg == v3sMemCat)
    {
      r.icon = VI_CHECK;
      r.flags |= V3ROW_GOOD;
    }
  }
}
