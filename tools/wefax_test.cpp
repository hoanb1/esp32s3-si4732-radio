// Host test of the WEFAX decoder (ats-mini/WefaxDecoder.cpp) on one recording resampled to 6 kHz mono
// 16-bit WAV. tools/wefax_test.py makes the test transmissions, builds this and runs all cases.
//   wefax_test in.wav out_prefix [ref.pgm] [--ppm N] [--start-at SECONDS]
// --ppm sets the decoder's slant correction, --start-at presses "start" at that time.
// Writes <out_prefix>-N.pgm for every picture and prints one line per picture and a summary.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "WefaxDecoder.h"

static wefax::Decoder decoder;
static std::string prefix;
static std::vector<uint8_t> ref, picture;
static int refRows = 0, images = 0;

static bool readWav(const char *path, std::vector<int16_t> &out)
{
  FILE *f = fopen(path, "rb");
  if (!f) return false;
  uint8_t h[12], c[8];
  bool ok = fread(h, 1, 12, f) == 12 && !memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVE", 4);
  while (ok && fread(c, 1, 8, f) == 8) {
    uint32_t n = c[4] | c[5] << 8 | c[6] << 16 | (uint32_t)c[7] << 24;
    if (!memcmp(c, "fmt ", 4)) {
      std::vector<uint8_t> m(n);
      ok = fread(m.data(), 1, n, f) == n && m[2] == 1 && (m[4] | m[5] << 8) == wefax::SAMPLE_RATE && m[14] == 16;
      if (!ok) fprintf(stderr, "need 6000 Hz mono 16-bit\n");
    } else if (!memcmp(c, "data", 4)) {
      out.resize(n / 2);
      out.resize(fread(out.data(), 2, n / 2, f));
      break;
    } else fseek(f, n + (n & 1), SEEK_CUR);
  }
  fclose(f);
  return ok && !out.empty();
}

static void onStart(void *) { picture.clear(); }

static void onRow(void *, const uint8_t *grey) { picture.insert(picture.end(), grey, grey + wefax::WIDTH); }

static void onEnd(void *, int drop)
{
  const int w = wefax::WIDTH;
  int rows = picture.size() / w - drop;
  char path[512];
  snprintf(path, sizeof(path), "%s-%d.pgm", prefix.c_str(), ++images);
  FILE *f = fopen(path, "wb");
  fprintf(f, "P5\n%d %d\n255\n", w, rows);
  fwrite(picture.data(), 1, (size_t)rows * w, f);
  fclose(f);

  // Best match against the reference: the picture may start some rows later or earlier, and by hand
  // anywhere in the line
  double best = 0;
  int bestDy = 0, bestDx = 0;
  for (int dy = -12; !ref.empty() && dy <= refRows / 2; dy++) {
    for (int dx = -w / 2; dx < w / 2; dx++) {
      double err = 0;
      long n = 0;
      for (int y = 4; y < rows - 4; y += 3) {
        int ry = y + dy;
        if (ry < 0 || ry >= refRows) continue;
        for (int x = (y % 5); x < w; x += 5) {
          double d = (double)picture[(size_t)y * w + x] - ref[(size_t)ry * w + (x + dx + w) % w];
          err += d * d;
          n++;
        }
      }
      if (n < 2000) continue;
      double p = 10 * log10(255.0 * 255.0 / (err / n + 1e-9));
      if (p > best) best = p, bestDy = dy, bestDx = dx;
    }
  }
  printf("image=%d rows=%d psnr=%.1f dy=%d dx=%d offset=%.0f measured=%.0f file=%s\n", images, rows, best, bestDy,
         bestDx, decoder.offsetHz(), decoder.hasMeasured() ? decoder.measuredPpm() : 99999.0f, path);
}

int main(int argc, char **argv)
{
  if (argc < 3) { fprintf(stderr, "usage: wefax_test in.wav out_prefix [ref.pgm] [--ppm N] [--start-at S]\n"); return 2; }
  std::vector<int16_t> audio;
  if (!readWav(argv[1], audio)) { fprintf(stderr, "cannot read %s\n", argv[1]); return 2; }
  prefix = argv[2];
  float ppm = 0;
  double startAt = -1;
  for (int i = 3; i < argc; i++) {
    if (!strcmp(argv[i], "--ppm") && i + 1 < argc) ppm = atof(argv[++i]);
    else if (!strcmp(argv[i], "--start-at") && i + 1 < argc) startAt = atof(argv[++i]);
    else {
      FILE *f = fopen(argv[i], "rb");
      int w, h, m;
      if (!f || fscanf(f, "P5 %d %d %d", &w, &h, &m) != 3 || w != wefax::WIDTH) return 2;
      fgetc(f);
      ref.resize((size_t)w * h);
      refRows = h;
      if (fread(ref.data(), 1, ref.size(), f) != ref.size()) return 2;
      fclose(f);
    }
  }
  decoder.begin();
  decoder.setSlantPpm(ppm);
  decoder.onStart = onStart;
  decoder.onRow = onRow;
  decoder.onEnd = onEnd;
  for (size_t i = 0; i < audio.size(); i += 600) {     // the firmware's chunk size
    if (startAt >= 0 && i >= startAt * wefax::SAMPLE_RATE) { decoder.startNow(); startAt = -1; }
    decoder.process(audio.data() + i, audio.size() - i < 600 ? audio.size() - i : 600);
  }
  bool open = decoder.state() == wefax::IMAGE;
  if (open) decoder.stopNow();
  printf("images=%d stopped=%s\n", images, open ? "end-of-file" : "signal");
  return 0;
}
