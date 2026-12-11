#!/usr/bin/env python3
"""CycleStation's accuracy tests: test cartridges whose authors checked them on real consoles, run through the same
bsnes CycleStation runs (built for this PC by tools/build-bsnes.sh, with CycleStation's patches and options), from
power-on, each at every power-on randomness the app offers; each cartridge says on its screen whether it passed.

  python3 tools/test-snes-accuracy.py --roms <folder> [--out build/snes-accuracy] [--frames 900]

<folder> holds the test cartridges (they are not in this repository); the ones found are run:
  cputest-full.sfc, cputest-basic.sfc   gilyon's snes-tests: every 65C816 instruction, in every addressing mode
  spctest.sfc                           gilyon's snes-tests: every SPC-700 (the sound CPU) instruction
(github.com/gilyon/snes-tests: build with cc65, `make`). Each reports "Success" or "Failed" and the test reached.

Writes into --out: results.csv (cartridge, power-on randomness, result, frames to the result, CRC-32s of the whole
run's picture and sound), <cartridge>-<randomness>.png (the screen at the end) and results.md (a table for the README).
A run repeated gives the same CRCs: the emulation is deterministic, so any change in them is a change in behaviour.

SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import csv
import os
import subprocess
import sys
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
HARNESS = ROOT / "build" / "bsnes-test" / "bsnes-trace"

# The cartridge, what it tests, and where on its screen the result is written: gilyon's write "Running tests... " and
# then "Success" or "Failed" on the second row of 8x8 characters, from column 2
SUITES = [
    ("cputest-full.sfc", "65C816 CPU: every instruction and addressing mode, emulation-mode wrapping"),
    ("cputest-basic.sfc", "65C816 CPU: every instruction and addressing mode"),
    ("spctest.sfc", "SPC-700 sound CPU: every instruction"),
]
ENTROPY = ["None", "Low", "High"]


def build():
    """The harness, against the PC build of CycleStation's bsnes (tools/build-bsnes.sh with the host's compiler)"""
    env = dict(os.environ, BSNES_COMPILER=os.environ.get("CXX", "clang++-18"))
    subprocess.run(["bash", str(ROOT / "tools" / "build-bsnes.sh")], check=True, env=env,
                   stdout=subprocess.DEVNULL)
    bsnes = Path(os.environ.get("BSNES_SOURCE", ROOT / "third_party" / "bsnes"))
    HARNESS.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run([os.environ.get("CC", "clang-18"), "-O2", f"-I{bsnes}/bsnes/target-libretro",
                    str(ROOT / "cores" / "bsnes" / "test" / "bsnes_trace.c"),
                    str(ROOT / "build" / "bsnes-host" / "libbsnes.a"), "-lstdc++", "-lm", "-lpthread", "-o",
                    str(HARNESS)], check=True)


def cell_lit(img, col, row):
    """whether the 8x8 character cell (in the SNES's 256-pixel columns) has any lit pixel"""
    sx, sy = img.width / 256, img.height / 224
    box = (int(col * 8 * sx), int(row * 8 * sy), int((col + 1) * 8 * sx), int((row + 1) * 8 * sy))
    return max(img.crop(box).convert("L").tobytes(), default=0) > 66


def verdict(img):
    """gilyon's: "Success" is seven characters from column 18 of row 1, "Failed" six; nothing yet: still running"""
    if not cell_lit(img, 18, 1):
        return "no result"
    return "pass" if cell_lit(img, 24, 1) else "FAIL"


def first_result_frame(frames_csv):
    """the first frame from which the picture no longer changes (the result written, the cartridge stopped)"""
    rows = list(csv.DictReader(open(frames_csv)))
    last = rows[-1]["video_crc32"]
    k = len(rows)
    while k > 1 and rows[k - 2]["video_crc32"] == last:
        k -= 1
    return k


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--roms", required=True)
    ap.add_argument("--out", default=str(ROOT / "build" / "snes-accuracy"))
    ap.add_argument("--frames", type=int, default=900)
    ap.add_argument("--no-build", action="store_true")
    args = ap.parse_args()
    if not args.no_build:
        build()
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    roms = Path(args.roms)
    results = []
    for name, what in SUITES:
        found = next(iter(sorted(roms.rglob(name))), None)
        if not found:
            print(f"{name}: not in {roms}, skipped")
            continue
        for entropy in ENTROPY:
            prefix = out / f"{Path(name).stem}-{entropy.lower()}"
            run = subprocess.run([str(HARNESS), str(found), str(args.frames), str(prefix)], capture_output=True,
                                 text=True, env=dict(os.environ, BSNES_TRACE_ENTROPY=entropy), check=True)
            fields = run.stdout.split()
            img = Image.open(f"{prefix}.ppm").convert("RGB")
            img.save(f"{prefix}.png")
            os.remove(f"{prefix}.ppm")
            result = verdict(img)
            row = {"cartridge": name, "tests": what, "power-on randomness": entropy, "result": result,
                   "frames to the result": first_result_frame(f"{prefix}.frames.csv"),
                   "picture crc32": fields[fields.index("video") + 1], "sound crc32": fields[fields.index("audio") + 1]}
            results.append(row)
            print(f"{name:20} {entropy:5} {result:9} at frame {row['frames to the result']}")
    if not results:
        print("no test cartridges found")
        return 1
    with open(out / "results.csv", "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(results[0]))
        w.writeheader()
        w.writerows(results)
    with open(out / "results.md", "w") as f:
        f.write("| Test cartridge | What it tests | Power-on randomness | Result | Frames |\n|---|---|---|---|---|\n")
        for r in results:
            f.write(f"| {r['cartridge']} | {r['tests']} | {r['power-on randomness']} | {r['result']} | "
                    f"{r['frames to the result']} |\n")
    failed = [r for r in results if r["result"] != "pass"]
    print(f"{len(results) - len(failed)} of {len(results)} passed; {out / 'results.csv'}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
