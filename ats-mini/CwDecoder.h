#ifndef CW_DECODER_H
#define CW_DECODER_H

//
// CW (Morse) receive decoder for 6 kHz mono audio.
// Portable C++ (no Arduino dependencies), tested on the host by tools/textdec_test.cpp.
//
// A Goertzel bank finds the pitch between 400 and 1000 Hz, a short sliding Goertzel at that pitch
// gives the key envelope, and the dot length follows the recent mark lengths (5 to 60 WPM).
//

#include <stddef.h>
#include <stdint.h>

namespace cw {

static const int SAMPLE_RATE = 6000;
static const int PITCH_LO = 400, PITCH_HI = 1000, PITCH_STEP = 20;

class Decoder {
public:
  void reset();
  void process(const int16_t *samples, size_t count);

  void (*onChar)(void *ctx, char c) = nullptr;
  void *ctx = nullptr;

  bool locked() const { return lockHold > 0; }      // A tone stands out of the noise
  bool keyed() const { return key; }
  float pitchHz() const { return pitch; }
  int wpm() const { return nMarks ? (int)(1200.0f / dot + 0.5f) : 0; }

private:
  static const int HOP = 30;          // 5 ms envelope step
  static const int WIN = 96;          // 16 ms envelope window
  static const int SPEC = 256;        // Pitch search window
  static const int BINS = (PITCH_HI - PITCH_LO) / PITCH_STEP + 1;
  static const int HISTORY = 12;
  static const int MAX_ELEMENTS = 8;

  void searchPitch();
  void envelope();
  void addMark(float ms);
  void silence(float ms);

  int16_t ring[SPEC];
  float win[WIN], specWin[SPEC];
  float coeff[BINS], spec[BINS];
  uint32_t n;
  float pitch, envCoeff;
  int lockHold;                       // Envelope steps the lock still holds
  float peak, floor_;
  bool key;
  int stateHops, otherHops;           // Length of the key state, and of a not yet accepted change
  float dot;                          // ms
  float marks[HISTORY];
  int nMarks;
  float element[MAX_ELEMENTS];
  int nElements;
  bool wordPending;
};

} // namespace cw

#endif // CW_DECODER_H
