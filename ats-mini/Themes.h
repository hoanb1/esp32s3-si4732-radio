#ifndef THEMES_H
#define THEMES_H

#include <stdint.h>
#include "Board.h"

// This is our current theme
#define TH (theme[themeIdx])

typedef struct __attribute__ ((packed))
{
  const char *name;
  uint16_t bg;
  uint16_t text;
  uint16_t text_muted;
  uint16_t text_warn;

  uint16_t smeter_icon;
  uint16_t smeter_bar;
  uint16_t smeter_bar_plus;
  uint16_t smeter_bar_empty;

  uint16_t save_icon;

  uint16_t stereo_icon;

  uint16_t rf_icon;
  uint16_t rf_icon_conn;

  uint16_t batt_voltage;
  uint16_t batt_border;
  uint16_t batt_full;
  uint16_t batt_low;
  uint16_t batt_charge;
  uint16_t batt_icon;

  uint16_t band_text;

  uint16_t mode_text;
  uint16_t mode_border;

  uint16_t box_bg;
  uint16_t box_border;
  uint16_t box_text;
  uint16_t box_off_bg;
  uint16_t box_off_text;

  uint16_t menu_bg;
  uint16_t menu_border;
  uint16_t menu_hdr;
  uint16_t menu_item;
  uint16_t menu_hl_bg;
  uint16_t menu_hl_text;
  uint16_t menu_param;

  uint16_t freq_text;
  uint16_t funit_text;
  uint16_t freq_hl;
  uint16_t freq_hl_sel;

  uint16_t rds_text;

  uint16_t scale_text;
  uint16_t scale_pointer;
  uint16_t scale_line;

  uint16_t scan_grid;
  uint16_t scan_snr;
  uint16_t scan_rssi;

#if defined(BOARD_V3S)
  // Further tokens of the V3S screens; bg, text and text_muted are above
  uint16_t panel;     // Bars and boxes
  uint16_t line;      // Borders and separators
  uint16_t accent;    // Frequency and highlighted values
  uint16_t accent2;   // Badges, tabs, icons and the focus bar; bg is the text on it
  uint16_t good;
  uint16_t warn;
  uint16_t bad;
  uint16_t off;       // Unavailable items
  uint16_t tick;      // Minor scale marks and old messages
  uint16_t bar_bg;    // Empty part of progress bars
  uint16_t needle;    // Dial pointer
  uint16_t wf_bg;     // Waterfall floor, then two steps up to accent2 and accent
  uint16_t wf_low;
  uint16_t wf_mid;
#endif
} ColorTheme;

// Fixed colours that must not follow the theme
#define LCD_BLANK   0x0000 // Panel cleared before the display sleeps
#define QR_LIGHT    0xFFFF // QR codes scan best as black on white
#define QR_DARK     0x0000
#define TEST_RED    0xF800 // Channels of the About screen colour bars
#define TEST_GREEN  0x07E0
#define TEST_BLUE   0x001F

extern uint8_t themeIdx;
int getTotalThemes();

extern ColorTheme theme[];
bool switchThemeEditor(int8_t state = 2);

#if defined(BOARD_V3S)
#define THEME_SET 2 // Bump when the theme list is reordered and map the old one
uint8_t themeFromOldList(uint8_t idx);
#endif

#endif // THEMES_H
