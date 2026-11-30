#ifndef WIFI_PAGE_H
#define WIFI_PAGE_H

#include "Board.h"

#if defined(BOARD_V3S)
#include <stdint.h>

// V3S Wi-Fi page (CMD_WIFI): switch, mode, scan, saved networks and the password editor

void wifiPageOpen(uint16_t parent);   // parent: the command Back returns to
void wifiPageTurn(int enc, int fast); // fast: the accelerated count, for the password
void wifiPageClick();
void wifiPageBack();                  // hold: one level up
bool wifiPageTick();                  // call from loop(): true to redraw
void wifiPageDraw();

#endif
#endif // WIFI_PAGE_H
