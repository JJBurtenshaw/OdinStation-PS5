#!/usr/bin/env python3
"""A Station app's placeholder artwork, from systems/<system>/station.txt (its name and its accent colour), until its
own comes (TurboStation's own: tools/make-turbostation-art.py):

  systems/<system>/art/station-logo.png   a logo: a cartridge and a disc, in the accent colour, transparent around it
                                          (tools/make-ymirstation-case-textures.py --system <system> puts it on the case)
  systems/<system>/sce_sys/icon0.png      the home screen icon (512x512): the logo and the name
  systems/<system>/sce_sys/pic0.dds, pic1.dds   the home and launch screens' background (3840x2160, tools/make_dds.py)
  systems/<system>/assets/nocover.png     the picture of a game whose cover hasn't come (500x500)

  python3 tools/make-station-art.py <system>        (e.g. stub)
  python3 tools/make-station-art.py <system> --splash
                                          only what comes from the app's wide logo (art/<name>-wordmark-source.png):
                                          assets/logo.png, assets/splash_bg.jpg and sce_sys/pic1.dds; for an app whose
                                          icon and no-cover picture are made elsewhere (NaomiStation)

An app's own logo: put it in systems/<system>/art/<name>-logo-source.png (lower case, e.g. cyclestation-logo-source.png;
a square picture, transparent around the logo) and run again: it is used for the logo, the icon (the logo alone, large)
and the no-cover picture in place of the drawn one; and its own background in <name>-background-source.png (16:9),
for the home and launch screens and behind the no-cover picture (or <name>-nocover-source.png, 16:9, behind that alone). The case art takes the logo from art/<logo in station.txt>.

SPDX-License-Identifier: GPL-3.0-or-later
"""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent))
from station_icon import make_icon  # noqa: E402
from station_splash import make_splash  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
FONT = ROOT / "assets" / "fonts" / "Montserrat-700.ttf"
BODY_FONT = ROOT / "assets" / "fonts" / "Montserrat-500.ttf"
if not BODY_FONT.exists():
    BODY_FONT = Path("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf")
if not FONT.exists():
    FONT = Path("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf")


def read_meta(system):
    path = ROOT / "systems" / system / "station.txt"
    return dict(line.split("=", 1) for line in path.read_text().splitlines() if "=" in line and not line.startswith("#"))


def hex_rgb(text):
    text = text.strip().lstrip("#")
    return tuple(int(text[i:i + 2], 16) for i in (0, 2, 4))


def logo(accent, size=1024):
    """A cartridge leaning on a disc, outlined in white over the accent colour, supersampled"""
    k = 3
    w, h = size * k, round(size * 0.72) * k
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    white = (245, 247, 250, 255)
    dark = tuple(int(c * 0.35) for c in accent) + (255,)
    line = round(w * 0.022)
    # the disc, behind
    cx, cy, r = w * 0.62, h * 0.47, h * 0.44
    d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=accent + (255,), outline=white, width=line)
    d.ellipse((cx - r * 0.72, cy - r * 0.72, cx + r * 0.72, cy + r * 0.72), outline=tuple(min(255, c + 70) for c in accent) + (255,),
              width=max(1, line // 2))
    d.ellipse((cx - r * 0.3, cy - r * 0.3, cx + r * 0.3, cy + r * 0.3), fill=dark, outline=white, width=line)
    d.ellipse((cx - r * 0.1, cy - r * 0.1, cx + r * 0.1, cy + r * 0.1), fill=(0, 0, 0, 0))
    # the cartridge, in front
    x0, y0, x1, y1 = w * 0.08, h * 0.12, w * 0.5, h * 0.94
    d.rounded_rectangle((x0, y0, x1, y1), round(w * 0.03), fill=dark, outline=white, width=line)
    d.rounded_rectangle((x0 + w * 0.05, y0 + h * 0.1, x1 - w * 0.05, y0 + h * 0.5), round(w * 0.015), fill=accent + (255,))
    for i in range(8):  # the contacts
        px = x0 + w * 0.06 + i * (x1 - x0 - w * 0.12) / 8
        d.rectangle((px, y1 - h * 0.15, px + (x1 - x0 - w * 0.12) / 8 * 0.6, y1 - line * 1.5), fill=white)
    img = img.resize((size, h // k), Image.LANCZOS)
    return img.crop(img.getbbox())


def own_logo(path, width=1024):
    """The app's own logo from its source picture (transparent around it): its near-opaque pixels made opaque (a
    picture saved with 253 for opaque), cropped to the logo, `width` wide"""
    img = Image.open(path).convert("RGBA")
    a = np.asarray(img).copy()
    a[..., 3] = np.where(a[..., 3] >= 248, 255, a[..., 3])
    img = Image.fromarray(a, "RGBA")
    img = img.crop(Image.fromarray((a[..., 3] > 8).astype(np.uint8) * 255).getbbox())
    return img.resize((width, round(img.height * width / img.width)), Image.LANCZOS)


def background(accent, name):
    """A dark backdrop with the accent's glow, a floor grid and the name, small, in a corner (1920x1080, then 3840x2160)"""
    w, h = 1920, 1080
    y = np.linspace(0, 1, h)[:, None, None]
    x = np.linspace(0, 1, w)[None, :, None]
    base = np.array([12, 14, 22], np.float32)
    glow = np.exp(-(((x - 0.5) / 0.45) ** 2 + ((y - 0.62) / 0.35) ** 2)) * np.array(accent, np.float32) * 0.35
    img = Image.fromarray(np.clip(base + glow + y * np.array([4, 4, 8]), 0, 255).astype(np.uint8), "RGB")
    d = ImageDraw.Draw(img, "RGBA")
    horizon = 700
    for i in range(1, 16):  # the floor's lines, closer together towards the horizon
        yy = horizon + (h - horizon) * (i / 15) ** 2
        d.line((0, yy, w, yy), fill=accent + (60,), width=2)
    for i in range(-20, 21):
        d.line((w / 2 + i * 40, horizon, w / 2 + i * 260, h), fill=accent + (50,), width=2)
    f = ImageFont.truetype(str(FONT), 40)
    d.text((70, h - 110), name, font=f, fill=(255, 255, 255, 90))
    return img.resize((3840, 2160), Image.LANCZOS)


def app_splash(word_source, back, assets, meta):
    """make_splash with the app's own settings from station.txt; the load picture (3840x2160)"""
    # splash_font: the app's default theme's own font (its assets/fonts, else the shared one)
    font = None
    if meta.get("splash_font"):
        font = assets / "fonts" / meta["splash_font"].strip()
        if not font.exists():
            font = ROOT / "assets" / "fonts" / meta["splash_font"].strip()
    return make_splash(word_source, back, assets, meta.get("systems", ""), font,
                       hex_rgb(meta.get("splash_colour", "#a8b0be")), BODY_FONT,
                       centred=meta.get("splash_centred", "").strip() == "1")


def main():
    args = [a for a in sys.argv[1:] if a != "--splash"]
    if len(args) != 1:
        sys.exit(__doc__)
    system, splash_only = args[0], "--splash" in sys.argv
    meta = read_meta(system)
    accent = hex_rgb(meta.get("accent", "#4fa3ff"))
    name = meta["name"]
    base = ROOT / "systems" / system
    # StubStation, the repository's own app: its no-cover picture is the top-level one, and its sce_sys pictures are
    # copied to the top-level sce_sys too (the repository's own app's, read by homebrew stores)
    sce = base / "sce_sys"
    assets = ROOT / "assets" if system == "stub" else base / "assets"
    for d in (base / "art", sce, assets):
        d.mkdir(parents=True, exist_ok=True)

    if splash_only:
        back_source = base / "art" / (name.lower() + "-background-source.png")
        word_source = base / "art" / (name.lower() + "-wordmark-source.png")
        for f in (back_source, word_source):
            if not f.exists():
                sys.exit(f"--splash: no {f}")
        back = Image.open(back_source).convert("RGB").resize((3840, 2160), Image.LANCZOS)
        with tempfile.TemporaryDirectory() as tmp:
            load = Path(tmp) / "load.png"
            app_splash(word_source, back, assets, meta).save(load)
            subprocess.run([sys.executable, str(ROOT / "tools" / "make_dds.py"), str(load), str(sce / "pic1.dds")],
                           check=True)
        print("wrote", assets / "logo.png", assets / "splash_bg.jpg", sce / "pic1.dds")
        return

    source = base / "art" / (name.lower() + "-logo-source.png")
    own = source.exists()
    mark = own_logo(source) if own else logo(accent)
    mark.save(base / "art" / meta.get("logo", "station-logo.png"), optimize=True)

    make_icon(mark).save(sce / "icon0.png", optimize=True)  # as every Station app's (tools/station_icon.py)

    # the app's own background (art/<name>-background-source.png, 16:9) in place of the drawn one
    back_source = base / "art" / (name.lower() + "-background-source.png")
    back = (Image.open(back_source).convert("RGB").resize((3840, 2160), Image.LANCZOS) if back_source.exists()
            else background(accent, name))
    # behind the no-cover picture: art/<name>-nocover-source.png (16:9) when the app has one, else the background
    no_source = base / "art" / (name.lower() + "-nocover-source.png")
    no_back = Image.open(no_source).convert("RGB") if no_source.exists() else back
    no = no_back.resize((889, 500), Image.LANCZOS).crop((194, 0, 694, 500))
    if back_source.exists() or no_source.exists():  # the app's own background is busy: darkened, so the logo and the words stand out
        no = Image.blend(no, Image.new("RGB", no.size, (8, 9, 14)), 0.55)
    no = no.convert("RGBA")
    mw = 280 if own else 300
    m = mark.resize((mw, round(mark.height * mw / mark.width)), Image.LANCZOS)
    a = np.asarray(m).copy()
    a[..., 3] = (a[..., 3] * (0.85 if own else 0.6)).astype(np.uint8)
    no.alpha_composite(Image.fromarray(a, "RGBA"), ((500 - mw) // 2, 345 - m.height if own else 110))
    d = ImageDraw.Draw(no)
    f = ImageFont.truetype(str(FONT), 40)
    l, t, r, b = f.getbbox("No cover")
    d.text(((500 - (r - l)) / 2 - l, 385 - t), "No cover", font=f, fill=(226, 230, 238))
    no.convert("RGB").save(assets / "nocover.png", optimize=True)

    big = Path(tempfile.mkdtemp()) / "background.png"
    back.save(big)
    load = big
    # the app's wide logo (art/<name>-wordmark-source.png), as Supermodel's: assets/logo.png for the opening splash
    # (src/ui/coverflow.c), over assets/splash_bg.jpg (the background, blurred and darkened); and the PS5's load picture
    # (pic1.dds) the same (tools/station_splash.py)
    word_source = base / "art" / (name.lower() + "-wordmark-source.png")
    if word_source.exists():
        load = big.with_name("load.png")
        app_splash(word_source, back, assets, meta).save(load)
    elif (assets / "logo.png").exists() and back_source.exists():
        # OdinStation: its wide logo is made already (assets/logo.png): the load picture shows it, with the splash line
        # (splash_line in station.txt) under it, over the background softened and darkened; the same backdrop without
        # the logo is the in-app splash's (assets/splash_bg.jpg)
        soft = Image.blend(back.filter(ImageFilter.GaussianBlur(10)), Image.new("RGB", back.size, (6, 7, 12)), 0.5)
        soft.resize((1920, 1080), Image.LANCZOS).save(assets / "splash_bg.jpg", quality=90)
        card = soft.convert("RGBA")
        wm = Image.open(assets / "logo.png").convert("RGBA")
        ww = 2000
        wm = wm.resize((ww, round(wm.height * ww / wm.width)), Image.LANCZOS)
        top = 1080 - wm.height // 2 - 120
        card.alpha_composite(wm, ((3840 - ww) // 2, top))
        line = meta.get("splash_line", "")
        if line:
            f = ImageFont.truetype(str(ROOT / "assets" / "fonts" / "Montserrat-500.ttf"), 68)
            l, t, r, b = f.getbbox(line)
            ImageDraw.Draw(card).text(((3840 - (r - l)) / 2 - l, top + wm.height + 70 - t), line, font=f,
                                      fill=(214, 218, 228))
        load = big.with_name("load.png")
        card.convert("RGB").save(load)
    subprocess.run([sys.executable, str(ROOT / "tools" / "make_dds.py"), str(big), str(sce / "pic0.dds"),
                    str(load), str(sce / "pic1.dds")], check=True)
    big.unlink()
    if load != big:
        load.unlink()
    if system == "stub":
        for f in ("icon0.png", "pic0.dds", "pic1.dds"):
            shutil.copyfile(sce / f, ROOT / "sce_sys" / f)
    print("wrote", base / "art" / meta.get("logo", "station-logo.png"), sce / "icon0.png",
          sce / "pic0.dds", sce / "pic1.dds", assets / "nocover.png")


if __name__ == "__main__":
    main()
