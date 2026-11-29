#ifndef MENU_SCREEN_H
#define MENU_SCREEN_H

#include "Common.h"

#if defined(BOARD_V3S)

// V3S full-screen menus, lists and value editors (docs/design/v2.35/menus).
// Menu.cpp provides the data and the editor state, MenuScreen.cpp draws it.

#define V3ROW_SAVED  1   // the stored choice of the list being edited
#define V3ROW_GOOD   2   // value shown in green

struct V3sRow
{
  char name[24];
  char value[28];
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
void v3sBack();                          // long press: one level up, nothing saved
const char *v3sToast(bool *saved);       // "Saved ..." / "Cancelled ...", nullptr if none
bool v3sToastExpired();                  // true once, when the toast has to be removed

// Station list (StationEdit.cpp)
bool stationEditInList();
int  stationEditListSel();
void stationEditListRow(int pos, V3sRow &row);
bool stationEditDirty();
bool stationEditBack();                  // true: stays in the editor (field -> list)

// Screens (MenuScreen.cpp)
bool drawV3sMenu();                      // false: currentCmd has no V3S screen

#endif
#endif // MENU_SCREEN_H
