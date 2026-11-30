#ifndef MENU_SCREEN_H
#define MENU_SCREEN_H

#include "Common.h"

#if defined(BOARD_V3S)
#include "V3sUi.h"

// V3S full-screen menus, lists and value editors (docs/design/v2.35/menus).
// Menu.cpp provides the data and the editor state, MenuScreen.cpp draws it.

#define V3ROW_SAVED  1   // the stored choice of the list being edited
#define V3ROW_GOOD   2
#define V3ROW_OFF    4   // greyed, value says why
#define V3ROW_EDITED 8   // a preset the user changed

struct V3sRow
{
  char name[24];
  char value[40];
  uint8_t icon;          // V3sIconId
  uint8_t flags;         // V3ROW_*
};

struct V3sNumber
{
  char title[20];
  char value[16];
  const char *unit;      // "" if none
  char saved[24];        // stored value
  const char *note;      // one line of help, "" if none
  float frac, savedFrac; // bar position 0..1, negative = no bar
  uint8_t icon;
};

// List model (Menu.cpp)
bool v3sIsList(uint16_t cmd);
int  v3sListSize(uint16_t cmd);
int  v3sListSel(uint16_t cmd);
void v3sListRow(uint16_t cmd, int pos, V3sRow &row);
void v3sListHeader(uint16_t cmd, char *title, size_t size, uint8_t *icon);
bool v3sNumberInfo(uint16_t cmd, V3sNumber &n);

// Editors: turn previews, push saves, hold cancels (Menu.cpp)
bool v3sEditing();                       // a value editor is open
bool v3sEditDirty();                     // ... and differs from the saved value
void v3sEditSync();                      // call once per loop after the input handling
void v3sEditTurned();                    // call after the knob changed the open command
void v3sEditExternal();                  // call before web tuning: drops the open radio editor
void v3sBack();                          // long press: one level up, nothing saved
const char *v3sToast(bool *saved);       // "Saved ..." / "Cancelled ...", nullptr if none
bool v3sToastExpired();                  // true once, when the toast has to be removed

// Memory list (Menu.cpp): the position shown in its header; returns what a push does
const char *v3sMemStatus(char *right, size_t size);

// Station list (StationEdit.cpp)
bool stationEditInList();
int  stationEditListSel();
void stationEditListRow(int pos, V3sRow &row);
bool stationEditDirty();
bool stationEditBack();                  // true: stays in the editor (field -> list)

// The open station field (StationEdit.cpp)
struct V3sField
{
  const char *name;
  const char *text;      // may end with the end marker '~'
  const char *set;       // characters the knob steps through
  uint8_t pos, max;
};
void stationEditFieldView(V3sField &f);

// Band scan screen (Menu.cpp): rows are Back, Seek down, Seek up, the
// stations, Rescan, Exit
void v3sScanMove(int enc);
int  v3sScanSel();
int  v3sScanPitch();                      // Hz the dial sits below a scanned signal
void v3sScanDone();                      // a sweep ended
void v3sSeek(int dir);                   // Next station down or up

// Screens (MenuScreen.cpp)
void v3sHeader(uint8_t icon, const char *title, const char *right = "", uint16_t color = V3C_MUTED);
void v3sFooter(const char *turn, const char *push, const char *hold);   // nullptr: no such action
bool v3sTileEditing();              // A value on the main screen is being edited in place
void v3sTileOpen(uint16_t cmd);
void v3sTileConfirm();
bool v3sDropOpen();                  // The Mode or Band list is open under its label
int  v3sDropSize();
int  v3sDropSel();
const char *v3sDropName(int i);
void v3sSeekDone();                 // Leaves the seek mode of the dial scale
void v3sContentTurn(int dir);        // The knob in the decoder's content area
void v3sContentDone();
bool v3sMemEditing();               // A push on a memory row opens its actions
void drawV3sOverlay();
bool drawV3sMenu();                      // false: currentCmd has no V3S screen

#endif
#endif // MENU_SCREEN_H
