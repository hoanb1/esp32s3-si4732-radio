#include "Common.h"
#include "Draw.h"
#include "Menu.h"
#include "V3sUi.h"
#include "MenuScreen.h"
#include "PowerSave.h"
#include "WifiNet.h"
#include "WifiPage.h"

#if defined(BOARD_V3S)
#include <WiFi.h>

#define LIST_ROWS 5
#define PASS_MAX  63
#define PASS_MIN  8

enum { VIEW_MAIN, VIEW_SCAN, VIEW_NET, VIEW_PASS, VIEW_JOIN };
enum { ROW_BACK, ROW_POWER, ROW_MODE, ROW_SCAN, ROW_SAVED, ROW_EXIT,   // main
       ROW_RESCAN, ROW_AP,                                            // scan
       ROW_CONNECT, ROW_PASSWORD, ROW_FORGET };                       // one network

// Picker entries before the characters
enum { PICK_DEL, PICK_OK, PICK_FIRST };
static const char pickChars[] =
  "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"
  "!@#$%^&*()-_=+.,;:'\"?/\\|<>[]{}`~ ";
#define PICK_COUNT (PICK_FIRST + (int)sizeof(pickChars) - 1)

static uint8_t view = VIEW_MAIN;
static uint16_t parentCmd = CMD_NONE;
static int mainSel, scanSel, netSel, pick = PICK_FIRST;
static char saved[WIFI_SLOTS][33];
static int savedCount;
static char target[33];                 // the network the page works on
static bool targetOpen;
static uint8_t netFrom = VIEW_MAIN;     // where VIEW_NET and VIEW_PASS were opened
static char pass[PASS_MAX + 1];
static bool forgetArmed;

static void reload() { savedCount = netSavedList(saved); }

static bool isSaved(const char *ssid)
{
  for(int i = 0 ; i < savedCount ; i++)
    if(!strcmp(saved[i], ssid)) return(true);
  return(false);
}

static bool isConnected(const char *ssid)
{
  return(WiFi.status() == WL_CONNECTED && WiFi.SSID() == ssid);
}

void wifiPageOpen(uint16_t parent)
{
  parentCmd = parent;
  view = VIEW_MAIN;
  mainSel = 1;
  reload();
  currentCmd = CMD_WIFI;
}

//
// Rows of the three lists
//
static int rowCount()
{
  if(view == VIEW_MAIN) return(savedCount + 5);
  if(view == VIEW_SCAN) return((netScanBusy() ? 0 : netScanCount()) + 3);
  return(isSaved(target) ? (targetOpen ? 4 : 5) : 3);
}

// Kind of a row and the saved network or scan result it stands for
static int rowKind(int row, int *index = nullptr)
{
  int last = rowCount() - 1;
  if(!row) return(ROW_BACK);
  if(row == last) return(ROW_EXIT);
  if(view == VIEW_MAIN)
  {
    if(row <= 3) return(row == 1 ? ROW_POWER : row == 2 ? ROW_MODE : ROW_SCAN);
    if(index) *index = row - 4;
    return(ROW_SAVED);
  }
  if(view == VIEW_SCAN)
  {
    if(row == 1) return(ROW_RESCAN);
    if(index) *index = row - 2;
    return(ROW_AP);
  }
  if(row == 1) return(ROW_CONNECT);
  if(row == 2 && !targetOpen && isSaved(target)) return(ROW_PASSWORD);
  return(ROW_FORGET);
}

static int &selection() { return(view == VIEW_MAIN ? mainSel : view == VIEW_SCAN ? scanSel : netSel); }

static void startScan()
{
  if(!powerWifiOn || WiFi.getMode() == WIFI_MODE_NULL) return;
  netScanStart();
}

// A stored password is never shown: the editor starts empty, or with what was just typed
static void openPassword(bool keep)
{
  if(!keep) pass[0] = '\0';
  pick = pass[0] ? PICK_OK : PICK_FIRST;
  view = VIEW_PASS;
}

static void join(const char *password)
{
  if(!powerWifiOn) return;
  netJoinStart(target, password);
  view = VIEW_JOIN;
}

static void openNetwork(const char *ssid, bool open, uint8_t from)
{
  strlcpy(target, ssid, sizeof(target));
  targetOpen = open;
  netFrom = from;
  forgetArmed = false;
  netSel = 1;
  if(isSaved(target)) view = VIEW_NET;
  else if(open) { pass[0] = '\0'; join(""); }
  else openPassword(false);
}

static void leavePage(uint16_t cmd)
{
  view = VIEW_MAIN;
  currentCmd = cmd;
}

void wifiPageBack()
{
  forgetArmed = false;
  switch(view)
  {
    case VIEW_MAIN: leavePage(parentCmd); break;
    case VIEW_SCAN: view = VIEW_MAIN; break;
    case VIEW_JOIN: reload(); view = netFrom; netSel = 1; if(view != VIEW_SCAN) view = VIEW_MAIN; break;
    default:        view = view == VIEW_PASS && isSaved(target) ? VIEW_NET : netFrom; break;
  }
}

void wifiPageTurn(int enc, int fast)
{
  if(view == VIEW_PASS)
  {
    pick = ((pick + fast) % PICK_COUNT + PICK_COUNT) % PICK_COUNT;
    return;
  }
  if(view == VIEW_JOIN) return;
  int rows = rowCount();
  int &sel = selection();
  sel = ((sel + enc) % rows + rows) % rows;
  forgetArmed = false;
}

void wifiPageClick()
{
  if(view == VIEW_PASS)
  {
    size_t len = strlen(pass);
    if(pick == PICK_DEL) { if(len) pass[len - 1] = '\0'; }
    else if(pick == PICK_OK) { if(len >= PASS_MIN) join(pass); }
    else if(len < PASS_MAX) { pass[len] = pickChars[pick - PICK_FIRST]; pass[len + 1] = '\0'; }
    return;
  }

  if(view == VIEW_JOIN)
  {
    uint8_t state = netJoinState();
    if(state == WIFI_JOIN_BUSY) return;
    if(state == WIFI_JOIN_PASSWORD && !targetOpen) openPassword(true);
    else wifiPageBack();
    return;
  }

  int index = 0;
  int &sel = selection();
  if(sel >= rowCount()) sel = 1;   // the list changed under the cursor
  switch(rowKind(sel, &index))
  {
    case ROW_BACK: wifiPageBack(); break;
    case ROW_EXIT: leavePage(CMD_NONE); break;
    case ROW_POWER:
      powerSet(POWER_WIFI, powerWifiOn ? POWER_OFF_NOW : POWER_ON);
      break;
    case ROW_MODE: currentCmd = CMD_WIFIMODE; break;
    case ROW_SCAN:
    case ROW_RESCAN:
      if(!powerWifiOn || WiFi.getMode() == WIFI_MODE_NULL) break;
      view = VIEW_SCAN;
      scanSel = 1;
      startScan();
      break;
    case ROW_SAVED:
    {
      // Open or not is only known from a scan
      bool open = false;
      for(int i = 0 ; i < netScanCount() ; i++)
        if(!strcmp(netScanAp(i).ssid, saved[index])) open = !netScanAp(i).enc;
      openNetwork(saved[index], open, VIEW_MAIN);
      break;
    }
    case ROW_AP:
    {
      const WifiAp &ap = netScanAp(index);
      openNetwork(ap.ssid, !ap.enc, VIEW_SCAN);
      break;
    }
    case ROW_CONNECT:
    {
      char p[PASS_MAX + 1] = "";
      netSavedPassword(target, p, sizeof(p));
      pass[0] = '\0';
      join(p);
      break;
    }
    case ROW_PASSWORD: openPassword(false); break;
    case ROW_FORGET:
      if(!forgetArmed) { forgetArmed = true; break; }
      netForget(target);
      reload();
      view = netFrom;
      if(view == VIEW_MAIN) mainSel = 3;
      break;
  }
}

bool wifiPageTick()
{
  static uint32_t last;
  static uint32_t seen;
  if(currentCmd != CMD_WIFI) return(false);
  // Scan, join and link state change on their own
  uint32_t now = netScanBusy() | netJoinState() << 1 | WiFi.status() << 8 | (uint32_t)powerWifiOn << 16;
  if(now == seen && millis() - last < 1000) return(false);
  if(now != seen) reload();
  seen = now;
  last = millis();
  return(true);
}

//
// Drawing
//
static void drawBars(int x, int y, int rssi, uint16_t color, uint16_t off)
{
  int level = rssi >= -55 ? 4 : rssi >= -67 ? 3 : rssi >= -78 ? 2 : 1;
  for(int i = 0 ; i < 4 ; i++)
    spr.fillRect(x + i * 4, y + 12 - 3 * i - 3, 3, 3 + 3 * i, i < level ? color : off);
}

static void drawLock(int x, int y, uint16_t color, uint16_t bg)
{
  spr.fillSmoothRoundRect(x + 1, y, 8, 10, 3, color, bg);
  spr.fillRect(x + 3, y + 2, 4, 5, bg);
  spr.fillRect(x, y + 5, 10, 8, color);
}

static void drawRows()
{
  int rows = rowCount();
  int sel = selection();
  if(sel >= rows) sel = selection() = rows - 1;
  bool wifiOk = powerWifiOn && WiFi.getMode() != WIFI_MODE_NULL;
  int first = constrain(sel - LIST_ROWS / 2, 0, max(0, rows - LIST_ROWS));

  for(int i = 0 ; i < LIST_ROWS && first + i < rows ; i++)
  {
    int y = 27 + i * 24;
    bool focus = first + i == sel;
    int index = 0;
    int kind = rowKind(first + i, &index);
    const char *name = "";
    char value[24] = "";
    V3sIconId icon = VI_BACK;
    uint16_t tint = V3C_TEXT;          // icon and value when not focused
    uint16_t valueColor = V3C_MUTED;
    const WifiAp *ap = nullptr;
    bool off = false;

    switch(kind)
    {
      case ROW_BACK: name = "Back"; break;
      case ROW_EXIT: name = "Exit"; icon = VI_TUNE14; strlcpy(value, "to radio", sizeof(value)); break;
      case ROW_POWER:
        name = "Wi-Fi"; icon = VI_POWER;
        strlcpy(value, powerWifiOn ? "On" : "Off", sizeof(value));
        tint = valueColor = powerWifiOn ? V3C_GOOD : V3C_MUTED;
        break;
      case ROW_MODE: name = "Mode"; icon = VI_GLOBE; strlcpy(value, wifiModeName(), sizeof(value)); break;
      case ROW_SCAN: name = "Scan"; icon = VI_SCAN; off = !wifiOk; if(off) strlcpy(value, "Wi-Fi off", sizeof(value)); break;
      case ROW_RESCAN:
        name = netScanBusy() ? "Scanning..." : "Rescan"; icon = netScanBusy() ? VI_CLOCK : VI_SCAN;
        if(netScanBusy()) tint = V3C_AMBER;
        else if(netScanFailed()) { strlcpy(value, "failed", sizeof(value)); valueColor = V3C_RED; }
        break;
      case ROW_SAVED:
        name = saved[index];
        if(isConnected(name)) { icon = VI_CHECK; tint = valueColor = V3C_GOOD; strlcpy(value, "Connected", sizeof(value)); }
        else { icon = VI_WIFI; strlcpy(value, "Saved", sizeof(value)); }
        break;
      case ROW_AP:
        ap = &netScanAp(index);
        name = ap->ssid;
        if(isConnected(name)) { tint = valueColor = V3C_GOOD; strlcpy(value, "Connected", sizeof(value)); }
        else if(isSaved(name)) strlcpy(value, "Saved", sizeof(value));
        break;
      case ROW_CONNECT: name = "Connect"; icon = VI_WIFI; if(isConnected(target)) { tint = valueColor = V3C_GOOD; strlcpy(value, "Connected", sizeof(value)); } break;
      case ROW_PASSWORD: name = "Password"; icon = VI_PENCIL; break;
      case ROW_FORGET:
        name = "Forget"; icon = VI_CLEAR;
        if(forgetArmed) { tint = valueColor = V3C_AMBER; strlcpy(value, "push again", sizeof(value)); }
        break;
    }

    uint16_t text = off ? (focus ? V3C_MUTED : V3C_TICK) : focus ? V3C_BG : V3C_TEXT;
    uint16_t bg = focus ? (off ? V3C_OFF : V3C_LIME) : V3C_BG;
    if(focus) spr.fillSmoothRoundRect(6, y + 1, 300, 22, 8, bg, V3C_BG);
    uint16_t ic = focus || off ? text : tint;

    if(ap)
    {
      drawBars(14, y + 5, ap->rssi, ic, focus ? V3C_TICK : V3C_OFF);
      if(ap->enc) drawLock(284, y + 5, text, bg);
    }
    else v3sIcon(icon, 14, y + 4, ic);

    int right = ap ? 276 : 298;
    int valueW = *value ? v3sText(right, y + 16, value, VF_115B, focus || off ? text : valueColor, V3_RIGHT, 90) : 0;
    v3sText(40, y + 16, name, VF_13X, text, V3_LEFT, right - 46 - valueW);
  }

  if(rows > LIST_ROWS)
  {
    int h = max(12, 120 * LIST_ROWS / rows);
    spr.fillRect(312, 27, 3, 120, V3C_BAR_BG);
    spr.fillRect(312, 27 + (120 - h) * first / (rows - LIST_ROWS), 3, h, V3C_LIME);
  }
}

static void drawPassword()
{
  size_t len = strlen(pass);
  v3sHeader(VI_PENCIL, target, "Password", V3C_MUTED);

  // The password as typed; a long one shows its end
  const char *shown = pass;
  while(v3sTextWidth(shown, VF_17X) > 284) shown++;
  spr.fillSmoothRoundRect(8, 32, 304, 30, 6, V3C_PANEL, V3C_BG);
  int w = len ? v3sText(18, 53, shown, VF_17X, V3C_TEXT, V3_LEFT) : 0;
  spr.fillRect(19 + w, 38, 2, 18, V3C_LIME);

  // The picker: the choice in the middle, its neighbours beside it
  for(int k = -3 ; k <= 3 ; k++)
  {
    int i = ((pick + k) % PICK_COUNT + PICK_COUNT) % PICK_COUNT;
    int x = 160 + k * 44;
    bool focus = !k;
    char c[8];
    if(i == PICK_DEL) strlcpy(c, "Del", sizeof(c));
    else if(i == PICK_OK) strlcpy(c, "OK", sizeof(c));
    else if(pickChars[i - PICK_FIRST] == ' ') strlcpy(c, "Space", sizeof(c));
    else snprintf(c, sizeof(c), "%c", pickChars[i - PICK_FIRST]);

    uint16_t color = focus ? V3C_BG : i == PICK_DEL ? V3C_AMBER : i == PICK_OK ? V3C_GOOD : V3C_MUTED;
    if(focus) spr.fillSmoothRoundRect(x - 21, 76, 42, 40, 8, V3C_LIME, V3C_BG);
    v3sText(x, 102, c, strlen(c) > 1 ? VF_13X : VF_22X, color, V3_CENTER, 40);
  }

  char info[40];
  if(pick == PICK_OK && len < PASS_MIN) snprintf(info, sizeof(info), "needs %d characters or more", PASS_MIN);
  else snprintf(info, sizeof(info), "%u characters", (unsigned)len);
  v3sText(160, 140, info, VF_115B, pick == PICK_OK && len < PASS_MIN ? V3C_AMBER : V3C_MUTED, V3_CENTER);

  v3sFooter("choose", pick == PICK_DEL ? "delete" : pick == PICK_OK ? "connect" : "add", "back");
}

static void drawJoin()
{
  uint8_t state = netJoinState();
  v3sHeader(VI_WIFI, "Connect");

  bool busy = state == WIFI_JOIN_BUSY, ok = state == WIFI_JOIN_OK;
  uint16_t color = busy ? V3C_AMBER : ok ? V3C_GOOD : V3C_RED;
  const char *word = busy ? "Connecting..." : ok ? "Connected" :
                     state == WIFI_JOIN_PASSWORD ? "Wrong password" :
                     state == WIFI_JOIN_NOT_FOUND ? "Not found" : "Failed";

  v3sText(160, 46, target, VF_15X, V3C_TEXT, V3_CENTER, 304);
  v3sIcon(busy ? VI_CLOCK : ok ? VI_CHECK : VI_WARNING, 152, 60, color);
  v3sText(160, 104, word, VF_22X, color, V3_CENTER, 304);
  if(ok) v3sText(160, 132, getWiFiIPAddress(), VF_15X, V3C_MUTED, V3_CENTER);
  else if(!busy) v3sText(160, 132, "not saved", VF_115B, V3C_MUTED, V3_CENTER);

  v3sFooter(nullptr, busy ? nullptr : state == WIFI_JOIN_PASSWORD && !targetOpen ? "retry" : "OK", "back");
}

void wifiPageDraw()
{
  if(view == VIEW_PASS) { drawPassword(); return; }
  if(view == VIEW_JOIN) { drawJoin(); return; }

  char right[40] = "";
  uint16_t color = V3C_MUTED;
  if(view == VIEW_SCAN)
  {
    if(netScanBusy()) { strlcpy(right, "Scanning", sizeof(right)); color = V3C_AMBER; }
    else snprintf(right, sizeof(right), "%d found", netScanCount());
    v3sHeader(VI_SCAN, "Networks", right, color);
  }
  else if(view == VIEW_MAIN)
  {
    // The address in use, or what the radio is doing
    strlcpy(right, getWiFiIPAddress(), sizeof(right));
    if(WiFi.status() == WL_CONNECTED) color = V3C_GOOD;
    else if(WiFi.getMode() & WIFI_MODE_AP) { snprintf(right, sizeof(right), "Hotspot %s", getWiFiIPAddress()); color = V3C_AMBER; }
    else strlcpy(right, WiFi.getMode() == WIFI_MODE_NULL ? "Off" : "Joining", sizeof(right));
    v3sHeader(VI_WIFI, "Wi-Fi", right, color);
  }
  else v3sHeader(VI_WIFI, target);

  drawRows();
  v3sFooter("move", "select", "back");
}

#endif
