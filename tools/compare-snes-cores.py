#!/usr/bin/env python3
"""CycleStation's bsnes against bsnes as it is: each game run through both from power-on with the same buttons, and
every frame's picture and sound compared (CRC-32s from cores/bsnes/test/bsnes_trace.c). Identical all the way: none of
CycleStation's changes (its patches, its options) changes what the game does.

  python3 tools/compare-snes-cores.py --games <folder of .sfc/.smc> [--frames 7200] [--out build/snes-compare]
                                      [--firmware <folder with cx4.data.rom, dsp1.data.rom, ...>]

Builds both for the PC first (tools/build-bsnes.sh, and with BSNES_REFERENCE=1 bsnes with only the patches it needs
to run). The buttons: a fixed, repeatable script (Start now and then, runs and jumps, a few presses at random from a
fixed seed), written to --out as inputs.txt, so a run can be repeated anywhere and give the same numbers.

Writes into --out: compare.csv (game, frames compared, the first frame that differs or none, the CRC-32s of the whole
run's picture and sound from each), compare.md (a table for the README) and screenshots at 30 s, 60 s and 90 s.

SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import csv
import os
import random
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TEST = ROOT / "build" / "bsnes-test"
BUILDS = {"cyclestation": ("bsnes-host", TEST / "bsnes-trace"),
          "reference": ("bsnes-host-reference", TEST / "bsnes-trace-reference")}


def build():
    bsnes = Path(os.environ.get("BSNES_SOURCE", ROOT / "third_party" / "bsnes"))
    TEST.mkdir(parents=True, exist_ok=True)
    for name, (folder, harness) in BUILDS.items():
        env = dict(os.environ, BSNES_COMPILER=os.environ.get("CXX", "clang++-18"))
        if name == "reference":
            env["BSNES_REFERENCE"] = "1"
        subprocess.run(["bash", str(ROOT / "tools" / "build-bsnes.sh")], check=True, env=env, stdout=subprocess.DEVNULL)
        subprocess.run([os.environ.get("CC", "clang-18"), "-O2", f"-I{bsnes}/bsnes/target-libretro",
                        str(ROOT / "cores" / "bsnes" / "test" / "bsnes_trace.c"),
                        str(ROOT / "build" / folder / "libbsnes.a"), "-lstdc++", "-lm", "-lpthread", "-o",
                        str(harness)], check=True)


def write_inputs(path, frames):
    """the button script: BizHawk's letters (UDLRsSYBXAlr), one line a frame"""
    r = random.Random(1994)
    with open(path, "w") as f:
        for i in range(frames):
            held = set()
            if 300 <= i % 600 < 306:
                held.add("S")
            if 90 <= i % 180 < 94:
                held.add("B")
            direction = ["", "R", "R", "L", "U", "D", "R", "", "R", "L", "R"][(i // 45) % 11]
            if direction:
                held.add(direction)
            if r.random() < 0.08:
                held.add(r.choice("BYAXlr"))
            f.write("".join(c if c in held else "." for c in "UDLRsSYBXAlr") + "\n")


def run(game, build_name, args, out):
    stem = game.stem
    prefix = out / f"{stem}-{build_name}"
    shots = ",".join(str(s) for s in (1800, 3600, 5400) if s <= args.frames)
    result = subprocess.run([str(BUILDS[build_name][1]), str(game), str(args.frames), str(prefix),
                             str(out / "inputs.txt"), str(args.firmware or game.parent)],
                            capture_output=True, text=True, env=dict(os.environ, BSNES_TRACE_SHOTS=shots))
    if result.returncode:
        raise RuntimeError(f"{stem} ({build_name}): {result.stderr.strip()}")
    fields = result.stdout.split()
    rows = list(csv.DictReader(open(f"{prefix}.frames.csv")))
    for f in list(out.glob(f"{stem}-{build_name}*.ppm")):
        from PIL import Image
        Image.open(f).save(f.with_suffix(".png"))
        f.unlink()
    return {"video": fields[fields.index("video") + 1], "audio": fields[fields.index("audio") + 1],
            "fps": fields[-2].lstrip("("), "rows": rows}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--games", required=True)
    ap.add_argument("--frames", type=int, default=7200)
    ap.add_argument("--out", default=str(ROOT / "build" / "snes-compare"))
    ap.add_argument("--firmware")
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) // 2))
    ap.add_argument("--no-build", action="store_true")
    args = ap.parse_args()
    if not args.no_build:
        build()
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    write_inputs(out / "inputs.txt", args.frames)
    games = sorted(p for p in Path(args.games).iterdir() if p.suffix.lower() in (".sfc", ".smc"))
    if not games:
        print("no games in", args.games)
        return 1

    def both(game):
        return game, {b: run(game, b, args, out) for b in BUILDS}

    results = []
    with ThreadPoolExecutor(args.jobs) as pool:
        for game, runs in pool.map(both, games):
            a, b = runs["cyclestation"]["rows"], runs["reference"]["rows"]
            first = next((int(x["frame"]) for x, y in zip(a, b)
                          if (x["video_crc32"], x["audio_crc32"]) != (y["video_crc32"], y["audio_crc32"])), None)
            row = {"game": game.stem, "frames": min(len(a), len(b)),
                   "first frame that differs": first if first else "none",
                   "identical": "yes" if first is None and len(a) == len(b) else "no",
                   "cyclestation picture/sound crc32": f"{runs['cyclestation']['video']}/{runs['cyclestation']['audio']}",
                   "reference picture/sound crc32": f"{runs['reference']['video']}/{runs['reference']['audio']}"}
            results.append(row)
            print(f"{game.stem:50} {row['identical']:4} {row['frames']} frames, first difference: "
                  f"{row['first frame that differs']}")
    with open(out / "compare.csv", "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(results[0]))
        w.writeheader()
        w.writerows(results)
    with open(out / "compare.md", "w") as f:
        f.write("| Game | Frames compared | Picture and sound identical to bsnes |\n|---|---|---|\n")
        for r in results:
            f.write(f"| {r['game']} | {r['frames']} | {'Yes, every frame' if r['identical'] == 'yes' else 'No: from frame ' + str(r['first frame that differs'])} |\n")
    same = sum(r["identical"] == "yes" for r in results)
    print(f"{same} of {len(results)} identical; {out / 'compare.csv'}")
    return 0 if same == len(results) else 1


if __name__ == "__main__":
    sys.exit(main())
