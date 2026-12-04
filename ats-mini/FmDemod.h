#ifndef FM_DEMOD_H
#define FM_DEMOD_H

//
// Quadrature FM demodulator for the audio subcarrier of the picture modes (SSTV, WEFAX):
// 6 kHz mono samples in, instantaneous frequency (Hz) out. Portable C++.
//

#include <math.h>
#include <stdint.h>
#include <string.h>

class FmDemod {
public:
  // centerHz must be a multiple of 100 Hz: the oscillator repeats every 60 samples at 6 kHz
  void begin(float centerHz)
  {
    center = centerHz;
    // Low pass at 1 kHz (Hamming windowed sinc): passes the signal, removes the mixer image
    float sum = 0;
    for (int i = 0; i < TAPS; i++) {
      float n = i - (TAPS - 1) / 2;
      float wc = 2.0f * PI_F * 1000.0f / RATE;
      float s = n == 0 ? wc / PI_F : sinf(wc * n) / (PI_F * n);
      taps[i] = s * (0.54f - 0.46f * cosf(2.0f * PI_F * i / (TAPS - 1)));
      sum += taps[i];
    }
    for (int i = 0; i < TAPS; i++) taps[i] /= sum;
    for (int i = 0; i < PERIOD; i++) {
      float a = 2.0f * PI_F * center * i / RATE;
      oscCos[i] = cosf(a);
      oscSin[i] = sinf(a);
    }
    reset();
  }

  void reset()
  {
    memset(histI, 0, sizeof(histI));
    memset(histQ, 0, sizeof(histQ));
    dc = prevI = prevQ = 0;
    histPos = oscPos = 0;
    dcValid = false;
  }

  // One audio sample in, instantaneous frequency (Hz, 800..2700) out
  int16_t process(int16_t x)
  {
    if (!dcValid) { dc = x; dcValid = true; }
    dc += (x - dc) * (1.0f / 128.0f);
    float s = x - dc;

    histI[histPos] = s * oscCos[oscPos];
    histQ[histPos] = -s * oscSin[oscPos];
    if (++oscPos >= PERIOD) oscPos = 0;
    if (++histPos >= TAPS) histPos = 0;

    float i = 0, q = 0;
    int k = histPos;
    for (int t = 0; t < TAPS; t++) {
      i += taps[t] * histI[k];
      q += taps[t] * histQ[k];
      if (++k >= TAPS) k = 0;
    }

    float re = i * prevI + q * prevQ;
    float im = q * prevI - i * prevQ;
    prevI = i;
    prevQ = q;
    float f = center + atan2f(im, re) * (RATE / (2.0f * PI_F));
    if (f < 800.0f) f = 800.0f;
    if (f > 2700.0f) f = 2700.0f;
    return (int16_t)lroundf(f);
  }

private:
  static const int TAPS = 21;
  static const int PERIOD = 60;
  static constexpr float RATE = 6000.0f;
  static constexpr float PI_F = 3.14159265f;

  float center = 1900.0f;
  float taps[TAPS], histI[TAPS], histQ[TAPS], oscCos[PERIOD], oscSin[PERIOD];
  float dc = 0, prevI = 0, prevQ = 0;
  int histPos = 0, oscPos = 0;
  bool dcValid = false;
};

#endif // FM_DEMOD_H
