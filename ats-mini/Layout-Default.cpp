#include "Common.h"
#include "Themes.h"
#include "Utils.h"
#include "Menu.h"
#include "Draw.h"
#include "Layout-FT8.h"
#include "V3sUi.h"
#include "MenuScreen.h"
#include "Presets.h"

#if defined(BOARD_V3S)

// First line of the RDS radio text, else the program info
static const char *rdsLine()
{
  for(const char *rt = getRadioText() ; *rt ; rt += strlen(rt) + 1)
    return rt;
  return getProgramInfo();
}

// Name of the saved memory, else of the preset, on the tuned frequency; "" if none
static const char *channelName()
{
  static char name[PRESET_NAME_LEN];
  static uint32_t lastKey = 0, lastAt = 0;

  uint32_t hz = freqToHz(currentFrequency, currentMode) + (isSSB() ? currentBFO : 0);
  uint32_t key = hz ^ ((uint32_t)currentMode << 29);
  // The lists are long and change rarely: searched on a new frequency or once a second
  if(key == lastKey && millis() - lastAt < 1000) return(name);
  lastKey = key;
  lastAt = millis();
  name[0] = '\0';

  uint32_t near = currentMode == FM ? 20000 : isSSB() ? 100 : 500;
  auto matches = [&](uint32_t f, uint8_t mode)
  { return mode == currentMode && (f > hz ? f - hz : hz - f) <= near; };

  for(int i = 0 ; i < getTotalMemories() ; i++)
    if(memories[i].freq && matches(memories[i].freq, memories[i].mode))
    {
      memoryName(i, name, sizeof(name));
      return(name);
    }

  for(int i = 0 ; i < builtinPresetCount() ; i++)
  {
    Preset p;
    builtinPreset(i, &p);
    if((p.flags & PRESET_DELETED) || p.dig != FT8_DIG_OFF || !matches(p.freqHz, p.mode)) continue;
    presetCopyName(name, sizeof(name), p.name);
    break;
  }
  return(name);
}

static void drawSignalRow()
{
  char buf[16];
  int strength = getStrength(rssi);   // 1..17: S0..S9, then +10..+60 dB

  const char *name = getStationName();
  if((uint8_t)*name == 0xFF) name++;
  // A calling frequency name alone would read as "decoder on"
  if(ft8GetDigitalMode() == FT8_DIG_OFF)
  {
    if(!strcmp(name, "FT8")) name = "FT8 dial";
    else if(!strcmp(name, "SSTV")) name = "SSTV dial";
  }
  // This line leads to Memory: without a station name it says so
  int w;
  if(*name)
  {
    v3sIcon(VI_TOWER13, 83, 94, V3C_TEXT);
    w = v3sText(99, 105, name, VF_13X, V3C_TEXT, V3_LEFT, 218);
  }
  else
  {
    const char *saved = channelName();
    v3sIcon(VI_MEM14, 83, 93, *saved ? V3C_TEXT : V3C_MUTED);
    w = *saved ? v3sText(99, 105, saved, VF_13X, V3C_TEXT, V3_LEFT, 218)
               : v3sText(99, 105, "Memory", VF_11B, V3C_MUTED);
  }
  const char *rds = rdsLine();
  if(*rds && 317 - (99 + w + 8) > 30)
    v3sText(317, 105, rds, VF_11B, V3C_MUTED, V3_RIGHT, 317 - (99 + w + 8));

  if(strength <= 10) snprintf(buf, sizeof(buf), "S%d", strength - 1);
  else snprintf(buf, sizeof(buf), "+%d", (strength - 10) * 10);
  v3sText(84, 119, buf, VF_11X, V3C_GOOD);

  for(int i = 0 ; i < 12 ; i++)
  {
    bool on = i < strength * 12 / 17;
    // Starts clear of the widest label ("+60")
    spr.fillRect(108 + i * 6, 110, 5, 10, !on ? V3C_OFF : i < 8 ? V3C_GOOD : V3C_AMBER);
  }

  int x = 188 + v3sText(188, 119, "RSSI ", VF_10B, V3C_MUTED);
  snprintf(buf, sizeof(buf), "%u", rssi);
  x += v3sText(x, 119, buf, VF_11X, V3C_TEXT);
  v3sText(x, 119, " dBuV", VF_10B, V3C_MUTED);
  snprintf(buf, sizeof(buf), "%u", snr);
  w = v3sTextWidth(buf, VF_11X);
  v3sText(317, 119, buf, VF_11X, V3C_TEXT, V3_RIGHT);
  v3sText(317 - w, 119, "SNR ", VF_10B, V3C_MUTED, V3_RIGHT);
  v3sFocusRing(V3E_STATION, 81, 91, 239, 18);
  v3sFocusRing(V3E_SIGNAL, 81, 107, 239, 16);
}

// The V3S default screen (docs/design/v2.35)
void drawLayoutDefault(const char *statusLine1, const char *statusLine2)
{
  spr.fillSprite(V3C_BG);
  v3sStatusBar();

  // Mode and band badges, FM stereo
  const char *mode = ft8GetDisplayModeDesc();
  // Amber while the knob changes them in place
  bool modeEdit = v3sTileEditing() && currentCmd == CMD_MODE;
  bool bandEdit = v3sTileEditing() && currentCmd == CMD_BAND;
  spr.fillRoundRect(84, 22, 34, 16, 4, modeEdit ? V3C_AMBER : V3C_LIME);
  v3sText(101, 34, mode, VF_12X, V3C_BG, V3_CENTER);
  const char *bandName = getCurrentBand()->bandName;
  int bw = v3sTextWidth(bandName, VF_11X) + 10;
  if(bw < 40) bw = 40;
  if(bandEdit) spr.fillRoundRect(122, 22, bw, 16, 4, V3C_AMBER);
  else spr.drawRoundRect(122, 22, bw, 16, 4, V3C_LIME);
  v3sText(122 + bw / 2, 34, bandName, VF_11X, bandEdit ? V3C_BG : V3C_LIME, V3_CENTER);
  // Countdown to the auto confirm
  if(modeEdit) spr.fillRect(84, 39, 34 * v3sIdleLeft / 10, 2, V3C_AMBER);
  if(bandEdit) spr.fillRect(122, 39, bw * v3sIdleLeft / 10, 2, V3C_AMBER);
  v3sFocusRing(V3E_MODE, 82, 20, 38, 20);
  v3sFocusRing(V3E_BAND, 120, 20, bw + 4, 20);

  if(currentMode == FM && rx.getCurrentPilot())
  {
    v3sIcon(VI_STEREO16, 250, 22, V3C_GOOD);
    v3sText(317, 34, "Stereo", VF_11X, V3C_GOOD, V3_RIGHT);
    v3sFocusRing(V3E_STEREO, 246, 20, 74, 20);
  }

  v3sFrequency(currentCmd == CMD_FREQ ? getFreqInputPos() + (pushAndRotate || v3sDigitSel ? 0x80 : 0) : 100);
  drawSignalRow();

  // Left column: radio settings (menus have screens of their own)
  v3sInfoPanel();

  uint32_t dialFreq = isSSB()? (currentFrequency + currentBFO/1000) : currentFrequency;

  // Scan graph and status messages take the place of the history and the scale
  if(currentCmd == CMD_SCAN)
  {
    spr.fillRect(0, 124, 320, 46, V3C_BG);
    drawScanGraphs(dialFreq);
  }
  else if(statusLine1 || statusLine2)
  {
    spr.fillRect(0, 124, 320, 46, V3C_BG);
    drawWiFiStatus(statusLine1, statusLine2, STATUS_OFFSET_X, STATUS_OFFSET_Y);
  }
  else
  {
    v3sSignalHistory();
    v3sDial(dialFreq);
    v3sFocusHint();
  }
}

#else // Classic ESP32 layout

// Positions specific to this layout (the S-meter layout keeps the classic ones from Draw.h)
#define TOPBAR_H        18    // Status bar height
#define DEF_FREQ_Y      56    // Frequency vertical center
#define DEF_FUNIT_Y     39    // Frequency unit top
#define DEF_NAME_Y      88    // Station name / signal line top
#define CHIP_X         122    // Band chip left edge

//
// Segmented S-meter with dimmed empty segments, drawn on the status bar
//
static void drawBarSMeter(int strength, int x, int y, bool stereo, uint16_t bg)
{
  spr.drawTriangle(x + 1, y + 1, x + 11, y + 1, x + 6, y + 6, TH.smeter_icon);
  spr.drawLine(x + 6, y + 1, x + 6, y + 14, TH.smeter_icon);

  for(int i=0 ; i<17 ; i++)
  {
    uint16_t color = i >= strength ? TH.smeter_bar_empty : i < 10 ? TH.smeter_bar : TH.smeter_bar_plus;
    spr.fillRect(15 + x + i * 4, 2 + y, 2, 12, color);
  }

  // FM pilot: split the meter into two rows
  if(stereo) spr.fillRect(15 + x, 7 + y, 4 * 17 - 2, 2, bg);
}

void drawLayoutDefault(const char *statusLine1, const char *statusLine2)
{
  uint16_t panel = panelColor();

  // Status bar: S-meter, indicators, band & mode chips, WiFi, battery
  spr.fillRect(0, 0, 320, TOPBAR_H, panel);
  spr.drawFastHLine(0, TOPBAR_H - 1, 320, shadeColor(panel, 1));

  drawBarSMeter(getStrength(rssi), 1, 1, (currentMode==FM) && rx.getCurrentPilot(), panel);
  drawSaveIndicator(SAVE_OFFSET_X, 2);

  int cx = CHIP_X;
  cx += drawChip(getCurrentBand()->bandName, cx, 1, panel, TH.band_text, true) + 4;
  cx += drawChip(ft8GetDisplayModeDesc(), cx, 1, TH.mode_text, panel, false) + 4;
  if(muteOn(MUTE_MAIN))
    drawChip("MUTE", cx, 1, TH.box_off_text, TH.box_off_bg, true);

  bool has_voltage = drawBattery(BATT_OFFSET_X, 1);
  drawWiFiIndicator(has_voltage ? WIFI_OFFSET_X : BATT_OFFSET_X - 13, 1, panel);

  if(switchThemeEditor())
  {
    spr.setTextDatum(TR_DATUM);
    spr.setTextColor(TH.text_warn);
    spr.drawString(TH.name, 319, TOPBAR_H + 2, 2);
  }

  drawClockIp(TOPBAR_H + 2, true);

  // Frequency, units, and optionally a highlighted digit
  spr.setFreeFont(&Orbitron_Light_24);
  drawFrequency(
    currentFrequency,
    FREQ_OFFSET_X, DEF_FREQ_Y,
    FUNIT_OFFSET_X, DEF_FUNIT_Y,
    currentCmd == CMD_FREQ ? getFreqInputPos() + (pushAndRotate ? 0x80 : 0) : 100
  );

  // Station or channel name if present, otherwise signal quality
  if(*getStationName() == 0xFF)
    drawLongStationName(getStationName() + 1, MENU_OFFSET_X + 1 + 76 + MENU_DELTA_X + 2, DEF_NAME_Y + 4);
  else if(*getStationName())
    drawStationName(getStationName(), RDS_OFFSET_X + 40, DEF_NAME_Y);
  else
  {
    char text[40];
    sprintf(text, "RSSI %u dBuV    SNR %u dB", rssi, snr);
    spr.setTextDatum(TC_DATUM);
    spr.setTextColor(TH.text_muted);
    spr.drawString(text, RDS_OFFSET_X + 40, DEF_NAME_Y + 6, 2);
  }

  // Left-side menu/info bar
  drawSideBar(currentCmd, MENU_OFFSET_X, MENU_OFFSET_Y, MENU_DELTA_X);

  if(currentCmd == CMD_SCAN)
  {
    drawScanGraphs(isSSB()? (currentFrequency + currentBFO/1000) : currentFrequency);
  }
  else if(!drawWiFiStatus(statusLine1, statusLine2, STATUS_OFFSET_X, STATUS_OFFSET_Y))
  {
    // Show radio text if present, else show frequency scale
    if(*getRadioText() || *getProgramInfo())
      drawRadioText(STATUS_OFFSET_Y, STATUS_OFFSET_Y + 25);
    else
      drawScale(isSSB()? (currentFrequency + currentBFO/1000) : currentFrequency);
  }
}

#endif
