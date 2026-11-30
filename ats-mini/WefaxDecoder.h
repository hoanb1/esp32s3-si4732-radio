#ifndef WEFAX_DECODER_H
#define WEFAX_DECODER_H

//
// HF weather fax receive decoder (WEFAX 120 LPM, IOC 576) for 6 kHz mono audio.
// Portable C++ (no Arduino dependencies), tested on the host by tools/wefax_test.cpp.
//
// FM subcarrier 1900 Hz, black 1500 Hz, white 2300 Hz. A transmission is: start tone (black/white
// alternating at 300 Hz), phasing lines (black with a white pulse of 5 % of the line at the line start,
// or the inverse), the picture, then the stop tone (450 Hz). The start tone also gives the tuning offset,
// the phasing lines the position of the line start. A picture can also be started by hand (mid-way).
//
// Two scan lines are averaged into one row of WIDTH grey pixels (the full line at IOC 576 has 1810
// pixels, more than 6 kHz audio resolves), so the picture keeps its proportions. Rows are handed out
// one by one: the decoder never holds the picture.
//

#include <stddef.h>
#include <stdint.h>
#include "FmDemod.h"

namespace wefax {

static const int SAMPLE_RATE  = 6000;
static const int LINE_SAMPLES = 3000;      // 0.5 s: 120 lines per minute
static const int WIDTH        = 904;       // Pixels of a row
static const int MAX_ROWS     = 2400;      // 40 minutes: a lost stop tone ends the picture here
static const float MAX_PPM    = 5000.0f;   // Largest slant correction

enum State : uint8_t { WAIT = 0, START, PHASING, IMAGE };

class Decoder {
public:
  void begin();
  void reset();                            // Back to waiting; a picture under way is dropped silently
  void process(const int16_t *samples, size_t count);

  void startNow();                         // Draw from here, without start tone or phasing
  void stopNow();                          // End the picture
  // Line period correction: positive when the lines of the picture drift to the right
  void setSlantPpm(float ppm);
  float slantPpm() const { return ppm; }

  void *ctx = nullptr;
  void (*onStart)(void *ctx) = nullptr;                    // A picture begins
  void (*onRow)(void *ctx, const uint8_t *grey) = nullptr; // One row of WIDTH pixels
  // The picture ended; the last `drop` rows hold the stop (or the next start) tone
  void (*onEnd)(void *ctx, int drop) = nullptr;

  State state() const { return st; }
  int rows() const { return nRows; }                 // Of the current or last picture
  float offsetHz() const { return offset; }          // Tuning offset from the start tone
  int phasingLines() const { return nPhase; }
  // Slant measured on the phasing lines (the value to set), valid when hasMeasured()
  bool hasMeasured() const { return measuredValid; }
  float measuredPpm() const { return measured; }
  uint32_t revision() const { return rev; }

private:
  static const int RING = 8192;            // Demodulated frequency, over two lines
  static const int TONE_BLOCK = 3000;      // 0.5 s: 300 and 450 Hz are whole bins
  static const int HISTORY = 32;           // Phasing pulse positions

  void toneSample(int16_t f);
  void toneBlock();
  void lineReady();
  void renderLine(double from, double period);
  bool phasingPulse(float *position) const;
  void clearPhasing();
  void addPulse(float position);
  void alignToPulses();
  void startImage();
  void endImage(int drop);
  double period() const { return LINE_SAMPLES * (1.0 + ppm * 1e-6); }

  FmDemod fm;
  int16_t ring[RING];
  uint64_t count = 0;                      // Samples processed
  double lineStart = 0;                    // First sample of the line being collected

  // Tone detector
  float s1a = 0, s2a = 0, s1b = 0, s2b = 0, sum = 0, sumSq = 0;
  int toneN = 0;
  int startRun = 0, stopRun = 0;           // Blocks in a row with the tone
  float startMean = 0;

  State st = WAIT;
  float ppm = 0, offset = 0, measured = 0;
  bool measuredValid = false;
  int nRows = 0;
  uint32_t rev = 0;

  uint8_t line[WIDTH], first[WIDTH], row[WIDTH];
  bool havePair = false;

  // Phasing: pulse positions (fraction of a line) with their line numbers
  float pulsePos[HISTORY];
  int pulseLine[HISTORY];
  int nPhase = 0, lineNo = 0, misses = 0, waited = 0;
};

} // namespace wefax

#endif // WEFAX_DECODER_H
