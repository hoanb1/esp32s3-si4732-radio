#include "StationEdit.h"
#include "Common.h"
#include "Themes.h"
#include "Ft8Tx.h"
#include "PskReporter.h"
#include "Menu.h"
#include "MenuScreen.h"
#include "V3sUi.h"
#include "Presets.h"

#define END_CH   '~'     // picker entry that ends the text; everything from it on is not saved
#define WINDOW   18      // characters shown per row
#define CELL_W   12

enum { F_CALL, F_GRID, F_ANT, F_COUNT };

static const char *const fieldName[F_COUNT] = {"Call", "Grid", "Antenna"};
static const uint8_t fieldMax[F_COUNT] = {10, 4, PSKR_ANT_MAX};
static char text[F_COUNT][PSKR_ANT_MAX + 1];
static char before[F_COUNT][PSKR_ANT_MAX + 1];
static uint8_t field, pos;
static bool invalid;
#if defined(BOARD_V3S)
// Rows of the station list: Back, one per field, Save
#define ROW_SAVE (F_COUNT + 1)
#define ROW_EXIT (ROW_SAVE + 1)
static int8_t listPos;
static bool inList;
#endif

static const char *charset()
{
  if(field == F_GRID) return(pos < 2 ? "~ABCDEFGHIJKLMNOPQR" : "~0123456789");
  if(field == F_ANT)  return("~ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 /-.");
  return("~ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/");
}

void stationEditStart()
{
  memset(text, 0, sizeof(text));
  strlcpy(text[F_CALL], ft8TxCallsign(), fieldMax[F_CALL] + 1);
  strlcpy(text[F_GRID], ft8TxGrid(), fieldMax[F_GRID] + 1);
  strlcpy(text[F_ANT], pskrAntenna(), fieldMax[F_ANT] + 1);
  memcpy(before, text, sizeof(text));
  field = pos = 0;
  invalid = false;
#if defined(BOARD_V3S)
  listPos = F_CALL + 1;
  inList = true;
#endif
}

void stationEditRotate(int dir)
{
#if defined(BOARD_V3S)
  if(inList)
  {
    listPos = ((listPos + dir) % (ROW_EXIT + 1) + ROW_EXIT + 1) % (ROW_EXIT + 1);
    invalid = false;
    return;
  }
#endif
  const char *set = charset();
  int n = strlen(set);
  const char *cur = text[field][pos] ? strchr(set, text[field][pos]) : set;
  int i = ((cur ? cur - set : 0) + dir) % n;
  if(i < 0) i += n;
  text[field][pos] = set[i];
  invalid = false;
}

void stationEditClick()
{
#if defined(BOARD_V3S)
  if(inList)
  {
    if(listPos == 0) currentCmd = CMD_GROUP;                            // Back: discard
    else if(listPos == ROW_EXIT) currentCmd = CMD_NONE;
    else if(listPos == ROW_SAVE)
    {
      invalid = false;
      if(stationEditSave()) currentCmd = CMD_GROUP;
    }
    else { field = listPos - 1; pos = 0; inList = false; invalid = false; }
    return;
  }
  // The last character of a field returns to the list
  char last = text[field][pos];
  if(!last || last == END_CH || pos + 1 >= fieldMax[field]) { inList = true; return; }
#endif
  char c = text[field][pos];
  if(c && c != END_CH && pos + 1 < fieldMax[field])
    pos++;
  else
  {
    field = (field + 1) % F_COUNT;
    pos = 0;
  }
  invalid = false;
}

bool stationEditSave()
{
  char out[F_COUNT][PSKR_ANT_MAX + 1];
  memcpy(out, text, sizeof(text));
  for(int f = 0; f < F_COUNT; f++)
  {
    char *end = strchr(out[f], END_CH);
    if(end) *end = '\0';
  }

  bool stationChanged = strcmp(out[F_CALL], before[F_CALL]) || strcmp(out[F_GRID], before[F_GRID]);
  // A second long press on the error discards the edits
  if(invalid) return(true);
  if(stationChanged && !ft8TxSetStation(out[F_CALL], out[F_GRID])) { invalid = true; return(false); }
  if(strcmp(out[F_ANT], before[F_ANT]) && !pskrSetAntenna(out[F_ANT])) { invalid = true; return(false); }
  return(true);
}

#if defined(BOARD_V3S)
bool stationEditInList()  { return(inList); }
int  stationEditListSel() { return(listPos); }
bool stationEditDirty()   { return(memcmp(text, before, sizeof(text)) != 0); }

bool stationEditBack()
{
  if(inList) return(false);
  inList = true;
  return(true);
}

// Field text without the end marker
static void fieldText(char *out, size_t size, int f)
{
  strlcpy(out, text[f], size);
  char *end = strchr(out, END_CH);
  if(end) *end = '\0';
}

void stationEditListRow(int row, V3sRow &r)
{
  static const char *const rowName[] = {"Back", "Callsign", "Grid", "Antenna", "Save", "Exit"};
  strlcpy(r.name, rowName[row], sizeof(r.name));
  r.icon = row == 0 ? VI_BACK : row == ROW_SAVE ? VI_CHECK : row == ROW_EXIT ? VI_TUNE14 : row == F_ANT + 1 ? VI_SEND : row == F_GRID + 1 ? VI_GLOBE : VI_PERSON;
  if(row > 0 && row < ROW_SAVE)
  {
    fieldText(r.value, sizeof(r.value), row - 1);
    if(!r.value[0]) strlcpy(r.value, "not set", sizeof(r.value));
  }
  else if(row == ROW_SAVE)
  {
    char call[12], grid[8];
    fieldText(call, sizeof(call), F_CALL);
    fieldText(grid, sizeof(grid), F_GRID);
    if(invalid) strlcpy(r.value, "call or grid invalid", sizeof(r.value));
    else snprintf(r.value, sizeof(r.value), "%s %s", call, grid);
  }
}

void stationEditFieldView(V3sField &v)
{
  static const char *const title[F_COUNT] = {"Callsign", "Grid", "Antenna"};
  v.name = title[field];
  v.text = text[field];
  v.set = charset();
  v.pos = pos;
  v.max = fieldMax[field];
}

#define VIEW     15      // characters shown at once
#define VIEW_W   20

// The end marker is drawn as a small square
static void drawChar(char c, int x, int y, V3sFontId font, uint16_t color)
{
  if(c == END_CH)
  {
    int h = font == VF_42X ? 22 : 8;
    spr.drawRect(x - h / 2, y - h - (font == VF_42X ? 4 : 1), h, h, color);
  }
  else if(c == ' ') spr.drawFastHLine(x - 5, y, 10, color);
  else if(c)
  {
    char s[2] = {c, '\0'};
    v3sText(x, y, s, font, color, V3_CENTER);
  }
}

// One open field: the letter under the knob large, the whole field below
static void drawField(const V3sField &f, uint8_t icon)
{
  char at[12];
  snprintf(at, sizeof(at), "%d/%d", f.pos + 1, f.max);
  v3sHeader(icon, f.name, at);

  // Neighbours in the character set show which way to turn
  int n = strlen(f.set);
  const char *cur = f.text[f.pos] ? strchr(f.set, f.text[f.pos]) : f.set;
  int i = cur ? cur - f.set : 0;
  spr.fillSmoothRoundRect(132, 29, 56, 54, 10, V3C_PANEL, V3C_BG);
  // A character the set does not have is shown as it is
  drawChar(f.text[f.pos] && !cur ? f.text[f.pos] : f.set[i], 160, 71, VF_42X, V3C_LIME);
  for(int d = 1 ; d <= 2 ; d++)
  {
    drawChar(f.set[(i + n - d) % n], 160 - 25 - d * 34, 64, VF_17X, d == 1 ? V3C_MUTED : V3C_TICK);
    drawChar(f.set[(i + d) % n], 160 + 25 + d * 34, 64, VF_17X, d == 1 ? V3C_MUTED : V3C_TICK);
  }

  int len = strlen(f.text);
  int first = f.pos >= VIEW ? f.pos - VIEW + 1 : 0;
  for(int c = 0 ; c < VIEW && first + c < f.max ; c++)
  {
    int k = first + c, x = (320 - VIEW * VIEW_W) / 2 + c * VIEW_W;
    char ch = k < len ? f.text[k] : '\0';
    bool focus = k == f.pos;
    if(focus) spr.fillSmoothRoundRect(x + 1, 96, VIEW_W - 2, 24, 5, V3C_LIME, V3C_BG);
    drawChar(ch, x + VIEW_W / 2, 114, VF_15X, focus ? V3C_BG : V3C_TEXT);
    spr.fillRect(x + 3, 123, VIEW_W - 6, 2, focus ? V3C_LIME : V3C_TICK);
    if(ch == END_CH) break;
  }

  v3sText(160, 142, "square = end of text", VF_105B, V3C_MUTED, V3_CENTER);
  bool more = f.text[f.pos] && f.text[f.pos] != END_CH && f.pos + 1 < f.max;
  v3sFooter("letter", more ? "next" : f.name[0] == 'R' ? "save" : "done", "back");
}

void drawStationEdit()
{
  V3sField f;
  stationEditFieldView(f);
  drawField(f, f.name[0] == 'G' ? VI_GLOBE : f.name[0] == 'A' ? VI_SEND : VI_PERSON);
}

//
// Memory and preset names
//
static const char nameSet[] =
  "~ ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.,-+/()'&:#!?";
static char nameText[PRESET_NAME_LEN], nameBefore[PRESET_NAME_LEN];
static uint8_t namePos;

void nameEditStart(const char *name)
{
  // The LCD edits ASCII: any other character becomes one '?'
  memset(nameText, 0, sizeof(nameText));
  int n = 0;
  for(const uint8_t *p = (const uint8_t *)name; *p && n < PRESET_NAME_LEN - 1; p++)
    if((*p & 0xC0) != 0x80) nameText[n++] = *p < 0x80 && *p != END_CH ? *p : '?';
  memcpy(nameBefore, nameText, sizeof(nameText));
  namePos = 0;
}

void nameEditRotate(int dir)
{
  int n = strlen(nameSet);
  const char *cur = nameText[namePos] ? strchr(nameSet, nameText[namePos]) : nameSet;
  int i = ((cur ? cur - nameSet : 0) + dir) % n;
  if(i < 0) i += n;
  nameText[namePos] = nameSet[i];
}

bool nameEditClick()
{
  char c = nameText[namePos];
  if(!c || c == END_CH || namePos + 1 >= PRESET_NAME_LEN - 1) return(true);
  namePos++;
  return(false);
}

bool nameEditResult(char *out, size_t size)
{
  char name[PRESET_NAME_LEN];
  memcpy(name, nameText, sizeof(name));
  char *end = strchr(name, END_CH);
  if(end) *end = '\0';
  for(int i = strlen(name) - 1; i >= 0 && name[i] == ' '; i--) name[i] = '\0';
  strlcpy(out, name, size);
  return(name[0] && strcmp(nameText, nameBefore));
}

void drawNameEdit()
{
  V3sField f = {"Rename", nameText, nameSet, namePos, PRESET_NAME_LEN - 1};
  drawField(f, VI_PENCIL);
}
#else

void drawStationEdit()
{
  spr.setTextDatum(TL_DATUM);
  spr.setTextColor(TH.text_muted);
  spr.drawString("Station", 4, 2, 4);

  for(int f = 0; f < F_COUNT; f++)
  {
    int y = 38 + f * 32;
    bool active = f == field;
    spr.setTextDatum(TL_DATUM);
    spr.setTextColor(active ? TH.text : TH.text_muted);
    spr.drawString(fieldName[f], 4, y + 2, 2);

    int first = active && pos >= WINDOW ? pos - WINDOW + 1 : 0;
    int len = strlen(text[f]);
    for(int i = 0; i < WINDOW && first + i < fieldMax[f]; i++)
    {
      int k = first + i, x = 84 + i * CELL_W;
      char c = k < len ? text[f][k] : '\0';
      bool cursor = active && k == pos;
      if(cursor) spr.fillRect(x, y - 1, CELL_W, 20, TH.menu_hl_bg);
      spr.setTextColor(cursor ? TH.menu_hl_text : TH.text);
      spr.setTextDatum(TC_DATUM);
      // The end marker is drawn as a small square
      if(c == END_CH) spr.drawRect(x + 3, y + 5, 6, 8, cursor ? TH.menu_hl_text : TH.text_muted);
      else if(c) { char s[2] = {c, '\0'}; spr.drawString(s, x + CELL_W / 2, y + 2, 2); }
      spr.drawFastHLine(x + 1, y + 20, CELL_W - 2, TH.text_muted);
      if(c == END_CH) break;
    }
  }

  spr.setTextDatum(BC_DATUM);
  spr.setTextColor(invalid ? TH.text : TH.text_muted);
  spr.drawString(invalid ? "! Call or grid invalid - hold again to discard"
                         : "Turn: letter   Push: next   Hold: save", 160, 168, 2);
}
#endif
