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
#else
inline void otaBootGuard() {}
inline void otaTickTime() {}
#endif

#endif // OTA_H
