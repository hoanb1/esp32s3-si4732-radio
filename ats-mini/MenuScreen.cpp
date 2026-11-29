#include "Common.h"
#include "Menu.h"
#include "Draw.h"
#include "V3sUi.h"
#include "MenuScreen.h"
#include "StationEdit.h"
#include "AutoCal.h"

#if defined(BOARD_V3S)

#define LIST_ROWS 5

// Header strip: icon, title and a short state on the right
void v3sHeader(uint8_t id, const char *title, const char *right, uint16_t color)
{
  V3sIconId icon = (V3sIconId)id;
  // fillScreen() on a sprite only covers the panel's native 170 px width
  spr.fillRect(0, 0, 320, 170, V3C_BG);
  spr.fillRect(0, 0, 320, 24, V3C_PANEL);
  v3sIcon(icon, 8, 4, color == V3C_RED ? V3C_RED : V3C_LIME);
  int w = v3sTextWidth(right, VF_115X);
  v3sText(30, 17, title, VF_13X, V3C_TEXT, V3_LEFT, 270 - w);
  v3sText(312, 16, right, VF_115X, color, V3_RIGHT);
}

// Footer strip: what the knob does; nullptr = no such action
void v3sFooter(const char *turn, const char *push, const char *hold)
{
  static const struct { V3sIconId icon; int ix, tx; const char *key; } part[] =
  {
    { VI_TURN,  14,  31, "Turn" },
    { VI_PUSH, 119, 136, "Push" },
    { VI_HOLD, 220, 237, "Hold" },
  };
  const char *what[] = { turn, push, hold };

  spr.fillRect(0, 149, 320, 21, V3C_PANEL);
  for(int i = 0 ; i < 3 ; i++)
  {
    if(!what[i]) continue;
    char text[24];
    snprintf(text, sizeof(text), "%s: %s", part[i].key, what[i]);
    v3sIcon(part[i].icon, part[i].ix, 153, V3C_MUTED);
    v3sText(part[i].tx, 163, text, VF_105B, V3C_TEXT);
  }
}

// Header counter of a list that starts with Back and ends with Exit
static void listCounter(char *out, size_t size, int sel, int rows)
{
  if(!sel) strlcpy(out, "Back", size);
  else if(sel == rows - 1) strlcpy(out, "Exit", size);
  else snprintf(out, size, "%d/%d", sel, rows - 2);
}

static void drawList(uint16_t cmd)
{
  int size = v3sListSize(cmd);
  int sel = v3sListSel(cmd);
  bool nav = cmd == CMD_MENU || cmd == CMD_GROUP || cmd == CMD_CALMENU;
  bool station = cmd == CMD_STATION;
  bool memory = cmd == CMD_MEMORY;
  const char *push = "OK";
  char title[24], right[32] = "";
  uint8_t icon;
  uint16_t rightColor = V3C_MUTED;
  V3sRow row;

  v3sListHeader(cmd, title, sizeof(title), &icon);

  if(nav)
  {
    push = "select";
    listCounter(right, sizeof(right), sel, size);
  }
  else if(station)
  {
    if(stationEditDirty()) { strlcpy(right, "not saved", sizeof(right)); rightColor = V3C_AMBER; }
  }
  else if(memory) push = v3sMemStatus(right, sizeof(right));
  else
  {
    if(!sel) push = "back";
    else if(sel == size - 1) push = "exit";
    if(v3sEditDirty()) { strlcpy(right, "not saved", sizeof(right)); rightColor = V3C_AMBER; }
    else listCounter(right, sizeof(right), sel, size);
  }
  v3sHeader(icon, title, right, rightColor);

  int first = constrain(sel - LIST_ROWS / 2, 0, max(0, size - LIST_ROWS));
  for(int i = 0 ; i < LIST_ROWS && first + i < size ; i++)
  {
    int y = 27 + i * 24;
    bool focus = first + i == sel;
    v3sListRow(cmd, first + i, row);

    bool saved = row.flags & V3ROW_SAVED;
    bool off = row.flags & V3ROW_OFF;
    bool edited = row.flags & V3ROW_EDITED;
    uint16_t text = off ? (focus ? V3C_MUTED : V3C_TICK) : focus ? V3C_BG : V3C_TEXT;
    uint16_t value = off ? text : focus ? V3C_BG : (saved || (row.flags & V3ROW_GOOD)) ? V3C_GOOD : V3C_MUTED;
    if(focus) spr.fillSmoothRoundRect(6, y + 1, 300, 22, 8, off ? V3C_OFF : V3C_LIME, V3C_BG);

    V3sIconId rowIcon = saved ? VI_CHECK : edited ? VI_PENCIL : (V3sIconId)row.icon;
    v3sIcon(rowIcon, 14, y + 4, focus ? text : saved ? V3C_GOOD : edited ? V3C_AMBER : text);

    char shown[48];
    if(!saved) strlcpy(shown, row.value, sizeof(shown));
    else if(row.value[0]) snprintf(shown, sizeof(shown), "saved - %s", row.value);
    else strlcpy(shown, "saved", sizeof(shown));

    int nameW = v3sText(40, y + 16, row.name, VF_13X, text, V3_LEFT, 170);
    v3sText(298, y + 16, shown, VF_115B, value, V3_RIGHT, 250 - nameW);
  }

  if(size > LIST_ROWS)
  {
    int h = max(12, 120 * LIST_ROWS / size);
    spr.fillRect(312, 27, 3, 120, V3C_BAR_BG);
    spr.fillRect(312, 27 + (120 - h) * first / (size - LIST_ROWS), 3, h, V3C_LIME);
  }

  if(nav || station) v3sFooter("move", "select", "back");
  else if(memory) v3sFooter("choose", push, "back");
  else v3sFooter(cmd == CMD_PSKR || cmd == CMD_WIFIMODE ? "move" : "preview", push, "back");
}

// The step list of AM and SSB is long and its names are short: three columns
static void drawStepGrid()
{
  int size = v3sListSize(CMD_STEP);
  int sel = v3sListSel(CMD_STEP);
  char title[24], right[16];
  uint8_t icon;

  v3sListHeader(CMD_STEP, title, sizeof(title), &icon);
  listCounter(right, sizeof(right), sel, size);
  for(int i = 0 ; v3sEditDirty() && i < size ; i++)
  {
    V3sRow row;
    v3sListRow(CMD_STEP, i, row);
    if(row.flags & V3ROW_SAVED) { snprintf(right, sizeof(right), "saved %s", row.name); break; }
  }
  v3sHeader(icon, title, right, v3sEditDirty() ? V3C_AMBER : V3C_MUTED);

  int rows = (size + 2) / 3;
  int first = constrain(sel / 3 - 1, 0, max(0, rows - 3));
  for(int i = first * 3 ; i < size && i < first * 3 + 9 ; i++)
  {
    int x = 8 + (i % 3) * 103;
    int y = 32 + (i / 3 - first) * 39;
    V3sRow row;
    v3sListRow(CMD_STEP, i, row);
    bool focus = i == sel;
    bool saved = row.flags & V3ROW_SAVED;
    uint16_t color = focus ? V3C_BG : saved ? V3C_GOOD : V3C_TEXT;

    if(saved && !focus)
    {
      spr.fillSmoothRoundRect(x, y, 98, 34, 6, V3C_GOOD, V3C_BG);
      spr.fillSmoothRoundRect(x + 2, y + 2, 94, 30, 5, V3C_PANEL, V3C_GOOD);
    }
    else spr.fillSmoothRoundRect(x, y, 98, 34, 6, focus ? V3C_LIME : V3C_PANEL, V3C_BG);

    if(saved) v3sIcon(VI_CHECK, x + 6, y + 9, color);
    v3sText(x + 49, y + 22, row.name, VF_13X, color, V3_CENTER, saved ? 54 : 90);
  }

  v3sFooter("preview", !sel ? "back" : sel == size - 1 ? "exit" : "OK", "back");
}

static void drawNumber(const V3sNumber &n)
{
  v3sHeader(n.icon, n.title, v3sEditDirty() ? "not saved" : "", V3C_AMBER);

  char value[32], saved[32];
  snprintf(value, sizeof(value), "%s%s%s", n.value, *n.unit ? " " : "", n.unit);
  snprintf(saved, sizeof(saved), "saved %s", n.saved);

  if(n.frac >= 0)
  {
    v3sText(160, 86, value, VF_42X, V3C_LIME, V3_CENTER);
    spr.fillSmoothRoundRect(30, 104, 260, 8, 4, V3C_BAR_BG, V3C_BG);
    int w = (int)(260 * n.frac + 0.5f);
    if(w >= 8) spr.fillSmoothRoundRect(30, 104, w, 8, 4, V3C_LIME, V3C_BAR_BG);
    if(n.savedFrac >= 0) spr.fillRect(30 + (int)(258 * n.savedFrac), 100, 2, 17, V3C_TEXT);
    v3sText(160, 130, saved, VF_115B, V3C_MUTED, V3_CENTER);
    v3sText(160, 144, n.note, VF_105B, V3C_MUTED, V3_CENTER);
  }
  else
  {
    v3sText(160, 88, value, VF_42X, V3C_LIME, V3_CENTER);
    v3sText(160, 110, n.note, VF_115B, V3C_MUTED, V3_CENTER);
    v3sText(160, 133, saved, VF_115X, V3C_GOOD, V3_CENTER);
  }

  v3sFooter("preview", "OK", "back");
}

static void drawAutoCalScreen()
{
  AutoCalInfo i = autoCalInfo();
  char buf[48];

  switch(i.state)
  {
    case AUTOCAL_IDLE:
      v3sHeader(VI_PLAY, "Auto calibrate");
      v3sText(160, 52, "reference station", VF_115B, V3C_MUTED, V3_CENTER);
    {
      int cursor = autoCalMenuCursor();
      snprintf(buf, sizeof(buf), "<  %s  >", cursor < 0 ? "Back" : cursor > 0 ? "Exit" : autoCalChoiceName(autoCalChoice()));
      v3sText(160, 90, buf, VF_22X, V3C_LIME, V3_CENTER);
      v3sText(160, 117, "5 - 10 - 15 MHz or Current", VF_115B, V3C_TEXT, V3_CENTER);
      v3sText(160, 135, "speaker off ~15 s", VF_115B, V3C_TEXT, V3_CENTER);
      v3sFooter("choose", cursor < 0 ? "back" : cursor > 0 ? "exit" : "start", "back");
      break;
    }

    case AUTOCAL_RUNNING:
      v3sHeader(VI_PLAY, "Auto calibrate", "measuring", V3C_AMBER);
      snprintf(buf, sizeof(buf), "%g MHz - %d%%", i.refKhz / 1000.0, i.progress);
      v3sText(160, 75, buf, VF_22X, V3C_TEXT, V3_CENTER);
      spr.fillSmoothRoundRect(30, 97, 260, 8, 4, V3C_BAR_BG, V3C_BG);
      if(i.progress > 3)
        spr.fillSmoothRoundRect(30, 97, 260 * min(i.progress, 100) / 100, 8, 4, V3C_LIME, V3C_BAR_BG);
      v3sText(160, 130, "do not retune", VF_115B, V3C_MUTED, V3_CENTER);
      v3sFooter(nullptr, nullptr, "back");
      break;

    case AUTOCAL_DONE:
      v3sHeader(VI_CHECK, "Auto calibrate", "not saved", V3C_AMBER);
      snprintf(buf, sizeof(buf), "%s - measured on %g MHz", i.good ? "Good" : "Fair", i.refKhz / 1000.0);
      v3sText(160, 52, buf, VF_13X, i.good ? V3C_GOOD : V3C_AMBER, V3_CENTER);
      snprintf(buf, sizeof(buf), "%+.1f -> %+.1f ppm", i.oldPpm10 / 10.0, i.newPpm10 / 10.0);
      v3sText(160, 93, buf, VF_22X, V3C_LIME, V3_CENTER);
      v3sText(160, 127, "old value kept until you save", VF_115B, V3C_MUTED, V3_CENTER);
      v3sFooter(nullptr, "save", "back");
      break;

    default:
      v3sHeader(VI_WARNING, "Auto calibrate", "failed", V3C_RED);
      v3sIcon(VI_WARNING, 152, 34, V3C_RED);
      v3sText(160, 78, i.error ? i.error : "Failed", VF_17X, V3C_RED, V3_CENTER, 304);
      snprintf(buf, sizeof(buf), "PPM unchanged: %+.1f", i.oldPpm10 / 10.0);
      v3sText(160, 108, buf, VF_115B, V3C_MUTED, V3_CENTER);
      v3sFooter(nullptr, "retry", "back");
      break;
  }
}

// Rounded message box with an icon
static void drawPill(const char *msg, V3sIconId icon, uint16_t color)
{
  spr.fillSmoothRoundRect(50, 104, 220, 32, 16, color);
  spr.fillSmoothRoundRect(52, 106, 216, 28, 14, V3C_PANEL, color);
  v3sIcon(icon, 62, 112, color);
  v3sText(168, 125, msg, VF_13X, V3C_TEXT, V3_CENTER, 176);
}

static void drawToast()
{
  bool saved;
  const char *msg = v3sToast(&saved);
  if(!msg) return;

  V3sIconId icon = saved ? VI_CHECK : VI_BACK;
  drawPill(msg, icon, saved ? V3C_GOOD : V3C_AMBER);
}

// Busy message over whatever is on screen ("Loading SSB", "Scanning...")
void v3sMessage(const char *msg)
{
  drawPill(msg, VI_CLOCK, V3C_AMBER);
}

// Over the main screen: the hint of seek, scan and tile editing, and the toast
void drawV3sOverlay()
{
  uint16_t cmd = currentCmd;
  const char *hint = nullptr;

  if(cmd == CMD_VOLUME) hint = "Turn: level - Push: mute - Hold: back";
  else if(cmd == CMD_FREQ) hint = v3sDigitSel ? "Turn: digit - Push: OK - Hold: back"
                                              : "Turn: tune - Push: step - Hold: back";
  else if(cmd == CMD_SEEK) hint = "Seek - Turn: direction - Push: mode - Hold: back";
  else if(cmd == CMD_SCAN) hint = "Scan - Turn: tune - Push: scan again - Hold: back";
  else if(v3sTileEditing()) hint = "Turn: change - Push: save - Hold: back";

  if(hint)
  {
    // The volume needs no scale: its hint covers everything down to the tabs
    int h = cmd == CMD_VOLUME ? 23 : 15;
    spr.fillRect(0, 124, 320, h, V3C_PANEL);
    v3sText(160, 124 + (h + 7) / 2, hint, VF_10X, V3C_LIME, V3_CENTER, 316);
  }
  drawToast();
}

bool drawV3sMenu()
{
  uint16_t cmd = currentCmd;
  V3sNumber number;

  // Volume and the info tiles are edited on the main screen
  if(cmd == CMD_VOLUME || v3sTileEditing()) return(false);

  if(cmd == CMD_AUTOCAL) drawAutoCalScreen();
  else if(cmd == CMD_STEP && currentMode != FM) drawStepGrid();
  else if(v3sIsList(cmd) && (cmd != CMD_STATION || stationEditInList())) drawList(cmd);
  else if(v3sNumberInfo(cmd, number)) drawNumber(number);
  else if(cmd == CMD_STATION) drawStationEdit();   // a field is open
  else if(cmd == CMD_RENAME) drawNameEdit();
  else if(cmd == CMD_ABOUT) drawAbout();
  else return(false);

  drawToast();
  return(true);
}

#endif
