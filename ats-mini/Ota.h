#ifndef OTA_H
#define OTA_H

#include "Board.h"

// Firmware update over the web page (V3S only: the classic board has a single app slot)
#if defined(BOARD_V3S)
#include <ESPAsyncWebServer.h>

// True for a request that came through the public address (Network.cpp)
bool webIsRemote(AsyncWebServerRequest *request);

// Adds /api/ota. A non-empty user name and password protect the upload.
void otaRegisterRoutes(AsyncWebServer &server, const String &user, const String &password);
// Call from loop(): restarts after an update and confirms a newly installed firmware
void otaTickTime();
#else
inline void otaTickTime() {}
#endif

#endif // OTA_H
