#include "WefaxDecoder.h"

#include <math.h>
#include <string.h>

#if defined(ARDUINO)
#include "Board.h"
#endif

#if !defined(ARDUINO) || defined(BOARD_V3S)

namespace wefax {

static const float PI_F = 3.14159265f;
static const float CENTER_HZ = 1900.0f;
static const float BLACK_HZ = 1500.0f;
static const float SPAN_HZ = 800.0f;          // Black to white
static const float START_TONE_HZ = 300.0f;    // IOC 576
static const float STOP_TONE_HZ = 450.0f;
static const float TONE_MIN_AMP = 200.0f;     // Fundamental of the tone in the demodulated frequency, Hz
static const float TONE_MIN_SHARE = 0.55f;    // Of its variance
static const int TONE_BLOCKS = 3;             // 1.5 s of tone
static const float MAX_OFFSET_HZ = 300.0f;
static const float SAME_PULSE = 0.04f;        // Phasing pulses of one transmission, fraction of a line
static const int PHASING_FOUND = 6;           // Lines that mean phasing when the start tone was missed
static const int PHASING_MAX_LINES = 80;      // 40 s: draw even without a phasing signal

// Distance between two line positions, -0.5 .. 0.5
static float wrapped(float d) { return d - floorf(d + 0.5f); }

void Decoder::begin()
{
  fm.begin(CENTER_HZ);
  reset();
}

void Decoder::reset()
{
  fm.reset();
  for (int i = 0; i < RING; i++) ring[i] = (int16_t)CENTER_HZ;
  count = 0;
  lineStart = 0;
  s1a = s2a = s1b = s2b = sum = sumSq = 0;
  toneN = startRun = stopRun = 0;
  startMean = 0;
  st = WAIT;
  offset = measured = 0;
  measuredValid = false;
  nRows = 0;
  havePair = false;
  clearPhasing();
  rev++;
}

void Decoder::setSlantPpm(float value)
{
  ppm = value > MAX_PPM ? MAX_PPM : value < -MAX_PPM ? -MAX_PPM : value;
}

void Decoder::process(const int16_t *samples, size_t n)
{
  for (size_t i = 0; i < n; i++) {
    int16_t f = fm.process(samples[i]);
    ring[count % RING] = f;
    count++;
    toneSample(f);
    if ((double)count >= lineStart + period() + 1.0) lineReady();
  }
}

void Decoder::toneSample(int16_t f)
{
  static const float ca = 2.0f * cosf(2.0f * PI_F * START_TONE_HZ / SAMPLE_RATE);
  static const float cb = 2.0f * cosf(2.0f * PI_F * STOP_TONE_HZ / SAMPLE_RATE);
  float x = f - CENTER_HZ;
  float a = x + ca * s1a - s2a;
  s2a = s1a;
  s1a = a;
  float b = x + cb * s1b - s2b;
  s2b = s1b;
  s1b = b;
  sum += x;
  sumSq += x * x;
  if (++toneN >= TONE_BLOCK) toneBlock();
}

void Decoder::toneBlock()
{
  float mean = sum / TONE_BLOCK;
  float variance = sumSq / TONE_BLOCK - mean * mean;
  auto tone = [&](float s1, float s2, float hz) {
    float c = 2.0f * cosf(2.0f * PI_F * hz / SAMPLE_RATE);
    float power = s1 * s1 + s2 * s2 - c * s1 * s2;
    float amp = 2.0f * sqrtf(power > 0 ? power : 0) / TONE_BLOCK;
    return amp > TONE_MIN_AMP && amp * amp * 0.5f > TONE_MIN_SHARE * variance;
  };
  bool start = tone(s1a, s2a, START_TONE_HZ);
  bool stop = tone(s1b, s2b, STOP_TONE_HZ);
  s1a = s2a = s1b = s2b = sum = sumSq = 0;
  toneN = 0;

  startRun = start ? startRun + 1 : 0;
  stopRun = stop ? stopRun + 1 : 0;
  startMean = start ? startMean + mean : 0;

  if (startRun >= TONE_BLOCKS) {
    if (st == IMAGE) endImage(2);
    if (st != START) {
      st = START;
      clearPhasing();
      measuredValid = false;
      rev++;
    }
    // Black and white take equal time: the mean is the centre of the signal
    float off = startMean / startRun;
    offset = fabsf(off) <= MAX_OFFSET_HZ ? off : 0;
  } else if (st == START && !start) {
    st = PHASING;
    clearPhasing();
    rev++;
  }
  if (stopRun >= TONE_BLOCKS) {
    if (st == IMAGE) endImage(2);
    else if (st == PHASING) {
      st = WAIT;
      clearPhasing();
      rev++;
    }
  }
}

// Grey values of the line starting at sample `from`
void Decoder::renderLine(double from, double len)
{
  double step = len / WIDTH;
  for (int x = 0; x < WIDTH; x++) {
    double a = from + x * step, b = a + step;
    if (a < 0) a = 0;
    uint64_t first_ = (uint64_t)a, last = (uint64_t)b;
    float total = 0, weight = 0;
    for (uint64_t k = first_; k <= last && k < count; k++) {
      float w = (float)((k + 1 < b ? k + 1.0 : b) - (k > a ? (double)k : a));
      total += w * ring[k % RING];
      weight += w;
    }
    float f = weight > 0 ? total / weight : CENTER_HZ;
    float g = (f - offset - BLACK_HZ) * (255.0f / SPAN_HZ);
    line[x] = g <= 0 ? 0 : g >= 255 ? 255 : (uint8_t)(g + 0.5f);
  }
}

// A phasing line has one narrow pulse of the other colour; its centre marks the line start
bool Decoder::phasingPulse(float *position) const
{
  int white = 0;
  for (int x = 0; x < WIDTH; x++) white += line[x] > 127;
  bool whitePulse = white >= WIDTH / 50 && white <= WIDTH * 12 / 100;
  bool blackPulse = white <= WIDTH - WIDTH / 50 && white >= WIDTH - WIDTH * 12 / 100;
  if (!whitePulse && !blackPulse) return false;
  float re = 0, im = 0;
  int n = 0;
  for (int x = 0; x < WIDTH; x++) {
    if ((line[x] > 127) != whitePulse) continue;
    float a = 2.0f * PI_F * (x + 0.5f) / WIDTH;
    re += cosf(a);
    im += sinf(a);
    n++;
  }
  if (sqrtf(re * re + im * im) < 0.9f * n) return false;   // Scattered: not one pulse
  *position = atan2f(im, re) / (2.0f * PI_F);
  return true;
}

void Decoder::clearPhasing()
{
  nPhase = lineNo = misses = waited = 0;
}

void Decoder::addPulse(float position)
{
  pulsePos[nPhase % HISTORY] = position;
  pulseLine[nPhase % HISTORY] = lineNo;
  nPhase++;
  misses = 0;
}

// Move the line start onto the pulses: a straight line through them also measures the slant
void Decoder::alignToPulses()
{
  int n = nPhase < HISTORY ? nPhase : HISTORY;
  if (!n) return;
  int last = (nPhase - 1) % HISTORY;
  float ref = pulsePos[last];
  float sx = 0, sy = 0, sxx = 0, sxy = 0;
  for (int i = 0; i < n; i++) {
    float x = pulseLine[i] - pulseLine[last];
    float y = wrapped(pulsePos[i] - ref);
    sx += x;
    sy += y;
    sxx += x * x;
    sxy += x * y;
  }
  float den = n * sxx - sx * sx;
  float slope = n >= 5 && den > 0 ? (n * sxy - sx * sy) / den : 0;
  float at = (sy - slope * sx) / n;                          // At the last pulse
  if (n >= 10) {
    measured = ppm + slope * 1e6f;
    measuredValid = fabsf(measured) <= MAX_PPM;
  }
  float shift = wrapped(ref + at + slope * (lineNo - pulseLine[last]));
  lineStart += shift * period();
  if (lineStart < 0) lineStart += period();
}

void Decoder::startImage()
{
  st = IMAGE;
  nRows = 0;
  havePair = false;
  rev++;
  if (onStart) onStart(ctx);
}

void Decoder::endImage(int drop)
{
  if (drop > nRows) drop = nRows;
  nRows -= drop;
  st = WAIT;
  clearPhasing();
  rev++;
  if (onEnd) onEnd(ctx, drop);
}

void Decoder::startNow()
{
  if (st != IMAGE) startImage();
}

void Decoder::stopNow()
{
  if (st == IMAGE) endImage(0);
  st = WAIT;
  clearPhasing();
  rev++;
}

void Decoder::lineReady()
{
  renderLine(lineStart, period());
  lineStart += period();

  if (st == IMAGE) {
    if (!havePair) {
      memcpy(first, line, WIDTH);
      havePair = true;
      return;
    }
    for (int x = 0; x < WIDTH; x++) row[x] = (uint8_t)((first[x] + line[x] + 1) / 2);
    havePair = false;
    nRows++;
    rev++;
    if (onRow) onRow(ctx, row);
    if (nRows >= MAX_ROWS) endImage(0);
    return;
  }
  if (st == START) return;

  float position = 0;
  bool pulse = phasingPulse(&position);
  if (pulse && nPhase && fabsf(wrapped(position - pulsePos[(nPhase - 1) % HISTORY])) > SAME_PULSE) {
    // Somewhere else: start over unless a series is already established
    if (nPhase < 3) clearPhasing();
    else pulse = false;
  }
  lineNo++;
  if (pulse) addPulse(position);
  else misses++;

  if (st == WAIT) {
    if (misses > 1) clearPhasing();
    else if (nPhase >= PHASING_FOUND) {
      st = PHASING;
      waited = 0;
      rev++;
    }
    return;
  }

  // Phasing: the picture starts when the pulses stop
  if (pulse) rev++;
  waited++;
  if ((nPhase >= 3 && misses >= 2) || waited >= PHASING_MAX_LINES) {
    if (nPhase >= 3) alignToPulses();
    startImage();
  }
}

} // namespace wefax

#endif
