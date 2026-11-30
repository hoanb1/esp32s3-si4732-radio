#ifndef UPDATE_PAGE_H
#define UPDATE_PAGE_H

#include "Board.h"

#if defined(BOARD_V3S)

// V3S Update page (CMD_UPDATE): the running and the offered version, Check, Install and progress

void updPageOpen();
void updPageTurn(int enc);
bool updPageClick();   // false: the Back row
bool updPageTick();    // call from loop(): true to redraw
void updPageDraw();

#endif
#endif // UPDATE_PAGE_H
