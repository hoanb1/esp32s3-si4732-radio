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

// Signal meter, on the row of Mode and Band: S units, bar, RSSI and SNR
static void drawSignal()
{
  char buf[16];
  int strength = getStrength(rssi);   // 1..17: S0..S9, then +10..+60 dB

  if(strength <= 10) snprintf(buf, sizeof(buf), "S%d", strength - 1);
  else snprintf(buf, sizeof(buf), "+%d", (strength - 10) * 10);
  v3sText(171, 34, buf, VF_11X, V3C_GOOD);

  for(int i = 0 ; i < 12 ; i++)
  {
    bool on = i < strength * 12 / 17;
    // Starts clear of the widest label ("+60")
    spr.fillRect(193 + i * 3, 25, 2, 10, !on ? V3C_OFF : i < 8 ? V3C_GOOD : V3C_AMBER);
  }

  // From the right: SNR, then RSSI before it
  snprintf(buf, sizeof(buf), "%u", snr);
  int x = 318 - v3sTextWidth(buf, VF_11X);
  v3sText(318, 34, buf, VF_11X, V3C_TEXT, V3_RIGHT);
  x -= v3sText(x - 1, 34, "SNR", VF_10B, V3C_MUTED, V3_RIGHT) + 6;
  snprintf(buf, sizeof(buf), "%u", rssi);
  v3sText(x, 34, buf, VF_11X, V3C_TEXT, V3_RIGHT);
  v3sText(x - v3sTextWidth(buf, VF_11X) - 1, 34, "RSSI", VF_10B, V3C_MUTED, V3_RIGHT);

  v3sFocusRing(V3E_SIGNAL, 167, 20, 153, 20);
}

// The station name on one line, in the largest font it fits, else on two lines.
// Returns the baseline of the last line used
static int drawName(const char *name, bool oneLine)
{
  const int x = 99, maxW = 219;
  static const V3sFontId fonts[] = { VF_17X, VF_15X, VF_13X };

  // Beside the radio text only one smaller line is free
  for(int i = oneLine ? 1 : 0 ; i < ITEM_COUNT(fonts) ; i++)
    if(v3sTextWidth(name, fonts[i]) <= maxW)
    {
      int y = oneLine ? 106 : 112;
      v3sText(x, y, name, fonts[i], V3C_TEXT);
      return y;
    }
  if(oneLine)
  {
    v3sText(x, 106, name, VF_13X, V3C_TEXT, V3_LEFT, maxW);
    return 106;
  }

  // Break at the last space the first line holds, else inside the word
  char head[64];
  int cut = 0, space = 0, len = strlen(name);
  while(cut < len && cut < (int)sizeof(head) - 1)
  {
    memcpy(head, name, cut + 1);
    head[cut + 1] = '\0';
    // Never between the bytes of one UTF-8 character
    if(((uint8_t)name[cut + 1] & 0xC0) != 0x80 && v3sTextWidth(head, VF_13X) > maxW) break;
    if(name[cut] == ' ') space = cut;
    cut++;
  }
  if(space) cut = space;
  while(cut && ((uint8_t)name[cut] & 0xC0) == 0x80) cut--;
  memcpy(head, name, cut);
  head[cut] = '\0';
  v3sText(x, 105, head, VF_13X, V3C_TEXT);
  v3sText(x, 120, name + cut + (name[cut] == ' '), VF_13X, V3C_TEXT, V3_LEFT, maxW);
  return 120;
}

static void drawStationRows()
{
  const char *name = getStationName();
  if((uint8_t)*name == 0xFF) name++;
  // A calling frequency name alone would read as "decoder on"
  if(!strcmp(name, "FT8")) name = "FT8 dial";
  else if(!strcmp(name, "SSTV")) name = "SSTV dial";
  const char *rds = rdsLine();
  // This line leads to Memory: without a station name it says so
  bool rdsName = *name;
  if(!rdsName) name = channelName();
  v3sIcon(rdsName ? VI_TOWER13 : VI_MEM14, 83, 95, *name ? V3C_TEXT : V3C_MUTED);
  if(*name) drawName(name, *rds);
  else v3sText(99, 106, "Memory", VF_11B, V3C_MUTED);
  if(*rds) v3sText(99, 120, rds, VF_11B, V3C_MUTED, V3_LEFT, 219);
  v3sFocusRing(V3E_STATION, 81, 91, 239, 33);
}

// The V3S main screen of every mode (docs/design/unified-modes.md). The decoder
// modes swap the radio's content for the decoder's; everything else is shared
void drawLayoutDefault(const char *statusLine1, const char *statusLine2)
{
  spr.fillSprite(V3C_BG);
  v3sStatusBar();

  bool decoder = ft8GetDigitalMode() != FT8_DIG_OFF;
  uint8_t hl = currentCmd == CMD_FREQ ? getFreqInputPos() + (pushAndRotate || v3sDigitSel ? 0x80 : 0) : 100;
  uint32_t dialFreq = isSSB()? (currentFrequency + currentBFO/1000) : currentFrequency;

  if(decoder)
  {
    bool compact = v3sCompact();
    int dy = compact ? -2 : 0;
    v3sModeBand(84, dy);
    v3sFrequency(hl, true, dy);
    if(compact)
    {
      // The slim line: a push on it brings the radio controls back
      spr.fillTriangle(6, 25, 16, 25, 11, 31, V3C_LIME);
      v3sText(21, 32, "Radio", VF_10B, V3C_MUTED);
    }
    else v3sDecoderButtons();
    ft8DrawContent(statusLine1);
    // A scan or a status message takes the place of the scale
    if(statusLine2)
    {
      spr.fillRect(0, 147, 320, 23, V3C_BG);
      v3sText(160, 163, statusLine2, VF_11X, V3C_TEXT, V3_CENTER, 316);
    }
    else if(!compact) v3sDial(dialFreq);
    v3sFocusHint();
    return;
  }

  v3sModeBand(84);

  if(currentMode == FM && rx.getCurrentPilot())
  {
    // Over the frequency unit
    v3sIcon(VI_STEREO16, 290, 47, V3C_GOOD);
    v3sText(318, 74, "Stereo", VF_105X, V3C_GOOD, V3_RIGHT);
    v3sFocusRing(V3E_STEREO, 277, 43, 43, 35);
  }

  drawSignal();
  v3sFrequency(hl);
  drawStationRows();

  // Left column: radio settings (menus have screens of their own)
  v3sInfoPanel();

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
