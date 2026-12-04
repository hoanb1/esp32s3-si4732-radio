#!/usr/bin/env python3
"""Make a WEFAX test transmission (120 LPM, IOC 576, 48 kHz mono WAV) and the expected picture (PGM).
Standard library only.

  wefax_gen.py out.wav ref.pgm [--lines N] [--ppm N] [--offset HZ] [--snr DB] [--rate HZ]
               [--black-pulse] [--no-start] [--no-phasing] [--no-stop]

--ppm: sender clock error (slant), --offset: tuning error, --snr: white noise measured in 3 kHz,
--rate: sample rate of the WAV (6000 for POST /api/wefax/test on the radio).
The signal follows the published WEFAX format, independently of the decoder: 5 s start tone (300 Hz
black/white), 20 s phasing, the picture, 5 s stop tone (450 Hz), black. The reference has 904 pixels
per row and one row for every two scan lines.
"""
import argparse, array, math, random, wave

PIXELS = 1808          # transmitted pixels per line (two per reference pixel)
LINE_MS = 500.0
BLACK, WHITE = 1500.0, 2300.0


def pixel(x, y, lines):
    """Grey level of transmitted pixel x of line y: a frame, grey wedge, disc, bars and fine lines."""
    u, v = x / PIXELS, y / lines
    if u < 0.01 or u > 0.99:
        return 255
    if v < 0.15:
        return int(u * 8) * 255 // 7
    if v < 0.3:
        return int(u * 255)
    if (u - 0.28) ** 2 * 6 + (v - 0.62) ** 2 < 0.05:
        return 0
    if 0.55 < u < 0.9 and 0.4 < v < 0.85:
        return 255 if int(u * 60) % 2 else 40
    if abs(u - 0.47) < 0.004 or abs(v - 0.9) < 0.006:
        return 0
    return 215


class Sender:
    def __init__(self, rate, ppm, offset, snr):
        self.rate = rate
        self.t = 0.0           # transmitted time in samples
        self.n = 0
        self.phase = 0.0
        self.scale = 1.0 + ppm * 1e-6
        self.offset = offset
        self.amp = 6000.0
        # noise sigma over the whole band that gives the wanted SNR in 3 kHz
        self.sigma = 0.0 if snr is None else self.amp / math.sqrt(2) / 10 ** (snr / 20) * math.sqrt(rate / 6000)
        self.out = array.array("h")
        self.rng = random.Random(1)

    def add(self, hz, ms):
        self.t += ms * self.rate / 1000 * self.scale
        step = 2 * math.pi * (hz + self.offset) / self.rate
        while self.n < self.t:
            v = self.amp * math.sin(self.phase)
            if self.sigma:
                v += self.rng.gauss(0, self.sigma)
            self.out.append(max(-32767, min(32767, int(v))))
            self.phase += step
            self.n += 1


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("wav")
    ap.add_argument("ref")
    ap.add_argument("--lines", type=int, default=160)
    ap.add_argument("--ppm", type=float, default=0)
    ap.add_argument("--offset", type=float, default=0)
    ap.add_argument("--snr", type=float)
    ap.add_argument("--rate", type=int, default=48000)
    ap.add_argument("--black-pulse", action="store_true", help="phasing: white lines with a black pulse")
    ap.add_argument("--no-start", action="store_true")
    ap.add_argument("--no-phasing", action="store_true")
    ap.add_argument("--no-stop", action="store_true")
    a = ap.parse_args()
    s = Sender(a.rate, a.ppm, a.offset, a.snr)

    s.add(1900, 1000)
    if not a.no_start:
        for i in range(5 * 600):               # 300 Hz: 600 half periods a second
            s.add(WHITE if i % 2 else BLACK, 1000 / 600)
    if not a.no_phasing:
        pulse, rest = (BLACK, WHITE) if a.black_pulse else (WHITE, BLACK)
        for _ in range(40):
            s.add(pulse, LINE_MS * 0.025)
            s.add(rest, LINE_MS * 0.95)
            s.add(pulse, LINE_MS * 0.025)
    img = [[pixel(x, y, a.lines) for x in range(PIXELS)] for y in range(a.lines)]
    for row in img:
        for v in row:
            s.add(BLACK + v * (WHITE - BLACK) / 255, LINE_MS / PIXELS)
    if not a.no_stop:
        for i in range(5 * 900):
            s.add(WHITE if i % 2 else BLACK, 1000 / 900)
    s.add(BLACK, 3000)

    with wave.open(a.wav, "wb") as f:
        f.setnchannels(1); f.setsampwidth(2); f.setframerate(a.rate)
        f.writeframes(s.out.tobytes())
    with open(a.ref, "wb") as f:
        f.write(b"P5\n%d %d\n255\n" % (PIXELS // 2, a.lines // 2))
        for y in range(0, a.lines - 1, 2):
            f.write(bytes((img[y][x] + img[y][x + 1] + img[y + 1][x] + img[y + 1][x + 1]) // 4
                          for x in range(0, PIXELS, 2)))


if __name__ == "__main__":
    main()
