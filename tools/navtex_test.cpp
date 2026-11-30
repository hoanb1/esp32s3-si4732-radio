// Host test of the NAVTEX decoder (ats-mini/NavtexDecoder.cpp on the demodulator of RttyDecoder.cpp)
// with a generated SITOR-B signal at 6 kHz with white noise. Build and run:
//   g++ -O2 -std=c++17 -Iats-mini tools/navtex_test.cpp ats-mini/NavtexDecoder.cpp ats-mini/RttyDecoder.cpp -o /tmp/navtex_test
//   /tmp/navtex_test                    the tests
//   /tmp/navtex_test write out.wav      the generated test message as a 16-bit mono WAV
//   /tmp/navtex_test decode in.wav      decode a 6 kHz 16-bit mono WAV (a recording of the radio)
// SNR is signal power over noise power in a 2.5 kHz bandwidth.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>
#include "NavtexDecoder.h"
#include "RttyDecoder.h"

static const int FS = 6000;
static const double PI2 = 6.283185307179586;
static std::mt19937 rng(1);

// CCIR 476, written again here (as the bit strings B/Y of ITU-R M.476, first bit first) so that a
// wrong table in the decoder cannot pass
struct Key { char letter, figure; const char *by; };
static const Key KEYS[] = {
  {'A','-',"BBBYYYB"}, {'B','?',"YBYYBBB"}, {'C',':',"BYBBBYY"}, {'D','$',"BBYYBYB"}, {'E','3',"YBBYBYB"},
  {'F','!',"BBYBBYY"}, {'G','&',"BYBYBBY"}, {'H','#',"BYYBYBB"}, {'I','8',"BYBBYYB"}, {'J',0,"BBBYBYY"},
  {'K','(',"YBBBBYY"}, {'L',')',"BYBYYBB"}, {'M','.',"BYYBBBY"}, {'N',',',"BYYBBYB"}, {'O','9',"BYYYBBB"},
  {'P','0',"BYBBYBY"}, {'Q','1',"YBBBYBY"}, {'R','4',"BYBYBYB"}, {'S','\'',"BBYBYYB"}, {'T','5',"YYBYBBB"},
  {'U','7',"YBBBYYB"}, {'V','=',"YYBBBBY"}, {'W','2',"BBBYYBY"}, {'X','/',"YBYBBBY"}, {'Y','6',"BBYBYBY"},
  {'Z','+',"BBYYYBB"} };
static const char *CR = "YYYBBBB", *LF = "YYBBYBB", *LTRS = "YBYBBYB", *FIGS = "YBBYBBY",
                  *SPACE = "YYBBBYB", *ALPHA = "BBBBYYY", *RQ = "YBBYYBB";

// The character codes of a text, with the shifts
static std::vector<const char *> encode(const std::string &text)
{
  std::vector<const char *> out = { LTRS };
  bool figs = false;
  for (char c : text) {
    if (c == ' ') { out.push_back(SPACE); continue; }
    if (c == '\n') { out.push_back(CR); out.push_back(LF); continue; }
    for (const Key &k : KEYS) {
      if (k.letter != c && k.figure != c) continue;
      bool f = k.figure == c;
      if (f != figs) { out.push_back(f ? FIGS : LTRS); figs = f; }
      out.push_back(k.by);
      break;
    }
  }
  return out;
}

// Collective B-mode: the DX and RX slots alternate, the RX copy follows five slots later
static std::string stream(const std::string &text, int phasingPairs)
{
  std::vector<const char *> chars = encode(text), dx(phasingPairs, RQ);
  dx.insert(dx.end(), chars.begin(), chars.end());
  for (int i = 0; i < 3; i++) dx.push_back(ALPHA);           // End of emission
  std::vector<const char *> slot(2 * dx.size() + 6, ALPHA);
  for (size_t i = 0; i < dx.size(); i++) {
    slot[2 * i] = dx[i];
    slot[2 * i + 5] = (int)i < phasingPairs ? ALPHA : dx[i];
  }
  std::string bits;
  for (const char *s : slot) bits += s;
  return bits;
}

struct Case {
  double centre = 1000, snr = 10, skipSec = 0, clockPpm = 0;
  bool inverted = false;
  double burstEvery = 0, burstSec = 0;      // Signal drops (fading), the noise stays
  double spur = 0;                          // Two steady tones at 400 and 570 Hz, times the signal
};

static std::vector<int16_t> modulate(const std::string &bits, const Case &c, double amp = 6000)
{
  double sigma = amp / sqrt(2.0) * pow(10.0, -c.snr / 20) * sqrt(3.0 / 2.5);
  std::normal_distribution<double> noise(0, sigma);
  std::vector<int16_t> out;
  double phase = 0, perBit = FS / 100.0 * (1 + c.clockPpm * 1e-6);
  size_t lead = FS, total = lead + (size_t)(bits.size() * perBit) + 2 * FS;
  for (size_t i = 0; i < total; i++) {
    double x = noise(rng) + c.spur * amp * (sin(PI2 * 400 * i / FS) + sin(PI2 * 570 * i / FS));
    if (i >= lead) {
      size_t b = (size_t)((i - lead) / perBit);
      if (b < bits.size()) {
        bool high = (bits[b] == 'B') != c.inverted;
        phase += PI2 * (c.centre + (high ? 85 : -85)) / FS;
        double t = (double)(i - lead) / FS;
        bool faded = c.burstEvery > 0 && fmod(t, c.burstEvery) > c.burstEvery - c.burstSec;
        if (!faded) x += amp * sin(phase);
      }
    }
    out.push_back((int16_t)std::max(-32767.0, std::min(32767.0, x)));
  }
  out.erase(out.begin(), out.begin() + std::min(out.size(), (size_t)(c.skipSec * FS)));
  return out;
}

static rtty::Decoder demod;
static navtex::Decoder nav;

static std::string decode(const std::vector<int16_t> &pcm)
{
  std::string got;
  nav.onChar = [](void *ctx, char ch) { *(std::string *)ctx += ch; };
  nav.ctx = &got;
  nav.reset();
  const int low = navtex::CENTER_HZ - rtty::SHIFT_HZ / 2;
  demod.configure(navtex::SAMPLES_PER_BIT, low, low - navtex::SEARCH_HZ, low + navtex::SEARCH_HZ);
  demod.onSoft = [](void *, float v) { nav.sample(v); };
  demod.reset();
  for (size_t i = 0; i < pcm.size(); i += 300)
    demod.process(pcm.data() + i, std::min<size_t>(300, pcm.size() - i));
  return got;
}

static int editDistance(const std::string &a, const std::string &b)
{
  std::vector<int> row(b.size() + 1);
  for (size_t j = 0; j <= b.size(); j++) row[j] = j;
  for (size_t i = 1; i <= a.size(); i++) {
    int diag = row[0]++;
    for (size_t j = 1; j <= b.size(); j++) {
      int next = std::min({ row[j] + 1, row[j - 1] + 1, diag + (a[i - 1] != b[j - 1]) });
      diag = row[j];
      row[j] = next;
    }
  }
  return row[b.size()];
}

// Errors of the part of `want` that matches best: text before and after does not count
static int innerDistance(const std::string &want, const std::string &got)
{
  std::vector<int> row(got.size() + 1, 0);
  for (size_t i = 1; i <= want.size(); i++) {
    int diag = row[0]++;
    for (size_t j = 1; j <= got.size(); j++) {
      int next = std::min({ row[j] + 1, row[j - 1] + 1, diag + (want[i - 1] != got[j - 1]) });
      diag = row[j];
      row[j] = next;
    }
  }
  return *std::min_element(row.begin(), row.end());
}

static const std::string MESSAGE =
  "ZCZC XE42\n301200 UTC NOV 26\nWEATHER FORECAST FOR THE EASTERN SEA:\nWIND NE 6-7, GUSTS 8. SEA ROUGH "
  "(3.0 TO 4.0 M).\nVISIBILITY 4/10 KM. QUICK BROWN FOX = 0123456789 + ?'\nNNNN\n";

static void put32(FILE *f, uint32_t v) { fwrite(&v, 4, 1, f); }
static void put16(FILE *f, uint16_t v) { fwrite(&v, 2, 1, f); }

static int writeWav(const char *path)
{
  Case c;
  std::vector<int16_t> pcm = modulate(stream(MESSAGE, 50), c);
  FILE *f = fopen(path, "wb");
  if (!f) { perror(path); return 1; }
  uint32_t bytes = pcm.size() * 2;
  fwrite("RIFF", 1, 4, f); put32(f, 36 + bytes); fwrite("WAVEfmt ", 1, 8, f);
  put32(f, 16); put16(f, 1); put16(f, 1); put32(f, FS); put32(f, FS * 2); put16(f, 2); put16(f, 16);
  fwrite("data", 1, 4, f); put32(f, bytes);
  fwrite(pcm.data(), 2, pcm.size(), f);
  fclose(f);
  return 0;
}

static int decodeWav(const char *path)
{
  FILE *f = fopen(path, "rb");
  if (!f) { perror(path); return 1; }
  uint8_t h[12], chunk[8];
  bool format = false;
  std::vector<int16_t> pcm;
  if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) { fprintf(stderr, "not a WAV\n"); return 1; }
  while (fread(chunk, 1, 8, f) == 8) {
    uint32_t len = chunk[4] | chunk[5] << 8 | chunk[6] << 16 | (uint32_t)chunk[7] << 24;
    if (!memcmp(chunk, "fmt ", 4) && len >= 16) {
      uint8_t d[16];
      if (fread(d, 1, 16, f) != 16) break;
      format = d[0] == 1 && d[2] == 1 && (d[4] | d[5] << 8) == FS && d[14] == 16;
      fseek(f, len - 16 + (len & 1), SEEK_CUR);
    } else if (!memcmp(chunk, "data", 4)) {
      int16_t s;
      for (uint32_t i = 0; i < len / 2 && fread(&s, 2, 1, f) == 1; i++) pcm.push_back(s);
      break;
    } else fseek(f, len + (len & 1), SEEK_CUR);
  }
  fclose(f);
  if (!format || pcm.empty()) { fprintf(stderr, "need 6 kHz 16-bit mono\n"); return 1; }
  std::string got = decode(pcm);
  const navtex::Header &head = nav.header();
  printf("%s\n--\n%zu characters", got.c_str(), got.size());
  if (head.station) printf(", station %c type %c (%s) serial %02u", head.station, head.type, navtex::typeName(head.type), head.serial);
  printf(", tones %.0f/%.0f Hz\n", demod.lowHz(), demod.lowHz() + rtty::SHIFT_HZ);
  return 0;
}

int main(int argc, char **argv)
{
  if (argc == 3 && !strcmp(argv[1], "write")) return writeWav(argv[2]);
  if (argc == 3 && !strcmp(argv[1], "decode")) return decodeWav(argv[2]);

  int failures = 0;
  auto check = [&](const char *name, bool ok, const std::string &info) {
    printf("%-34s %s %s\n", name, ok ? "ok  " : "FAIL", info.c_str());
    failures += !ok;
  };

  // Whole transmissions: name, case, errors allowed
  struct { const char *name; Case c; int max; } cases[] = {
    { "clean, 20 dB",             { 1000, 20 }, 0 },
    { "5 dB",                     { 1000, 5 }, 0 },
    { "0 dB",                     { 1000, 0 }, 0 },
    { "-3 dB",                    { 1000, -3 }, 3 },
    { "-5 dB",                    { 1000, -5 }, 15 },
    { "off tune, 800 Hz",         { 800, 3 }, 0 },
    { "off tune, 1250 Hz",        { 1250, 3 }, 0 },
    { "strong tones at 400/570",  { 1000, 10, 0, 0, false, 0, 0, 1.0 }, 0 },
    { "inverted tones",           { 1000, 5, 0, 0, true }, 0 },
    { "clock +200 ppm",           { 1000, 5, 0, 200 }, 0 },
    { "clock -200 ppm",           { 1000, 5, 0, -200 }, 0 },
    { "fading 200 ms every 2 s",  { 1000, 10, 0, 0, false, 2.0, 0.2 }, 2 },
  };
  for (auto &t : cases) {
    std::string got = decode(modulate(stream(MESSAGE, 50), t.c));
    int errors = innerDistance(MESSAGE.substr(0, MESSAGE.size() - 1), got);
    bool header = nav.header().station == 'X' && nav.header().type == 'E' && nav.header().serial == 42 && !nav.header().open;
    int extra = (int)got.size() - (int)MESSAGE.size();
    char info[96];
    snprintf(info, sizeof(info), "errors %d/%zu, extra %d, header %s", errors, MESSAGE.size(), extra, header ? "yes" : "no");
    check(t.name, errors <= t.max && extra <= 12 && (t.c.snr < -2 || header), info);
    if (getenv("SHOW")) printf("[%s]\n", got.c_str());
  }

  // Tuned in during the message: no phasing, the alignment comes from the repetitions
  for (double skip : { 14.0, 19.33 }) {
    Case c;
    c.snr = 5;
    c.skipSec = skip;                        // Phasing ends at 1 + 7 s
    std::string got = decode(modulate(stream(MESSAGE, 50), c));
    std::string rest = MESSAGE.substr(MESSAGE.find("VISIBILITY"));
    int errors = innerDistance(rest.substr(0, rest.size() - 1), got);
    char info[64];
    snprintf(info, sizeof(info), "errors %d, %zu characters", errors, got.size());
    check("tuned in mid-message", errors == 0, info);
    if (getenv("SHOW")) printf("[%s]\n", got.c_str());
  }

  // Noise alone: nothing may come out for long
  {
    Case c;
    c.snr = -60;
    std::string got = decode(modulate(std::string(600 * 100, 'B'), c));
    char info[64];
    snprintf(info, sizeof(info), "%zu characters in 10 min", got.size());
    check("noise only", got.size() <= 40, info);
  }

  // Two messages, the second after a gap of noise
  {
    Case c;
    c.snr = 3;
    std::vector<int16_t> pcm = modulate(stream("ZCZC QA07\nBUOY ADRIFT\nNNNN\n", 40), c);
    std::vector<int16_t> second = modulate(stream("ZCZC KB99\nGALE WARNING\nNNNN\n", 40), c);
    pcm.insert(pcm.end(), second.begin(), second.end());
    std::string got = decode(pcm);
    bool ok = got.find("BUOY ADRIFT") != std::string::npos && got.find("GALE WARNING") != std::string::npos &&
              nav.header().station == 'K' && nav.header().type == 'B' && nav.header().serial == 99;
    check("two messages", ok && editDistance("ZCZC QA07\nBUOY ADRIFT\nNNNN\nZCZC KB99\nGALE WARNING\nNNNN\n", got) <= 12,
          std::to_string(got.size()) + " characters");
    if (getenv("SHOW")) printf("[%s]\n", got.c_str());
  }

  printf(failures ? "%d FAILED\n" : "all passed\n", failures);
  return failures != 0;
}
