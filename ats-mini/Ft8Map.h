#ifndef FT8MAP_VIEW_H
#define FT8MAP_VIEW_H

#include <Arduino.h>

// World map of the stations heard in FT8/FT4, placed by the Maidenhead grid they send.
// All calls are for the main loop only.

void ft8MapAdd(const char *msg, int snr);   // one decoded message
void ft8MapClear();
void ft8MapDraw(int y0, int height);        // 320 px wide, height rows from y0
int ft8MapHeight();                         // rows of the stored map, drawn unscaled

#endif
