#ifndef DRAW_H
#define DRAW_H

#include <functional>
#include "Board.h"

// V3S has PSRAM: one full-screen 16-bit sprite, as in upstream ATS-Mini. The classic ESP32 has none:
// the 320x170 screen is drawn through a 320x85 8-bit sprite, twice per frame (top and bottom band)
#if defined(BOARD_V3S)
#define SPR_BAND_H     170
#define SPR_DEPTH       16
#else
#define SPR_BAND_H      85
#define SPR_DEPTH        8
#endif
#define SPR_BANDS      (170 / SPR_BAND_H)

// Display position control
#define MENU_OFFSET_X    0    // Menu horizontal offset
#define MENU_OFFSET_Y   18    // Menu vertical offset
#define ALT_MENU_OFFSET_X    0    // Menu horizontal offset
#define ALT_MENU_OFFSET_Y    0    // Menu vertical offset
#define MENU_DELTA_X    10    // Menu width delta
#define METER_OFFSET_X   0    // Meter horizontal offset
#define METER_OFFSET_Y   0    // Meter vertical offset
#define ALT_METER_OFFSET_X  75    // Meter horizontal offset
#define ALT_METER_OFFSET_Y 136    // Meter vertical offset
#define SAVE_OFFSET_X   90    // Preferences save icon horizontal offset
#define SAVE_OFFSET_Y    0    // Preferences save icon vertical offset
#define FREQ_OFFSET_X  250    // Frequency horizontal offset
#define FREQ_OFFSET_Y   62    // Frequency vertical offset
#define FUNIT_OFFSET_X 255    // Frequency Unit horizontal offset
#define FUNIT_OFFSET_Y  45    // Frequency Unit vertical offset
#define BAND_OFFSET_X  150    // Band horizontal offset
#define BAND_OFFSET_Y    9    // Band vertical offset
#define ALT_STEREO_OFFSET_X 100
#define ALT_STEREO_OFFSET_Y 24
#define RDS_OFFSET_X   165    // RDS horizontal offset
#define RDS_OFFSET_Y    94    // RDS vertical offset
#define STATUS_OFFSET_X 160   // Status & RDS text horizontal offset
#define STATUS_OFFSET_Y 135   // Status & RDS text vertical offset
#define BATT_OFFSET_X  288    // Battery meter x offset
#define BATT_OFFSET_Y    0    // Battery meter y offset
#define WIFI_OFFSET_X  237    // WiFi x offset
#define WIFI_OFFSET_Y    0    // WiFi y offset

// Colors on the sprite's 8-bit RGB332 grid (r,g: 0..7, b: 0..3), so they render without dithering loss
#define C332(r, g, b) ((uint16_t)(((r) << 13) | ((g) << 8) | ((b) << 3)))

uint16_t shadeColor(uint16_t color, int8_t steps);
uint16_t panelColor();
int drawChip(const char *text, int x, int y, uint16_t fg, uint16_t bg, bool filled);

void drawBands(const std::function<void()> &render);
void drawInvalidate();                // the panel lost its content: send the whole next frame
extern int sprBandY;                 // Screen row of the band being rendered (multiple of SPR_BAND_H)
void drawScreenBand(int band);       // Render one band of the current screen into the sprite, no push
bool screenshotPending();
bool screenshotBand(int band);       // True when the sprite holds the given screen band
void screenshotDone();
void drawMessage(const char *msg);
void drawZoomedMenu(const char *text, bool force = false);
void drawScanGraphs(uint32_t freq);
void drawScreen(const char *statusLine1 = 0, const char *statusLine2 = 0);

void drawWiFiIndicator(int x, int y, int32_t bg = -1);
void drawClockIp(int y, bool oneRow = false);
bool ipTickTime();
void drawSaveIndicator(int x, int y);
void drawSMeter(int strength, int x, int y);
void drawStereoIndicator(int x, int y, bool stereo);
void drawBandAndMode(const char *band, const char *mode, int x, int y);
void drawFrequency(uint32_t freq, int x, int y, int ux, int uy, uint8_t hl);
// One digit of the frequency font with its top left corner at (x, y)
struct FreqDigits;
void drawFreqDigit(int x, int y, const FreqDigits &set, char digit, uint16_t color);
void drawLongStationName(const char *name, int x, int y);
void drawStationName(const char *name, int x, int y);
bool drawWiFiStatus(const char *statusLine1, const char *statusLine2, int x, int y);
void drawRadioText(int y, int ymax);
void drawScale(uint32_t freq);

void drawLayoutDefault(const char *statusLine1, const char *statusLine2);
void drawLayoutSmeter(const char *statusLine1, const char *statusLine2);

void drawAbout();
void drawAboutHelp(uint8_t arrow);

#endif /* DRAW_H */
