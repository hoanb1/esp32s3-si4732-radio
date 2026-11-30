#ifndef WEFAX_RX_H
#define WEFAX_RX_H

//
// HF weather fax receiver on the V3S board: takes the 6 kHz audio of the FT8 sampler, runs
// wefax::Decoder in its own task on core 0 and keeps the newest rows in PSRAM (a picture is
// never held whole beyond that; the web page collects the rows as they come).
// All buffers are allocated when WEFAX is first selected
//

#include "Board.h"

#if defined(BOARD_V3S)

#include <stdint.h>
#include "WefaxDecoder.h"

class AsyncWebServer;

#define WEFAX_ROWS   1200   // Rows kept: 20 minutes, 1.1 MB
#define WEFAX_IMAGES 4      // Pictures listed (newest last)

struct WefaxImage
{
  uint32_t id;              // 1, 2, ... since power on
  uint32_t first;           // Number of its first row (rows are numbered since power on)
  uint32_t rows;
  bool     done;
  uint32_t epoch;           // UTC at the start, 0: clock not set
};

struct WefaxStatus
{
  bool     active;          // WEFAX selected and the buffers are allocated
  uint8_t  state;           // wefax::State
  int16_t  ppm;             // Slant correction in use
  int16_t  measured;        // Slant measured on the phasing lines
  bool     hasMeasured;
  int16_t  offsetHz;
  uint32_t revision;        // Changes with the state and the picture
  uint32_t total, oldest;   // Row numbers kept: oldest .. total-1
  uint8_t  images;
  WefaxImage image[WEFAX_IMAGES];
};

void wefaxSetActive(bool on);             // Loop task only
bool wefaxIsActive();
void wefaxFeed(float sample);             // One 6 kHz sample, from the sampler task
void wefaxGetStatus(WefaxStatus &out);

// Manual control; carried out by the decoder task
void wefaxStart();                        // Draw from here (mid-picture)
void wefaxStop();
void wefaxClear();                        // Forget the listed pictures
void wefaxSetPpm(int ppm);                // Slant correction, saved
int  wefaxPpm();

// Row `number` (wefax::WIDTH grey bytes), NULL when it is not kept
const uint8_t *wefaxRow(uint32_t number);

// LCD preview: rows scrolled back from the newest
void wefaxScroll(int rows);
int  wefaxScrollPos();
void wefaxScrollLimit(int max);

void wefaxRegisterWeb(AsyncWebServer &server);

#endif // BOARD_V3S
#endif // WEFAX_RX_H
