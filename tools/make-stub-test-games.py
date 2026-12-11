#!/usr/bin/env python3
"""StubStation's test games for the cartridge cases (systems/stub/test-games): a .stub file and its cover for each.

 - Snap Case Test (USA): a Mega Drive cartridge's black snap case, a Mega Drive cartridge coming out (MegaStation's);
 - 32X Snap Case Test (USA): the same with a 32X cartridge;
 - Cardboard Box Test (USA): a Super Nintendo game's cardboard box, its cartridge rising out (CycleStation's);
 - Cardboard Box Test (Japan): a Super Famicom box, lower, with a Super Famicom cartridge.

StubStation chooses those cases by the games' names (src/ui/coverflow.c, stub_case_kind); the covers have the shapes
the real ones have. The jewel, tall and DVD case tests (made earlier) are kept as they are. Run from the repository:

  python3 tools/make-stub-test-games.py

SPDX-License-Identifier: GPL-3.0-or-later
"""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "systems" / "stub" / "test-games"
FONT = ROOT / "assets" / "fonts" / "Montserrat-700.ttf"

GAMES = [
    # name, size (w, h), colours (top, bottom), big words, small words, what the .stub says
    ("Snap Case Test (USA)", (600, 840), ((52, 120, 220), (24, 46, 110)), "SNAP CASE",
     "a Mega Drive cartridge\nin its snap case", "a Mega Drive cartridge's snap case"),
    ("32X Snap Case Test (USA)", (600, 840), ((226, 176, 40), (120, 72, 16)), "32X CASE",
     "a 32X cartridge\nin its snap case", "a 32X cartridge's snap case"),
    ("Cardboard Box Test (USA)", (840, 608), ((120, 70, 200), (52, 28, 110)), "CARDBOARD BOX",
     "a Super Nintendo box\nand its cartridge", "a Super Nintendo game's cardboard box"),
    ("Cardboard Box Test (Japan)", (900, 520), ((210, 60, 80), (110, 24, 40)), "SUPER FAMICOM BOX",
     "lower than an American one,\na Super Famicom cartridge", "a Super Famicom game's cardboard box"),
]


def font(size):
    return ImageFont.truetype(str(FONT), size)


def cover(size, colours, big, small):
    w, h = size
    img = Image.new("RGB", size)
    d = ImageDraw.Draw(img)
    top, bottom = colours
    for y in range(h):
        t = y / (h - 1)
        d.line([(0, y), (w, y)], fill=tuple(int(a + (b - a) * t) for a, b in zip(top, bottom)))
    grid = tuple(min(255, c + 30) for c in top)
    for x in range(0, w, 60):
        d.line([(x, 0), (x, h)], fill=grid)
    for y in range(0, h, 60):
        d.line([(0, y), (w, y)], fill=grid)
    band = 72
    d.rectangle([0, 0, w, band], fill=(250, 250, 250))
    d.text((w / 2, band / 2), "TOP", font=font(40), fill=(20, 20, 20), anchor="mm")
    size_big = 84
    while d.textlength(big, font=font(size_big)) > w - 60:
        size_big -= 4
    d.text((w / 2, h * 0.42), big, font=font(size_big), fill=(255, 255, 255), anchor="mm", stroke_width=6,
           stroke_fill=(0, 0, 0))
    d.multiline_text((w / 2, h * 0.64), small, font=font(36), fill=(255, 255, 255), anchor="mm", align="center",
                     stroke_width=3, stroke_fill=(0, 0, 0))
    d.text((w / 2, h - 38), "StubStation test game", font=font(26), fill=(255, 255, 255), anchor="mm")
    return img


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    for name, size, colours, big, small, what in GAMES:
        cover(size, colours, big, small).save(OUT / f"{name}.png", optimize=True)
        (OUT / f"{name}.stub").write_text(
            f"{name}\nA StubStation test game: {what}, chosen by its name; its cover, beside it with the same name.\n")
        print("wrote", OUT / f"{name}.png", "and .stub")


if __name__ == "__main__":
    main()
