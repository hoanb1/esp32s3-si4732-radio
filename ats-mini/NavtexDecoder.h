#ifndef NAVTEX_DECODER_H
#define NAVTEX_DECODER_H

//
// NAVTEX receive decoder: SITOR-B (collective FEC, ITU-R M.476/M.625, CCIR 476 code), 100 baud,
// 170 Hz shift. Takes the soft slicer values of the FSK demodulator (rtty::Decoder::onSoft, 6 kHz).
// Portable C++ (no Arduino dependencies), tested on the host by tools/navtex_test.cpp.
//
// Every character is 7 bits with exactly four ones and is sent twice: first in a DX slot, again five
// character slots later in an RX slot. A bit clock follows the transitions, the character and slot
// alignment come from the phasing signals or from the repetitions, and the two copies are added
// before the four strongest bits are taken.
//

#include <stdint.h>

namespace navtex {

static const int SAMPLES_PER_BIT = 60;      // 100 baud at 6 kHz
static const int CENTER_HZ = 1000;          // Audio centre of the tone pair: USB dial = frequency - 1 kHz
static const int SEARCH_HZ = 300;           // How far off it may be: other signals further away are ignored

// The header of a message, ZCZC B1 B2 B3 B4
struct Header {
  char station;                             // B1, transmitter identifier; 0: no header yet
  char type;                                // B2, subject indicator
  uint8_t serial;                           // B3 B4, 00..99
  bool open;                                // The message has not ended (no NNNN yet)
};

// English name of a subject indicator B2, "" if it has none
const char *typeName(char b2);

class Decoder {
public:
  void reset();
  void sample(float v);                     // Slicer value, positive: the higher tone

  void (*onChar)(void *ctx, char c) = nullptr;
  void *ctx = nullptr;

  bool synced() const { return sync; }      // Character and slot alignment found
  bool inverted() const { return invert; }  // The tones are in the unusual sense
  const Header &header() const { return head; }

private:
  static const int HISTORY = 16 * 7;        // Soft bits kept: 16 characters

  void takeBit(float v);                    // "bit" is an Arduino macro
  void acquire();
  bool find(bool &inv, bool &newestRx, int &backfill) const;
  void receive();
  int code(int back, bool inv) const;       // Hard bits of the character ending `back` bits ago
  float soft(int index) const { return hist[(count - 1 - index) % HISTORY]; }
  void drop();                              // Sync lost or the transmission ended
  void character(int c);
  void put(char c);

  float hist[HISTORY];
  uint32_t count;                           // Bits so far
  float level;                              // Average slicer magnitude, to scale the soft bits
  float phase;                              // Bit clock in samples, the edges at 0
  bool last, sampled;
  bool sync, invert, rxSlot, figures;
  int bitInChar;
  int errors;                               // Rises with failed characters, drops the sync
  int stars;                                // Lost characters not yet shown
  Header head;
  char tail[10];                            // Last characters, for ZCZC and NNNN
};

} // namespace navtex

#endif // NAVTEX_DECODER_H
