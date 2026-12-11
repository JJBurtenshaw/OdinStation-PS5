#!/usr/bin/env python3
"""Charts of how a Station app kept time on a real PS5, from its logs (<data folder>/<App>.log): for the READMEs.

  python3 tools/plot-pacing.py --out docs/pacing CycleStation.log [more logs...]

Reads what the app logs as a game runs (src/main.c and src/core/host.c):
  loaded <path>: ...                          the game
  screen: Vulkan, WxH @ <hz> Hz ...           the screen's mode
  host: emulation thread: <ms> ms a frame     the emulator's work for one frame, on its own CPU core
  clock: a frame every <ms> ms (... the game's <ms> ms), <ms> ms off at worst
                                              the frames shown, by the game's own clock (120 Hz / VRR pacing)
and writes, into --out:
  emulation-cost.png   the emulator's milliseconds per frame by game, against one frame's time (60.10 Hz) and one
                       120 Hz refresh
  frame-clock.png      the frame rate reached by game, against the game's own rate
  pacing-summary.csv   the numbers behind them, and the screen modes they were measured on

Nothing is estimated: a game with no samples is left out, and the charts say which screen modes the samples come from.

SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import csv
import re
import statistics
from collections import OrderedDict
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402

LOADED = re.compile(r"loaded (?:.*/)?([^/]+?)\.(?:sfc|smc|md|gen|bin|cue|chd|pce|iso):")
SCREEN = re.compile(r"screen: Vulkan, (\d+x\d+) @ ([\d.]+) Hz")
EMU = re.compile(r"emulation thread: ([\d.]+) ms a frame")
CLOCK = re.compile(r"clock: a frame every ([\d.]+) ms \([\d.]+ Hz; the game's ([\d.]+) ms\), ([\d.]+) ms off at worst")

INK, INK_SOFT, GRID = "#191919", "#666666", "#e5e5e5"
BLUE, ORANGE = "#257de0", "#f47230"
LOW, HIGH = 59.0, 60.5  # the frame-rate chart's scale: samples outside it (a pause, loading) are counted beside it


def short(title):
    return re.sub(r"\s*\((USA|Europe|Japan|World|En|Fr|Rev \d|[^)]*,[^)]*)\)", "", title).strip()


def read(paths):
    games = OrderedDict()
    modes = set()
    for path in paths:
        game = None
        for line in Path(path).read_text(encoding="utf-8", errors="replace").splitlines():
            if m := SCREEN.search(line):
                modes.add(f"{m.group(1)} @ {m.group(2)} Hz")
            elif m := LOADED.search(line):
                game = short(m.group(1))
                games.setdefault(game, {"emu": [], "period": [], "target": None, "worst": []})
            elif game and (m := EMU.search(line)):
                games[game]["emu"].append(float(m.group(1)))
            elif game and (m := CLOCK.search(line)):
                g = games[game]
                g["period"].append(float(m.group(1)))
                g["target"] = float(m.group(2))
                g["worst"].append(float(m.group(3)))
    return games, sorted(modes)


def style(ax, title, subtitle):
    ax.set_title(title, loc="left", fontsize=13, color=INK, fontweight="bold", pad=22)
    ax.text(0, 1.02, subtitle, transform=ax.transAxes, fontsize=9, color=INK_SOFT)
    for side in ("top", "right", "left"):
        ax.spines[side].set_visible(False)
    ax.spines["bottom"].set_color(GRID)
    ax.tick_params(colors=INK_SOFT, labelsize=9, length=0)
    ax.grid(axis="x", color=GRID, linewidth=0.8)
    ax.set_axisbelow(True)


def emulation_chart(games, modes, out):
    rows = [(name, g["emu"]) for name, g in games.items() if g["emu"]]
    if not rows:
        return False
    rows.sort(key=lambda r: statistics.median(r[1]))
    fig, ax = plt.subplots(figsize=(8, 1.2 + 0.55 * len(rows)), dpi=150)
    for y, (name, values) in enumerate(rows):
        ax.plot([min(values), max(values)], [y, y], color=BLUE, alpha=0.35, linewidth=2, solid_capstyle="round")
        ax.scatter(values, [y] * len(values), s=18, color=BLUE, alpha=0.5, linewidths=0, zorder=3)
        med = statistics.median(values)
        ax.scatter([med], [y], s=60, color=BLUE, edgecolors="white", linewidths=1.5, zorder=4)
        ax.text(max(values) + 0.25, y, f"{med:.1f} ms", va="center", fontsize=8, color=INK)
    frame = 1000 / 60.0988
    for x, label in ((frame, f"one frame at 60.10 Hz: {frame:.2f} ms"), (frame / 2, f"one 120 Hz refresh: {frame / 2:.2f} ms")):
        ax.axvline(x, color=INK_SOFT, linewidth=1, linestyle=(0, (4, 3)))
        ax.text(x - 0.15, -0.5, label, fontsize=8, color=INK_SOFT, ha="right")
    ax.set_yticks(range(len(rows)), [r[0] for r in rows])
    ax.set_xlim(0, frame * 1.15)
    ax.set_ylim(-0.6, len(rows) - 0.1)
    ax.set_xlabel("milliseconds of emulation per frame (each dot: a logged sample; large dot: median)", fontsize=9,
                  color=INK_SOFT)
    style(ax, "Cycle-accurate bsnes: the work of one frame, on a PS5",
          "Measured on the console" + (f" ({', '.join(modes)})" if modes else ""))
    fig.tight_layout()
    fig.savefig(out / "emulation-cost.png")
    plt.close(fig)
    return True


def clock_chart(games, modes, out):
    rows = [(name, g) for name, g in games.items() if g["period"]]
    if not rows:
        return False
    fig, ax = plt.subplots(figsize=(9, 1.2 + 0.45 * len(rows)), dpi=150)
    for y, (name, g) in enumerate(rows):
        all_rates = [1000 / p for p in g["period"]]
        rates = [r for r in all_rates if LOW <= r <= HIGH]
        ax.scatter(rates, [y] * len(rates), s=18, color=ORANGE, alpha=0.5, linewidths=0, zorder=3)
        med = statistics.median(all_rates)
        ax.scatter([med], [y], s=60, color=ORANGE, edgecolors="white", linewidths=1.5, zorder=4)
        below = len(all_rates) - len(rates)
        ax.text(HIGH + 0.02, y, f"{med:.2f} Hz" + (f"  ({below} of {len(all_rates)} off the scale)" if below else ""),
                va="center", fontsize=8, color=INK)
    target = 1000 / rows[0][1]["target"]
    ax.axvline(target, color=INK_SOFT, linewidth=1, linestyle=(0, (4, 3)))
    ax.text(target, len(rows) - 0.4, f"the game's own rate: {target:.2f} Hz", fontsize=8, color=INK_SOFT, ha="right")
    ax.set_yticks(range(len(rows)), [r[0] for r in rows])
    ax.set_xlim(LOW, HIGH)
    ax.set_ylim(-0.6, len(rows) - 0.1)
    ax.set_xlabel("frames shown a second (each dot: a logged 2-second sample; large dot: median)", fontsize=9,
                  color=INK_SOFT)
    style(ax, "Frames by the game's own clock", "Measured on the console" + (f" ({', '.join(modes)})" if modes else ""))
    fig.tight_layout()
    fig.savefig(out / "frame-clock.png")
    plt.close(fig)
    return True


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("logs", nargs="+")
    ap.add_argument("--out", default="docs/pacing")
    args = ap.parse_args()
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    games, modes = read(args.logs)
    with open(out / "pacing-summary.csv", "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["game", "emulation samples", "emulation median ms", "emulation max ms", "clock samples",
                    "frame rate median Hz", "game's rate Hz", "worst lateness ms", "screen modes"])
        for name, g in games.items():
            if not g["emu"] and not g["period"]:
                continue
            w.writerow([name, len(g["emu"]), f"{statistics.median(g['emu']):.2f}" if g["emu"] else "",
                        f"{max(g['emu']):.2f}" if g["emu"] else "", len(g["period"]),
                        f"{statistics.median(1000 / p for p in g['period']):.3f}" if g["period"] else "",
                        f"{1000 / g['target']:.3f}" if g["target"] else "", f"{max(g['worst']):.2f}" if g["worst"] else "",
                        "; ".join(modes)])
    made = [n for n, ok in (("emulation-cost.png", emulation_chart(games, modes, out)),
                            ("frame-clock.png", clock_chart(games, modes, out))) if ok]
    print("wrote", out / "pacing-summary.csv", *[out / m for m in made])


if __name__ == "__main__":
    main()
