#ifndef STATION_EDIT_H
#define STATION_EDIT_H

// LCD editor for the station settings (callsign, grid, antenna text), shared with the web page.
// Rotate picks the character, click moves on, long press saves.

void stationEditStart();
void stationEditRotate(int dir);
void stationEditClick();
bool stationEditSave();    // long press: true when the editor can close
void drawStationEdit();

#if defined(BOARD_V3S)
// One memory or preset name, edited the same way as a station field
void nameEditStart(const char *name);
void nameEditRotate(int dir);
bool nameEditClick();                              // true: the name is finished
bool nameEditResult(char *out, size_t size);       // false: unchanged or empty
void drawNameEdit();
#endif

#endif // STATION_EDIT_H
