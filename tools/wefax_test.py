#!/usr/bin/env python3
"""Run the WEFAX decoder host test: make test transmissions, resample them to 6 kHz (ffmpeg),
build tools/wefax_test.cpp with g++ and check start, phasing, stop and picture quality.
Standard library only.

  python3 tools/wefax_test.py [output_dir]
"""
import array, os, random, re, subprocess, sys, tempfile, wave

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LINES = 160                      # 80 s of picture: 80 rows
# name, generator options, decoder options, minimum PSNR (dB), expected measured ppm (None: not checked),
# whether the stop tone must end the picture, largest horizontal error in pixels (None: not checked)
CASES = [
    ("clean", [], [], 17, 0, True, 6),
    ("black-pulse", ["--black-pulse"], [], 17, 0, True, 6),
    ("offset-high", ["--offset", "90", "--snr", "20"], [], 15, 0, True, 6),
    ("offset-low", ["--offset", "-120", "--snr", "20"], [], 15, 0, True, 6),
    ("noisy", ["--snr", "12"], [], 13, 0, True, 8),
    ("weak", ["--snr", "8"], [], 9, None, True, None),
    ("slant-measured", ["--ppm", "300"], [], 0, 300, True, None),
    ("slant-set", ["--ppm", "300"], ["--ppm", "300"], 17, 300, True, 6),
    ("slant-set-neg", ["--ppm", "-450", "--snr", "20"], ["--ppm", "-450"], 15, -450, True, 6),
    ("no-start", ["--no-start", "--snr", "20"], [], 15, 0, True, 6),     # Found from the phasing lines
    ("no-stop", ["--no-stop"], [], 17, 0, False, 6),
    ("manual", ["--no-start", "--no-phasing", "--snr", "20"], ["--start-at", "1.0"], 14, None, True, None),
]


def run(*cmd, **kw):
    return subprocess.run(cmd, check=True, timeout=300, **kw)


def to6k(src, dst):
    run("ffmpeg", "-y", "-loglevel", "error", "-i", src, "-ar", "6000", dst)


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else tempfile.mkdtemp(prefix="wefax-")
    os.makedirs(out, exist_ok=True)
    exe = os.path.join(out, "wefax_test")
    run("g++", "-O2", "-Wall", "-I" + os.path.join(ROOT, "ats-mini"), "-o", exe,
        os.path.join(ROOT, "tools", "wefax_test.cpp"), os.path.join(ROOT, "ats-mini", "WefaxDecoder.cpp"))
    passed = total = 0

    def report(name, ok, text):
        nonlocal passed, total
        total += 1
        passed += ok
        print("%-4s %-15s %s" % ("ok" if ok else "FAIL", name, text))

    for name, gen, opts, floor, ppm, stops, dx_max in CASES:
        wav48, wav, ref = (os.path.join(out, name + s) for s in ("-48k.wav", ".wav", ".pgm"))
        run(sys.executable, os.path.join(ROOT, "tools", "wefax_gen.py"), wav48, ref,
            "--lines", str(LINES), *gen)
        to6k(wav48, wav)
        text = run(exe, wav, os.path.join(out, name), ref, *opts, capture_output=True, text=True).stdout.strip()
        images = re.findall(r"image=\d+ rows=(\d+) psnr=([\d.]+) dy=(-?\d+) dx=(-?\d+) offset=(-?\d+) measured=(-?\d+)", text)
        ok = len(images) == 1
        if ok:
            rows, psnr, dy, dx, offset, measured = (float(v) for v in images[0])
            ok = psnr >= floor
            if stops:
                ok = ok and "stopped=signal" in text and abs(rows - LINES / 2) <= 8
            else:
                ok = ok and "stopped=end-of-file" in text and rows >= LINES / 2 - 4
            if ppm is not None:
                ok = ok and abs(measured - ppm) <= 60
            if dx_max is not None:
                ok = ok and abs(dx) <= dx_max
            want = int(gen[gen.index("--offset") + 1]) if "--offset" in gen else 0
            if "--no-start" not in gen:
                ok = ok and abs(offset - want) <= 25
        report(name, ok, " | ".join(text.split("\n")))

    # Noise alone and steady tones must not start a picture
    for name, kind in (("noise", None), ("carrier", 1900)):
        wav = os.path.join(out, name + ".wav")
        rnd = random.Random(7)
        if kind is None:
            data = array.array("h", (int(max(-32000, min(32000, rnd.gauss(0, 5000)))) for _ in range(6000 * 120)))
        else:
            import math
            data = array.array("h", (int(6000 * math.sin(2 * math.pi * kind * i / 6000) + rnd.gauss(0, 300))
                                     for i in range(6000 * 120)))
        with wave.open(wav, "wb") as f:
            f.setnchannels(1); f.setsampwidth(2); f.setframerate(6000)
            f.writeframes(data.tobytes())
        text = run(exe, wav, os.path.join(out, name), capture_output=True, text=True).stdout.strip()
        report(name, text.startswith("images=0"), text)

    print("%d of %d passed, output in %s" % (passed, total, out))
    sys.exit(0 if passed == total else 1)


if __name__ == "__main__":
    main()
