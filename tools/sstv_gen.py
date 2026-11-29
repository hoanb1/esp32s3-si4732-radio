#!/usr/bin/env python3
"""Make an SSTV test transmission (48 kHz mono WAV) and its source picture (PPM). Standard library only.

  sstv_gen.py {m1|s1|r36} out.wav ref.ppm [--ppm N] [--offset HZ] [--snr DB]

--ppm: sender clock error (slant), --offset: tuning error, --snr: white noise measured in 3 kHz.
Timings follow the published mode definitions, independently of the decoder.
"""
import argparse, array, math, random, wave

RATE = 48000
MODES = {"m1": (44, 320, 256), "s1": (60, 320, 256), "r36": (8, 320, 240)}


def picture(w, h):
    """Colour bars, grey ramp, a disc and fine vertical stripes (to show slant)."""
    bars = [(255, 255, 255), (255, 255, 0), (0, 255, 255), (0, 255, 0),
            (255, 0, 255), (255, 0, 0), (0, 0, 255), (0, 0, 0)]
    rows = []
    for y in range(h):
        row = []
        for x in range(w):
            if y < h // 3:
                p = bars[x * 8 // w]
            elif y < h // 2:
                g = x * 255 // (w - 1)
                p = (g, g, g)
            else:
                p = (40, 60 + (y - h // 2) * 150 // (h // 2), 120)
                if (x - 90) ** 2 + (y - 3 * h // 4) ** 2 < (h // 6) ** 2:
                    p = (240, 170, 30)
                if 180 <= x < 300 and (x // 12) % 2 == 0 and y > h * 5 // 8:
                    p = (230, 230, 230)
                if abs(x - 160) < 3:
                    p = (255, 40, 40)
            row.append(p)
        rows.append(row)
    return rows


class Tone:
    def __init__(self, ppm, offset, snr):
        self.t = 0.0          # transmitted time, samples of an ideal clock
        self.n = 0
        self.phase = 0.0
        self.scale = 1.0 + ppm * 1e-6
        self.offset = offset
        self.amp = 6000.0
        # noise sigma over the full 24 kHz band that gives the wanted SNR in 3 kHz
        self.sigma = 0.0 if snr is None else self.amp / math.sqrt(2) / 10 ** (snr / 20) * math.sqrt(8)
        self.out = array.array("h")
        self.rng = random.Random(1)

    def add(self, hz, ms):
        self.t += ms * RATE / 1000 * self.scale
        step = 2 * math.pi * (hz + self.offset) / RATE
        while self.n < self.t:
            v = self.amp * math.sin(self.phase)
            if self.sigma:
                v += self.rng.gauss(0, self.sigma)
            self.out.append(max(-32767, min(32767, int(v))))
            self.phase += step
            self.n += 1


def hz(v):
    return 1500 + v * 800 / 255


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("mode", choices=MODES)
    ap.add_argument("wav")
    ap.add_argument("ref")
    ap.add_argument("--ppm", type=float, default=0)
    ap.add_argument("--offset", type=float, default=0)
    ap.add_argument("--snr", type=float)
    a = ap.parse_args()
    vis, w, h = MODES[a.mode]
    img = picture(w, h)
    t = Tone(a.ppm, a.offset, a.snr)

    t.add(0 - a.offset, 500)                       # silence
    t.add(1900, 300); t.add(1200, 10); t.add(1900, 300); t.add(1200, 30)
    bits = [(vis >> i) & 1 for i in range(7)]
    bits.append(sum(bits) & 1)
    for b in bits:
        t.add(1100 if b else 1300, 30)
    t.add(1200, 30)

    def scan(values, ms):
        for v in values:
            t.add(hz(v), ms / len(values))

    if a.mode == "m1":
        for row in img:
            t.add(1200, 4.862); t.add(1500, 0.572)
            for c in (1, 2, 0):
                scan([p[c] for p in row], 146.432); t.add(1500, 0.572)
    elif a.mode == "s1":
        t.add(1200, 9)
        for row in img:
            t.add(1500, 1.5); scan([p[1] for p in row], 138.24)
            t.add(1500, 1.5); scan([p[2] for p in row], 138.24)
            t.add(1200, 9); t.add(1500, 1.5); scan([p[0] for p in row], 138.24)
    else:
        for y, row in enumerate(img):
            r_, g_, b_ = 0, 1, 2
            luma = [16 + (65.738 * p[r_] + 129.057 * p[g_] + 25.064 * p[b_]) / 256 for p in row]
            other = img[y ^ 1]
            avg = [tuple((p[i] + q[i]) / 2 for i in range(3)) for p, q in zip(row, other)]
            if y % 2 == 0:
                chroma = [128 + (112.439 * p[0] - 94.154 * p[1] - 18.285 * p[2]) / 256 for p in avg]
            else:
                chroma = [128 + (-37.945 * p[0] - 74.494 * p[1] + 112.439 * p[2]) / 256 for p in avg]
            half = [(chroma[x] + chroma[x + 1]) / 2 for x in range(0, w, 2)]
            t.add(1200, 9); t.add(1500, 3); scan(luma, 88)
            t.add(1500 if y % 2 == 0 else 2300, 4.5); t.add(1900, 1.5); scan(half, 44)
    t.add(0 - a.offset, 800)

    with wave.open(a.wav, "wb") as f:
        f.setnchannels(1); f.setsampwidth(2); f.setframerate(RATE)
        f.writeframes(t.out.tobytes())
    with open(a.ref, "wb") as f:
        f.write(b"P6\n%d %d\n255\n" % (w, h))
        f.write(bytes(c for row in img for p in row for c in p))


if __name__ == "__main__":
    main()
