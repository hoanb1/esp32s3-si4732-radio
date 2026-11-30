#ifndef RTTY_DECODER_H
#define RTTY_DECODER_H

//
// RTTY receive decoder (45.45 baud, 170 Hz shift, Baudot ITA2) for 6 kHz mono audio.
// Portable C++ (no Arduino dependencies), tested on the host by tools/textdec_test.cpp.
//
// An averaged spectrum finds the tone pair, two one-bit matched filters with automatic threshold
// correction slice it, and a start/stop framer reads the characters. The demodulator alone (onSoft)
// also serves the synchronous NAVTEX decoder (NavtexDecoder), at 100 baud.
//

#include <stddef.h>
#include <stdint.h>

namespace rtty {

static const int SAMPLE_RATE = 6000;
static const int SHIFT_HZ = 170;
static const int TONE_LO = 400, TONE_HI = 2700;     // Range of the lower tone

class Decoder {
public:
  void reset();
  void process(const int16_t *samples, size_t count);
  // false: the mark is the higher tone (the usual sense on USB), true: the lower one
  void setReverse(bool on) { reverse = on; }

  void (*onChar)(void *ctx, char c) = nullptr;
  // When set, gets the slicer value of every sample (positive: mark) and no characters are framed
  void (*onSoft)(void *ctx, float v) = nullptr;
  void *ctx = nullptr;

  static const int DEFAULT_BIT = 132;  // Samples per bit at 45.45 baud, the longest

  // Samples per bit (up to DEFAULT_BIT), the lower tone to start from and the range it is searched
  // in. Takes effect with the next reset()
  void configure(int samplesPerBit, float startLowHz, float minLowHz = TONE_LO, float maxLowHz = TONE_HI) {
    bitLen = samplesPerBit < DEFAULT_BIT ? samplesPerBit : DEFAULT_BIT;
    startLow = startLowHz;
    searchLo = minLowHz;
    searchHi = maxLowHz;
  }

  bool locked() const { return lockHold > 0; }      // A tone pair stands out of the noise
  float lowHz() const { return low; }
  float markHz() const { return reverse ? low : low + SHIFT_HZ; }
  float spaceHz() const { return reverse ? low + SHIFT_HZ : low; }

private:
  static const int FFT = 512;
  static const int BIT = DEFAULT_BIT;
  static const int LUT = 1024;

  struct Tone {
    uint32_t phase, step;
    int16_t i[BIT], q[BIT];
    int32_t sumI, sumQ;
    float peak, noise;
  };

  void searchTones();
  void setTones(float lowerHz);
  float filter(Tone &t, int16_t x);
  void slice(bool mark);
  void character(int code);

  int16_t ring[FFT];
  int16_t sine[LUT];
  float re[FFT], im[FFT], window[FFT];
  float spec[FFT / 2];
  float sorted[FFT / 2];
  Tone tone[2];                       // Lower, upper
  float low;
  uint32_t n;
  int lockHold;                       // Samples the lock still holds
  int bitLen = BIT;
  float startLow = 2125;
  float searchLo = TONE_LO, searchHi = TONE_HI;
  bool reverse = false;
  bool last;                          // Previous slicer output (true: mark)
  int timer, bit, shiftReg;           // Framer: samples to the next bit centre, bit number
  bool figures;
};

} // namespace rtty

#endif // RTTY_DECODER_H
