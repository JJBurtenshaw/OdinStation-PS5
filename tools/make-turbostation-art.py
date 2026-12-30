#!/usr/bin/env python3
"""TurboStation's own artwork, made from its three source pictures (systems/pce/art):

  turbostation-logo-source.png        the logo, transparent around it (or on black: cut out of it), 1254x1254
  turbostation-background-source.png  the background (16:9)
  turbostation-wordmark-source.png    the wide logo, transparent around it

into
  systems/pce/art/turbostation-logo.png       the logo cut out of its black (transparent around it, its glow kept
                                              soft), 1024 wide: tools/make-ymirstation-case-textures.py --system pce
                                              puts it on the case
  systems/pce/sce_sys/icon0.png               the app's icon on the PS5 home screen (512x512)
  systems/pce/sce_sys/pic0.dds                the home screen's background: the background at 3840x2160, through
                                              tools/make_dds.py
  systems/pce/sce_sys/pic1.dds                the launch screen: the opening splash's picture (tools/station_splash.py)
  systems/pce/assets/logo.png, splash_bg.jpg  the opening splash's wide logo, and the background blurred and darkened
  systems/pce/assets/nocover.png              the picture of a game whose cover hasn't come (500x500)

Replace a source picture with a better one of the same kind and run, from the repository:

  python3 tools/make-turbostation-art.py

SPDX-License-Identifier: GPL-3.0-or-later
"""
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont
from scipy import ndimage

sys.path.insert(0, str(Path(__file__).resolve().parent))
from station_icon import make_icon  # noqa: E402
from station_splash import make_splash  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
ART = ROOT / "systems" / "pce" / "art"
SCE = ROOT / "systems" / "pce" / "sce_sys"
ASSETS = ROOT / "systems" / "pce" / "assets"
FONT = ASSETS / "fonts" / "ArchivoBlack-400.ttf"
SPLASH_LINE = "PC Engine / TurboGrafx-16, CD-ROM² and SuperGrafx"  # STATION_SPLASH_LINE in src/profiles/pce.h
SPLASH_FONT = ASSETS / "fonts" / "TurboSans-500.ttf"  # the default theme's font and text_dim (src/ui/theme.c)
SPLASH_COLOUR = (0x9A, 0x96, 0x8F)


def cut_out(img):
    """The logo without its black: the black reached from the picture's edges becomes transparent, its glows fading
    into it (alpha from their brightness, their colour un-darkened); the dark inside the logo stays"""
    rgb = np.asarray(img.convert("RGB")).astype(np.float32)
    bg = np.median(np.concatenate([rgb[:16].reshape(-1, 3), rgb[-16:].reshape(-1, 3)]), axis=0)
    level = (rgb - bg).max(axis=2)
    dark, _ = ndimage.label(level < 14)
    outside = np.isin(dark, np.unique(np.concatenate([dark[0], dark[-1], dark[:, 0], dark[:, -1]])))
    outside &= level < 14
    # the edge between them: its dark pixels part transparent, by their brightness (the logo's glows, anti-aliasing)
    edge = ndimage.binary_dilation(outside, iterations=4) & ~outside
    glow = ndimage.binary_dilation(~outside, iterations=24) & outside  # a glow reaches this far into the black
    alpha = np.where(glow, np.clip((level - 4.0) / 30.0, 0.0, 1.0), np.where(outside, 0.0, 1.0))
    alpha = np.where(edge, np.clip(level / 40.0, 0.0, 1.0), alpha)
    a = np.maximum(alpha, 1e-3)[..., None]
    colour = np.clip(bg + (rgb - bg) / a, 0, 255)
    colour = np.where(alpha[..., None] >= 0.999, rgb, colour)
    out = np.dstack([colour, alpha * 255]).astype(np.uint8)
    logo = Image.fromarray(out, "RGBA")
    return logo.crop(Image.fromarray((alpha > 0.03).astype(np.uint8) * 255).getbbox())


def main():
    source = Image.open(ART / "turbostation-logo-source.png")
    if source.mode == "RGBA" and np.asarray(source)[..., 3].min() == 0:
        # transparent around the logo already: its near-opaque pixels made opaque, cropped to it
        a = np.asarray(source).copy()
        a[..., 3] = np.where(a[..., 3] >= 248, 255, a[..., 3])
        logo = Image.fromarray(a, "RGBA")
        logo = logo.crop(Image.fromarray((a[..., 3] > 8).astype(np.uint8) * 255).getbbox())
    else:
        logo = cut_out(source.convert("RGB"))
    w = 1024
    logo = logo.resize((w, round(logo.height * w / logo.width)), Image.LANCZOS)
    logo.save(ART / "turbostation-logo.png", optimize=True)

    # the icon: as every Station app's (tools/station_icon.py)
    make_icon(logo).save(SCE / "icon0.png", optimize=True)

    # the home screen's background
    background = Image.open(ART / "turbostation-background-source.png").convert("RGB")
    background = background.resize((3840, 2160), Image.LANCZOS)
    big = Path(tempfile.mkdtemp()) / "launch-background.png"
    background.save(big)

    # no cover: the logo, dimmed, over the background's dark middle
    no = background.resize((889, 500), Image.LANCZOS).crop((194, 0, 694, 500))
    no = Image.blend(no, Image.new("RGB", no.size, (8, 9, 14)), 0.35).convert("RGBA")
    lw = 330
    mark = logo.resize((lw, round(logo.height * lw / logo.width)), Image.LANCZOS)
    a = np.asarray(mark).copy()
    a[..., 3] = (a[..., 3] * 0.7).astype(np.uint8)
    mark = Image.fromarray(a, "RGBA")
    no.alpha_composite(mark, ((500 - lw) // 2, 80))
    d = ImageDraw.Draw(no)
    f = ImageFont.truetype(str(FONT), 40)
    l, t, r, b = f.getbbox("No cover")
    d.text(((500 - (r - l)) / 2 - l, 385 - t), "No cover", font=f, fill=(226, 222, 216))
    no.convert("RGB").save(ASSETS / "nocover.png", optimize=True)

    # the opening splash, and the launch screen the same
    load = big.with_name("load.png")
    make_splash(ART / "turbostation-wordmark-source.png", background, ASSETS, SPLASH_LINE, SPLASH_FONT, SPLASH_COLOUR).save(load)

    subprocess.run([sys.executable, str(ROOT / "tools" / "make_dds.py"),
                    str(big), str(SCE / "pic0.dds"), str(load), str(SCE / "pic1.dds")], check=True)
    big.unlink()
    load.unlink()
    print("wrote", ART / "turbostation-logo.png", SCE / "icon0.png",
          SCE / "pic0.dds", SCE / "pic1.dds", ASSETS / "nocover.png", ASSETS / "logo.png", ASSETS / "splash_bg.jpg")


if __name__ == "__main__":
    main()
