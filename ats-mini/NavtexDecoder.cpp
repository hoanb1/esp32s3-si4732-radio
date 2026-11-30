#include "NavtexDecoder.h"

#include <math.h>
#include <string.h>

namespace navtex {

// CCIR 476: seven bits, the first one sent is bit 0, 1 is the higher emitted frequency (B)
static const uint8_t LETTER_CODES[26] = {   // A..Z
  0x47, 0x72, 0x1D, 0x53, 0x56, 0x1B, 0x35, 0x69, 0x4D, 0x17, 0x1E, 0x65, 0x39,
  0x59, 0x71, 0x2D, 0x2E, 0x55, 0x4B, 0x74, 0x4E, 0x3C, 0x27, 0x3A, 0x2B, 0x63 };
// The figures on the same keys; 0: not printed (J is the bell)
static const char FIGURES[27] = "-?:$3!&#8\0().,9014'57=2/6+";
enum {
  CODE_CR = 0x78, CODE_LF = 0x6C, CODE_LTRS = 0x5A, CODE_FIGS = 0x36, CODE_SPACE = 0x5C,
  CODE_BLANK = 0x6A, CODE_ALPHA = 0x0F, CODE_BETA = 0x33, CODE_RQ = 0x66 };

static const int DIVERSITY = 5;             // Character slots from the DX copy to the RX copy
static const int LOSE_SYNC = 14, MUTE = 8, REALIGN = 4;  // Error count

static int ones(int c) { return __builtin_popcount(c); }

const char *typeName(char b2)
{
  switch (b2) {
    case 'A': case 'L': return "Nav warning";
    case 'B': return "Weather warning";
    case 'C': return "Ice report";
    case 'D': return "Search and rescue";
    case 'E': return "Weather forecast";
    case 'F': return "Pilot service";
    case 'G': return "AIS";
    case 'H': return "LORAN";
    case 'J': return "SatNav";
    case 'K': return "Navaid";
    case 'T': return "Test";
    case 'V': case 'W': case 'X': case 'Y': return "Special service";
    case 'Z': return "No message";
    default:  return "";
  }
}

void Decoder::reset()
{
  memset(hist, 0, sizeof(hist));
  memset(&head, 0, sizeof(head));
  memset(tail, 0, sizeof(tail));
  count = 0;
  level = 0;
  phase = 0;
  last = sampled = false;
  sync = invert = rxSlot = figures = false;
  bitInChar = errors = stars = 0;
}

// Bit clock: transitions pull the phase to 0, the bit is read half a bit later (the matched
// filters lag by half a bit, so this is where their output is best)
void Decoder::sample(float v)
{
  const float period = SAMPLES_PER_BIT;
  bool s = v > 0;
  if (s != last) {
    float error = phase < period / 2 ? phase : phase - period;
    phase -= error * (sync ? 0.02f : 0.15f);
    last = s;
    if (phase < 0) { phase += period; sampled = true; }
  }
  phase += 1;
  if (!sampled && phase >= period / 2) {
    sampled = true;
    takeBit(v);
  }
  if (phase >= period) {
    phase -= period;
    sampled = false;
  }
}

void Decoder::takeBit(float v)
{
  level += 0.02f * (fabsf(v) - level);
  float s = v / (level + 1e-6f);
  hist[count % HISTORY] = s > 1.5f ? 1.5f : s < -1.5f ? -1.5f : s;
  count++;

  if (sync && ++bitInChar == 7) {
    bitInChar = 0;
    rxSlot = !rxSlot;
    if (rxSlot) receive();
  }
  if (!sync || errors >= REALIGN) acquire();
}

int Decoder::code(int back, bool inv) const
{
  int c = 0;
  for (int i = 0; i < 7; i++)
    if ((soft(back + 6 - i) > 0) != inv) c |= 1 << i;
  return c;
}

// An alignment whose newest character ends with the newest bit
bool Decoder::find(bool &inv, bool &newestRx, int &backfill) const
{
  backfill = -1;
  if (count < 4 * 7) return false;

  for (int i = 0; i < 2; i++) {
    // Phasing: the repetition signal in the DX slots, idle alpha in the RX slots
    for (int p = 0; p < 2; p++) {
      int wrong = 0;
      for (int k = 0; k < 4 && wrong <= 1; k++) {
        bool rx = (k & 1) != p;
        wrong += ones(code(7 * k, i) ^ (rx ? CODE_ALPHA : CODE_RQ));
      }
      if (wrong <= 1) {
        inv = i;
        newestRx = p;
        return true;
      }
    }
  }

  // Tuned in during a message: valid characters whose copies five slots apart agree
  if (count < 14 * 7) return false;
  for (int i = 0; i < 2; i++) {
    int c[14], valid = 0;
    for (int k = 0; k < 14; k++) {
      c[k] = code(7 * k, i);
      valid += ones(c[k]) == 4;
      if (k + 1 - valid > 2) break;
    }
    if (valid < 12) continue;
    int match[2] = { 0, 0 };                // Newest character in an RX slot, in a DX slot
    for (int p = 0; p < 2; p++)
      for (int k = p; k < p + 8; k += 2)
        match[p] += ones(c[k]) == 4 && c[k] == c[k + DIVERSITY];
    int p = match[1] > match[0];
    if (match[p] < 3 || match[p] <= match[!p]) continue;
    inv = i;
    newestRx = !p;
    backfill = p;
    return true;
  }
  return false;
}

void Decoder::acquire()
{
  bool inv, newestRx;
  int backfill;
  if (!find(inv, newestRx, backfill)) return;
  // While synced only a different alignment counts: after a slip of the bit clock
  if (sync && bitInChar == 0 && inv == invert && newestRx == rxSlot) return;

  bool fresh = !sync;
  sync = true;
  invert = inv;
  rxSlot = newestRx;
  bitInChar = errors = stars = 0;
  if (!fresh) return;
  figures = false;
  if (backfill < 0) {
    if (rxSlot) receive();
    return;
  }
  // The characters already received, oldest first
  const uint32_t newest = count;
  for (int back = 8 + backfill; back >= backfill && sync; back -= 2) {
    if (newest < (uint32_t)(back + DIVERSITY + 1) * 7) continue;
    count = newest - 7 * back;              // soft() counts from the end of that character
    receive();
    count = newest;
  }
}

// The character that ends now, in an RX slot, and its first copy
void Decoder::receive()
{
  int dx = code(7 * DIVERSITY, invert), rx = code(0, invert);
  if (ones(dx ^ CODE_RQ) + ones(rx ^ CODE_ALPHA) <= 2) { // Phasing
    if (errors > 0) errors--;
    return;
  }

  // End of emission: idle alpha in the DX slots
  if (dx == CODE_ALPHA && code(7 * (DIVERSITY + 2), invert) == CODE_ALPHA) {
    drop();
    return;
  }

  // Add both copies, then take the four strongest bits: the code has a constant weight
  float sum[7];
  for (int i = 0; i < 7; i++) {
    float s = soft(6 - i) + soft(7 * DIVERSITY + 6 - i);
    sum[i] = invert ? -s : s;
  }
  int c = 0;
  float fourth = 0, fifth = 0;
  for (int n = 0; n < 5; n++) {
    int best = -1;
    for (int i = 0; i < 7; i++)
      if (!(c >> i & 1) && (best < 0 || sum[i] > sum[best])) best = i;
    if (n < 4) { c |= 1 << best; fourth = sum[best]; }
    else fifth = sum[best];
  }

  bool dxValid = ones(dx) == 4, rxValid = ones(rx) == 4;
  bool backed = (dxValid && dx == c) || (rxValid && rx == c);
  bool good = backed || fourth - fifth > 0.7f;
  if (good && (dxValid || rxValid)) {
    errors -= (dxValid && rxValid && dx == rx) ? 2 : 1;
    if (errors < 0) errors = 0;
  } else {
    errors += 2;
    if (errors >= LOSE_SYNC) {
      drop();
      return;
    }
  }
  if (errors >= MUTE) return;
  // A lost character shows as '*', once a good one follows: no stars from the noise at the end
  if (good) {
    for (; stars > 0; stars--) put('*');
    character(c);
  } else stars++;
}

// The search starts afresh: the bits received so far belong to the alignment just lost
void Decoder::drop()
{
  sync = false;
  stars = errors = 0;
  count = 0;
  put('\n');
}

void Decoder::character(int c)
{
  switch (c) {
    case CODE_LTRS:  figures = false; return;
    case CODE_FIGS:  figures = true; return;
    case CODE_LF:    put('\n'); return;
    case CODE_SPACE: put(' '); return;
    case CODE_CR: case CODE_BLANK: case CODE_ALPHA: case CODE_BETA: case CODE_RQ: return;
  }
  for (int i = 0; i < 26; i++) {
    if (LETTER_CODES[i] != c) continue;
    char out = figures ? FIGURES[i] : (char)('A' + i);
    if (out) put(out);
    return;
  }
}

void Decoder::put(char c)
{
  // No runs of line feeds
  if (c == '\n' && (tail[sizeof(tail) - 1] == '\n' || !tail[sizeof(tail) - 1])) return;
  memmove(tail, tail + 1, sizeof(tail) - 1);
  tail[sizeof(tail) - 1] = c;

  const char *t = tail + sizeof(tail) - 9;  // "ZCZC B1B2B3B4"
  auto letter = [](char x) { return x >= 'A' && x <= 'Z'; };
  auto digit = [](char x) { return x >= '0' && x <= '9'; };
  if (!memcmp(t, "ZCZC ", 5) && letter(t[5]) && letter(t[6]) && digit(t[7]) && digit(t[8])) {
    head.station = t[5];
    head.type = t[6];
    head.serial = (t[7] - '0') * 10 + (t[8] - '0');
    head.open = true;
  } else if (!memcmp(tail + sizeof(tail) - 4, "NNNN", 4)) {
    head.open = false;
  }
  if (onChar) onChar(ctx, c);
}

} // namespace navtex
