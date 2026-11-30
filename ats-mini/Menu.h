#ifndef MENU_H
#define MENU_H

#include "Common.h"

// Number of memory slots
#define MEMORY_COUNT  99

// Band Types
#define FM_BAND_TYPE  0
#define MW_BAND_TYPE  1
#define SW_BAND_TYPE  2
#define LW_BAND_TYPE  3

// Commands
#define CMD_NONE      0x0000
#define CMD_FREQ      0x0100
#define CMD_BAND      0x1000 //-MENU MODE starts here
#define CMD_VOLUME    0x1100 // |
#define CMD_AGC       0x1200 // |
#define CMD_BANDWIDTH 0x1300 // |
#define CMD_STEP      0x1400 // |
#define CMD_MODE      0x1500 // |
#define CMD_MENU      0x1600 // |
#define CMD_SOFTMUTE  0x1700 // |
#define CMD_AVC       0x1800 // |
#define CMD_MEMORY    0x1900 // |
#define CMD_SEEK      0x1A00 // |
#define CMD_SCAN      0x1B00 // |
#define CMD_SQUELCH   0x1C00 // |
#define CMD_FT8VIEW   0x1D00 // |
#define CMD_TABS      0x1E00 // | V3S: the encoder moves along the screen elements
#define CMD_CONTENT   0x1F00 //-+ V3S: the encoder moves in the decoder's content area
#define CMD_SETTINGS  0x2000 //-SETTINGS MODE starts here
#define CMD_BRT       0x2100 // |
#define CMD_CAL       0x2200 // |
#define CMD_RDS       0x2300 // |
#define CMD_UTCOFFSET 0x2400 // |
#define CMD_FM_REGION 0x2500 // |
#define CMD_THEME     0x2600 // |
#define CMD_UI        0x2700 // |
#define CMD_ZOOM      0x2800 // |
#define CMD_SCROLL    0x2900 // |
#define CMD_SLEEP     0x2A00 // |
#define CMD_SLEEPMODE 0x2B00 // |
#define CMD_STATION   0x2C00 // |
#define CMD_PSKR      0x2D00 // |
#define CMD_WIFIMODE  0x2E00 // |
#define CMD_ABOUT     0x2F00 // |
#define CMD_PPM       0x3000 // |
#define CMD_AUTOCAL   0x3100 // |
#define CMD_GROUP      0x3300 // V3S: a page of the menu tree
#define CMD_CALMENU   0x3200 // |
#define CMD_FREQUNIT   0x3400 // | V3S: frequency unit of the band
#define CMD_RENAME     0x3500 // | V3S: memory or preset name
#define CMD_POWER      0x3600 // | Power item
#define CMD_SLEEPTIMER 0x3700 // | V3S: bedtime Sleep Timer
#define CMD_WIFI       0x3800 // | V3S: Wi-Fi page
#define CMD_UPDATE     0x3900 //-+ V3S: online firmware update page

// UI Layouts
#define UI_DEFAULT  0
#define UI_SMETER   1
#define UI_FT8      2

bool updateFrequency(int newFreq, bool wrap = true);

// Seek modes
#define SEEK_DEFAULT  0
#define SEEK_SCHEDULE 1

//
// Data Types
//

typedef struct
{
  uint8_t idx;      // SI473X device bandwidth index
  const char *desc; // Bandwidth description
} Bandwidth;

typedef struct
{
  int step;         // Step
  const char *desc; // Step description
  uint8_t spacing;  // Seek spacing
} Step;

typedef struct
{
  uint8_t mode;     // Combination of RDS_* values
  const char *desc; // Mode description
} RDSMode;

//
// Global Variables
//

extern Band bands[];
extern Memory memories[];
extern const UTCOffset utcOffsets[];
extern const char *bandModeDesc[];
extern const FMRegion fmRegions[];
extern int bandIdx;

// These are menu commands
// These are settings
uint8_t seekMode(bool toggle = false);
void drawSideBar(uint16_t cmd, int x, int y, int sx);
bool doSideBar(uint16_t cmd, int16_t enc, int16_t enca);
void doSelectDigit(int16_t enc);
bool clickHandler(uint16_t cmd, bool shortPress);
bool calibrationBack();  // long press in the calibration menus: one level up
void selectBand(uint8_t idx, bool drawLoadingSSB = true);
int findBandForKhz(uint16_t khz);
void setBandwidth();
int getTotalBands();
int getTotalModes();
int getTotalMemories();
Band *getCurrentBand();
uint8_t getFreqInputPos();
int getFreqInputStep();
const Step *getCurrentStep();
const Bandwidth *getCurrentBandwidth();
uint8_t getRDSMode();

int getCurrentUTCOffset();
int getTotalUTCOffsets();
bool setUTCOffset(int quarters);

void doSoftMute(int16_t enc);
void doAgc(int16_t enc);
void doAvc(int16_t enc);
void doFmRegion(int16_t enc);
void doBandwidth(int16_t enc);
void doVolume(int16_t enc);
void doBrt(int16_t enc);
void doCal(int16_t enc);
void doStep(int16_t enc);
void doMode(int16_t enc);
void doBand(int16_t enc);
void changeBand(int idx, bool drawLoadingSSB, bool autoDigital = true);   // autoDigital: a dial frequency turns FT8/FT4 on
void changeMode(uint8_t mode, bool cw, bool drawLoadingSSB);   // FM, LSB, USB, AM
void changeDigitalMode(uint8_t dig);                           // FT8_DIG_*
bool memoryDeletePending(uint8_t idx);   // second push deletes this slot
bool tuneToMemory(const Memory *memory, int stepIdx = -1, int bwIdx = -1, int dig = -1);
uint8_t getDefaultBwIdx(uint8_t mode);

#if defined(BOARD_V3S)
const char *wifiModeName();
#endif

#endif // MENU_H
