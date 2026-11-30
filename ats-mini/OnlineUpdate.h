#ifndef ONLINE_UPDATE_H
#define ONLINE_UPDATE_H

#include "Board.h"

#if defined(BOARD_V3S)
#include <stdint.h>
#include <ESPAsyncWebServer.h>

// Firmware update from a published release: a manifest.json (written by tools/release.py) names
// the version and, per board, the image with its size and SHA-256. The default is the latest
// GitHub release of UPDATE_REPO_DEFAULT; the repository or the whole manifest address is a setting.
// Checking and installing run in their own task, one at a time.
#define UPDATE_REPO_DEFAULT "hoanb1/amberwave"

enum UpdState
{
  UPD_IDLE, UPD_CHECKING, UPD_CURRENT, UPD_AVAILABLE,
  UPD_DOWNLOADING, UPD_VERIFYING, UPD_DONE, UPD_FAILED
};

struct UpdInfo
{
  uint8_t state;
  uint8_t percent;      // of the download
  uint32_t size;        // of the offered image
  char version[12];     // offered, empty before a successful check
  char build[20];
  char notes[200];
  char error[24];       // short words, with UPD_FAILED
};

void updInfo(UpdInfo &out);
bool updBusy();                 // checking, downloading or verifying
// Update mode: from the start of an install until the restart that always ends it. The loop task
// quiets the radio and then calls updSetQuiet(); the audio and decoder tasks end themselves on
// updQuiet() to give their stacks back to the download
bool updInstalling();
bool updQuiet();
void updSetQuiet();
const char *updStateWord(uint8_t state);
const char *updRunningBuild();  // git hash of this firmware, "" if unknown
// Both return false (and say why in updInfo) if they could not start
bool updCheck();
bool updInstall();              // the image found by the last check
// Adds /api/update (changes need webAdminAllowed())
void updRegisterRoutes(AsyncWebServer &server);

#else
inline bool updBusy() { return false; }   // the classic board has no second app slot
inline bool updInstalling() { return false; }
inline bool updQuiet() { return false; }
#endif // BOARD_V3S
#endif // ONLINE_UPDATE_H
