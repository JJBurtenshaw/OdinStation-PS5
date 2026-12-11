#!/usr/bin/env python3
"""YmirStation's own artwork, original placeholder pictures in place of SwanStationPS5's (its duck, its logo and the
PlayStation logo of its "no cover" picture):

  systems/saturn/sce_sys/icon0.png     the app's icon on the PS5 home screen (512x512): YmirStation's logo,
                                       systems/saturn/art/ymirstation-logo.png, as tools/station_icon.py makes every app's
  (systems/saturn/sce_sys/launch-background-source.png, the home screen's and launch screen's background, 3840x2160, is YmirStation's
  own artwork, not drawn here: tools/make_dds.py turns it into pic0.dds and pic1.dds)
  systems/saturn/assets/nocover.png    the picture of a game whose cover hasn't come (500x500)

The others: a ringed planet (drawn here) and the app's name in Inter (assets/fonts, SIL OFL). Replace any of them with
your own picture of the same size. Run from the repository, then tools/make_dds.py:

  python3 tools/make-ymirstation-art.py && python3 tools/make_dds.py

SPDX-License-Identifier: GPL-3.0-or-later
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent))
from station_icon import make_icon  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
LOGO = ROOT / "systems" / "saturn" / "art" / "ymirstation-logo.png"
FONT = ROOT / "assets" / "fonts" / "Inter-600.ttf"
NAME = "YmirStation"

NIGHT = (12, 14, 24)
DEEP = (26, 30, 52)
GOLD = (236, 188, 96)
WHITE = (240, 240, 244)


def gradient(size, top, bottom, glow_at=None, glow=(70, 80, 140), glow_r=0.6):
    """A vertical gradient, with a soft round glow."""
    w, h = size
    t = np.linspace(0, 1, h)[:, None, None]
    img = np.asarray(top, np.float32) * (1 - t) + np.asarray(bottom, np.float32) * t
    img = np.repeat(img, w, axis=1)
    if glow_at:
        yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
        d = np.hypot((xx - glow_at[0] * w) / w, (yy - glow_at[1] * h) / w) / glow_r
        k = np.clip(1 - d, 0, 1)[..., None] ** 2
        img = img * (1 - k * 0.55) + np.asarray(glow, np.float32) * k * 0.55
    return Image.fromarray(np.clip(img, 0, 255).astype(np.uint8), "RGB")


def planet(size, body=GOLD, ring=WHITE, tilt=-18):
    """A ringed planet, RGBA, `size` square: the ring's far half behind the planet, its near half over it."""
    s = size * 4
    c, r = s / 2, s * 0.25

    ring_w = max(s // 30, 2)

    def ring_layer(width):
        # PIL draws an outline inside its box: the box grows so every width is centred on the same ellipse
        g = (width - ring_w) / 2
        layer = Image.new("RGBA", (s, s), (0, 0, 0, 0))
        ImageDraw.Draw(layer).ellipse((s * 0.04 - g, c - s * 0.12 - g, s * 0.96 + g, c + s * 0.12 + g),
                                      outline=ring + (255,), width=width)
        return layer.rotate(tilt, resample=Image.BICUBIC, center=(c, c))

    def disc():
        layer = Image.new("RGBA", (s, s), (0, 0, 0, 0))
        d = ImageDraw.Draw(layer)
        d.ellipse((c - r, c - r, c + r, c + r), fill=body + (255,))
        # a shaded side and two bands
        shade = Image.new("RGBA", (s, s), (0, 0, 0, 0))
        ImageDraw.Draw(shade).ellipse((c - r * 0.55, c - r * 1.25, c + r * 1.45, c + r * 0.75), fill=(0, 0, 0, 90))
        shade = shade.filter(ImageFilter.GaussianBlur(s * 0.03))
        mask = layer.getchannel("A")
        layer = Image.alpha_composite(layer, Image.composite(shade, Image.new("RGBA", (s, s)), mask))
        bands = Image.new("RGBA", (s, s), (0, 0, 0, 0))
        bd = ImageDraw.Draw(bands)
        for dy, a in ((-0.35, 50), (0.25, 40)):
            bd.rectangle((0, c + dy * r - r * 0.07, s, c + dy * r + r * 0.07), fill=(255, 255, 255, a))
        bands = bands.rotate(tilt, resample=Image.BICUBIC, center=(c, c))
        return Image.alpha_composite(layer, Image.composite(bands, Image.new("RGBA", (s, s)), mask))

    ring_img = ring_layer(ring_w)
    out = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    upper = Image.new("L", (s, s), 0)
    ImageDraw.Draw(upper).polygon([(0, 0), (s, 0), (s, c + np.tan(np.radians(-tilt)) * c), (0, c - np.tan(np.radians(-tilt)) * c)], fill=255)
    out.paste(ring_img, (0, 0), Image.composite(ring_img.getchannel("A"), Image.new("L", (s, s), 0), upper))
    out = Image.alpha_composite(out, disc())
    lower = Image.eval(upper, lambda v: 255 - v)
    # a thin gap of night between the near half of the ring and the planet
    gap = ring_layer(ring_w * 3)
    gap_mask = Image.composite(gap.getchannel("A"), Image.new("L", (s, s), 0), lower)
    planet_mask = disc().getchannel("A")
    gap_mask = Image.fromarray(np.minimum(np.asarray(gap_mask), np.asarray(planet_mask)))
    out.paste(Image.new("RGBA", (s, s), NIGHT + (255,)), (0, 0), gap_mask)
    out.paste(ring_img, (0, 0), Image.composite(ring_img.getchannel("A"), Image.new("L", (s, s), 0), lower))
    return out.resize((size, size), Image.LANCZOS)


def text_size(draw, text, font):
    l, t, r, b = draw.textbbox((0, 0), text, font=font)
    return r - l, b - t, l, t


def icon():
    """The logo (systems/saturn/art/ymirstation-logo.png, transparent) as every Station app's icon (tools/station_icon.py)"""
    return make_icon(Image.open(LOGO))


def no_cover():
    img = gradient((500, 500), (34, 38, 58), (18, 20, 32))
    mark = planet(300, body=(120, 126, 160), ring=(170, 176, 205))
    img.paste(mark, (100, 50), mark)
    d = ImageDraw.Draw(img)
    f = ImageFont.truetype(str(FONT), 44)
    w, h, l, t = text_size(d, "No cover", f)
    d.text(((500 - w) / 2 - l, 390 - t), "No cover", font=f, fill=(200, 204, 222))
    return img


def main():
    icon().save(ROOT / "systems" / "saturn" / "sce_sys" / "icon0.png", optimize=True)
    no_cover().save(ROOT / "systems" / "saturn" / "assets" / "nocover.png", optimize=True)
    print("wrote systems/saturn/sce_sys/icon0.png and systems/saturn/assets/nocover.png")


if __name__ == "__main__":
    main()
