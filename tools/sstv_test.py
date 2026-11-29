#!/usr/bin/env python3
"""Run the SSTV decoder host test: make test transmissions, resample them to 6 kHz (ffmpeg),
build tools/sstv_test.cpp with g++ and check mode and picture quality. Standard library only.

  python3 tools/sstv_test.py [output_dir]
"""
import array, os, random, re, subprocess, sys, tempfile, wave

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# name, mode, expected mode name, generator options, minimum PSNR (dB)
CASES = [
    ("m1", "m1", "Martin M1", [], 17),
    ("s1", "s1", "Scottie S1", [], 17),
    ("r36", "r36", "Robot36", [], 15),
    ("m1-slant", "m1", "Martin M1", ["--ppm", "1500", "--offset", "80"], 17),
    ("s1-slant", "s1", "Scottie S1", ["--ppm", "-2500", "--offset", "-90"], 17),
    ("r36-noisy", "r36", "Robot36", ["--ppm", "400", "--offset", "40", "--snr", "15"], 13),
    ("m1-noisy", "m1", "Martin M1", ["--ppm", "-300", "--snr", "10"], 12),
    ("s1-weak", "s1", "Scottie S1", ["--snr", "7"], 15),
    ("m1-high", "m1", "Martin M1", ["--offset", "200", "--snr", "15"], 14),     # Off tune, with header
    ("s1-low", "s1", "Scottie S1", ["--offset", "-300"], 15),
    ("r36-high", "r36", "Robot36", ["--offset", "300", "--snr", "15"], 12),
]
# Tuned in mid-picture (no header): name, mode, expected mode name, generator options, seconds cut off, PSNR floor
JOINED = [
    ("m1-mid", "m1", "Martin M1", ["--ppm", "300", "--offset", "60", "--snr", "15"], 30, 12),
    ("s1-mid", "s1", "Scottie S1", ["--offset", "-70"], 40, 15),
    ("r36-mid", "r36", "Robot36", ["--snr", "15"], 10, 12),
    ("m1-mid-high", "m1", "Martin M1", ["--offset", "200", "--snr", "15"], 30, 11),
    ("s1-mid-high", "s1", "Scottie S1", ["--offset", "300", "--snr", "15"], 40, 12),
    ("r36-mid-high", "r36", "Robot36", ["--offset", "200", "--snr", "15"], 10, 11),
    ("s1-mid-low", "s1", "Scottie S1", ["--offset", "-250", "--snr", "15"], 40, 12),
    ("r36-mid-low", "r36", "Robot36", ["--offset", "-150", "--snr", "15"], 10, 11),
]
# Fades: name, mode, expected mode name, generator options, seconds cut off, (from, to) seconds replaced by noise,
# PSNR floor. The picture must stay one picture and reach the same length
FADES = [
    ("m1-vis-fade", "m1", "Martin M1", [], 0, (1.5, 12), 11),       # Right after the header
    ("s1-mid-fade", "s1", "Scottie S1", [], 40, (3, 14), 11),       # Right after a start without header
    ("r36-mid-fade", "r36", "Robot36", [], 10, (8, 18), 8),
]


def fade(path, start, end):
    with wave.open(path, "rb") as w:
        params, data = w.getparams(), array.array("h", w.readframes(w.getnframes()))
    peak, rnd = max(data), random.Random(1)
    for i in range(int(start * 6000), int(end * 6000)):
        data[i] = rnd.randint(-peak // 2, peak // 2)
    with wave.open(path, "wb") as w:
        w.setparams(params)
        w.writeframes(data.tobytes())


def run(*cmd, **kw):
    return subprocess.run(cmd, check=True, timeout=300, **kw)


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else tempfile.mkdtemp(prefix="sstv-")
    os.makedirs(out, exist_ok=True)
    exe = os.path.join(out, "sstv_test")
    run("g++", "-O2", "-Wall", "-Wextra", "-I", os.path.join(ROOT, "ats-mini"),
        os.path.join(ROOT, "tools/sstv_test.cpp"), os.path.join(ROOT, "ats-mini/SstvDecoder.cpp"), "-o", exe)
    failed = 0
    cases = [c[:4] + (0, None) + c[4:] for c in CASES] + [c[:5] + (None,) + c[5:] for c in JOINED] + FADES
    for name, mode, expect, opts, cut, gap, floor in cases:
        wav, wav6, ref = (os.path.join(out, name + e) for e in (".wav", "-6k.wav", "-ref.ppm"))
        run(sys.executable, os.path.join(ROOT, "tools/sstv_gen.py"), mode, wav, ref, *opts)
        run("ffmpeg", "-v", "error", "-y", "-i", wav, "-ss", str(cut), "-af", "apad=pad_dur=%d" % (20 if cut else 0), "-ar", "6000", "-ac", "1", "-c:a", "pcm_s16le", wav6)
        if gap:
            fade(wav6, *gap)
        r = subprocess.run([exe, wav6, os.path.join(out, name), ref], capture_output=True, text=True, timeout=120)
        m = re.search(r'mode="([^"]+)" lines=(\d+).*psnr=([\d.]+)', r.stdout)
        height = 240 if mode == "r36" else 256
        full = height if not cut else height // 3
        ok = bool(m) and m[1] == expect and int(m[2]) >= full and float(m[3]) >= floor
        ok = ok and "headers=1 images=1" in r.stdout
        failed += not ok
        print("%-4s %-12s %s" % ("ok" if ok else "FAIL", name, r.stdout.strip().replace("\n", " | ")))
        if m:
            run("ffmpeg", "-v", "error", "-y", "-i", os.path.join(out, name + "-1.ppm"), os.path.join(out, name + ".png"))
        os.remove(wav)
    # Noise must not start a picture: white, and band limited like receiver audio
    noises = [("noise", "anoisesrc=r=6000:d=600:a=0.3:seed=1", "anull"),
              ("noise-band", "anoisesrc=r=6000:d=600:a=0.3:seed=2", "highpass=f=300,lowpass=f=2700")]
    for name, source, filt in noises:
        noise = os.path.join(out, name + ".wav")
        run("ffmpeg", "-v", "error", "-y", "-f", "lavfi", "-i", source, "-af", filt,
            "-ac", "1", "-c:a", "pcm_s16le", noise)
        r = subprocess.run([exe, noise, os.path.join(out, name)], capture_output=True, text=True, timeout=120)
        ok = "headers=0 images=0" in r.stdout
        failed += not ok
        print("%-4s %-10s %s" % ("ok" if ok else "FAIL", name, r.stdout.strip().replace("\n", " | ")))
        os.remove(noise)
    total = len(cases) + len(noises)
    print("%d of %d passed, output in %s" % (total - failed, total, out))
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
