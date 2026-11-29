// Host test of the SSTV decoder (ats-mini/SstvDecoder.cpp) on one recording resampled to 6 kHz mono
// 16-bit WAV. tools/sstv_test.py makes the test transmissions, builds this and runs all cases.
//   sstv_test in.wav out_prefix [ref.ppm]
// Writes <out_prefix>-N.ppm for every received image and prints one line per image.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "SstvDecoder.h"

static sstv::Decoder decoder;
static std::string prefix;
static std::vector<uint8_t> ref;
static int images = 0;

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
      ok = fread(m.data(), 1, n, f) == n && m[2] == 1 && (m[4] | m[5] << 8) == sstv::SAMPLE_RATE && m[14] == 16;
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

static void onImage(void *)
{
  const sstv::ModeInfo &mi = sstv::modeInfo(decoder.mode());
  char path[512];
  snprintf(path, sizeof(path), "%s-%d.ppm", prefix.c_str(), ++images);
  FILE *f = fopen(path, "wb");
  fprintf(f, "P6\n%d %d\n255\n", mi.width, mi.height);
  std::vector<uint8_t> out;
  for (int y = 0; y < mi.height; y++)
    for (int x = 0; x < mi.width; x++) {
      uint16_t p = decoder.pixels()[y * sstv::MAX_WIDTH + x];
      uint8_t rgb[3] = { (uint8_t)((p >> 8 & 0xF8) | p >> 13), (uint8_t)((p >> 3 & 0xFC) | (p >> 9 & 3)),
                         (uint8_t)((p << 3 & 0xF8) | (p >> 2 & 7)) };
      fwrite(rgb, 1, 3, f);
      out.insert(out.end(), rgb, rgb + 3);
    }
  fclose(f);
  // A picture joined mid-way starts further down the reference: take the best matching row shift
  double psnr = 0;
  int shift = 0, row = mi.width * 3;
  for (int s = 0; !ref.empty() && s < mi.height - 16; s++) {
    int rows = decoder.lines() < mi.height - s ? decoder.lines() : mi.height - s;
    double err = 0;
    for (int i = 0; i < rows * row; i++) err += pow((double)out[i] - ref[i + s * row], 2);
    double p = 10 * log10(255.0 * 255.0 / (err / (rows * row) + 1e-9));
    if (p > psnr) psnr = p, shift = s;
  }
  printf("image=%d mode=\"%s\" lines=%d syncs=%d offset=%.0f slant=%.0f psnr=%.1f shift=%d file=%s\n", images, mi.name,
         decoder.lines(), decoder.syncCount(), decoder.offsetHz(), decoder.slantPpm(), psnr, shift, path);
}

int main(int argc, char **argv)
{
  if (argc < 3) { fprintf(stderr, "usage: sstv_test in.wav out_prefix [ref.ppm]\n"); return 2; }
  std::vector<int16_t> audio;
  if (!readWav(argv[1], audio)) { fprintf(stderr, "cannot read %s\n", argv[1]); return 2; }
  prefix = argv[2];
  if (argc > 3) {
    FILE *f = fopen(argv[3], "rb");
    int w, h, m;
    if (!f || fscanf(f, "P6 %d %d %d", &w, &h, &m) != 3) return 2;
    fgetc(f);
    ref.resize((size_t)w * h * 3);
    if (fread(ref.data(), 1, ref.size(), f) != ref.size()) return 2;
    fclose(f);
  }
  std::vector<int16_t> freq(sstv::FREQ_CAPACITY);
  std::vector<uint16_t> pixels(sstv::MAX_WIDTH * sstv::MAX_HEIGHT);
  decoder.begin(freq.data(), freq.size(), pixels.data());
  decoder.onImage = onImage;
  for (size_t i = 0; i < audio.size(); i += 960)       // the firmware's block size
    decoder.process(audio.data() + i, audio.size() - i < 960 ? audio.size() - i : 960);
  printf("headers=%u images=%d\n", (unsigned)decoder.headers(), images);
  return images ? 0 : 1;
}
