#include "Common.h"
#include "Draw.h"
#include "Menu.h"
#include "V3sUi.h"
#include "MenuScreen.h"
#include "OnlineUpdate.h"
#include "UpdatePage.h"

#if defined(BOARD_V3S)

enum { ROW_BACK, ROW_CHECK, ROW_INSTALL };

static int sel = ROW_CHECK;
static bool armed;     // Install asks for a second push

// Install is offered for an update found by the check, also after a failed download
static bool canInstall(const UpdInfo &i)
{
  return(i.state == UPD_AVAILABLE || (i.state == UPD_FAILED && i.version[0]));
}

void updPageOpen()
{
  sel = ROW_CHECK;
  armed = false;
  currentCmd = CMD_UPDATE;
}

void updPageTurn(int enc)
{
  UpdInfo i;
  updInfo(i);
  int rows = canInstall(i) ? 3 : 2;
  if(sel >= rows) sel = ROW_CHECK;
  sel = ((sel + enc) % rows + rows) % rows;
  armed = false;
}

bool updPageClick()
{
  UpdInfo i;
  updInfo(i);
  if(sel == ROW_BACK) return(false);
  if(updBusy() || i.state == UPD_DONE) return(true);
  if(sel == ROW_INSTALL && canInstall(i))
  {
    if(armed) updInstall();
    armed = !armed;
  }
  else if(updCheck()) sel = ROW_CHECK;
  return(true);
}

bool updPageTick()
{
  static uint32_t seen;
  static uint8_t last = UPD_IDLE;
  if(currentCmd != CMD_UPDATE) return(false);

  UpdInfo i;
  updInfo(i);
  // A found update moves the knob to Install
  if(i.state == UPD_AVAILABLE && last == UPD_CHECKING) sel = ROW_INSTALL;
  last = i.state;
  uint32_t now = i.state | (i.percent << 8) | ((uint32_t)i.error[0] << 16);
  if(now == seen) return(false);
  seen = now;
  return(true);
}

static void versionRow(int y, V3sIconId icon, const char *name, const char *version,
                       const char *build, uint16_t color)
{
  char value[48];
  if(!version[0]) strlcpy(value, "--", sizeof(value));
  else snprintf(value, sizeof(value), "v%s  %s", version, build);
  v3sIcon(icon, 14, y - 12, color);
  v3sText(40, y, name, VF_13X, V3C_MUTED);
  v3sText(306, y, value, VF_13X, color, V3_RIGHT, 200);
}

void updPageDraw()
{
  UpdInfo i;
  updInfo(i);

  V3sIconId icon = VI_INFO;
  uint16_t color = V3C_MUTED;
  switch(i.state)
  {
    case UPD_CHECKING:    icon = VI_CLOCK;    color = V3C_AMBER; break;
    case UPD_CURRENT:     icon = VI_CHECK;    color = V3C_GOOD;  break;
    case UPD_AVAILABLE:   icon = VI_DOWNLOAD; color = V3C_AMBER; break;
    case UPD_DOWNLOADING: icon = VI_DOWNLOAD; color = V3C_AMBER; break;
    case UPD_VERIFYING:   icon = VI_TARGET;   color = V3C_AMBER; break;
    case UPD_DONE:        icon = VI_CHECK;    color = V3C_GOOD;  break;
    case UPD_FAILED:      icon = VI_WARNING;  color = V3C_RED;   break;
  }
  v3sHeader(VI_DOWNLOAD, "Update");

  char now[12];
  snprintf(now, sizeof(now), "%d.%02d", VER_APP / 100, VER_APP % 100);
  versionRow(42, VI_INFO, "Current", now, updRunningBuild(), V3C_TEXT);
  versionRow(62, VI_DOWNLOAD, "New", i.version, i.build,
             i.state == UPD_CURRENT ? V3C_MUTED : V3C_TEXT);

  // State: icon, colour and a short word
  char word[40];
  if(i.state == UPD_DOWNLOADING) snprintf(word, sizeof(word), "%s %u%%", updStateWord(i.state), i.percent);
  else if(i.state == UPD_FAILED) strlcpy(word, i.error, sizeof(word));
  else strlcpy(word, updStateWord(i.state), sizeof(word));
  int w = v3sTextWidth(word, VF_17X);
  v3sIcon(icon, 160 - w / 2 - 30, 72, color);
  v3sText(160 - w / 2, 90, word, VF_17X, color);

  if(i.state == UPD_DOWNLOADING || i.state == UPD_VERIFYING || i.state == UPD_DONE)
  {
    spr.fillRect(40, 98, 240, 5, V3C_BAR_BG);
    spr.fillRect(40, 98, 240 * (i.state == UPD_DOWNLOADING ? i.percent : 100) / 100, 5, color);
  }
  else if(i.notes[0] && i.state == UPD_AVAILABLE)
    v3sText(160, 103, i.notes, VF_10X, V3C_MUTED, V3_CENTER, 304);

  // Back, Check and, with an update, Install
  bool busy = updBusy() || i.state == UPD_DONE;
  int rows = canInstall(i) ? 3 : 2;
  if(sel >= rows) sel = ROW_CHECK;
  int width = (308 - (rows - 1) * 6) / rows;
  for(int row = 0 ; row < rows ; row++)
  {
    const char *name = row == ROW_BACK ? "Back" : row == ROW_CHECK ? "Check" : armed ? "Confirm?" : "Install";
    V3sIconId ri = row == ROW_BACK ? VI_BACK : row == ROW_CHECK ? VI_SCAN : armed && row == sel ? VI_WARNING : VI_DOWNLOAD;
    int x = 6 + row * (width + 6);
    bool focus = row == sel;
    bool off = busy && row != ROW_BACK;
    uint16_t bg = focus ? (off ? V3C_OFF : armed && row == ROW_INSTALL ? V3C_AMBER : V3C_LIME) : V3C_PANEL;
    uint16_t fg = off ? V3C_TICK : focus ? V3C_BG : V3C_TEXT;
    spr.fillSmoothRoundRect(x, 116, width, 28, 8, bg, V3C_BG);
    int tw = v3sTextWidth(name, VF_13X);
    v3sIcon(ri, x + (width - tw - 22) / 2, 122, fg);
    v3sText(x + (width - tw - 22) / 2 + 22, 135, name, VF_13X, fg);
  }

  v3sFooter("move", "select", "back");
}

#endif
