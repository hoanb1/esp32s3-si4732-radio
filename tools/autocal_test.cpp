// Host test of the Auto Cal math (ats-mini/AutoCalMath.h) on synthetic tones. From the repo root:
//   F=libraries/ft8_lib/src/fft; gcc -O2 -c $F/kiss_fft.c $F/kiss_fftr.c
//   g++ -O2 -Wall -Iats-mini -Ilibraries/ft8_lib/src tools/autocal_test.cpp kiss_fft.o kiss_fftr.o -o autocal_test && ./autocal_test

#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>
#include "AutoCalMath.h"

static std::mt19937 rng(1);
static int failures = 0;

// Run `frames` frames of a tone (amplitude 0 = none) in white noise through the analyzer
static acal::Result run(float tone, float amp, float noise, int blocks, int nfft, int frames, float drift = 0.0f)
{
  int n = 960 * blocks;
  kiss_fftr_cfg cfg = kiss_fftr_alloc(nfft, 0, NULL, NULL);
  std::vector<float> t(nfft), mag(nfft / 2 + 1);
  std::vector<kiss_fft_cpx> spec(nfft / 2 + 1);
  std::normal_distribution<float> nd(0.0f, noise);
  acal::Collector col;
  double phase = 0.3;
  for(int f = 0 ; f < frames ; f++)
  {
    float hz = tone + drift * f;
    for(int i = 0 ; i < n ; i++)
    {
      t[i] = amp * (float)sin(phase) + nd(rng);
      phase += 2.0 * M_PI * hz / acal::SAMPLE_RATE;
    }
    float freq = 0, snr = 0;
    bool ok = acal::analyzeFrame(cfg, t.data(), n, nfft, spec.data(), mag.data(), &freq, &snr);
    col.add(ok, freq, snr);
  }
  free(cfg);
  return col.result();
}

static void check(bool ok, const char *what)
{
  printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  if(!ok) failures++;
}

int main()
{
  char buf[160];
  const int variants[2][3] = { { 4, 4096, 20 }, { 1, 1024, 80 } };   // V3S, classic
  for(auto &v : variants)
  {
    for(float tone : { 300.0f, 683.0f, 999.3f, 1000.0f, 1234.56f, 2400.0f })
    {
      acal::Result r = run(tone, 1.0f, 0.1f, v[0], v[1], v[2]);
      snprintf(buf, sizeof(buf), "nfft %d tone %.2f -> %.3f Hz std %.3f snr %.1f", v[1], tone, r.freqHz, r.stdHz, r.snrDb);
      check(r.verdict == acal::VERDICT_OK && fabsf(r.freqHz - tone) < 0.2f, buf);
    }
    acal::Result weak = run(1100.0f, 0.2f, 0.3f, v[0], v[1], v[2]);
    snprintf(buf, sizeof(buf), "nfft %d weak tone -> verdict %d %.3f Hz snr %.1f", v[1], weak.verdict, weak.freqHz, weak.snrDb);
    check(weak.verdict != acal::VERDICT_OK || fabsf(weak.freqHz - 1100.0f) < 1.0f, buf);
    check(run(1000.0f, 0.0f, 0.3f, v[0], v[1], v[2]).verdict == acal::VERDICT_NO_CARRIER, "noise only -> no carrier");
    check(run(1000.0f, 0.0f, 0.0f, v[0], v[1], v[2]).verdict == acal::VERDICT_NO_CARRIER, "silence -> no carrier");
    check(run(900.0f, 1.0f, 0.05f, v[0], v[1], v[2], 200.0f / v[2]).verdict != acal::VERDICT_OK, "drifting tone rejected");
  }

  // Sign and scale against the measurement in ats-mini.ino: 10.000 MHz carrier, dial 9991 kHz USB
  // (expected tone 9000 Hz) gave 683 Hz with +61.2 ppm stored -> +892.9 ppm. In Auto Cal terms the
  // expected tone is 1000 Hz, so the same error is 683 - 8000 Hz away.
  int16_t ppm = acal::newPpm10(612, acal::deltaPpm(683.0f - 8000.0f, 10000));
  snprintf(buf, sizeof(buf), "10 MHz reference example -> %.1f ppm (expected 892.9)", ppm / 10.0);
  check(abs(ppm - 8929) <= 1, buf);
  check(acal::deltaPpm(1000.0f, 5000) == 0.0f, "on target -> no change");
  check(acal::deltaPpm(900.0f, 10000) > 0.0f, "low tone -> receiver high -> ppm up");
  check(acal::newPpm10(14990, 100.0f) == 15000 && acal::newPpm10(-14990, -100.0f) == -15000, "clamped to +-1500");

  printf("%d failures\n", failures);
  return failures ? 1 : 0;
}
