#ifndef SSTV_DECODER_H
#define SSTV_DECODER_H

//
// SSTV receive decoder (Martin M1, Scottie S1, Robot36) for 6 kHz mono audio.
// Portable C++ (no Arduino dependencies), tested on the host by tools/sstv_test.cpp.
//
// Quadrature FM demodulator -> instantaneous frequency stream -> VIS header
// detection (also gives the tuning offset, up to about 300 Hz) -> line sync tracking. Without a header
// (tuned in mid-picture, or a header lost in noise) a train of line syncs at the
// period of a known mode starts the picture instead. Lines are drawn as they arrive, through fades and missed
// syncs; only a new header or a long gap ends a picture early. At the end a straight line is fitted through all
// sync pulses and the whole image is redrawn with it (slant correction).
//

#include <stddef.h>
#include <stdint.h>

namespace sstv {

static const int SAMPLE_RATE = 6000;
static const int MAX_WIDTH   = 320;
static const int MAX_HEIGHT  = 256;
// Martin M1 (the longest mode, 114 s) with room for the clock error
static const size_t FREQ_CAPACITY = 700000;

enum Mode : uint8_t { MODE_NONE = 0, MODE_MARTIN_M1, MODE_SCOTTIE_S1, MODE_ROBOT36, MODE_COUNT };

struct ModeInfo {
  const char *name;
  uint8_t vis;
  uint16_t width, height;
  float lineMs;     // Line period
  float syncMs;     // Sync pulse length
  float firstMs;    // Nominal start of the first line's sync after the VIS stop bit
  float endMs;      // Last used sample of a line, after its sync start
};

const ModeInfo &modeInfo(Mode mode);

class Decoder {
public:
  // freqBuf: FREQ_CAPACITY samples (or less: long images are then cut short);
  // image: MAX_WIDTH * MAX_HEIGHT RGB565 pixels. Both stay owned by the caller
  void begin(int16_t *freqBuf, size_t freqCap, uint16_t *image);
  void reset();                       // Drop the current image and wait for the next one
  void process(const int16_t *samples, size_t count);

  // Called when an image ends: complete, cut short by a new header after 32+ lines, or after a long gap
  void (*onImage)(void *ctx) = nullptr;
  void *ctx = nullptr;

  bool receiving() const { return rx; }
  Mode mode() const { return curMode; }          // Of the current or last image
  int lines() const { return nextLine; }         // Lines drawn
  int syncCount() const { return nSync; }
  float offsetHz() const { return offset; }      // Tuning offset from the VIS leader or the syncs
  float slantPpm() const { return ppm; }         // Line period error of the last fit
  uint32_t headers() const { return nHeaders; }  // Pictures started (header or sync train)
  uint32_t revision() const { return rev; }      // Bumped whenever the image changes
  const uint16_t *pixels() const { return img; }

private:
  static const int TAPS = 21;
  static const int RING = 4096;       // Frequency history for the header search (0.68 s)

  int16_t demod(int16_t x);
  void searchHeader();
  void searchSyncs(int16_t f);
  void matchSyncs(int range);
  void startImage(Mode m, float off, uint32_t from, double firstSync);
  void finishImage();
  void stepLines();
  bool findSync(double predicted, double window, double *found) const;
  void fit(double *base, double *period);
  void renderLine(int line, double base, double period);
  float windowFreq(const int16_t *buf, size_t len, double from, double to) const;

  // Demodulator
  float taps[TAPS], histI[TAPS], histQ[TAPS], oscCos[60], oscSin[60];
  float dc = 0, prevI = 0, prevQ = 0;
  int histPos = 0, oscPos = 0;
  bool dcValid = false;

  // Header search
  int16_t ring[RING];
  uint32_t count = 0;                 // Samples processed
  float candError = 0, candOffset = 0;
  uint32_t candEnd = 0;
  Mode candMode = MODE_NONE;

  // Line sync search (only while no picture is being received)
  struct Pulse { uint32_t centre; uint16_t width; float freq; };
  static const int PULSES = 24;
  static const int SMOOTH = 12;       // 2 ms
  static const int TRAINS = 3;        // One per range of tuning offsets
  struct SyncTrain {
    Pulse pulses[PULSES];
    int n;                            // Pulses stored since the last clear
    uint32_t lowStart, lowEnd;        // Current low run; lowStart 0: none
  };
  SyncTrain trains[TRAINS];
  int16_t smooth[SMOOTH];
  int32_t smoothSum = 0;

  // Image
  int16_t *freq = nullptr;
  size_t cap = 0, len = 0;
  uint16_t *img = nullptr;
  bool rx = false;
  Mode curMode = MODE_NONE;
  float offset = 0, ppm = 0;
  double startPos = 0;                // Predicted sync start of line 0 in freq[]
  int nextLine = 0, nSync = 0, lastSynced = 0;
  uint32_t nHeaders = 0, rev = 0;
  float syncPos[MAX_HEIGHT];          // Measured sync start per line, < 0: not found
  uint8_t chroma[2][MAX_WIDTH];       // Robot36: last Cr and Cb
};

} // namespace sstv

#endif // SSTV_DECODER_H
