#ifndef V3S_UI_H
#define V3S_UI_H

//
// Drawing primitives of the V3S LCD screens (docs/design/v2.35): anti-aliased
// text and icons blended into the 16-bit sprite, and the parts both screens share
//

#include <stdint.h>
#include "Board.h"

#if defined(BOARD_V3S)

#define V3RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

#define V3C_BG        V3RGB(0x00, 0x00, 0x00)
#define V3C_PANEL     V3RGB(0x14, 0x1B, 0x22)
#define V3C_LINE      V3RGB(0x3D, 0x4D, 0x5C)
#define V3C_TEXT      V3RGB(0xFF, 0xFF, 0xFF)
#define V3C_MUTED     V3RGB(0xB9, 0xC6, 0xCF)
#define V3C_LIME      V3RGB(0xC6, 0xF4, 0x32)
#define V3C_AMBER     V3RGB(0xFF, 0xC2, 0x2E)
#define V3C_GOOD      V3RGB(0x7E, 0xE7, 0x87)
#define V3C_RED       V3RGB(0xFF, 0x54, 0x36)
#define V3C_OFF       V3RGB(0x37, 0x44, 0x4F)
#define V3C_TICK      V3RGB(0x84, 0x97, 0xA5)
#define V3C_BAR_BG    V3RGB(0x2B, 0x37, 0x42)
#define V3C_WF_BG     V3RGB(0x08, 0x14, 0x0C)
#define V3C_SELECT    V3RGB(0x2C, 0x3A, 0x12)

enum V3sFontId
{
  VF_10B, VF_10X, VF_105B, VF_105X, VF_11B, VF_11X, VF_115B, VF_115X, VF_12X, VF_13X, VF_15X, VF_17X, VF_22X, VF_42X
};

enum V3sIconId
{
  VI_CLOCK13, VI_WIFI15, VI_SAVE12, VI_STEP11, VI_BW11, VI_VOL11, VI_AGC11, VI_STEREO16, VI_TOWER13,
  VI_TUNE14, VI_MODE14, VI_BARS14, VI_MENU14, VI_CLOCK12, VI_WIFI14, VI_CLOCK11, VI_RX10, VI_UP10, VI_BOLT10,
  VI_BACK, VI_MODE, VI_BAND, VI_VIEW, VI_CLEAR, VI_VOLUME, VI_STEPS, VI_SEEK,
  VI_SCAN, VI_MEMORY, VI_SQUELCH, VI_BANDWIDTH, VI_AGC, VI_AVC, VI_SOFTMUTE, VI_GEAR,
  VI_TARGET, VI_INFO, VI_SUN, VI_RDS, VI_CLOCK, VI_GLOBE, VI_PALETTE, VI_LAYOUT,
  VI_ZOOM, VI_SCROLL, VI_MOON, VI_POWER, VI_DOWNLOAD, VI_WIFI, VI_PERSON, VI_SEND,
  VI_PENCIL, VI_PLAY, VI_UP, VI_DOWN, VI_CHECK, VI_WARNING, VI_TURN, VI_PUSH,
  VI_HOLD
};

enum V3sAlign { V3_LEFT, V3_CENTER, V3_RIGHT };

// Bottom tabs
enum V3sTab { V3_TAB_TUNE, V3_TAB_MODE, V3_TAB_FT8, V3_TAB_MENU, V3_TABS };

extern uint8_t v3sTabFocus;   // Tab under the encoder while currentCmd is CMD_TABS

int v3sTextWidth(const char *text, V3sFontId font);
// Text with its baseline at y. maxW > 0 truncates with "..". Returns the drawn width
int v3sText(int x, int y, const char *text, V3sFontId font, uint16_t color, V3sAlign align = V3_LEFT, int maxW = 0);
// x, y: top left of the icon's 24x24 view box on screen
void v3sIcon(V3sIconId icon, int x, int y, uint16_t color);

// Battery outline at (x, y), w x h, with the charge level; percent < 0: charging
void v3sBattery(int x, int y, int w, int h, int percent);
void v3sStatusBar();                                  // Top bar of the main screen
void v3sInfoPanel();                                  // Step, BW, volume, AGC and signal history
void v3sFrequency(uint8_t hl);                        // Seven-segment dial frequency
void v3sDial(uint32_t freq);                          // Tuning scale
void v3sTabBar(uint8_t active);                       // Bottom tabs
void v3sSignalSample(uint8_t level);                  // One point of the signal history

#endif // BOARD_V3S
#endif // V3S_UI_H
