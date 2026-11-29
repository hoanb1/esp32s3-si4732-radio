#ifndef DECODE_RX_H
#define DECODE_RX_H

//
// CW and RTTY text receivers (V3S only): one task runs one of the two decoders (CwDecoder,
// RttyDecoder) on the 6 kHz audio of the FT8 sampler and keeps the decoded text.
//

#include <stddef.h>
#include <stdint.h>
#include "Board.h"

#if defined(BOARD_V3S)

class AsyncWebServer;

#define TEXTRX_OFF    0
#define TEXTRX_CW     1
#define TEXTRX_RTTY   2
#define TEXTRX_TEXT   2048            // Characters kept, a power of two

struct TextRxStatus
{
  uint8_t kind;                       // TEXTRX_*
  bool locked;                        // A tone (CW) or tone pair (RTTY) stands out of the noise
  bool keyed;                         // CW: the key is down
  bool reverse;                       // RTTY: the mark is the lower tone
  uint16_t wpm;                       // CW
  uint16_t toneHz;                    // CW pitch
  uint16_t markHz, spaceHz;           // RTTY
  uint16_t load;                      // Decoder time per audio time, 0.1 %
  uint32_t first, total;              // Character numbers of the kept text: first .. total-1
  uint32_t revision;                  // Changes with anything above or the text
};

void textRxSetMode(int kind);         // Main loop; a change of kind clears the text
void textRxFeed(float sample);        // Sampler task
void textRxSetReverse(bool on);
bool textRxReverse();
void textRxGetStatus(TextRxStatus &out);
// Copy the characters from number `from` (clipped to the kept text); returns how many, and the
// number of the first one in *at
size_t textRxCopy(uint32_t from, char *out, size_t max, uint32_t *at = nullptr);
void textRxClear();
// Lines scrolled back from the newest text, for the LCD
void textRxScroll(int lines);
int textRxScrollPos();
void textRxScrollLimit(int max);
void textRxRegisterWeb(AsyncWebServer &server);

#endif // BOARD_V3S

#endif // DECODE_RX_H
