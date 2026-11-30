#include "Common.h"
#include "Themes.h"
#include "Utils.h"
#include "Menu.h"
#include "Draw.h"
#include "FreqFont.h"
#include "FreqUnit.h"
#include "Storage.h"
#include "V3sUi.h"
#include "Layout-FT8.h"
#include "MenuScreen.h"
#include "PowerSave.h"
#include "AutoCal.h"

#if defined(BOARD_V3S)

#include <WiFi.h>
#include "V3sAssets.h"

uint8_t v3sTabFocus = V3E_MENU;
uint8_t v3sTabSel = V3E_MENU;
uint16_t v3sMemHidden;
uint8_t v3sIdleLeft = 0;
bool v3sTabHint = false;
bool v3sDigitSel = false;

static const V3sFont *const fonts[] =
{
  &F10B, &F10X, &F105B, &F105X, &F11B, &F11X, &F115B, &F115X, &F12X, &F13X, &F15X, &F17X, &F22X, &F42X
};

static const V3sIcon *const icons[] =
{
  &I_CLOCK13, &I_WIFI15, &I_SAVE12, &I_STEP11, &I_BW11, &I_VOL11, &I_AGC11, &I_STEREO16, &I_TOWER13,
  &I_TUNE14, &I_VOL14, &I_MEM14, &I_MENU14, &I_CLOCK12, &I_WIFI14, &I_CLOCK11, &I_RX10, &I_UP10, &I_BOLT10,
  &I_BACK, &I_MODE, &I_BAND, &I_VIEW, &I_CLEAR, &I_VOLUME, &I_STEPS, &I_SEEK,
  &I_SCAN, &I_MEMORY, &I_SQUELCH, &I_BANDWIDTH, &I_AGC, &I_AVC, &I_SOFTMUTE, &I_GEAR,
  &I_TARGET, &I_INFO, &I_SUN, &I_RDS, &I_CLOCK, &I_GLOBE, &I_PALETTE, &I_LAYOUT,
  &I_ZOOM, &I_SCROLL, &I_MOON, &I_POWER, &I_DOWNLOAD, &I_WIFI, &I_PERSON, &I_SEND,
  &I_PENCIL, &I_PLAY, &I_UP, &I_DOWN, &I_CHECK, &I_WARNING, &I_TURN, &I_PUSH,
  &I_HOLD, &I_IMAGE14
};

// Blend a w x h block of 4-bit alpha pixels into the sprite
static void blit(const uint8_t *bits, int x, int y, int w, int h, uint16_t color)
{
  uint16_t *fb = (uint16_t *)spr.getPointer();
  if(!fb) return;

  int i = 0;
  for(int row = y ; row < y + h ; row++)
    for(int col = x ; col < x + w ; col++, i++)
    {
      uint8_t a = (i & 1) ? bits[i >> 1] & 0x0F : bits[i >> 1] >> 4;
      if(!a || col < 0 || col >= 320 || row < 0 || row >= SPR_BAND_H) continue;
      uint16_t *p = &fb[row * 320 + col];   // The sprite stores pixels byte-swapped
      uint16_t c = a == 15 ? color : spr.alphaBlend(a * 17, color, __builtin_bswap16(*p));
      *p = __builtin_bswap16(c);
    }
}

static const V3sGlyph &glyphOf(const V3sFont *f, char c)
{
  uint8_t u = (uint8_t)c;
  return f->glyphs[(u < 32 || u > 126 ? '?' : u) - 32];
}

// UTF-8 continuation bytes draw nothing, so a non-ASCII letter shows as one '?'
static inline bool skipByte(char c) { return ((uint8_t)c & 0xC0) == 0x80; }

int v3sTextWidth(const char *text, V3sFontId font)
{
  int w4 = 0;
  for(const char *p = text ; *p ; p++)
    if(!skipByte(*p)) w4 += glyphOf(fonts[font], *p).adv4;
  return (w4 + 2) >> 2;
}

int v3sText(int x, int y, const char *text, V3sFontId font, uint16_t color, V3sAlign align, int maxW)
{
  const V3sFont *f = fonts[font];
  int width = v3sTextWidth(text, font);
  bool cut = maxW > 0 && width > maxW;
  int limit4 = 0;

  if(cut)
  {
    int dots = v3sTextWidth("..", font);
    int w4 = 0;
    for(const char *p = text ; *p ; p++)
    {
      if(skipByte(*p)) continue;
      int next = w4 + glyphOf(f, *p).adv4;
      if(((next + 2) >> 2) + dots > maxW) break;
      w4 = next;
    }
    limit4 = w4;
    width = ((w4 + 2) >> 2) + dots;
  }

  if(align == V3_CENTER) x -= width / 2;
  else if(align == V3_RIGHT) x -= width;

  int x4 = x * 4;
  auto put = [&](char c)
  {
    const V3sGlyph &g = glyphOf(f, c);
    if(g.w) blit(f->bits + g.offset, ((x4 + 2) >> 2) + g.xoff, y + g.yoff, g.w, g.h, color);
    x4 += g.adv4;
  };

  for(const char *p = text ; *p ; p++)
  {
    if(skipByte(*p)) continue;
    if(cut && x4 - x * 4 >= limit4) break;
    put(*p);
  }
  if(cut) { put('.'); put('.'); }
  return width;
}

void v3sIcon(V3sIconId icon, int x, int y, uint16_t color)
{
  const V3sIcon *i = icons[icon];
  blit(i->bits, x - 1, y - 1, i->side, i->side, color);   // 1 px padding in the bitmap
}

void v3sBattery(int x, int y, int w, int h, int percent)
{
  spr.drawRect(x, y, w, h, V3C_TEXT);
  spr.fillRect(x + w, y + h / 2 - 2, 2, 4, V3C_TEXT);
  int full = w - 4;
  int fill = percent < 0 ? full : (full * percent + 50) / 100;
  if(fill > 0) spr.fillRect(x + 2, y + 2, fill, h - 4, percent >= 0 && percent <= 15 ? V3C_RED : V3C_GOOD);
}

// Strikes through an icon of the given size: its feature is off. The gap in the
// colour behind keeps the stroke readable over the icon
static void strike(int x, int y, int size, uint16_t color, uint16_t behind)
{
  spr.drawWideLine(x + 1, y, x + size - 1, y + size - 2, 4, behind);
  spr.drawWideLine(x + 1, y, x + size - 1, y + size - 2, 2, color);
}

// The speaker amplifier is off without the user having muted it
static bool ampOff()
{
  return muteOn(MUTE_SQUELCH) || autoCalActive();
}

// Wi-Fi state, never hidden: off = dim and struck through, joining = dim,
// own hotspot = amber, connected = good
V3sWifiState v3sWifiIcon(V3sIconId icon, int x, int y, int size)
{
  wifi_mode_t mode = WiFi.getMode();
  V3sWifiState state = mode == WIFI_MODE_NULL ? V3_WIFI_OFF :
    (mode & WIFI_MODE_STA) && WiFi.status() == WL_CONNECTED ? V3_WIFI_ON :
    (mode & WIFI_MODE_AP) ? V3_WIFI_AP : V3_WIFI_JOINING;
  uint16_t color = state == V3_WIFI_ON ? V3C_GOOD : state == V3_WIFI_AP ? V3C_AMBER : V3C_OFF;
  v3sIcon(icon, x, y, color);
  if(state == V3_WIFI_OFF) strike(x, y, size, V3C_MUTED, V3C_PANEL);
  return state;
}

//
// Knob focus
//
static bool focused(uint8_t e)
{
  return currentCmd == CMD_TABS && v3sTabFocus == e;
}

static bool elementShown(uint8_t e)
{
  switch(e)
  {
    case V3E_IP:     return !switchThemeEditor() && *getWiFiIPAddress();
    case V3E_TIMER:  return !switchThemeEditor() && sleepTimerLeft();
    case V3E_STEREO: return currentMode == FM && rx.getCurrentPilot();
    default:         return true;
  }
}

// Reading order of the knob on the radio screen and on the decoder screens
static const uint8_t radioRing[] =
{
  V3E_BACK, V3E_CLOCK, V3E_IP, V3E_TIMER, V3E_VOLUME, V3E_WIFI, V3E_BATTERY,
  V3E_SEEK_DOWN, V3E_FREQ, V3E_SEEK_UP, V3E_MODE, V3E_BAND, V3E_STEREO,
  V3E_STEP, V3E_BW, V3E_AGC, V3E_SCAN, V3E_MENU, V3E_STATION, V3E_SIGNAL,
};
static const uint8_t decoderRing[] =
{
  V3E_BACK, V3E_DECODER, V3E_FREQ, V3E_BAND, V3E_CLOCK, V3E_WIFI, V3E_BATTERY,
  V3E_VOLUME, V3E_MEMORY, V3E_SCAN, V3E_MENU,
};

static const uint8_t *focusRing(int &count)
{
  bool decoder = ft8GetDigitalMode() != FT8_DIG_OFF;
  count = decoder ? ITEM_COUNT(decoderRing) : ITEM_COUNT(radioRing);
  return decoder ? decoderRing : radioRing;
}

// Position of e in the ring, -1 if this screen does not have it
static int ringIndex(const uint8_t *ring, int count, uint8_t e)
{
  for(int i = 0 ; i < count ; i++)
    if(ring[i] == e) return i;
  return -1;
}

uint8_t v3sFocusStep(uint8_t e, int dir)
{
  int count;
  const uint8_t *ring = focusRing(count);
  int i = ringIndex(ring, count, e);
  if(i < 0) i = 0;
  do i = (i + count + dir) % count; while(!elementShown(ring[i]));
  return ring[i];
}

uint8_t v3sFocusVisible(uint8_t e)
{
  int count;
  const uint8_t *ring = focusRing(count);
  int i = ringIndex(ring, count, e);
  // Memory is the station line on the radio screen and a tab on the decoder screens
  if(i < 0 && (e == V3E_MEMORY || e == V3E_STATION))
    i = ringIndex(ring, count, e == V3E_MEMORY ? V3E_STATION : V3E_MEMORY);
  if(i < 0) return V3E_MENU;
  while(!elementShown(ring[i])) i--;   // Back, the first, is always there
  return ring[i];
}

void v3sFocusRing(uint8_t e, int x, int y, int w, int h)
{
  if(!focused(e)) return;
  spr.drawRoundRect(x, y, w, h, 5, V3C_TEXT);
  spr.drawRoundRect(x + 1, y + 1, w - 2, h - 2, 4, V3C_TEXT);
}

// Speaker volume and mute in the status bar. A push there opens Volume
static void statusVolume()
{
  bool focus = focused(V3E_VOLUME);
  bool edit = currentCmd == CMD_VOLUME;
  bool on = focus || edit;
  if(on) spr.fillRoundRect(158, 2, 51, 15, 4, edit ? V3C_AMBER : V3C_LIME);

  bool muted = muteOn(MUTE_MAIN) || ft8IsSpeakerMuted() || !powerSpeakerOn;
  char buf[12];
  if(muted) strcpy(buf, "Mute");
  else if(muteOn(MUTE_SQUELCH)) snprintf(buf, sizeof(buf), "%d/sq", volume);
  else snprintf(buf, sizeof(buf), "%d", volume);

  // Muted: red. Amplifier off (squelch closed, Auto Cal): amber. Both struck through
  bool off = muted || ampOff();
  uint16_t color = muted ? V3C_RED : off ? V3C_AMBER : V3C_LIME;
  // Colours would vanish on the highlight: there the stroke and the word say it
  v3sIcon(VI_VOL14, 161, 3, on ? V3C_BG : color);
  if(off) strike(161, 3, 14, on ? V3C_BG : color, on ? (edit ? V3C_AMBER : V3C_LIME) : V3C_PANEL);
  v3sText(178, 14, buf, VF_11X, on ? V3C_BG : muted ? V3C_RED : V3C_TEXT, V3_LEFT, 31);
  // Countdown to the auto exit
  if(edit) spr.fillRect(158, 17, 51 * v3sIdleLeft / 10, 2, V3C_TEXT);
}

void v3sStatusBar()
{
  char buf[24];
  spr.fillRect(0, 0, 320, 19, V3C_PANEL);

  v3sIcon(VI_CLOCK13, 4, 3, V3C_MUTED);
  const char *time = clockGet();
  v3sText(20, 14, time ? time : "--:--", VF_13X, V3C_TEXT);
  v3sFocusRing(V3E_CLOCK, 1, 0, 57, 19);

  if(switchThemeEditor())
    v3sText(62, 14, TH.name, VF_105B, V3C_AMBER, V3_LEFT, 78);
  else
  {
    int w = v3sText(62, 14, getWiFiIPAddress(), VF_105B, V3C_MUTED, V3_LEFT, sleepTimerLeft() ? 61 : 93);
    v3sFocusRing(V3E_IP, 59, 0, w + 6, 19);
  }
  // The running Sleep Timer and its minutes, between the address and the speaker
  if(!switchThemeEditor() && sleepTimerLeft())
  {
    char left[4];
    snprintf(left, sizeof(left), "%u", sleepTimerLeft());
    // A crescent smaller than the menu icon: three digits must fit beside it
    spr.fillSmoothCircle(131, 10, 5, V3C_AMBER);
    spr.fillSmoothCircle(134, 8, 4, V3C_PANEL);
    v3sText(155, 14, left, VF_105B, V3C_AMBER, V3_RIGHT);
    v3sFocusRing(V3E_TIMER, 123, 0, 35, 19);
  }

  if(switchThemeEditor()) v3sIcon(VI_SAVE12, 143, 3, V3C_AMBER);
  statusVolume();

  V3sWifiState wifi = v3sWifiIcon(VI_WIFI15, 214, 2, 15);
  if(wifi == V3_WIFI_ON)
  {
    snprintf(buf, sizeof(buf), "%d", (int)WiFi.RSSI());
    v3sText(231, 14, buf, VF_105B, V3C_TEXT);
  }
  else if(wifi == V3_WIFI_AP)
    v3sText(231, 14, "AP", VF_105B, V3C_AMBER);
  v3sFocusRing(V3E_WIFI, 211, 0, 46, 19);

  int percent = batteryPercent();
  v3sBattery(262, 5, 15, 9, percent);
  if(percent < 0)
    v3sIcon(VI_BOLT10, 288, 4, V3C_AMBER);
  else
  {
    snprintf(buf, sizeof(buf), "%d%%", percent);
    v3sText(317, 14, buf, VF_11X, V3C_TEXT, V3_RIGHT);
  }
  v3sFocusRing(V3E_BATTERY, 258, 0, 62, 19);
}

// Signal history, newest last
#define SIG_POINTS 137
static uint8_t sigHistory[SIG_POINTS];

void v3sSignalSample(uint8_t level)
{
  memmove(sigHistory, sigHistory + 1, SIG_POINTS - 1);
  sigHistory[SIG_POINTS - 1] = level;
}

static void infoRow(int row, V3sIconId icon, const char *label, const char *value)
{
  static const uint16_t tileCmd[3] = { CMD_STEP, CMD_BANDWIDTH, CMD_AGC };
  int y = 25 + row * 15;
  // The tile under the encoder, or the one being edited in place
  bool focus = focused(V3E_STEP + row);
  bool edit = v3sTileEditing() && currentCmd == tileCmd[row];
  if(focus) spr.fillRoundRect(4, y - 2, 74, 15, 4, V3C_LIME);
  if(edit) spr.fillRoundRect(4, y - 2, 74, 15, 4, V3C_AMBER);
  bool on = focus || edit;
  v3sIcon(icon, 6, y, on ? V3C_BG : V3C_LIME);
  int w = v3sText(20, y + 9, label, VF_10B, on ? V3C_BG : V3C_MUTED);
  v3sText(76, y + 9, value, VF_115X, on ? V3C_BG : V3C_TEXT, V3_RIGHT, 76 - 22 - w);
  // Countdown to the auto confirm
  if(edit) spr.fillRect(4, y + 12, 74 * v3sIdleLeft / 10, 1, V3C_TEXT);
}

// A button of the radio screen: icon over its label, focused by the knob
static void navButton(int x, uint8_t element, V3sIconId icon, int size, const char *label)
{
  bool focus = focused(element);
  if(focus)
  {
    spr.fillRoundRect(x, 74, 38, 48, 7, V3C_TEXT);
    spr.fillRoundRect(x + 2, 76, 34, 44, 5, V3C_LIME);
  }
  else
  {
    spr.fillRoundRect(x, 74, 38, 48, 7, V3C_PANEL);
    spr.drawRoundRect(x, 74, 38, 48, 7, V3C_LINE);
  }
  v3sIcon(icon, x + 19 - size / 2, 90 - size / 2, focus ? V3C_BG : V3C_LIME);
  v3sText(x + 19, 114, label, VF_11X, focus ? V3C_BG : V3C_TEXT, V3_CENTER);
}

void v3sInfoPanel()
{
  char buf[16];
  spr.fillRoundRect(2, 22, 78, 49, 5, V3C_PANEL);
  spr.drawRoundRect(2, 22, 78, 49, 5, V3C_LINE);

  infoRow(0, VI_STEP11, "Step", getCurrentStep()->desc);
  infoRow(1, VI_BW11, "BW", getCurrentBandwidth()->desc);

  if(!agcNdx && !agcIdx) strcpy(buf, "On");
  else snprintf(buf, sizeof(buf), "Att %d", agcNdx);
  infoRow(2, VI_AGC11, "AGC", buf);

  // Scan and Menu, under the tiles
  navButton(2, V3E_SCAN, VI_SCAN, 16, "Scan");
  navButton(42, V3E_MENU, VI_MENU14, 14, "Menu");
}

// Signal history, across the screen under the S-meter row
void v3sSignalHistory()
{
  spr.fillRoundRect(2, 124, 316, 22, 5, V3C_PANEL);
  v3sText(7, 139, "Signal", VF_10B, V3C_MUTED);
  for(int i = 0 ; i < SIG_POINTS ; i++)
  {
    int h = sigHistory[i] * 18 / 64;
    if(h > 18) h = 18;
    if(h > 0) spr.fillRect(40 + i * 2, 144 - h, 2, h, V3C_LIME);
  }
  spr.drawFastHLine(40, 144, SIG_POINTS * 2, V3C_LINE);
}

// The "<" and ">" Seek buttons beside the frequency, focused by the knob like a tile
void v3sSeekButtons()
{
  for(int i = 0 ; i < 2 ; i++)
  {
    int x = i ? 298 : 276, cx = x + 10, d = i ? 5 : -5;
    bool focus = focused(i ? V3E_SEEK_UP : V3E_SEEK_DOWN);
    if(focus)
    {
      spr.fillRoundRect(x, 48, 21, 21, 6, V3C_TEXT);
      spr.fillRoundRect(x + 2, 50, 17, 17, 4, V3C_LIME);
    }
    else
    {
      spr.fillRoundRect(x, 48, 21, 21, 6, V3C_PANEL);
      spr.drawRoundRect(x, 48, 21, 21, 6, V3C_LINE);
    }
    spr.fillTriangle(cx + d, 58, cx - d, 52, cx - d, 64, focus ? V3C_BG : V3C_LIME);
  }
}

// hl: digit selected by the encoder (see getFreqInputPos), top bit: digit selector on, 100: none
void v3sFrequency(uint8_t hl)
{
  const int right = 272, left = 82, sp = 11;  // sp: pitch of the small digits
  char text[16], widest[16], tail[8] = "";
  bool fm = currentMode == FM, mhz = freqUnitMhz();
  bool selectOn = hl & 0x80;
  hl &= 0x7F;
  // Dimmed while the knob is elsewhere on the screen
  uint16_t ink = currentCmd == CMD_TABS && v3sTabHint && v3sTabFocus != V3E_FREQ ? V3C_MUTED : V3C_AMBER;

  // Big digits: "7.906" MHz or "7 906" kHz. SSB adds the Hz as small digits
  uint32_t hz = fm ? currentFrequency * 10000UL
    : (uint32_t)currentFrequency * 1000 + (isSSB() ? currentBFO : 0);
  freqUnitFormat(text, sizeof(text), hz, fm, mhz);
  if(!fm && isSSB()) snprintf(tail, sizeof(tail), "%03lu", (unsigned long)(hz % 1000));
  int small = strlen(tail);
  // Space before the small digits, wider in kHz where it holds the decimal dot.
  // Reserved outside FM even when empty (AM), so the number stays where it is
  int tailGap = mhz ? 3 : 6;
  int tailW = fm ? 0 : 3 * sp + tailGap;

  // One layout per band and unit: cells and digit size come from the band's widest
  // value, never from the value shown
  freqUnitFormat(widest, sizeof(widest), getCurrentBand()->maximumFreq * (fm ? 10000UL : 1000UL), fm, mhz);
  static const FreqDigits *const sizes[] = { &freqDigits37, &freqDigits31, &freqDigits25, &freqDigits21, &freqDigits19 };
  const FreqDigits *set = sizes[0];
  for(int i = 0 ; i < ITEM_COUNT(sizes) ; i++)
  {
    set = sizes[i];
    int width = tailW;
    for(const char *c = widest ; *c ; c++)
      width += *c == '.' ? (set->w + 2) * 7 / 20 : *c == ' ' ? set->h / 7 : set->w + 2;
    if(width <= right - left) break;
  }
  int w = set->w, h = set->h, pitch = w + 2, dotW = pitch * 7 / 20, gapW = h / 7;
  int y = 67 - h / 2;

  // Left edge and width of every digit cell, from the right
  int px[16], pw[16], count = 0;
  for(int i = 2 ; i >= 3 - small ; i--, count++)
  {
    px[count] = right - (3 - i) * sp;
    pw[count] = sp - 1;
    char c[2] = { tail[i], 0 };
    v3sText(px[count] + sp / 2, y + h, c, VF_17X, ink, V3_CENTER);
  }
  if(small && !mhz)
    spr.fillRoundRect(right - 3 * sp - 5, y + h - 4, 4, 4, 1, ink);

  // Walk the widest value from the right; cells the shown value does not reach stay blank
  int edge = right - tailW;  // Right edge of the next big digit
  int next = strlen(text) - 1;
  for(int i = strlen(widest) - 1 ; i >= 0 && count < ITEM_COUNT(px) ; i--)
  {
    if(widest[i] == '.')
    {
      int dot = h / 8 + 1;
      spr.fillRoundRect(edge + 1 - (dotW + 2 + dot) / 2, y + h - dot, dot, dot, 1, ink);
      edge -= dotW;
    }
    else if(widest[i] == ' ')
      edge -= gapW;
    else
    {
      while(next >= 0 && !isdigit((unsigned char)text[next])) next--;
      px[count] = edge - w;
      pw[count] = w;
      if(next >= 0) drawFreqDigit(px[count], y, *set, text[next--], ink);
      count++;
      edge -= pitch;
    }
  }

  v3sText(278, 91, mhz ? "MHz" : "kHz", VF_15X, ink);
  v3sFocusRing(V3E_FREQ, left - 2, y - 4, right - left + 4, h + 8);
  if(currentCmd == CMD_FREQ) // Countdown to the auto exit
    spr.fillRect(left, 42, (right - left) * v3sIdleLeft / 10, 2, V3C_AMBER);

  // Underline of the selected digit; odd positions (steps of 5) cover two digits
  if(hl < (fm ? 9 : 15))
  {
    // Places count from 10 kHz on FM and from 1 Hz elsewhere: take off the ones not shown
    int lowest = fm ? (mhz ? 0 : -1) : small ? 3 - small : 3;
    int low = hl / 2 - lowest, high = low + (hl & 1);
    if(low < 0) return;
    // Positions past the leftmost digit are its leading zeros
    auto digitX = [&](int d) { return d < count ? px[d] : px[count - 1] - (d - count + 1) * pitch; };
    int x0 = digitX(high);
    int x1 = digitX(low) + (low < count ? pw[low] : w);
    if(x0 < left) x0 = left;
    spr.fillRect(x0, y + h + 2, x1 - x0, 3, selectOn ? V3C_RED : V3C_LIME);
  }
}

void v3sDial(uint32_t freq)
{
  spr.fillRect(0, 147, 320, 23, V3C_PANEL);

  const Band *band = getCurrentBand();
  uint32_t minUnit = band->minimumFreq / 10;
  uint32_t maxUnit = band->maximumFreq / 10;

  // 16 px per scale unit (10 dial steps), the tuned frequency in the middle
  for(int32_t unit = (int32_t)(freq / 10) - 11 ; unit <= (int32_t)(freq / 10) + 11 ; unit++)
  {
    int x = 160 + (unit * 10 - (int32_t)freq) * 16 / 10;
    if(unit < (int32_t)minUnit || unit > (int32_t)maxUnit || x < 0 || x >= 320) continue;

    bool major = !(unit % 5);
    spr.drawFastVLine(x, 148, major ? 7 : 4, major ? V3C_MUTED : V3C_TICK);
    if(major)
    {
      char label[12];
      // A scale unit is 100 kHz on FM and 10 kHz elsewhere
      if(!freqUnitMhz()) snprintf(label, sizeof(label), "%ld", (long)(unit * (currentMode == FM ? 100 : 10)));
      else if(currentMode == FM) snprintf(label, sizeof(label), "%ld.%ld", (long)(unit / 10), (long)(unit % 10));
      else snprintf(label, sizeof(label), "%ld.%02ld", (long)(unit / 100), (long)(unit % 100));
      bool centre = x > 152 && x < 168;
      if(x > 12 && x < 308)
        v3sText(x, 166, label, centre ? VF_105X : VF_105B, centre ? V3C_TEXT : V3C_MUTED, V3_CENTER);
    }
  }

  spr.fillTriangle(154, 147, 166, 147, 160, 153, V3C_NEEDLE);
  spr.fillRect(159, 151, 2, 6, V3C_NEEDLE);
}

// Tab shown as active: the one that leads to the current command
static uint8_t activeTab()
{
  if(v3sTileEditing()) return V3E_COUNT;
  switch(currentCmd)
  {
    case CMD_VOLUME: return V3E_VOLUME;
    case CMD_MEMORY: return V3E_MEMORY;
    case CMD_SCAN:   return V3E_SCAN;
    case CMD_FREQ:
    case CMD_NONE:
    case CMD_SEEK:   return V3E_COUNT;
    default:         return V3E_MENU;
  }
}

// Where a push on the element leads, for the hint
static const char *elementTarget(uint8_t e)
{
  static const char *const names[V3E_COUNT] =
  {
    "back", "UTC offset", "network", "sleep timer", "volume", "Wi-Fi", "power",
    "seek", "tune", "seek", "mode", "band", "FM settings",
    "step", "bandwidth", "AGC", "memory", "AGC",
    "memory", "scan", "menu", "decoder",
  };
  return e < V3E_COUNT ? names[e] : "";
}

// While the knob moves: the Back pill, or what a push opens, over the strip above
// the dial (radio screen) or the tabs (decoder screens)
void v3sFocusHint()
{
  if(currentCmd != CMD_TABS) return;
  bool digital = ft8GetDigitalMode() != FT8_DIG_OFF;
  bool back = v3sTabFocus == V3E_BACK;
  if(!back && !v3sTabHint) return;

  // Say what the knob does now
  spr.fillRect(0, 124, 320, 23, V3C_PANEL);
  if(back)
  {
    // The Back row of the focus ring, drawn like a focused tab
    spr.fillRoundRect(1, 126, 62, 20, 10, V3C_TEXT);
    spr.fillRoundRect(3, 128, 58, 16, 8, V3C_LIME);
    v3sText(32, 140, "Back", VF_11X, V3C_BG, V3_CENTER);
    v3sText(200, 140, digital ? "Push: back - Hold: back" : "Push: back", VF_115X, V3C_TEXT, V3_CENTER);
  }
  else
  {
    char hint[48];
    snprintf(hint, sizeof(hint), "%s - Push: %s", digital ? "Hold: back" : "Turn: move",
             elementTarget(v3sTabFocus));
    v3sText(160, 140, hint, VF_115X, V3C_TEXT, V3_CENTER);
  }
}

void v3sTabBar()
{
  // Decoder screens only (the radio screen has no tab bar). They have no speaker,
  // so Volume is a tab there
  static const struct { uint8_t element; V3sIconId icon; const char *label; } tabs[] =
  {
    { V3E_VOLUME, VI_VOL14,  "Volume" },
    { V3E_MEMORY, VI_MEM14,  "Memory" },
    { V3E_SCAN,   VI_SCAN,   "Scan" },
    { V3E_MENU,   VI_MENU14, "Menu" },
  };
  int count = ITEM_COUNT(tabs), tw = 320 / count;

  spr.fillRect(0, 147, 320, 23, V3C_BG);
  spr.drawFastHLine(0, 147, 320, V3C_LINE);

  bool knob = currentCmd == CMD_TABS;
  uint8_t active = knob ? v3sTabFocus : activeTab();

  v3sFocusHint();

  for(int i = 0 ; i < count ; i++)
  {
    const auto &tab = tabs[i];
    int x = i * tw;
    bool on = tab.element == active;
    if(on && knob)
    {
      // The encoder focus: a lime pill with a white ring
      spr.fillRoundRect(x + 1, 149, tw - 2, 20, 10, V3C_TEXT);
      spr.fillRoundRect(x + 3, 151, tw - 6, 16, 8, V3C_LIME);
    }
    // On the filled pill the content is dark
    bool pill = on && knob;
    uint16_t color = pill ? V3C_BG : knob ? V3C_TEXT : on ? V3C_LIME : V3C_MUTED;
    // The tab's own background, for the gap behind a strike
    uint16_t behind = pill ? V3C_LIME : V3C_PANEL;

    // The Volume tab carries the state: mute, or the level while the knob sets it
    bool vol = tab.element == V3E_VOLUME;
    bool muted = vol && (muteOn(MUTE_MAIN) || ft8IsSpeakerMuted() || !powerSpeakerOn);
    bool setting = vol && currentCmd == CMD_VOLUME;
    if(on && !knob && !setting) spr.fillRect(x + tw / 2 - 20, 168, 40, 2, V3C_LIME);
    int level = ft8GetAdcVolume();
    char text[12];
    if(muted) strcpy(text, "Mute");
    else if(vol) snprintf(text, sizeof(text), "Dec %d", level);
    else strlcpy(text, tab.label, sizeof(text));

    // Icon and label centred in the tab. The scan icon is the larger one
    int iw = tab.icon == VI_SCAN ? 16 : 14;
    int ix = x + (tw - iw - 3 - v3sTextWidth(text, VF_11X)) / 2;
    v3sIcon(tab.icon, ix, iw == 16 ? 150 : 152, color);
    if(vol && (muted || ampOff())) strike(ix, 152, 14, pill ? color : muted ? V3C_RED : V3C_AMBER, behind);
    v3sText(ix + iw + 3, 163, text, VF_11X, color);

    if(setting)
    {
      // Countdown to the auto exit
      int bx = x + (tw - 56) / 2;
      spr.fillRect(bx, 148, 56 * v3sIdleLeft / 10, 2, V3C_AMBER);
      int w = constrain(level - 36, 0, 63 - 36) * 56 / (63 - 36);
      spr.fillRect(bx, 166, 56, 4, V3C_BAR_BG);
      spr.fillRect(bx, 166, w, 4, muted ? V3C_MUTED : V3C_LIME);
    }
  }
}

#endif // BOARD_V3S
