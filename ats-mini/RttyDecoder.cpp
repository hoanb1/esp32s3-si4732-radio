#include "RttyDecoder.h"

#include <math.h>
#include <string.h>
#include <algorithm>

namespace rtty {

static const float TWO_PI_F = 6.28318531f;
static const int LOCK_SAMPLES = 2 * SAMPLE_RATE;

// ITA2 with the US figures; 0: not printed
static const char LETTERS[32] = {
  0, 'E', '\n', 'A', ' ', 'S', 'I', 'U', 0, 'D', 'R', 'J', 'N', 'F', 'C', 'K',
  'T', 'Z', 'L', 'W', 'H', 'Y', 'P', 'Q', 'O', 'B', 'G', 0, 'M', 'X', 'V', 0 };
static const char FIGURES[32] = {
  0, '3', '\n', '-', ' ', 0, '8', '7', 0, '$', '4', '\'', ',', '!', ':', '(',
  '5', '"', ')', '2', '#', '6', '0', '1', '9', '?', '&', 0, '.', '/', ';', 0 };
enum { CODE_FIGS = 27, CODE_LTRS = 31, CODE_SPACE = 4 };

static void fft(float *re, float *im, int n)
{
  for (int i = 1, j = 0; i < n; i++) {
    int b = n >> 1;
    for (; j & b; b >>= 1) j ^= b;
    j |= b;
    if (i < j) {
      std::swap(re[i], re[j]);
      std::swap(im[i], im[j]);
    }
  }
  for (int len = 2; len <= n; len <<= 1) {
    float wr = cosf(TWO_PI_F / len), wi = -sinf(TWO_PI_F / len);
    for (int i = 0; i < n; i += len) {
      float cr = 1, ci = 0;
      for (int k = 0; k < len / 2; k++) {
        int a = i + k, b = a + len / 2;
        float tr = re[b] * cr - im[b] * ci, ti = re[b] * ci + im[b] * cr;
        re[b] = re[a] - tr;
        im[b] = im[a] - ti;
        re[a] += tr;
        im[a] += ti;
        float t = cr * wr - ci * wi;
        ci = cr * wi + ci * wr;
        cr = t;
      }
    }
  }
}

void Decoder::reset()
{
  memset(ring, 0, sizeof(ring));
  memset(spec, 0, sizeof(spec));
  memset(tone, 0, sizeof(tone));
  for (int i = 0; i < LUT; i++) sine[i] = (int16_t)lroundf(32767 * sinf(TWO_PI_F * i / LUT));
  for (int i = 0; i < FFT; i++) window[i] = 0.5f - 0.5f * cosf(TWO_PI_F * (i + 0.5f) / FFT);
  setTones(startLow);
  n = 0;
  lockHold = 0;
  last = true;
  timer = 0;
  bit = -1;
  shiftReg = 0;
  figures = false;
}

void Decoder::setTones(float lowerHz)
{
  low = lowerHz;
  for (int k = 0; k < 2; k++)
    tone[k].step = (uint32_t)((double)(low + k * SHIFT_HZ) / SAMPLE_RATE * 4294967296.0);
}

void Decoder::searchTones()
{
  for (int i = 0; i < FFT; i++) {
    re[i] = ring[(n + i) & (FFT - 1)] * window[i];
    im[i] = 0;
  }
  fft(re, im, FFT);
  for (int k = 0; k < FFT / 2; k++) spec[k] += 0.06f * (re[k] * re[k] + im[k] * im[k] - spec[k]);
  if (n < 6 * FFT) return;                             // Too few frames averaged yet

  const float binHz = (float)SAMPLE_RATE / FFT;
  auto at = [&](float hz) {
    float x = hz / binHz;
    int k = (int)x;
    return spec[k] + (x - k) * (spec[k + 1] - spec[k]);
  };

  float best = 0, bestHz = low;
  for (float f = searchLo; f <= searchHi; f += 3.0f) {
    float s = at(f) * at(f + SHIFT_HZ);
    if (s > best) { best = s; bestHz = f; }
  }

  int lo = (int)(TONE_LO / binHz), count = (int)((TONE_HI + SHIFT_HZ) / binHz) - lo;
  memcpy(sorted, spec + lo, count * sizeof(float));
  std::nth_element(sorted, sorted + count / 3, sorted + count);
  float noise = sorted[count / 3] + 1.0f;

  float a = at(bestHz), b = at(bestHz + SHIFT_HZ);
  if (sqrtf(a * b) < 6.0f * noise || a < 3.0f * noise || b < 3.0f * noise) return;

  float cur = at(low) * at(low + SHIFT_HZ);
  bool near = fabsf(bestHz - low) < 25.0f;
  if (near) setTones(low + 0.15f * (bestHz - low));
  else if (!locked() || best > 2.5f * cur) setTones(bestHz);
  else return;
  lockHold = LOCK_SAMPLES;
}

// One-bit matched filter: the magnitude of the tone over the last BIT samples
float Decoder::filter(Tone &t, int16_t x)
{
  int slot = n % bitLen, p = t.phase >> 22;
  t.phase += t.step;
  int16_t i = (int16_t)((x * sine[(p + LUT / 4) & (LUT - 1)]) >> 15);
  int16_t q = (int16_t)((x * sine[p]) >> 15);
  t.sumI += i - t.i[slot];
  t.sumQ += q - t.q[slot];
  t.i[slot] = i;
  t.q[slot] = q;
  float m = sqrtf((float)t.sumI * t.sumI + (float)t.sumQ * t.sumQ) * (2.0f / bitLen);

  // Envelope and noise floor of this tone, for the threshold correction
  t.peak += (m > t.peak ? 1.0f / (bitLen / 4) : 1.0f / (bitLen * 16)) * (m - t.peak);
  t.noise += (m < t.noise ? 1.0f / (bitLen / 4) : 1.0f / (bitLen * 48)) * (m - t.noise);
  return m;
}

void Decoder::process(const int16_t *samples, size_t count)
{
  for (size_t i = 0; i < count; i++) {
    int16_t x = samples[i];
    ring[n & (FFT - 1)] = x;

    float l = filter(tone[0], x), h = filter(tone[1], x);
    float noise = std::min(tone[0].noise, tone[1].noise);
    // Automatic threshold correction: each tone is clipped to its own envelope, so selective
    // fading of one of them does not bias the decision
    float lc = std::max(std::min(l, tone[0].peak), noise) - noise;
    float hc = std::max(std::min(h, tone[1].peak), noise) - noise;
    float le = std::max(tone[0].peak - noise, 0.0f), he = std::max(tone[1].peak - noise, 0.0f);
    float v = hc * he - lc * le - 0.25f * (he * he - le * le);
    if (onSoft) onSoft(ctx, reverse ? -v : v);
    else slice(reverse ? v < 0 : v > 0);

    n++;
    if (lockHold > 0) lockHold--;
    if (n >= FFT && !(n & (FFT / 2 - 1))) searchTones();
  }
}

// Start bit (space), five data bits, stop bit (mark). The filters lag half a bit, so their
// output crosses over half a bit after an edge and is best read half a bit after that.
void Decoder::slice(bool mark)
{
  if (bit < 0) {
    if (last && !mark) {
      bit = 0;
      timer = bitLen / 2;
      shiftReg = 0;
    }
  } else if (--timer <= 0) {
    timer = bitLen;
    if (bit == 0) {
      if (mark) bit = -2;                              // A glitch, not a start bit
    } else if (bit <= 5) {
      if (mark) shiftReg |= 1 << (bit - 1);
    } else {
      if (mark && locked()) character(shiftReg);
      bit = -2;
    }
    bit++;
  }
  last = mark;
}

void Decoder::character(int code)
{
  if (code == CODE_FIGS) { figures = true; return; }
  if (code == CODE_LTRS) { figures = false; return; }
  char c = (figures ? FIGURES : LETTERS)[code];
  if (code == CODE_SPACE) figures = false;             // Unshift on space
  if (c && onChar) onChar(ctx, c);
}

} // namespace rtty
