#ifndef STATION_EDIT_H
#define STATION_EDIT_H

// LCD editor for the station settings (callsign, grid, antenna text), shared with the web page.
// Rotate picks the character, click moves on, long press saves.

void stationEditStart();
void stationEditRotate(int dir);
void stationEditClick();
bool stationEditSave();    // long press: true when the editor can close
void drawStationEdit();

#endif // STATION_EDIT_H
