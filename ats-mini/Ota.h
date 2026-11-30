#ifndef OTA_H
#define OTA_H

#include "Board.h"

// Firmware update over the web page (V3S only: the classic board has a single app slot)
#if defined(BOARD_V3S)
#include <ESPAsyncWebServer.h>

// Adds /api/ota (the upload needs webAdminAllowed())
void otaRegisterRoutes(AsyncWebServer &server);
// Call early in setup(): watches a newly installed firmware until it is confirmed
void otaBootGuard();
// Call from loop(): restarts after an update, confirms or rolls back a newly installed firmware
void otaTickTime();
// Loop watchdog: call from loop() and from jobs that block it; no call for 2 minutes restarts
void otaLoopAlive();
// Stops the loop watchdog (light sleep) until the next otaLoopAlive()
void otaLoopPause();
// True while a newly installed firmware still waits to be confirmed
bool otaUnconfirmed();
// Why no update may be written now, NULL if one may (used by OnlineUpdate.cpp)
const char *otaRefuseReason();
// Restarts into the new boot slot from otaTickTime(), after the replies went out
void otaRestartSoon();
#else
inline void otaBootGuard() {}
inline void otaTickTime() {}
inline void otaLoopAlive() {}
inline void otaLoopPause() {}
inline bool otaUnconfirmed() { return false; }
#endif

#endif // OTA_H
