// V3S memory list: the memories and built-in presets of MemList.h, as the web page shows them.
// Included by MenuV3s.inc.
//
// Row 0 picks the category. Turn previews a row, push recalls it (or opens its actions
// while "Edit entries" is on), hold leaves.

static const char *const v3sMemCatName[PRESET_CATEGORIES] =
{
  "Memories", "FT8 - FT4", "Ham calling", "Time standard", "Broadcast VN",
  "VOV MW/SW", "International SW", "VOLMET", "NCDXF beacon", "Coast/Maritime",
};

static uint8_t v3sMemCat = PRESET_MEMORY;
static bool v3sMemOnFilter;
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

static int v3sMemSize()
{
  return(1 + (v3sMemCat == PRESET_MEMORY ? getTotalMemories() : presetListCount(v3sMemCat)));
}

static int v3sMemSel()
{
  if(v3sMemOnFilter || v3sMemSize() < 2) return(0);
  return(1 + (v3sMemCat == PRESET_MEMORY ? memoryIdx : v3sMemPresetPos()));
}

// Receiver on the selected row; a row without a station keeps the one it came from
static void v3sMemPreview()
{
  int sel = v3sMemSel();
  bool tuned = false;

  if(sel && v3sMemCat == PRESET_MEMORY) tuned = tuneToMemory(&memories[memoryIdx]);
  else if(sel) tuned = presetPreview(presetListAt(v3sMemCat, sel - 1));
  if(!tuned) tuneToMemory(&newMemory);
}

static void v3sMemTurn(int enc)
{
  int size = v3sMemSize();
  int pos = ((v3sMemSel() + enc) % size + size) % size;

  v3sMemOnFilter = !pos;
  if(pos && v3sMemCat == PRESET_MEMORY) memoryIdx = pos - 1;
  else if(pos)
  {
    Preset p;
    builtinPreset(presetListAt(v3sMemCat, pos - 1), &p);
    v3sMemId = p.id;
    v3sMemPos = pos - 1;
  }
  v3sMemPreview();
}

static uint8_t v3sMemActPage() { return(v3sMemTarget.preset ? PG_PREACT : PG_MEMACT); }

static void v3sMemOpenActions()
{
  int sel = v3sMemSel();
  if(!sel) return;
  v3sMemTarget.preset = v3sMemCat != PRESET_MEMORY;
  v3sMemTarget.slot = memoryIdx;
  if(v3sMemTarget.preset)
  {
    Preset p;
    builtinPreset(presetListAt(v3sMemCat, sel - 1), &p);
    v3sMemTarget.id = p.id;
    v3sMemId = p.id;
    v3sMemPos = sel - 1;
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

static void v3sMemAction(const V3sItem &it)
{
  int idx = v3sMemTarget.preset ? builtinPresetFind(v3sMemTarget.id) : -1;

  switch(it.act)
  {
    case ACT_MEMSAVE:
      // Only an empty slot is filled without asking
      if(v3sMemTarget.preset || memories[v3sMemTarget.slot].freq) v3sOpenPage(PG_REPOK);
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
      else if(!v3sMemTarget.preset)
      {
        memorySaveStation(v3sMemTarget.slot);
        v3sMemDone("Memory saved", true);
      }
      else if(presetSave(idx, "", 0, 0, -1, -1)) v3sMemDone("Preset saved", true);
      else v3sMemDone("Not allowed here", false);
      break;
    case ACT_MEMCAT:
      v3sMemCat = it.arg;
      v3sMemOnFilter = false;
      v3sMemPos = 0;
      v3sMemId = 0;
      openMemory();
      break;
    case ACT_MEMLEAVE: currentCmd = CMD_NONE; break;
    case ACT_MEMEDIT:
      v3sMemEdit = !v3sMemEdit;
      openMemory();
      break;
  }
}

// Push in the list
static void v3sMemClick()
{
  int sel = v3sMemSel();

  if(!sel)
  {
    v3sEditCancel();
    v3sOpenPage(PG_MEMCAT);
    v3sIdx[PG_MEMCAT] = v3sMemCat;
    return;
  }

  if(v3sMemEdit)
  {
    v3sEditCancel();
    v3sMemOpenActions();
    return;
  }

  bool recalled = v3sMemCat == PRESET_MEMORY ? memories[memoryIdx].freq != 0 :
                  presetTune(presetListAt(v3sMemCat, sel - 1));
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
  v3sMemOnFilter = false;
  currentCmd = CMD_NONE;
}

static void v3sMemRename()
{
  char name[PRESET_NAME_LEN];
  if(!nameEditResult(name, sizeof(name))) { openMemory(); return; }
  if(v3sMemTarget.preset) presetRename(builtinPresetFind(v3sMemTarget.id), name);
  else memoryRename(v3sMemTarget.slot, name);
  v3sMemDone("Renamed", true);
}

static void v3sMemStation(V3sRow &r, uint32_t freqHz, uint8_t mode, uint8_t band, uint8_t dig, int slot)
{
  char freq[16], number[4] = "";
  memListFreq(freq, sizeof(freq), freqHz, mode, band);
  if(slot >= 0) snprintf(number, sizeof(number), "%02d ", slot + 1);
  const char *what = dig == FT8_DIG_FT8 ? "FT8" : dig == FT8_DIG_FT4 ? "FT4" : dig == FT8_DIG_SSTV ? "SSTV" :
                     mode < getTotalModes() ? bandModeDesc[mode] : "?";
  snprintf(r.name, sizeof(r.name), "%s%s %s %s", number, freq, memListUnit(freqHz, band), what);
}

static void v3sMemRow(int pos, V3sRow &r)
{
  if(!pos)
  {
    r.icon = VI_VIEW;
    strlcpy(r.name, "Show", sizeof(r.name));
    strlcpy(r.value, v3sMemCatName[v3sMemCat], sizeof(r.value));
    return;
  }

  r.icon = VI_MEMORY;
  if(v3sMemCat == PRESET_MEMORY)
  {
    int slot = pos - 1;
    const Memory &m = memories[slot];
    if(!m.freq) { snprintf(r.name, sizeof(r.name), "%02d - - - empty", slot + 1); return; }
    v3sMemStation(r, m.freq, m.mode, m.band, FT8_DIG_OFF, slot);
    memoryName(slot, r.value, sizeof(r.value));
    return;
  }

  int idx = presetListAt(v3sMemCat, pos - 1);
  if(idx < 0) return;
  Preset p;
  builtinPreset(idx, &p);
  v3sMemStation(r, p.freqHz, p.mode, p.band, p.dig, -1);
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

void v3sMemStatus(char *right, size_t size, bool *onFilter)
{
  int sel = v3sMemSel();
  *onFilter = !sel;
  right[0] = '\0';
  if(sel) snprintf(right, size, "%d/%d", sel, v3sMemSize() - 1);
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
  else if(page == PG_REPOK) snprintf(title, size, "Replace %s?", what);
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
    int n = 0;
    if(it.arg == PRESET_MEMORY)
    {
      for(int i = 0 ; i < getTotalMemories() ; i++) n += memories[i].freq != 0;
    }
    else n = presetListCount(it.arg);
    snprintf(r.value, sizeof(r.value), "%d", n);
    if(it.arg == v3sMemCat)
    {
      r.icon = VI_CHECK;
      r.flags |= V3ROW_GOOD;
    }
  }
}
