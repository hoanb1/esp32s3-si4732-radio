#include "Common.h"
#include "Themes.h"
#include "Storage.h"
#include "Utils.h"
#include "Menu.h"
#include "Draw.h"
#include "Layout-FT8.h"
#include "StationEdit.h"
#include "PerfMon.h"
#include "MenuScreen.h"
#include "FreqFont.h"
#include "FreqUnit.h"
#include "V3sUi.h"

//
// Move a color up (steps > 0) or down the RGB332 grid by whole levels
//
uint16_t shadeColor(uint16_t color, int8_t steps)
{
  int r = (color >> 13) + steps;
  int g = ((color >> 8) & 7) + steps;
  int b = ((color >> 3) & 3) + (steps > 0 ? (steps + 1) / 2 : -((1 - steps) / 2));
  r = r < 0 ? 0 : r > 7 ? 7 : r;
  g = g < 0 ? 0 : g > 7 ? 7 : g;
  b = b < 0 ? 0 : b > 3 ? 3 : b;
  return C332(r, g, b);
}

//
// Background of status bars: one step lighter than a dark theme, darker than a light one
//
uint16_t panelColor()
{
  uint16_t bg = TH.bg;
  int lum = (bg >> 11) * 2 + ((bg >> 5) & 0x3F) + (bg & 0x1F) * 2;
  return lum > 128 ? shadeColor(bg, -1) : shadeColor(bg, 1);
}

//
// Draw a small rounded label, return its width
//
int drawChip(const char *text, int x, int y, uint16_t fg, uint16_t bg, bool filled)
{
  int w = spr.textWidth(text, 2) + 8;
  if(filled)
    spr.fillRoundRect(x, y, w, 15, 3, bg);
  else
    spr.drawRoundRect(x, y, w, 15, 3, fg);
  spr.setTextDatum(MC_DATUM);
  spr.setTextColor(fg);
  spr.drawString(text, x + w / 2, y + 8, 2);
  return w;
}

//
// Draw preferences write indicator
//
void drawSaveIndicator(int x, int y)
{
  if(prefsAreWritten() || switchThemeEditor())
  {
    // Draw preferences write request icon
    spr.fillRect(x+3, y+2, 3, 5, TH.save_icon);
    spr.fillTriangle(x+1, y+7, x+7, y+7, x+4, y+10, TH.save_icon);
    spr.drawLine(x, y+12, x, y+13, TH.save_icon);
    spr.drawLine(x, y+13, x+8, y+13, TH.save_icon);
    spr.drawLine(x+8, y+13, x+8, y+12, TH.save_icon);
  }
}

//
// Draw WiFi indicator
//
void drawWiFiIndicator(int x, int y, int32_t bg)
{
  if(bg < 0) bg = TH.bg;

  int8_t status = getWiFiStatus();

  // If need to draw WiFi icon...
  if(status || switchThemeEditor())
  {
    uint16_t color = (status>0) ? TH.rf_icon_conn : TH.rf_icon;

    // For the editor, alternate between WiFi states every ~8 seconds
    if(switchThemeEditor())
      color = millis()&0x2000? TH.rf_icon_conn : TH.rf_icon;

    spr.drawSmoothArc(x, 15+y, 14, 13, 150, 210, color, bg);
    spr.drawSmoothArc(x, 15+y, 9, 8, 150, 210, color, bg);
    spr.drawSmoothArc(x, 15+y, 4, 3, 150, 210, color, bg);
  }
}

//
// Draw network status
//
bool drawWiFiStatus(const char *statusLine1, const char *statusLine2, int x, int y)
{
  if(statusLine1 || statusLine2)
  {
    // Draw two lines of network status
#if defined(BOARD_V3S)
    if(statusLine1) v3sText(x, y+3, statusLine1, VF_13X, V3C_TEXT, V3_CENTER, 312);
    if(statusLine2) v3sText(x, y+23, statusLine2, VF_11X, V3C_MUTED, V3_CENTER, 312);
#else
    spr.setTextDatum(TC_DATUM);
    spr.setTextColor(TH.rds_text);
    if(statusLine1) spr.drawString(statusLine1, x, y, 2);
    if(statusLine2) spr.drawString(statusLine2, x, y+17, 2);
#endif
    return(true);
  }

  return(false);
}

//
// Render the screen through the sprite: render() draws the whole 320x170 screen, the sprite
// origin shifts so that one band at a time lands in it (one full band on V3S), and each is pushed
//
static void drawScreenContent(const char *statusLine1, const char *statusLine2);
int sprBandY = 0;
static volatile uint8_t shotState = 0;   // 0 idle, 1 band requested, 2 band held for the reader
static volatile int8_t  shotWant  = 0;
static volatile uint32_t shotTime = 0;

static void renderBand(int band, const std::function<void()> &render)
{
  sprBandY = band * SPR_BAND_H;
  spr.setOrigin(0, -sprBandY);
  render();
  spr.setOrigin(0, 0);
}

void drawScreenBand(int band)
{
  renderBand(band, []() { spr.fillSprite(TH.bg); drawScreenContent(0, 0); });
}

#if defined(BOARD_V3S)
// Sending a full frame over the 8-bit bus takes far longer than comparing two frames, so only the
// rows that changed go to the panel. A copy of what the panel shows is kept in PSRAM.
// Unchanged rows are also resent, one stripe at a time, to repair a disturbed panel
#define PUSH_STRIPE_MS 1000
#define PUSH_STRIPES   5

static uint16_t *shadow = NULL;
static bool shadowValid = false;

void drawInvalidate() { shadowValid = false; }

static void pushFrame()
{
  const int w = 320, h = SPR_BAND_H;
  static uint32_t stripeAt = 0;
  static int stripe = 0;
  const uint16_t *img = (const uint16_t *)spr.getPointer();
  if(!shadow) shadow = (uint16_t *)ps_malloc(w * h * sizeof(uint16_t));

  if(!shadow || !img || !shadowValid)
  {
    spr.pushSprite(0, 0);
    if(shadow && img)
    {
      memcpy(shadow, img, w * h * sizeof(uint16_t));
      shadowValid = true;
    }
    stripeAt = millis();
    return;
  }

  if(millis() - stripeAt >= PUSH_STRIPE_MS)
  {
    const int sh = h / PUSH_STRIPES, top = stripe * sh;
    spr.pushSprite(0, top, 0, top, w, sh);
    memcpy(shadow + top * w, img + top * w, w * sh * sizeof(uint16_t));
    stripe = (stripe + 1) % PUSH_STRIPES;
    stripeAt = millis();
  }

  // Adjacent changed rows go out as one rectangle
  for(int y = 0 ; y < h ; )
  {
    if(!memcmp(img + y * w, shadow + y * w, w * sizeof(uint16_t))) { y++; continue; }

    int top = y, left = w, right = 0;
    for( ; y < h && memcmp(img + y * w, shadow + y * w, w * sizeof(uint16_t)) ; y++)
    {
      const uint16_t *a = img + y * w;
      uint16_t *b = shadow + y * w;
      int l = 0, r = w - 1;
      while(l < r && a[l] == b[l]) l++;
      while(r > l && a[r] == b[r]) r--;
      if(l < left) left = l;
      if(r > right) right = r;
      memcpy(b + l, a + l, (r - l + 1) * sizeof(uint16_t));
    }
    spr.pushSprite(left, top, left, top, right - left + 1, y - top);
  }
}
#else
void drawInvalidate() {}
#endif

void drawBands(const std::function<void()> &render)
{
  // The web screenshot is reading the sprite: leave it alone
  if(shotState == 2 && (millis() - shotTime) < 3000) return;
  shotState = 0;

  for(int band = 0 ; band < SPR_BANDS ; band++)
  {
    renderBand(band, render);
    uint32_t start = micros();
#if defined(BOARD_V3S)
    pushFrame();
#else
    spr.pushSprite(0, sprBandY);
#endif
    perfAdd(PERF_PUSH, micros() - start);
  }
  sprBandY = 0;
}

// Screenshot access to the half-height sprite, called from the web task
bool screenshotPending() { return shotState == 1; }

void screenshotDone() { shotState = 0; }

bool screenshotBand(int band)
{
  if(shotState == 2 && shotWant == band) { shotTime = millis(); return true; }
  if(shotState == 1 && shotWant == band) return false;
  shotWant = band;
  shotTime = millis();
  shotState = 1;
  return false;
}

//
// Draw zoomed menu item
//
void drawZoomedMenu(const char *text, bool force)
{
  if (!zoomMenu && !force) return;

  spr.fillSmoothRoundRect(RDS_OFFSET_X - 72 + 1, RDS_OFFSET_Y - 3 + 1, 152, 26, 4, TH.menu_bg);
  spr.setTextDatum(TC_DATUM);
  spr.setTextColor(TH.menu_item);
  spr.drawString(text, RDS_OFFSET_X + 5, RDS_OFFSET_Y, 4);
  spr.drawSmoothRoundRect(RDS_OFFSET_X - 72, RDS_OFFSET_Y - 3, 4, 4, 154, 28, TH.menu_border, TH.menu_bg);
}

//
// Show overlay message in large letters
//
void drawMessage(const char *msg)
{
  if(screenDark()) return;

  // Redraw the current screen with the message on top, as the sprite holds only one band
  drawBands([msg]() {
    spr.fillSprite(TH.bg);
    drawScreenContent(0, 0);
#if defined(BOARD_V3S)
    v3sMessage(msg);
#else
    drawZoomedMenu(msg, true);
#endif
  });
}

//
// Draw band and mode indicators
//
void drawBandAndMode(const char *band, const char *mode, int x, int y)
{
  spr.setTextDatum(TC_DATUM);
  spr.setTextColor(TH.band_text);
  uint16_t band_width = spr.drawString(band, x, y);

  spr.setTextDatum(TL_DATUM);
  spr.setTextColor(TH.mode_text);
  uint16_t mode_width = spr.drawString(mode, x + band_width / 2 + 12, y + 8, 2);

  spr.drawSmoothRoundRect(x + band_width / 2 + 7, y + 7, 4, 4, mode_width + 8, 17, TH.mode_border, TH.bg);
}

//
// Draw radio text
//
void drawRadioText(int y, int ymax)
{
  const char *rt = getRadioText();

  // Draw potentially multi-line radio text
  spr.setTextDatum(TC_DATUM);
  spr.setTextColor(TH.rds_text);
  for(; *rt && (y<ymax) ; y+=17, rt+=strlen(rt)+1)
    spr.drawString(rt, 160, y, 2);

  // Show program info if we have it and there is enough space
  if((y<ymax) && *getProgramInfo())
    spr.drawString(getProgramInfo(), 160, y, 2);
}

//
// Draw frequency
//
// Draw one digit of the anti-aliased frequency font, blended with what is under it
//
void drawFreqDigit(int x, int y, const FreqDigits &set, char digit, uint16_t color)
{
  if(digit < '0' || digit > '9') return;
  const uint8_t *bits = set.bits + (digit - '0') * ((set.w * set.h + 1) / 2);

  int i = 0;
  for(int row = y ; row < y + set.h ; row++)
    for(int col = x ; col < x + set.w ; col++, i++)
    {
      uint8_t a = (i & 1) ? bits[i >> 1] & 0x0F : bits[i >> 1] >> 4;
      if(!a) continue;
      spr.drawPixel(col, row, a == 15 ? color : spr.alphaBlend(a * 17, color, spr.readPixel(col, row)));
    }
}

// Frequency text of digits, '.' and ' ', right edge at x, vertical middle at y.
// 32 px per digit, 12 px per dot or space, which the digit selector underlines rely on
static void drawBigFrequency(const char *text, int x, int y, uint16_t color)
{
  for(int i = strlen(text) - 1 ; i >= 0 ; i--)
  {
    if(text[i] == '.')
    {
      x -= 12;
      spr.fillRoundRect(x + 3, y + 17, 7, 7, 1, color);
    }
    else if(text[i] == ' ')
      x -= 12;
    else
    {
      x -= 32;
      drawFreqDigit(x + 2, y - 24, freqDigits48, text[i], color);
    }
  }
}

//
void drawFrequency(uint32_t freq, int x, int y, int ux, int uy, uint8_t hl)
{
  struct Line { int x, y, w; };

  const Line hlDigitsFM[] =
  {
    { x - 30 - 32 * 0 -  0, y + 28, 27 }, //         .01
    { x - 30 - 32 * 0 - 16, y + 28, 27 + 16 }, //    .05
    { x - 30 - 32 * 1 -  0, y + 28, 27 }, //         .10
    { x - 30 - 32 * 1 - 22, y + 28, 27 + 22 }, //    .50
    { x - 30 - 32 * 2 - 12, y + 28, 27 }, //        1.00
    { x - 30 - 32 * 2 - 28, y + 28, 27 + 16 }, //   5.00
    { x - 30 - 32 * 3 - 12, y + 28, 27 }, //       10.00
    { x - 30 - 32 * 3 - 28, y + 28, 27 + 16 }, //  50.00
    { x - 30 - 32 * 4 +  4, y + 28, 11 }, //      100.00
  };

  const Line hlDigitsAMSSB[] =
  {
    { x + 12 + 14 * 2 -  0, y + 28, 12 }, //           .001
    { x + 12 + 14 * 2 -  7, y + 28, 12 + 7 }, //       .005
    { x + 12 + 14 * 1 -  0, y + 28, 12 }, //           .010
    { x + 12 + 14 * 1 -  7, y + 28, 12 + 7 }, //       .050
    { x + 12 + 14 * 0 -  0, y + 28, 12 }, //           .100
    { x + 12 + 14 * 0 - 11, y + 28, 12 + 11 }, //      .500
    { x - 30 - 32 * 0 -  0, y + 28, 27 }, //          1.000
    { x - 30 - 32 * 0 - 16, y + 28, 27 + 16 }, //     5.000
    { x - 30 - 32 * 1 -  0, y + 28, 27 }, //         10.000
    { x - 30 - 32 * 1 - 16, y + 28, 27 + 16 }, //    50.000
    { x - 30 - 32 * 2 -  0, y + 28, 27 }, //        100.000
    { x - 30 - 32 * 2 - 16, y + 28, 27 + 16 }, //   500.000
    { x - 30 - 32 * 3 -  0, y + 28, 27 }, //       1000.000
    { x - 30 - 32 * 3 - 16, y + 28, 27 + 16 }, //  5000.000
    { x - 30 - 32 * 4 -  0, y + 28, 27 }, //      10000.000
  };

  // Top bit specifies if the digit selector is on
  bool selectOn = hl & 0x80;
  const struct Line *li;

  // Lower 7 bits specify the selected digit
  hl &= 0x7F;

  spr.setTextDatum(MR_DATUM);
  spr.setTextColor(TH.freq_text);

  bool mhz = freqUnitIsMhz(bandIdx, currentMode==FM ? freq * 10 : freq);
  Line moved;

  if(currentMode==FM)
  {
    // Determine where underscore is located
    li = hl<ITEM_COUNT(hlDigitsFM)? &hlDigitsFM[hl] : 0;

    // FM frequency
    char text[16];
    freqUnitFormat(text, sizeof(text), freq * 10000, true, mhz);
    if(mhz)
      drawBigFrequency(text, x, y, TH.freq_text);
    else
    {
      // Up to six digits in kHz: narrower ones so they clear the side bar
      const int pitch = 28, gap = 6;  // gap: between the thousands
      for(int i = strlen(text) - 1, right = x ; i >= 0 ; i--)
      {
        if(text[i] == ' ') { right -= gap; continue; }
        right -= pitch;
        drawFreqDigit(right + 2, y - 22, freqDigits25, text[i], TH.freq_text);
      }
      if(li)
      {
        // In kHz the digits start one place higher (96000 against 96.00)
        int k = hl / 2 + 1, odd = hl & 1;
        moved = { x - (k + 1 + odd) * pitch + 2 + (odd ? 12 : 0), y + 28, odd ? 2 * pitch - 16 : pitch - 4 };
        if(k + odd >= 3) moved.x -= gap;
        if(odd && k == 2) moved.w += gap;
        li = &moved;
      }
    }
  }
  else
  {
    // Determine where underscore is located
    li = hl<ITEM_COUNT(hlDigitsAMSSB)? &hlDigitsAMSSB[hl] : 0;

    uint32_t hz = freq * 1000 + (isSSB() ? currentBFO : 0);
    char text[32];

    // "7.906" MHz or "7 906" kHz
    freqUnitFormat(text, sizeof(text), hz, false, mhz);
    drawBigFrequency(text, x, y, TH.freq_text);

    // The dot or space in the big digits moves the underlines left of it
    if(li && hl >= 10 && (mhz || hz >= 1800000))
    {
      moved = *li;
      if(hl >= 12) moved.x -= 12;
      else if(hl & 1) { moved.x -= 12; moved.w += 12; }
      li = &moved;
    }

    if(isSSB())
    {
      // Small Hz digits, always three so nothing moves
      snprintf(text, sizeof(text), "%s%03lu", mhz ? "" : ".", (unsigned long)(hz % 1000));
      spr.setTextDatum(ML_DATUM);
      spr.drawString(text, (mhz ? 8 : 4) + x, 17 + y, 4);
      // Without the dot the small digits start further left
      if(li && mhz && hl < 6)
      {
        moved = *li;
        moved.x -= 4;
        li = &moved;
      }
    }
    else if(hl < 6)
      li = 0;
  }

  spr.setTextDatum(ML_DATUM);
  spr.setTextColor(TH.funit_text);
  spr.drawString(mhz ? "MHz" : "kHz", ux, uy);

  // If drawing an underscore...
  if(li)
  {
    if(selectOn)
    {
      spr.fillRoundRect(li->x + 1, li->y - 1, li->w - 2, 3, 1, TH.freq_hl_sel);
      spr.fillTriangle(li->x, li->y, li->x + 2, li->y - 2, li->x + 2, li->y + 2, TH.freq_hl_sel);
      spr.fillTriangle(li->x + li->w - 1, li->y, li->x + li->w - 3, li->y - 2, li->x + li->w - 3, li->y + 2, TH.freq_hl_sel);
    }
    else
    {
      spr.fillRoundRect(li->x, li->y - 1, li->w, 3, 1, TH.freq_hl);
    }
  }
}

//
// Draw tuner scale
//
void drawScale(uint32_t freq)
{
  // Scale pointer
  spr.fillTriangle(156, 120, 160, 130, 164, 120, TH.scale_pointer);
  spr.drawLine(160, 130, 160, 169, TH.scale_pointer);

  spr.setTextDatum(MC_DATUM);
  spr.setTextColor(TH.scale_text);

  // Extra frequencies to draw outside the screen boundaries
  // (ensures frequency numbers don't disappear at the edges)
  int16_t slack = 3;

  // Scale offset
  int16_t offset = ((freq % 10) / 10.0 + slack) * 8;

  // Start drawing frequencies from the left
  freq = freq / 10 - 20 - slack;

  // Get band edges
  const Band *band = getCurrentBand();
  uint32_t minFreq = band->minimumFreq / 10;
  uint32_t maxFreq = band->maximumFreq / 10;

  for(int i=0 ; i<(slack + 41 + slack) ; i++, freq++)
  {
    int16_t x = i * 8 - offset;
    if(freq >= minFreq && freq <= maxFreq)
    {
      uint16_t lineColor = (i==20) && (!offset || (!(freq%5) && offset==1))?
        TH.scale_pointer : TH.scale_line;

      if((freq % 10) == 0)
      {
        spr.drawLine(x, 169, x, 150, lineColor);
        spr.drawLine(x + 1, 169, x + 1, 150, lineColor);
        // A scale unit is 100 kHz on FM and 10 kHz elsewhere
        if(!freqUnitMhz())
          spr.drawNumber(freq * (currentMode == FM ? 100 : 10), x, 140, 2);
        else if(currentMode == FM)
          spr.drawFloat(freq / 10.0, 1, x, 140, 2);
        else
          spr.drawFloat(freq / 100.0, 3, x, 140, 2);
      }
      else if((freq % 5) == 0 && (freq % 10) != 0)
      {
        spr.drawLine(x, 169, x, 155, lineColor);
        spr.drawLine(x + 1, 169, x + 1, 155, lineColor);
      }
      else
      {
        spr.drawLine(x, 169, x, 160, lineColor);
      }
    }
  }
}

//
// Draw S-meter
//
//
// Draw stereo indicator
//
//
// Draw RDS station name (also CB channel, etc)
//
void drawStationName(const char *name, int x, int y)
{
  spr.setTextDatum(TC_DATUM);
  spr.setTextColor(TH.rds_text);
  spr.drawString(name, x, y, 4);
}

//
// Draw long (EIBI) station name
//
void drawLongStationName(const char *name, int x, int y)
{
  int width = spr.textWidth(name, 2);
  spr.setTextColor(TH.rds_text);

  if((x + width) >= 320)
  {
    spr.setTextDatum(TL_DATUM);
    spr.drawString(name, x, y, 2);
  }
  else if(width <= 60)
  {
    spr.setTextDatum(TC_DATUM);
    spr.drawString(name, x + (320 - x) / 3, y, 2);
  }
  else
  {
    spr.setTextDatum(TC_DATUM);
    spr.drawString(name, x + (320 - x + width) / 4, y, 2);
  }
}

//
// Draw the local clock (HH:MM, once it is set) and the WiFi address (while connected, or the AP one),
// right-aligned under the WiFi and battery icons: on one row, or on two where the space is narrow
//
void drawClockIp(int y, bool oneRow)
{
  if(switchThemeEditor()) return;   // the theme name goes there

  spr.setTextFont(1);
  spr.setTextDatum(TR_DATUM);
  spr.setTextColor(TH.text_muted);

  int x = 319;
  const char *ip = getWiFiIPAddress();
  if(*ip)
  {
    int w = spr.drawString(ip, x, y + (oneRow ? 0 : 9));
    if(oneRow) x -= w + 8;
  }

  const char *time = clockGet();
  if(time)
  {
    x -= spr.drawString(time, x, y) + 7;
    // Clock icon
    spr.drawCircle(x, y + 3, 4, TH.text_muted);
    spr.drawFastVLine(x, y + 1, 3, TH.text_muted);
    spr.drawFastHLine(x, y + 3, 3, TH.text_muted);
  }
}

//
// Ask for a screen update when the shown WiFi address changes (the clock asks for its own, each minute)
//
bool ipTickTime()
{
  static uint32_t checkTime = 0;
  static char shownIp[16] = "";

  if(millis() - checkTime < 1000) return(false);
  checkTime = millis();

  const char *ip = getWiFiIPAddress();
  if(!strcmp(ip, shownIp)) return(false);
  strcpy(shownIp, ip);
  return(true);
}

//
// Draw scan graphs
//
void drawScanGraphs(uint32_t freq)
{
  // Scale offset
  int16_t offset = (freq % 10) / 10.0 * 8;

  // Start drawing frequencies from the left
  freq = freq / 10 - 20;

  // Get band edges
  const Band *band = getCurrentBand();
  uint32_t minFreq = band->minimumFreq / 10;
  uint32_t maxFreq = band->maximumFreq / 10;

  for(int i=0 ; i<41 ; i++, freq++)
  {
    int16_t x = i * 8 - offset;

    if(freq >= minFreq && freq <= maxFreq)
    {
      if((freq % 5) == 0) {
        for(int y=0; y<42; y+=2) {
          spr.drawPixel(x, 169-y, TH.scan_grid);
        }
      }

      if((freq+1) <= maxFreq) {
        for(int xd=x; xd<(x+8); xd+=2) {
          spr.drawPixel(xd, 169-40, TH.scan_grid);
          spr.drawPixel(xd, 169-30, TH.scan_grid);
          spr.drawPixel(xd, 169-20, TH.scan_grid);
          spr.drawPixel(xd, 169-10, TH.scan_grid);
          spr.drawPixel(xd, 169-0, TH.scan_grid);
        }
        int snr1 = 40 * scanGetSNR(freq * 10);
        int snr2 = 40 * scanGetSNR((freq+1) * 10);
        spr.drawLine(x, 169-snr1, x+8, 169-snr2, TH.scan_snr);
        int rssi1 = 40 * scanGetRSSI(freq * 10);
        int rssi2 = 40 * scanGetRSSI((freq+1) * 10);
        spr.drawLine(x, 169-rssi1, x+8, 169-rssi2, TH.scan_rssi);
      }
    }
  }
  // Scale pointer
  spr.fillTriangle(156, 125, 160, 130, 164, 125, TH.scale_pointer);
  spr.drawLine(160, 130, 160, 169, TH.scale_pointer);
}

//
// Draw screen according to given command
//
static void drawScreenContent(const char *statusLine1, const char *statusLine2)
{
#if defined(BOARD_V3S)
  if(drawV3sMenu()) return;
#endif

  // About screen is a special case
  if(currentCmd==CMD_ABOUT)
  {
    drawAbout();
    return;
  }

  // So is the station editor
  if(currentCmd==CMD_STATION)
  {
    drawStationEdit();
    return;
  }

  // The V3S has one screen for every mode (drawLayoutDefault). The classic board gives
  // FT8/FT4 their own screen; listening modes use the chosen radio layout
#if !defined(BOARD_V3S)
  if(ft8GetDigitalMode() != FT8_DIG_OFF)
    drawLayoutFT8(statusLine1, statusLine2);
  else if(uiLayoutIdx == UI_SMETER)
    drawLayoutSmeter(statusLine1, statusLine2);
  else
    drawLayoutDefault(statusLine1, statusLine2);
#else
  drawLayoutDefault(statusLine1, statusLine2);
#endif

#if defined(BOARD_V3S)
  drawV3sOverlay();
#endif
}

//
// Boot splash: one full frame (name, version, status) pushed while the backlight is still off
//
#if defined(BOARD_V3S)
#define SPLASH_ACCENT TH.accent
#else
#define SPLASH_ACCENT TH.freq_text
#endif

void drawSplash(const char *status, int pct)
{
  drawBands([status, pct]() {
    char ver[16];
    snprintf(ver, sizeof(ver), "v%d.%02d", VER_APP / 100, VER_APP % 100);
    spr.fillSprite(TH.bg);

    // Layered amber waves across the lower part, tapering toward the screen edges
    for(int layer = 0; layer < 3; layer++)
    {
      uint16_t c = spr.alphaBlend(70 + layer * 80, SPLASH_ACCENT, TH.bg);
      for(int x = 0; x < 320; x++)
      {
        float env = 0.35f + 0.65f * sinf(x * 3.1416f / 320);
        int y = 128 + layer * 5 + (int)(sinf(x * 0.035f + layer * 1.3f) * (9 - layer * 2) * env);
        spr.drawPixel(x, y, c);
        spr.drawPixel(x, y + 1, c);
      }
    }

    // Antenna icon: dot with radiating arcs on both sides
    const int cx = 160, cy = 40;
    spr.fillCircle(cx, cy, 5, SPLASH_ACCENT);
    for(int r = 12; r <= 32; r += 10)
    {
      uint16_t c = spr.alphaBlend(255 - (r - 12) * 5, SPLASH_ACCENT, TH.bg);
      for(int d = -45; d <= 45; d += 3)
      {
        float ang = d * 0.01745f;
        int ox = (int)(cosf(ang) * r), oy = (int)(sinf(ang) * r);
        spr.fillCircle(cx + ox, cy + oy, 1, c);
        spr.fillCircle(cx - ox, cy + oy, 1, c);
      }
    }

    spr.setTextDatum(MC_DATUM);
    spr.setFreeFont(&Orbitron_Light_24);
    spr.setTextColor(SPLASH_ACCENT, TH.bg);
    spr.drawString(RECEIVER_NAME, 160, 85);
    spr.setTextFont(2);
    spr.setTextColor(TH.text_muted, TH.bg);
    spr.drawString(ver, 160, 106);

    // Status line over a thin progress track
    spr.drawString(status, 160, 154);
    spr.drawFastHLine(100, 164, 120, spr.alphaBlend(80, TH.text_muted, TH.bg));
    spr.drawFastHLine(100, 164, 120 * pct / 100, SPLASH_ACCENT);
    spr.drawFastHLine(100, 165, 120 * pct / 100, SPLASH_ACCENT);
  });
}

void drawScreen(const char *statusLine1, const char *statusLine2)
{
  // Web screenshot asked for one band: render it and hold it until the reader is done
  // (also while the display sleeps, or the reader would wait forever)
  if(shotState == 1)
  {
    renderBand(shotWant, []() { spr.fillSprite(TH.bg); drawScreenContent(0, 0); });
    shotTime = millis();
    shotState = 2;
    return;
  }

  if(screenDark()) return;

  uint32_t start = micros();
  drawBands([statusLine1, statusLine2]() {
    spr.fillSprite(TH.bg);
    drawScreenContent(statusLine1, statusLine2);
  });
  perfAdd(PERF_DRAW, micros() - start);
  perfDrawn();
}
