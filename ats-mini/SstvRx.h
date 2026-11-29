#ifndef SSTV_RX_H
#define SSTV_RX_H

//
// SSTV receiver on the V3S board: takes the 6 kHz audio of the FT8 sampler, runs
// sstv::Decoder in its own task on core 0 and keeps the last images in PSRAM.
// All buffers are allocated when SSTV is first selected
//

#include "Board.h"

#if defined(BOARD_V3S)

#include <stdint.h>
#include "SstvDecoder.h"

class AsyncWebServer;

#define SSTV_SAVED 4      // Finished images kept (newest first)

struct SstvImageInfo
{
  uint32_t id;            // 1, 2, ... since power on
  uint8_t  mode;          // sstv::Mode
  uint16_t lines;         // Lines received
  int16_t  offsetHz;
  int16_t  slantPpm;
  uint32_t epoch;         // UTC when the header arrived, 0: clock not set
};

struct SstvStatus
{
  bool     active;        // SSTV selected and the buffers are allocated
  bool     receiving;
  SstvImageInfo live;     // Current or last image; id 0, mode 0: nothing yet
  uint16_t syncs;
  uint32_t headers;       // VIS headers accepted
  uint32_t revision;      // Changes with the live image
};

void sstvSetActive(bool on);              // Loop task only
bool sstvIsActive();
void sstvFeed(float sample);              // One 6 kHz sample, from the sampler task
void sstvGetStatus(SstvStatus &out);

int sstvImageCount();
// index 0: newest. Pixels: sstv::MAX_WIDTH wide RGB565, valid until two more images arrive
bool sstvGetImage(int index, SstvImageInfo &info, const uint16_t **pixels);
const uint16_t *sstvLivePixels();         // NULL before the first activation

// LCD: 0 shows the live image, 1..sstvImageCount() a saved one
void sstvBrowse(int dir);
int sstvViewIndex();

void sstvRegisterWeb(AsyncWebServer &server);

#endif // BOARD_V3S
#endif // SSTV_RX_H
