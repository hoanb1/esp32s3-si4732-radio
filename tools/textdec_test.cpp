// Host test of the CW and RTTY decoders (ats-mini/CwDecoder.cpp, RttyDecoder.cpp) on generated
// 6 kHz audio with white noise. Build and run:
//   g++ -O2 -std=c++17 -Iats-mini tools/textdec_test.cpp ats-mini/CwDecoder.cpp ats-mini/RttyDecoder.cpp -o /tmp/textdec_test
// SNR is signal power over noise power in a 2.5 kHz bandwidth.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <vector>
#include "CwDecoder.h"
#include "RttyDecoder.h"

static const int FS = 6000;
static const double PI2 = 6.283185307179586;
static std::mt19937 rng(1);

struct Audio {
  std::vector<float> v;
  double phase = 0;
  void tone(double hz, double sec, bool on = true) {
    static double carry = 0;
    double want = sec * FS + carry;
    int n = (int)want;
    carry = want - n;
    for (int i = 0; i < n; i++) {
      phase += PI2 * hz / FS;
      v.push_back(on ? (float)sin(phase) : 0.0f);
    }
  }
  std::vector<int16_t> pcm(double snrDb, double amp = 6000) {
    // Noise over 0..3 kHz; its share in 2.5 kHz is 2.5/3
    double sigma = amp / sqrt(2.0) * pow(10.0, -snrDb / 20) * sqrt(3.0 / 2.5);
    std::normal_distribution<double> d(0, sigma);
    std::vector<int16_t> out;
    for (float s : v) {
      double x = s * amp + d(rng);
      out.push_back((int16_t)std::max(-32767.0, std::min(32767.0, x)));
    }
    return out;
  }
};

static void keyCw(Audio &a, const std::string &text, double wpm, double hz)
{
  static const char *abc[] = { ".-", "-...", "-.-.", "-..", ".", "..-.", "--.", "....", "..", ".---", "-.-",
    ".-..", "--", "-.", "---", ".--.", "--.-", ".-.", "...", "-", "..-", "...-", ".--", "-..-", "-.--", "--.." };
  static const char *num[] = { "-----", ".----", "..---", "...--", "....-", ".....", "-....", "--...", "---..", "----." };
  double dot = 1.2 / wpm;
  for (char c : text) {
    if (c == ' ') { a.tone(hz, 4 * dot, false); continue; }
    std::string code = c >= 'A' && c <= 'Z' ? abc[c - 'A'] : c >= '0' && c <= '9' ? num[c - '0'] : c == '?' ? "..--.." : "-..-.";
    for (char e : code) {
      a.tone(hz, (e == '-' ? 3 : 1) * dot);
      a.tone(hz, dot, false);
    }
    a.tone(hz, 2 * dot, false);
  }
}

static void keyRtty(Audio &a, const std::string &text, double lowHz, bool markLow)
{
  static const char *letters = "\0E\nA SIU\0DRJNFCKTZLWHYPQOBG\0MXV";
  static const char *figures = "\0003\n- \00087\0$4',!:(5\")2#6019?&\0./;";
  double bit = 1.0 / 45.45, mark = lowHz + (markLow ? 0 : 170), space = lowHz + (markLow ? 170 : 0);
  bool figs = false;
  auto send = [&](int code) {
    a.tone(space, bit);
    for (int i = 0; i < 5; i++) a.tone(code >> i & 1 ? mark : space, bit);
    a.tone(mark, 1.5 * bit);
  };
  a.tone(mark, 1.0);
  for (int i = 0; i < 12; i++) send(31);
  for (char c : text) {
    int code = -1;
    bool f = false;
    for (int i = 1; i < 32 && code < 0; i++)
      if (i != 27 && i != 31 && letters[i] == c) code = i;
    for (int i = 1; i < 32 && code < 0; i++)
      if (i != 27 && i != 31 && figures[i] == c) { code = i; f = true; }
    if (code < 0) continue;
    if (c != ' ' && c != '\n' && f != figs) { send(f ? 27 : 31); figs = f; }
    send(code);
    if (c == ' ') figs = false;
  }
  a.tone(mark, 0.5);
}

static void collect(void *ctx, char c) { static_cast<std::string *>(ctx)->push_back(c); }

// Edit distance from want to the best matching part of got
static int errors(const std::string &want, const std::string &got)
{
  std::vector<int> row(got.size() + 1, 0), prev;
  for (size_t i = 1; i <= want.size(); i++) {
    prev = row;
    row[0] = i;
    for (size_t j = 1; j <= got.size(); j++)
      row[j] = std::min({ prev[j] + 1, row[j - 1] + 1, prev[j - 1] + (want[i - 1] != got[j - 1]) });
  }
  return *std::min_element(row.begin(), row.end());
}

static int failures = 0;

static void report(const char *name, const std::string &want, const std::string &got, double maxCer, const char *extra)
{
  double cer = 100.0 * errors(want, got) / want.size();
  bool ok = cer <= maxCer;
  if (!ok) failures++;
  printf("%s %-34s errors %5.1f%% (limit %.0f%%) %s\n", ok ? "PASS" : "FAIL", name, cer, maxCer, extra);
  if (!ok || getenv("SHOW")) printf("     got: %s\n", got.c_str());
}

int main()
{
  // The decoder is checked on the text after a short lead-in that trains pitch and speed
  const std::string cwText = "CQ CQ DE XV9ABC XV9ABC PSE K THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG 0123456789 599 TU?";
  struct { double wpm, hz, snr, max; } cwCases[] = {
    { 15, 700, 20, 3 }, { 25, 700, 20, 3 }, { 15, 520, 6, 8 }, { 25, 880, 6, 8 },
    { 15, 640, 0, 20 }, { 25, 640, 0, 25 }, { 12, 450, 10, 5 }, { 35, 760, 10, 8 },
  };
  static cw::Decoder cwd;
  for (auto &c : cwCases) {
    Audio a;
    a.tone(c.hz, 1.0, false);
    keyCw(a, "VVV VVV " + cwText + " ", c.wpm, c.hz);
    a.tone(c.hz, 1.5, false);
    auto pcm = a.pcm(c.snr);
    std::string got;
    cwd.reset();
    cwd.ctx = &got;
    cwd.onChar = collect;
    cwd.process(pcm.data(), pcm.size());
    char name[64], extra[64];
    snprintf(name, sizeof(name), "CW %2.0f WPM %3.0f Hz SNR %2.0f dB", c.wpm, c.hz, c.snr);
    snprintf(extra, sizeof(extra), "pitch %.0f Hz, %d WPM", cwd.pitchHz(), cwd.wpm());
    report(name, cwText, got, c.max, extra);
  }

  const std::string rttyText = "CQ CQ DE XV9ABC XV9ABC K\nRYRYRY THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG 0123456789 UR RST 599-599 (73) QTH?";
  struct { double lowHz; bool markLow, reverse; double snr, max; } rttyCases[] = {
    { 2125, false, false, 20, 1 }, { 2125, true, true, 20, 1 }, { 915, false, false, 6, 3 },
    { 1275, true, true, 6, 3 }, { 1500, false, false, 0, 8 }, { 1500, true, true, 0, 8 }, { 590, false, false, -3, 30 },
  };
  static rtty::Decoder rt;
  for (auto &c : rttyCases) {
    Audio a;
    keyRtty(a, rttyText, c.lowHz, c.markLow);
    auto pcm = a.pcm(c.snr);
    std::string got;
    rt.reset();
    rt.setReverse(c.reverse);
    rt.ctx = &got;
    rt.onChar = collect;
    rt.process(pcm.data(), pcm.size());
    char name[64], extra[64];
    snprintf(name, sizeof(name), "RTTY %s %4.0f Hz SNR %2.0f dB", c.reverse ? "rev " : "norm", c.lowHz, c.snr);
    snprintf(extra, sizeof(extra), "mark %.0f Hz", rt.markHz());
    report(name, rttyText, got, c.max, extra);
  }

  // Noise alone must print next to nothing
  {
    Audio a;
    a.tone(700, 60, false);
    auto pcm = a.pcm(0);
    std::string c, r;
    cwd.reset(); cwd.ctx = &c; cwd.onChar = collect; cwd.process(pcm.data(), pcm.size());
    rt.reset(); rt.setReverse(false); rt.ctx = &r; rt.onChar = collect; rt.process(pcm.data(), pcm.size());
    bool ok = c.size() < 10 && r.size() < 10;
    if (!ok) failures++;
    printf("%s noise only, 60 s: CW %zu chars, RTTY %zu chars\n", ok ? "PASS" : "FAIL", c.size(), r.size());
  }
  printf(failures ? "%d FAILED\n" : "all passed\n", failures);
  return failures ? 1 : 0;
}
