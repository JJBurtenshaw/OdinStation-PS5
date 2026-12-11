#!/usr/bin/env python3
"""TurboStation's theme fonts (systems/pce/assets/fonts, copied over assets/fonts when SYSTEM=pce builds): fixed weights
cut from the fonts' variable versions, CFF outlines turned into TrueType ones (the interface's stb_truetype reads
both, TrueType faster), every one subset to the Latin characters the other theme fonts have.

  TurboGrafx: Archivo Black (titles) and Source Sans 3 Medium    SIL Open Font License 1.1   (TurboSans-500)
  PC Engine:  TeX Gyre Adventor, regular and bold                 GUST Font License           (PceSans-*)
  Dawn:       Poppins Medium and Bold                             SIL Open Font License 1.1
  Slate:      Bitter Regular and Bold                             SIL Open Font License 1.1   (SlateSerif-*)

Source Sans 3, Bitter and TeX Gyre Adventor, changed here, get other names (their licences' Reserved Font Names, and
the GUST licence's request).

The sources are the Debian / Google Fonts packages' (fonts-*, tex-gyre); pass another folder of them with --from.

  python3 tools/make-turbostation-fonts.py

SPDX-License-Identifier: GPL-3.0-or-later
"""
import sys
from pathlib import Path

from fontTools.pens.cu2quPen import Cu2QuPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.subset import Options, Subsetter
from fontTools.ttLib import TTFont, newTable
from fontTools.varLib.instancer import instantiateVariableFont

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "systems" / "pce" / "assets" / "fonts"
GOOGLE = Path("/usr/share/fonts/truetype/google-fonts")
GYRE = Path("/usr/share/texmf/fonts/opentype/public/tex-gyre")

FONTS = [  # output, source, variable axes
    ("ArchivoBlack-400.ttf", GOOGLE / "ofl/archivoblack/ArchivoBlack-Regular.ttf", None),
    ("TurboSans-500.ttf", GOOGLE / "ofl/sourcesans3/SourceSans3[wght].ttf", {"wght": 500}),
    ("PceSans-400.ttf", GYRE / "texgyreadventor-regular.otf", None),
    ("PceSans-700.ttf", GYRE / "texgyreadventor-bold.otf", None),
    ("Poppins-500.ttf", GOOGLE / "Poppins-Medium.ttf", None),
    ("Poppins-700.ttf", GOOGLE / "Poppins-Bold.ttf", None),
    ("SlateSerif-400.ttf", GOOGLE / "ofl/bitter/Bitter[wght].ttf", {"wght": 400}),
    ("SlateSerif-700.ttf", GOOGLE / "ofl/bitter/Bitter[wght].ttf", {"wght": 700}),
]

# Modified (cut and subset) fonts with a Reserved Font Name (OFL: "Source", "Bitter Pro") or a request for new names
# (GUST: TeX Gyre) are named otherwise, inside and as files
RENAME = {"TurboSans-500.ttf": "TurboStation Sans", "PceSans-400.ttf": "TurboStation PCE",
          "PceSans-700.ttf": "TurboStation PCE", "SlateSerif-400.ttf": "TurboStation Slate",
          "SlateSerif-700.ttf": "TurboStation Slate"}


def rename(font, family):
    style = "Bold" if font["OS/2"].usWeightClass >= 600 else "Regular"
    names = font["name"]
    for rec in list(names.names):
        if rec.nameID in (1, 3, 4, 6, 16, 17, 21, 22):
            names.removeNames(nameID=rec.nameID)
    for nid, text in ((1, family), (2, style), (3, f"{family} {style}; TurboStation"), (4, f"{family} {style}"),
                      (6, f"{family.replace(' ', '')}-{style}")):
        names.setName(text, nid, 3, 1, 0x409)
        names.setName(text, nid, 1, 0, 0)


def wanted_characters():
    """The characters of the theme fonts there are (Latin-1, the punctuation the texts use, ², ...)"""
    chars = set()
    for name in ("DMSans-400.ttf", "Roboto-400.ttf", "Montserrat-500.ttf"):
        chars |= set(TTFont(ROOT / "assets" / "fonts" / name).getBestCmap())
    return chars


def cff_to_glyf(font):
    """CFF (PostScript) outlines as TrueType quadratic ones"""
    order = font.getGlyphOrder()
    glyphs = font.getGlyphSet()
    glyf = newTable("glyf")
    glyf.glyphOrder = order
    glyf.glyphs = {}
    for name in order:
        pen = TTGlyphPen(glyphs)
        glyphs[name].draw(Cu2QuPen(pen, 1.0, reverse_direction=True))
        glyf.glyphs[name] = pen.glyph()
    font["glyf"] = glyf
    font["loca"] = newTable("loca")
    maxp = font["maxp"]
    maxp.tableVersion = 0x00010000
    for attr in ("maxZones", "maxTwilightPoints", "maxStorage", "maxFunctionDefs", "maxInstructionDefs",
                 "maxStackElements", "maxSizeOfInstructions", "maxComponentElements", "maxPoints", "maxContours",
                 "maxCompositePoints", "maxCompositeContours", "maxComponentDepth"):
        setattr(maxp, attr, 0)
    maxp.maxZones = 1
    font["head"].glyphDataFormat = 0
    font["head"].indexToLocFormat = 0
    for tag in ("CFF ", "VORG"):
        if tag in font:
            del font[tag]
    font["post"].formatType = 2.0
    font["post"].extraNames = []
    font["post"].mapping = {}
    font.sfntVersion = "\x00\x01\x00\x00"


def main():
    if "--from" in sys.argv:
        global GOOGLE, GYRE
        GOOGLE = GYRE = Path(sys.argv[sys.argv.index("--from") + 1])
    OUT.mkdir(parents=True, exist_ok=True)
    chars = wanted_characters()
    for out, source, axes in FONTS:
        font = TTFont(source)
        if axes:
            font = instantiateVariableFont(font, axes)
        if "CFF " in font:
            cff_to_glyf(font)
        options = Options()
        options.layout_features = ["kern", "liga"]
        options.name_IDs = ["*"]
        options.notdef_outline = True
        sub = Subsetter(options)
        sub.populate(unicodes=sorted(c for c in chars if c in font.getBestCmap()))
        sub.subset(font)
        if out in RENAME:
            rename(font, RENAME[out])
        font.save(OUT / out)
        print("wrote", OUT / out, (OUT / out).stat().st_size, "bytes")


if __name__ == "__main__":
    main()
