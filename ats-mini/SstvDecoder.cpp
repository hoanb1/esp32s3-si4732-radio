#include "SstvDecoder.h"

#include <algorithm>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#if defined(ARDUINO)
#include "Board.h"
#endif

#if !defined(ARDUINO) || defined(BOARD_V3S)

namespace sstv {

static const float PI_F = 3.14159265f;
static const float CENTER_HZ = 1700.0f;       // 1700/6000 = 17/60: the oscillator repeats every 60 samples
static const float SPM = SAMPLE_RATE / 1000.0f; // Samples per millisecond
static const int PRE_SAMPLES = 360;           // History kept before the end of the header
static const int SYNC_SEARCH_STEP = 12;       // Header search every 2 ms
static const float MAX_OFFSET_HZ = 350.0f;    // Largest tuning offset accepted from a VIS leader
static const float SYNC_SPREAD_HZ = 80.0f;    // Pulses of one train have about the same frequency
static const int SYNC_HISTORY = 2000;         // Samples kept before a first sync found without a header (Scottie: 278 ms)
static const float LOST_SYNC_MS = 15000.0f;   // Long gap: this long without a line sync ends the picture

static const ModeInfo MODES[MODE_COUNT] = {
  { "-",          0,   320, 256, 0.0f,    0.0f,   0.0f,    0.0f },
  { "Martin M1",  44,  320, 256, 446.446f, 4.862f, 0.0f,   445.9f },
  { "Scottie S1", 60,  320, 256, 428.22f,  9.0f,   288.48f, 148.74f },
  { "Robot36",    8,   320, 240, 150.0f,   9.0f,   0.0f,   150.0f },
};

// Line sync detectors, one per range of tuning offsets: a pulse is a run of the smoothed frequency below
// "below", a train of them counts if its sync frequency gives an offset inside the range. Off tune the same
// threshold cannot work: at +200 Hz the sync is at 1400 Hz, at -300 Hz black is at 1200 Hz. Black pixels
// pass the high threshold of a signal that is on tune, so that detector asks for two more lines and the
// middle one gets there first. The middle range comes first for the same reason
static const struct { float below, minOff, maxOff; int extra; } SYNC_RANGES[] = {
  { 1360.0f, -150.0f, 125.0f, 0 },
  { 1170.0f, -330.0f, -80.0f, 0 },
  { 1560.0f,   80.0f, 340.0f, 2 },
};

const ModeInfo &modeInfo(Mode mode) { return MODES[mode < MODE_COUNT ? mode : MODE_NONE]; }

void Decoder::begin(int16_t *freqBuf, size_t freqCap, uint16_t *image)
{
  freq = freqBuf;
  cap = freqCap;
  img = image;

  // Low pass at 1 kHz (Hamming windowed sinc): passes the signal, removes the mixer image
  float sum = 0;
  for (int i = 0; i < TAPS; i++) {
    float n = i - (TAPS - 1) / 2;
    float wc = 2.0f * PI_F * 1000.0f / SAMPLE_RATE;
    float s = n == 0 ? wc / PI_F : sinf(wc * n) / (PI_F * n);
    taps[i] = s * (0.54f - 0.46f * cosf(2.0f * PI_F * i / (TAPS - 1)));
    sum += taps[i];
  }
  for (int i = 0; i < TAPS; i++) taps[i] /= sum;
  for (int i = 0; i < 60; i++) {
    float a = 2.0f * PI_F * CENTER_HZ * i / SAMPLE_RATE;
    oscCos[i] = cosf(a);
    oscSin[i] = sinf(a);
  }
  reset();
}

void Decoder::reset()
{
  memset(histI, 0, sizeof(histI));
  memset(histQ, 0, sizeof(histQ));
  memset(ring, 0, sizeof(ring));
  dc = prevI = prevQ = 0;
  histPos = oscPos = 0;
  dcValid = false;
  count = 0;
  candMode = MODE_NONE;
  memset(trains, 0, sizeof(trains));
  smoothSum = 0;
  for (int i = 0; i < SMOOTH; i++) { smooth[i] = 1900; smoothSum += 1900; }
  rx = false;
  curMode = MODE_NONE;
  len = 0;
  nextLine = nSync = 0;
  offset = ppm = 0;
  rev++;
}

// One audio sample in, instantaneous frequency (Hz) out
int16_t Decoder::demod(int16_t x)
{
  if (!dcValid) { dc = x; dcValid = true; }
  dc += (x - dc) * (1.0f / 128.0f);
  float s = x - dc;

  histI[histPos] = s * oscCos[oscPos];
  histQ[histPos] = -s * oscSin[oscPos];
  if (++oscPos >= 60) oscPos = 0;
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
  float f = CENTER_HZ + atan2f(im, re) * (SAMPLE_RATE / (2.0f * PI_F));
  if (f < 800.0f) f = 800.0f;
  if (f > 2700.0f) f = 2700.0f;
  return (int16_t)lroundf(f);
}

void Decoder::process(const int16_t *samples, size_t n)
{
  if (!img || !freq) return;
  for (size_t i = 0; i < n; i++) {
    int16_t f = demod(samples[i]);
    ring[count % RING] = f;
    count++;
    if (rx && len < cap) freq[len++] = f;

    if (count % SYNC_SEARCH_STEP == 0) searchHeader();

    // The best alignment within 20 ms of the first match wins
    if (candMode != MODE_NONE && count - candEnd >= 120) {
      Mode m = candMode;
      candMode = MODE_NONE;
      // freq[0] is PRE_SAMPLES before the end of the header. The demodulator filter delays the stream by half
      // its length; the header end was measured on the same delayed stream, so no correction is needed
      startImage(m, candOffset, candEnd - PRE_SAMPLES, PRE_SAMPLES + modeInfo(m).firstMs * SPM);
    }
    if (!rx) searchSyncs(f);
    if (rx && (count % 60 == 0)) stepLines();
  }
}

// Does a VIS header end at the newest sample?
// 1900 Hz leader, then 30 ms each: start 1200, 7 data bits (1100 = 1, 1300 = 0), even parity, stop 1200
void Decoder::searchHeader()
{
  if (count < 3200) return;
  const int bit = 180;                       // 30 ms
  uint32_t end = count;
  uint32_t first = end - 10 * bit;           // Start bit

  // Mean of the middle 20 ms of the 30 ms cell n (0 = start bit, 9 = stop bit)
  auto cell = [&](int n) {
    int32_t sum = 0;
    for (int i = 30; i < 150; i++) sum += ring[(first + n * bit + i) % RING];
    return sum / 120.0f;
  };

  float stop = cell(9);
  const float lowest = 1190.0f - MAX_OFFSET_HZ, highest = 1210.0f + MAX_OFFSET_HZ;
  if (stop < lowest || stop > highest) return;
  float start = cell(0);
  if (start < lowest || start > highest) return;

  // Leader: 200 ms before the start bit
  const int lead = 1200;
  float mean = 0;
  for (int i = 0; i < lead; i++) mean += ring[(first - lead - 12 + i) % RING];
  mean /= lead;
  float off = mean - 1900.0f;
  if (off < -MAX_OFFSET_HZ || off > MAX_OFFSET_HZ) return;
  // Steadiness, judged on 2 ms averages so that noise on single samples does not count
  int close = 0;
  for (int i = 0; i < lead; i += 12) {
    int32_t sum = 0;
    for (int k = 0; k < 12; k++) sum += ring[(first - lead - 12 + i + k) % RING];
    if (fabsf(sum / 12.0f - mean) < 120.0f) close++;
  }
  if (close < lead / 12 * 3 / 4) return;

  float e0 = start - off - 1200.0f, e9 = stop - off - 1200.0f;
  if (fabsf(e0) > 60.0f || fabsf(e9) > 60.0f) return;
  float error = e0 * e0 + e9 * e9;

  uint8_t code = 0, ones = 0;
  for (int n = 0; n < 8; n++) {
    float d = cell(1 + n) - off - 1200.0f;
    if (fabsf(d) < 45.0f || fabsf(d) > 160.0f) return;
    float e = fabsf(d) - 100.0f;
    error += e * e;
    if (d < 0) {
      ones++;
      if (n < 7) code |= 1 << n;
    }
  }
  if (ones & 1) return;

  Mode m = MODE_NONE;
  for (int i = 1; i < MODE_COUNT; i++)
    if (MODES[i].vis == code) m = (Mode)i;
  if (m == MODE_NONE) return;

  // Score the alignment by the edges too: the cells alone are flat over several ms
  int32_t edge = 0;
  for (int i = 0; i < 30; i++)
    edge += abs((int)(ring[(first + i) % RING] - off) - 1200) + abs((int)(ring[(end - 30 + i) % RING] - off) - 1200);
  error += edge / 30.0f * 20.0f;

  if (candMode == MODE_NONE) candEnd = end;
  else if (error >= candError) return;
  candMode = m;
  candError = error;
  candOffset = off;
  candEnd = end;
}

// Collect pulses at the sync frequency: runs of 3 to 14 ms of the smoothed frequency below a threshold
void Decoder::searchSyncs(int16_t f)
{
  int slot = count % SMOOTH;
  smoothSum += f - smooth[slot];
  smooth[slot] = f;

  for (int d = 0; d < TRAINS && !rx; d++) {
    SyncTrain &t = trains[d];
    if (smoothSum < SYNC_RANGES[d].below * SMOOTH) {
      if (!t.lowStart) t.lowStart = count;
      t.lowEnd = count;
      continue;
    }
    if (!t.lowStart || count - t.lowEnd < 6) continue;  // Bridge dips shorter than 1 ms
    uint32_t from = t.lowStart, width = t.lowEnd - t.lowStart + 1;
    t.lowStart = 0;
    if (width < 3 * SPM || width > 14 * SPM || from < SMOOTH) continue;

    // The average lags the stream by half its length
    from -= SMOOTH / 2;
    // Median: a high threshold takes in the porch next to the sync, which must not bias the frequency
    int16_t sorted[(int)(14 * SPM)];
    int n = 0;
    for (uint32_t i = from + 6; i < from + width - 6; i++) sorted[n++] = ring[i % RING];
    std::nth_element(sorted, sorted + n / 2, sorted + n);
    Pulse &p = t.pulses[t.n++ % PULSES];
    p.centre = from + width / 2;
    p.width = (uint16_t)width;
    p.freq = sorted[n / 2];
    matchSyncs(d);
  }
}

// Do the newest pulse and the ones before it repeat at the line period of a mode?
void Decoder::matchSyncs(int d)
{
  const SyncTrain &t = trains[d];
  const Pulse &last = t.pulses[(t.n - 1) % PULSES];
  int stored = t.n < PULSES ? t.n : PULSES;

  for (int m = 1; m < MODE_COUNT; m++) {
    const ModeInfo &mi = MODES[m];
    // Width limits keep Martin (5 ms) apart from the 9 ms modes: 3 Robot36 lines are close to one Martin line
    float lo = mi.syncMs < 7.0f ? 3.0f : 6.5f, hi = mi.syncMs < 7.0f ? 7.5f : 13.0f;
    if (last.width < lo * SPM || last.width > hi * SPM) continue;
    int back = (mi.lineMs < 200.0f ? 8 : 5) + SYNC_RANGES[d].extra, need = back - 1;
    double period = mi.lineMs * SPM;
    int found = 0;
    float freqSum = last.freq;
    for (int k = 1; k <= back; k++) {
      double expect = last.centre - k * period;
      double tol = 1.5 * SPM + k * period * 0.002;
      for (int j = 1; j < stored; j++) {
        const Pulse &p = t.pulses[(t.n - 1 - j) % PULSES];
        if (p.width < lo * SPM || p.width > hi * SPM || fabs(p.centre - expect) > tol) continue;
        if (fabsf(p.freq - last.freq) > SYNC_SPREAD_HZ) continue;
        found++;
        freqSum += p.freq;
        break;
      }
    }
    if (found < need) continue;
    float off = freqSum / (found + 1) - 1200.0f;
    if (off < SYNC_RANGES[d].minOff || off > SYNC_RANGES[d].maxOff) continue;

    double sync = last.centre - mi.syncMs * SPM / 2.0;
    if (sync < SYNC_HISTORY || count < RING / 2) return;
    uint32_t from = (uint32_t)sync - SYNC_HISTORY;
    startImage((Mode)m, off, from, sync - from);
    return;
  }
}

void Decoder::startImage(Mode m, float off, uint32_t from, double firstSync)
{
  if (rx && nextLine >= 32) finishImage();

  curMode = m;
  offset = off;
  ppm = 0;
  nHeaders++;
  nextLine = nSync = lastSynced = 0;
  rx = true;
  memset(trains, 0, sizeof(trains));

  len = 0;
  for (uint32_t i = from; i != count && len < cap; i++) freq[len++] = ring[i % RING];
  startPos = firstSync;
  for (int i = 0; i < MAX_HEIGHT; i++) syncPos[i] = -1.0f;
  memset(img, 0, MAX_WIDTH * MAX_HEIGHT * sizeof(uint16_t));
  memset(chroma, 128, sizeof(chroma));
  rev++;
}

// Straight line through the measured syncs: position = base + line * period
void Decoder::fit(double *base, double *period)
{
  const double nominal = modeInfo(curMode).lineMs * SPM;
  double b = startPos, p = nominal;
  double limit = 1e9;

  for (int pass = 0; pass < 3; pass++) {
    double n = 0, sx = 0, sy = 0, sxx = 0, sxy = 0;
    int lo = MAX_HEIGHT, hi = -1;
    for (int i = 0; i < nextLine; i++) {
      if (syncPos[i] < 0) continue;
      if (fabs(syncPos[i] - (b + i * p)) > limit) continue;
      double y = syncPos[i] - i * nominal;    // Residual against the nominal period
      n++; sx += i; sy += y; sxx += (double)i * i; sxy += i * y;
      if (i < lo) lo = i;
      if (i > hi) hi = i;
    }
    if (n < 1) break;
    double slope = 0;
    double den = n * sxx - sx * sx;
    if (n >= 4 && hi - lo >= 3 && den > 0) slope = (n * sxy - sx * sy) / den;
    double maxSlope = nominal * 0.006;
    if (slope > maxSlope) slope = maxSlope;
    if (slope < -maxSlope) slope = -maxSlope;
    p = nominal + slope;
    b = (sy - slope * sx) / n;
    limit = pass == 0 ? 3.0 * SPM : 1.0 * SPM;
  }
  *base = b;
  *period = p;
}

// Sync pulse (1200 Hz) near the predicted start position
bool Decoder::findSync(double predicted, double window, double *found) const
{
  int length = (int)lroundf(modeInfo(curMode).syncMs * SPM);
  int from = (int)(predicted - window), to = (int)(predicted + window);
  if (from < 0) from = 0;
  if (to + length + length / 4 >= (int)len) to = (int)len - length - length / 4 - 1;
  if (to < from) return false;

  // 1 at the sync frequency, 0 at black and above
  auto level = [&](int i) {
    float v = (1450.0f - (freq[i] - offset)) / 200.0f;
    return v < 0 ? 0.0f : v > 1 ? 1.0f : v;
  };

  float sum = 0;
  for (int i = 0; i < length; i++) sum += level(from + i);
  float best = sum;
  int at = from;
  for (int s = from + 1; s <= to; s++) {
    sum += level(s + length - 1) - level(s - 1);
    if (sum > best) { best = sum; at = s; }
  }
  if (best < length * 0.6f) return false;

  // Centre of mass of the pulse gives the position with sub-sample resolution
  int a = at - length / 4, b = at + length + length / 4;
  if (a < 0) a = 0;
  if (b > (int)len) b = (int)len;
  float mass = 0, moment = 0;
  for (int i = a; i < b; i++) {
    float v = level(i);
    mass += v;
    moment += v * (i + 0.5f);
  }
  if (mass <= 0) return false;
  *found = moment / mass - length / 2.0;
  return true;
}

// Mean frequency over [from, to) in samples, corrected for the tuning offset
float Decoder::windowFreq(const int16_t *buf, size_t n, double from, double to) const
{
  if (from < 0) from = 0;
  if (to > (double)n) to = (double)n;
  if (to <= from) return 1500.0f;
  int a = (int)from, b = (int)to;
  float sum;
  if (a == b) return buf[a] - offset;
  sum = buf[a] * (float)(a + 1 - from);
  for (int i = a + 1; i < b; i++) sum += buf[i];
  if (b < (int)n) sum += buf[b] * (float)(to - b);
  return sum / (float)(to - from) - offset;
}

static inline uint8_t clamp8(float v) { return v <= 0 ? 0 : v >= 255 ? 255 : (uint8_t)(v + 0.5f); }

static inline uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b)
{
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

void Decoder::renderLine(int line, double base, double period)
{
  const ModeInfo &mi = modeInfo(curMode);
  double sync = base + line * period;
  double scale = period / mi.lineMs;          // Samples per transmitted millisecond

  // One scan of mi.width pixels starting startMs after the sync, lengthMs long
  auto scan = [&](float startMs, float lengthMs, uint8_t *out) {
    double first = sync + startMs * scale;
    double pixel = lengthMs * scale / mi.width;
    double half = (pixel > 1.6 ? pixel : 1.6) / 2.0;
    // Keep inside the scan: what follows it can be the next sync pulse
    double lastCentre = first + mi.width * pixel - 1.0 - half;
    for (int x = 0; x < mi.width; x++) {
      double c = first + (x + 0.5) * pixel;
      if (c > lastCentre) c = lastCentre;
      out[x] = clamp8((windowFreq(freq, len, c - half, c + half) - 1500.0f) / 3.1372549f);
    }
  };

  uint8_t a[MAX_WIDTH], b[MAX_WIDTH], c[MAX_WIDTH];
  uint16_t *row = img + line * MAX_WIDTH;

  if (curMode == MODE_ROBOT36) {
    scan(12.0f, 88.0f, a);
    // The separator tells which colour difference follows: 1500 Hz R-Y, 2300 Hz B-Y
    float sep = windowFreq(freq, len, sync + 100.7 * scale, sync + 103.8 * scale);
    int which = sep > 1900.0f ? 1 : 0;
    scan(106.0f, 44.0f, chroma[which]);
    auto paint = [&](int y, const uint8_t *luma) {
      uint16_t *out = img + y * MAX_WIDTH;
      for (int x = 0; x < mi.width; x++) {
        float l = 1.164f * (luma[x] - 16), cr = chroma[0][x] - 128.0f, cb = chroma[1][x] - 128.0f;
        out[x] = rgb565(clamp8(l + 1.596f * cr), clamp8(l - 0.813f * cr - 0.392f * cb), clamp8(l + 2.017f * cb));
      }
    };
    paint(line, a);
    // The second line of a pair completes the colour of the first one
    if (which == 1 && line > 0) {
      sync -= period;
      scan(12.0f, 88.0f, b);
      paint(line - 1, b);
    }
    return;
  }

  if (curMode == MODE_MARTIN_M1) {
    scan(5.434f, 146.432f, a);                 // Green
    scan(152.438f, 146.432f, b);               // Blue
    scan(299.442f, 146.432f, c);               // Red
  } else {
    scan(-277.98f, 138.24f, a);
    scan(-138.24f, 138.24f, b);
    scan(10.5f, 138.24f, c);
  }
  for (int x = 0; x < mi.width; x++) row[x] = rgb565(c[x], a[x], b[x]);
}

// Draw every line whose samples have all arrived
void Decoder::stepLines()
{
  const ModeInfo &mi = modeInfo(curMode);

  while (rx && nextLine < mi.height) {
    double base, period;
    fit(&base, &period);
    double predicted = base + nextLine * period;
    double window = (nSync >= 12 ? 3.0 : 9.0) * SPM;
    double need = predicted + window + mi.endMs * SPM + 2;
    if (len >= cap) need = 0;                  // Buffer full: finish with what is there
    if ((double)len < need) return;
    if (need == 0 && predicted + mi.endMs * SPM > (double)len) break;

    double found;
    if (findSync(predicted, window, &found)) {
      syncPos[nextLine] = (float)found;
      nSync++;
      lastSynced = nextLine + 1;
    }
    nextLine++;
    fit(&base, &period);
    renderLine(nextLine - 1, base, period);
    rev++;

    // Fades and missed syncs are drawn through on the predicted timing. Only a long gap ends the picture
    // (end of a transmission joined mid-way, or signal gone): it is cut at its last sync
    if ((nextLine - lastSynced) * mi.lineMs > LOST_SYNC_MS) {
      nextLine = lastSynced;
      if (nextLine >= 16) break;
      rx = false;                             // Next to nothing received: a false start
      nextLine = 0;
      rev++;
      return;
    }
  }
  if (rx) finishImage();
}

// Redraw everything with the final fit (slant correction) and report the image
void Decoder::finishImage()
{
  const ModeInfo &mi = modeInfo(curMode);
  double base, period;
  fit(&base, &period);
  if (nSync >= 6) {
    memset(chroma, 128, sizeof(chroma));
    for (int y = 0; y < nextLine; y++) renderLine(y, base, period);
  }
  ppm = (float)((period / (mi.lineMs * SPM) - 1.0) * 1e6);
  rx = false;
  rev++;
  if (onImage) onImage(ctx);
}

} // namespace sstv

#endif
