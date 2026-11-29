#include "CwDecoder.h"

#include <math.h>
#include <string.h>

namespace cw {

static const float TWO_PI_F = 6.28318531f;
static const float DOT_MIN = 20.0f, DOT_MAX = 240.0f;
static const int LOCK_HOPS = 600;     // 3 s

static const struct { const char *code; char c; } MORSE[] = {
  {".-", 'A'}, {"-...", 'B'}, {"-.-.", 'C'}, {"-..", 'D'}, {".", 'E'}, {"..-.", 'F'}, {"--.", 'G'},
  {"....", 'H'}, {"..", 'I'}, {".---", 'J'}, {"-.-", 'K'}, {".-..", 'L'}, {"--", 'M'}, {"-.", 'N'},
  {"---", 'O'}, {".--.", 'P'}, {"--.-", 'Q'}, {".-.", 'R'}, {"...", 'S'}, {"-", 'T'}, {"..-", 'U'},
  {"...-", 'V'}, {".--", 'W'}, {"-..-", 'X'}, {"-.--", 'Y'}, {"--..", 'Z'},
  {"-----", '0'}, {".----", '1'}, {"..---", '2'}, {"...--", '3'}, {"....-", '4'}, {".....", '5'},
  {"-....", '6'}, {"--...", '7'}, {"---..", '8'}, {"----.", '9'},
  {".-.-.-", '.'}, {"--..--", ','}, {"..--..", '?'}, {"-..-.", '/'}, {"-...-", '='}, {".-.-.", '+'},
  {"-....-", '-'}, {".--.-.", '@'}, {"---...", ':'}, {"-.--.", '('}, {"-.--.-", ')'},
  {".----.", '\''}, {".-..-.", '"'}, {"-.-.--", '!'},
};

// Power of the newest len samples at one frequency
static float goertzel(const int16_t *ring, int size, uint32_t end, const float *window, int len, float c)
{
  float s1 = 0, s2 = 0;
  uint32_t at = end - len;
  for (int i = 0; i < len; i++) {
    float s = ring[(at + i) & (size - 1)] * window[i] + c * s1 - s2;
    s2 = s1;
    s1 = s;
  }
  return s1 * s1 + s2 * s2 - c * s1 * s2;
}

void Decoder::reset()
{
  memset(ring, 0, sizeof(ring));
  for (int i = 0; i < WIN; i++) win[i] = 0.5f - 0.5f * cosf(TWO_PI_F * (i + 0.5f) / WIN);
  for (int i = 0; i < SPEC; i++) specWin[i] = 0.5f - 0.5f * cosf(TWO_PI_F * (i + 0.5f) / SPEC);
  for (int b = 0; b < BINS; b++) {
    coeff[b] = 2.0f * cosf(TWO_PI_F * (PITCH_LO + b * PITCH_STEP) / SAMPLE_RATE);
    spec[b] = 0;
  }
  n = 0;
  pitch = 700;
  envCoeff = 2.0f * cosf(TWO_PI_F * pitch / SAMPLE_RATE);
  lockHold = 0;
  peak = floor_ = 0;
  key = false;
  stateHops = otherHops = 0;
  dot = 80;
  nMarks = nElements = 0;
  wordPending = false;
}

void Decoder::process(const int16_t *samples, size_t count)
{
  for (size_t i = 0; i < count; i++) {
    ring[n & (SPEC - 1)] = samples[i];
    n++;
    if (n >= SPEC && !(n & (SPEC / 2 - 1))) searchPitch();
    if (n >= WIN && !(n % HOP)) envelope();
  }
}

void Decoder::searchPitch()
{
  float sorted[BINS];
  int best = 0;
  for (int b = 0; b < BINS; b++) {
    float p = goertzel(ring, SPEC, n, specWin, SPEC, coeff[b]);
    spec[b] += 0.06f * (p - spec[b]);
    if (spec[b] > spec[best]) best = b;
    int j = b;
    for (; j > 0 && sorted[j - 1] > spec[b]; j--) sorted[j] = sorted[j - 1];
    sorted[j] = spec[b];
  }
  if (n < 6 * SPEC) return;                            // Too few frames averaged yet

  // The lower third of the bins is the noise: a strong tone leaks into many of the others
  float noise = sorted[BINS / 3] + 1.0f;

  int cur = (int)((pitch - PITCH_LO) / PITCH_STEP + 0.5f);
  if (cur < 0) cur = 0;
  if (cur >= BINS) cur = BINS - 1;

  if (spec[best] > 7.0f * noise) {
    // Move to another tone only if it is clearly the stronger one, follow drift of the same tone
    bool same = best >= cur - 2 && best <= cur + 2;
    if (same || !locked() || spec[best] > 2.5f * spec[cur]) {
      float d = 0;
      if (best > 0 && best < BINS - 1) {
        float a = sqrtf(spec[best - 1]), m = sqrtf(spec[best]), c = sqrtf(spec[best + 1]);
        float den = a - 2 * m + c;
        if (den < 0) d = 0.5f * (a - c) / den;
      }
      float f = PITCH_LO + (best + d) * PITCH_STEP;
      pitch = same ? pitch + 0.3f * (f - pitch) : f;
      envCoeff = 2.0f * cosf(TWO_PI_F * pitch / SAMPLE_RATE);
      lockHold = LOCK_HOPS;
    }
  }
}

void Decoder::envelope()
{
  float p = goertzel(ring, SPEC, n, win, WIN, envCoeff);
  float env = sqrtf(p > 0 ? p : 0) * (4.0f / WIN);     // Tone amplitude

  if (n <= SPEC) { peak = floor_ = env; return; }
  if (env > peak) peak += 0.5f * (env - peak);
  else peak += 0.0025f * (floor_ - peak);
  if (env < floor_) floor_ += 0.15f * (env - floor_);
  else if (!key) floor_ += (env < 2.0f * floor_ + 1.0f ? 0.03f : 0.003f) * (env - floor_);

  bool open = lockHold > 0 && peak > 3.5f * floor_ + 8.0f;
  if (lockHold > 0) lockHold--;
  float level = floor_ + (peak - floor_) * (key ? 0.40f : 0.55f);
  bool now = open && env > level;

  // A change counts after it has lasted a fraction of a dot
  int need = (int)(0.3f * dot / 5.0f + 0.5f);
  if (need < 2) need = 2;
  if (need > 6) need = 6;

  if (now == key) {
    stateHops += otherHops + 1;
    otherHops = 0;
  } else if (++otherHops >= need) {
    if (key) addMark(stateHops * 5.0f);
    key = now;
    stateHops = otherHops;
    otherHops = 0;
  }
  if (!key) silence(stateHops * 5.0f);
}

void Decoder::addMark(float ms)
{
  if (ms < 0.35f * dot || ms < 18.0f || ms > 6 * DOT_MAX) return;

  if (nMarks == HISTORY) memmove(marks, marks + 1, (HISTORY - 1) * sizeof(marks[0]));
  else nMarks++;
  marks[nMarks - 1] = ms;

  float lo = marks[0], hi = marks[0], sum = 0;
  for (int i = 0; i < nMarks; i++) {
    if (marks[i] < lo) lo = marks[i];
    if (marks[i] > hi) hi = marks[i];
    sum += marks[i];
  }
  if (hi > 2.0f * lo) {
    // Dots and dashes both present
    float split = sqrtf(lo * hi), units = 0;
    for (int i = 0; i < nMarks; i++) units += marks[i] > split ? marks[i] / 3.0f : marks[i];
    dot = units / nMarks;
  } else {
    float mean = sum / nMarks;
    if (mean > 2.0f * dot) mean /= 3.0f;               // Dashes only
    dot += 0.3f * (mean - dot);
  }
  if (dot < DOT_MIN) dot = DOT_MIN;
  if (dot > DOT_MAX) dot = DOT_MAX;

  if (nElements < MAX_ELEMENTS) element[nElements] = ms;
  nElements++;
}

void Decoder::silence(float ms)
{
  if (nElements && ms >= 2.0f * dot) {
    if (nElements < MAX_ELEMENTS) {
      char code[MAX_ELEMENTS];
      for (int i = 0; i < nElements; i++) code[i] = element[i] > 2.0f * dot ? '-' : '.';
      code[nElements] = 0;
      char c = '*';
      for (const auto &m : MORSE)
        if (!strcmp(m.code, code)) { c = m.c; break; }
      if (onChar) onChar(ctx, c);
      wordPending = true;
    }
    nElements = 0;
  }
  if (wordPending && !nElements && ms >= 5.0f * dot) {
    wordPending = false;
    if (onChar) onChar(ctx, ' ');
  }
}

} // namespace cw
