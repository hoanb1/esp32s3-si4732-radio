#ifndef AUTOCALMATH_H
#define AUTOCALMATH_H

// Carrier measurement for Auto Cal. No Arduino dependencies, so it can be tested on a host.
// The receiver is tuned in USB 1 kHz below a reference carrier; the tone should be 1000 Hz.

#include <math.h>
#include <stdint.h>
#include <algorithm>
#include "fft/kiss_fftr.h"

namespace acal {

constexpr float SAMPLE_RATE = 6000.0f;
constexpr float TARGET_HZ   = 1000.0f;
constexpr float SEARCH_LO   = 250.0f;
constexpr float SEARCH_HI   = 2500.0f;
constexpr float MIN_SNR_DB  = 20.0f;   // peak over the median of the search band
constexpr float INLIER_HZ   = 3.0f;    // frames further than this from the median are ignored
constexpr float MAX_STD_HZ  = 1.5f;
constexpr int   MAX_FRAMES  = 80;

// One frame: n samples (<= nfft), Hann window, zero padded. timeBuf holds nfft floats and is
// overwritten; spec and mag hold nfft/2+1 elements.
inline bool analyzeFrame(kiss_fftr_cfg cfg, float *timeBuf, int n, int nfft,
                         kiss_fft_cpx *spec, float *mag, float *freqHz, float *snrDb)
{
  for(int i = 0 ; i < n ; i++)
    timeBuf[i] *= 0.5f - 0.5f * cosf(6.2831853f * i / (n - 1));
  for(int i = n ; i < nfft ; i++) timeBuf[i] = 0.0f;
  kiss_fftr(cfg, timeBuf, spec);

  float binHz = SAMPLE_RATE / nfft;
  int lo = (int)ceilf(SEARCH_LO / binHz);
  int hi = (int)floorf(SEARCH_HI / binHz);
  int count = hi - lo + 1;

  int peak = lo;
  float best = -1.0f;
  for(int k = lo ; k <= hi ; k++)
  {
    float p = spec[k].r * spec[k].r + spec[k].i * spec[k].i;
    mag[k - lo] = p;
    if(p > best) { best = p; peak = k; }
  }
  std::nth_element(mag, mag + count / 2, mag + count);
  float median = mag[count / 2];
  // A peak on the search edge is the skirt of something outside the band
  if(best <= 0.0f || peak == lo || peak == hi) return false;

  // Parabolic interpolation of the log magnitude around the peak
  auto logp = [&](int k) { return logf(spec[k].r * spec[k].r + spec[k].i * spec[k].i + 1e-20f); };
  float a = logp(peak - 1), b = logp(peak), c = logp(peak + 1);
  float den = a - 2.0f * b + c;
  float delta = den < 0.0f ? 0.5f * (a - c) / den : 0.0f;

  *freqHz = (peak + delta) * binHz;
  *snrDb = 10.0f * log10f(best / (median + 1e-20f));
  return true;
}

enum Verdict { VERDICT_OK, VERDICT_NO_CARRIER, VERDICT_UNSTABLE };

struct Result
{
  Verdict verdict;
  float freqHz, stdHz, snrDb;
  int used, total;
};

// Collects per-frame peaks and decides whether they describe one steady carrier
struct Collector
{
  float freq[MAX_FRAMES], snr[MAX_FRAMES];
  int good = 0, total = 0;

  void reset() { good = total = 0; }

  void add(bool found, float f, float s)
  {
    total++;
    if(found && s >= MIN_SNR_DB && good < MAX_FRAMES) { freq[good] = f; snr[good] = s; good++; }
  }

  // At least half of all frames must show the same carrier
  Result result() const
  {
    Result r = { VERDICT_NO_CARRIER, 0.0f, 0.0f, 0.0f, 0, total };
    if(total == 0 || good * 2 < total) return r;

    float sorted[MAX_FRAMES];
    for(int i = 0 ; i < good ; i++) sorted[i] = freq[i];
    std::sort(sorted, sorted + good);
    float median = sorted[good / 2];

    float sum = 0.0f, sum2 = 0.0f, sumSnr = 0.0f;
    int n = 0;
    for(int i = 0 ; i < good ; i++)
    {
      float d = freq[i] - median;
      if(fabsf(d) > INLIER_HZ) continue;
      sum += d; sum2 += d * d; sumSnr += snr[i]; n++;
    }
    r.verdict = VERDICT_UNSTABLE;
    r.used = n;
    if(n * 2 < total || n < 2) return r;

    float mean = sum / n;
    r.freqHz = median + mean;
    r.stdHz = sqrtf(fmaxf(0.0f, sum2 / n - mean * mean));
    r.snrDb = sumSnr / n;
    if(r.stdHz <= MAX_STD_HZ) r.verdict = VERDICT_OK;
    return r;
  }
};

// Correction to ADD to the stored value. Stored ppm is "+ = receiver tunes high", and a receiver
// that tunes high lowers the USB tone: delta = (1000 - measured) / reference[MHz].
inline float deltaPpm(float measuredHz, uint32_t refKhz)
{
  return (TARGET_HZ - measuredHz) * 1000.0f / (float)refKhz;
}

// New stored value in 0.1 ppm, limited to the same +-1500 ppm as manual entry
inline int16_t newPpm10(int16_t oldPpm10, float delta)
{
  long v = oldPpm10 + lroundf(delta * 10.0f);
  if(v > 15000) v = 15000;
  if(v < -15000) v = -15000;
  return (int16_t)v;
}

} // namespace acal

#endif
