#!/usr/bin/env python3
"""Run the SSTV decoder host test: make test transmissions, resample them to 6 kHz (ffmpeg),
build tools/sstv_test.cpp with g++ and check mode and picture quality. Standard library only.

  python3 tools/sstv_test.py [output_dir]
"""
import os, re, subprocess, sys, tempfile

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
]


def run(*cmd, **kw):
    return subprocess.run(cmd, check=True, timeout=300, **kw)


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else tempfile.mkdtemp(prefix="sstv-")
    os.makedirs(out, exist_ok=True)
    exe = os.path.join(out, "sstv_test")
    run("g++", "-O2", "-Wall", "-Wextra", "-I", os.path.join(ROOT, "ats-mini"),
        os.path.join(ROOT, "tools/sstv_test.cpp"), os.path.join(ROOT, "ats-mini/SstvDecoder.cpp"), "-o", exe)
    failed = 0
    for name, mode, expect, opts, floor in CASES:
        wav, wav6, ref = (os.path.join(out, name + e) for e in (".wav", "-6k.wav", "-ref.ppm"))
        run(sys.executable, os.path.join(ROOT, "tools/sstv_gen.py"), mode, wav, ref, *opts)
        run("ffmpeg", "-v", "error", "-y", "-i", wav, "-ar", "6000", "-ac", "1", "-c:a", "pcm_s16le", wav6)
        r = subprocess.run([exe, wav6, os.path.join(out, name), ref], capture_output=True, text=True, timeout=120)
        m = re.search(r'mode="([^"]+)" lines=(\d+).*psnr=([\d.]+)', r.stdout)
        height = 240 if mode == "r36" else 256
        ok = bool(m) and m[1] == expect and int(m[2]) == height and float(m[3]) >= floor
        failed += not ok
        print("%-4s %-10s %s" % ("ok" if ok else "FAIL", name, r.stdout.strip().replace("\n", " | ")))
        if m:
            run("ffmpeg", "-v", "error", "-y", "-i", os.path.join(out, name + "-1.ppm"), os.path.join(out, name + ".png"))
        os.remove(wav)
    print("%d of %d passed, output in %s" % (len(CASES) - failed, len(CASES), out))
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
