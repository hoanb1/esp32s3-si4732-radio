#ifndef V3S_UI_H
#define V3S_UI_H

//
// Drawing primitives of the V3S LCD screens (docs/design/v2.35): anti-aliased
// text and icons blended into the 16-bit sprite, and the parts both screens share
//

#include <stdint.h>
#include "Board.h"
#include "Themes.h"

#if defined(BOARD_V3S)

// Colour tokens of the current theme (Themes.cpp). Draw with these only
#define V3C_BG        (TH.bg)
#define V3C_PANEL     (TH.panel)
#define V3C_LINE      (TH.line)
#define V3C_TEXT      (TH.text)
#define V3C_MUTED     (TH.text_muted)
#define V3C_ACCENT    (TH.accent)
#define V3C_ACCENT2   (TH.accent2)
#define V3C_GOOD      (TH.good)
#define V3C_WARN      (TH.warn)
#define V3C_BAD       (TH.bad)
#define V3C_OFF       (TH.off)
#define V3C_TICK      (TH.tick)
#define V3C_BAR_BG    (TH.bar_bg)
#define V3C_NEEDLE    (TH.needle)
// Older names
#define V3C_LIME      V3C_ACCENT2
#define V3C_AMBER     V3C_ACCENT
#define V3C_RED       V3C_BAD

enum V3sFontId
{
  VF_10B, VF_10X, VF_105B, VF_105X, VF_11B, VF_11X, VF_115B, VF_115X, VF_12X, VF_13X, VF_15X, VF_17X, VF_22X, VF_42X
};

enum V3sIconId
{
  VI_CLOCK13, VI_WIFI15, VI_SAVE12, VI_STEP11, VI_BW11, VI_VOL11, VI_AGC11, VI_STEREO16, VI_TOWER13,
  VI_TUNE14, VI_VOL14, VI_MEM14, VI_MENU14, VI_CLOCK12, VI_WIFI14, VI_CLOCK11, VI_RX10, VI_UP10, VI_BOLT10,
  VI_BACK, VI_MODE, VI_BAND, VI_VIEW, VI_CLEAR, VI_VOLUME, VI_STEPS, VI_SEEK,
  VI_SCAN, VI_MEMORY, VI_SQUELCH, VI_BANDWIDTH, VI_AGC, VI_AVC, VI_SOFTMUTE, VI_GEAR,
  VI_TARGET, VI_INFO, VI_SUN, VI_RDS, VI_CLOCK, VI_GLOBE, VI_PALETTE, VI_LAYOUT,
  VI_ZOOM, VI_SCROLL, VI_MOON, VI_POWER, VI_DOWNLOAD, VI_WIFI, VI_PERSON, VI_SEND,
  VI_PENCIL, VI_PLAY, VI_UP, VI_DOWN, VI_CHECK, VI_WARNING, VI_TURN, VI_PUSH,
  VI_HOLD, VI_IMAGE14
};

enum V3sAlign { V3_LEFT, V3_CENTER, V3_RIGHT };

// Everything on the main screen, in any mode, that the knob can focus. Each piece
// of information is also the way to its function. The order of the knob is in
// V3sUi.cpp. Saved as numbers: append only
enum V3sElement
{
  V3E_BACK_GONE,                               // The Back pill is gone
  V3E_CLOCK, V3E_IP, V3E_TIMER, V3E_VOLUME, V3E_WIFI, V3E_BATTERY,
  V3E_SEEK_DOWN, V3E_FREQ, V3E_SEEK_UP,        // The Seek buttons are gone (see V3E_SCALE)
  V3E_MODE, V3E_BAND, V3E_STEREO,
  V3E_STEP_GONE, V3E_BW, V3E_AGC,              // BW and AGC, consecutive: the info tiles
  V3E_STATION, V3E_SIGNAL,
  V3E_MEMORY, V3E_SCAN, V3E_MENU,              // Memory: a button in decoder modes, else the station line
  V3E_MORE,                                    // Decoder modes: the settings of the content area
  V3E_SCALE,                                   // Dial scale: seek
  V3E_CONTENT,                                 // Decoder modes: the content area takes the knob
  V3E_COUNT
};

extern uint8_t v3sTabFocus;   // Element under the encoder while currentCmd is CMD_TABS
extern uint8_t v3sTabSel;     // Last used element, focused first by a push on the idle screen. Saved
extern uint16_t v3sMemHidden; // Memory groups left out of the list, one bit per preset category. Saved
extern uint8_t v3sIdleLeft;   // Tenths left before Volume or Tune gives the knob back
extern bool v3sTabHint;       // The tab hint is shown over the dial, the frequency dimmed
extern bool v3sDigitSel;      // Tune: the knob picks the digit instead of tuning

void v3sTabsFocus();          // The knob moves to the screen, on the last used element

uint8_t v3sFocusStep(uint8_t e, int dir);  // The next shown element
uint8_t v3sFocusVisible(uint8_t e);        // e, or its nearest stand-in on this screen
// Ring around an element drawn at x, y, if the knob is on it
void v3sFocusRing(uint8_t e, int x, int y, int w, int h);

int v3sTextWidth(const char *text, V3sFontId font);
// Text with its baseline at y. maxW > 0 truncates with "..". Returns the drawn width
int v3sText(int x, int y, const char *text, V3sFontId font, uint16_t color, V3sAlign align = V3_LEFT, int maxW = 0);
// x, y: top left of the icon's 24x24 view box on screen
void v3sIcon(V3sIconId icon, int x, int y, uint16_t color);
enum V3sWifiState { V3_WIFI_OFF, V3_WIFI_JOINING, V3_WIFI_AP, V3_WIFI_ON };
V3sWifiState v3sWifiIcon(V3sIconId icon, int x, int y, int size);

// Battery outline at (x, y), w x h, with the charge level; percent < 0: charging
void v3sBattery(int x, int y, int w, int h, int percent);
void v3sStatusBar();                                  // Top bar of the main screen
void v3sInfoPanel();                                  // BW, AGC, Scan and Menu
void v3sModeBand(int modeX, int dy = 0);              // Mode and Band elements, from modeX
void v3sDropList();                                   // The open Mode or Band list, over the screen
void v3sDecoderButtons();                             // Memory, Scan and Menu of the decoder modes
void v3sFrequency(uint8_t hl, bool compact = false, int dy = 0);  // compact: in the decoder row
void v3sDial(uint32_t freq);                          // Tuning scale
void v3sSignalHistory();                              // Signal strength over time
// Decoder modes give the screen to the content area: the radio controls fold into one
// slim line, until it is pushed or the knob rests on it
bool v3sCompact();
void v3sExpand();
void v3sKnobMoved();                                  // The knob moved the focus ring
int  v3sExpandTick(uint32_t idle);                    // idle: ms since the knob. 1: unfolded now, -1: folded
void v3sFocusHint();                                  // What the knob does, while it moves
void v3sMessage(const char *msg);       // Busy message box
void v3sSignalSample(uint8_t level);                  // One point of the signal history

#endif // BOARD_V3S
#endif // V3S_UI_H
