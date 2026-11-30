#!/usr/bin/env python3
"""Build both boards and write what a release carries into dist/.

    python3 tools/release.py --notes "What changed"

dist/ then holds amberwave-v3s.bin, amberwave-classic.bin and manifest.json: attach
all three to the GitHub release tagged v<version>. The radio reads
releases/latest/download/manifest.json (ats-mini/OnlineUpdate.cpp). This script
publishes nothing: no tag, no release, no push.
"""
import argparse
import datetime
import hashlib
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SKETCH = ROOT / "ats-mini"
# board, chip, arduino-cli output directory, largest image (one app slot)
BOARDS = (
    ("v3s", "esp32s3", "esp32.esp32.esp32s3", 0x2F0000),
    ("classic", "esp32", "esp32.esp32.esp32", 0x300000),
)
BOARD_MARK = b"AMBERWAVE-BOARD:v3s"
NOTES_MAX = 190


def git(*args: str) -> str:
    return subprocess.run(["git", "-C", str(ROOT), *args], check=True,
                          capture_output=True, text=True).stdout.strip()


def version() -> str:
    text = (SKETCH / "Common.h").read_text(encoding="utf-8")
    number = int(re.search(r"^#define VER_APP\s+(\d+)", text, re.M).group(1))
    return f"{number // 100}.{number % 100:02d}"


def default_repo() -> str:
    text = (SKETCH / "OnlineUpdate.h").read_text(encoding="utf-8")
    return re.search(r'^#define UPDATE_REPO_DEFAULT\s+"([^"]+)"', text, re.M).group(1)


def private_strings(image: bytes) -> list[str]:
    """Traces of the build machine that must not be published."""
    needles = {str(pathlib.Path.home()), str(ROOT)}
    return sorted(n for n in needles if n.encode() in image)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--notes", default="", help=f"short release notes, up to {NOTES_MAX} characters")
    parser.add_argument("--out", default=str(ROOT / "dist"), help="output directory (default: dist/)")
    parser.add_argument("--build-id", help="build id instead of the git hash (test builds)")
    parser.add_argument("--allow-dirty", action="store_true", help="build with uncommitted changes")
    args = parser.parse_args()

    if len(args.notes.encode()) > NOTES_MAX:
        sys.exit(f"notes are longer than {NOTES_MAX} bytes")
    dirty = bool(git("status", "--porcelain", "--untracked-files=normal", "--", "ats-mini", "libraries"))
    if dirty and not args.allow_dirty:
        sys.exit("uncommitted changes in ats-mini/ or libraries/: commit first (or --allow-dirty)")
    build_id = args.build_id or git("rev-parse", "--short=7", "HEAD") + ("+" if dirty else "")
    if not re.fullmatch(r"[0-9A-Za-z._+-]{1,19}", build_id):
        sys.exit("build id: up to 19 letters, digits, . _ + -")

    repo = default_repo()
    remote = git("remote", "get-url", "origin")
    if not re.search(re.escape(repo) + r"(\.git)?$", remote):
        sys.exit(f"UPDATE_REPO_DEFAULT is {repo}, but origin is {remote}")

    out = pathlib.Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    (out / "manifest.json").unlink(missing_ok=True)  # never left next to other images

    boards = []
    for board, chip, build_dir, limit in BOARDS:
        print(f"== {board}", flush=True)
        # -B: the build id is a compiler flag, which make does not track. --clean: the
        # cached core would keep the build machine's paths
        subprocess.run(["make", "-B", "-C", str(SKETCH), f"PROFILE={board}", f"GIT_HASH={build_id}",
                        "CLI_FLAGS=--clean --jobs 4"],  # more jobs can exhaust the laptop
                       check=True, env=os.environ)
        name = f"amberwave-{board}.bin"
        shutil.copyfile(SKETCH / "build" / build_dir / "ats-mini.ino.bin", out / name)
        image = (out / name).read_bytes()
        if len(image) > limit:
            sys.exit(f"{name}: {len(image)} bytes do not fit the app partition ({limit})")
        if (BOARD_MARK in image) != (board == "v3s"):
            sys.exit(f"{name}: wrong board marker")
        if found := private_strings(image):
            sys.exit(f"{name}: contains local paths {found}")
        boards.append({"board": board, "chip": chip, "size": len(image),
                       "sha256": hashlib.sha256(image).hexdigest(),
                       # relative to the manifest: the same release, or the same directory
                       "url": name})

    manifest = {
        "format": 1,
        "name": "Amberwave",
        "repo": repo,
        "version": version(),
        "build": build_id,
        "date": datetime.date.today().isoformat(),
        "notes": args.notes,
        "boards": boards,
    }
    text = json.dumps(manifest, indent=1, ensure_ascii=False) + "\n"
    if len(text.encode()) >= 4096:  # UPD_MANIFEST_MAX
        sys.exit("manifest.json is larger than the radio reads")
    (out / "manifest.json").write_text(text, encoding="utf-8")

    print(f"\n{out}: manifest.json, " + ", ".join(b["url"] for b in boards))
    print(f"Release tag to create (not done here): v{manifest['version']} on {repo}")


if __name__ == "__main__":
    main()
