"""An app's splash from its wide logo (systems/<system>/art/<name>-wordmark-source.png), as Supermodel's, for
tools/make-station-art.py and tools/make-turbostation-art.py:

  <assets>/logo.png       the wide logo, for the opening splash (src/ui/coverflow.c)
  <assets>/splash_bg.jpg  what it is over: the app's background, blurred and darkened

SPDX-License-Identifier: GPL-3.0-or-later
"""
from PIL import Image, ImageDraw, ImageFilter, ImageFont


def make_splash(word_source, back, assets, caption="", font=None, colour=(168, 176, 190), body_font=None,
                centred=False):
    """Writes the two and returns the PS5's load picture (pic1.dds, 3840x2160): the same, the logo and caption where the
    splash draws them, so the logo shows for the whole load. font: the app's default theme's own; else body_font.
    centred: the logo and its caption in the middle of the screen, as coverflow.c has them for NaomiStation"""
    word = Image.open(word_source).convert("RGBA")
    l, t, r, b = word.getchannel("A").point(lambda v: 255 if v > 8 else 0).getbbox()
    word = word.crop((max(0, l - 24), max(0, t - 24), min(word.width, r + 24), min(word.height, b + 24)))
    if word.width > 1600:
        word = word.resize((1600, round(word.height * 1600 / word.width)), Image.LANCZOS)
    word.save(assets / "logo.png", optimize=True)
    splash = Image.blend(back.resize((1920, 1080), Image.LANCZOS).filter(ImageFilter.GaussianBlur(18)),
                         Image.new("RGB", (1920, 1080), (6, 8, 12)), 0.6)
    splash.save(assets / "splash_bg.jpg", quality=90)
    # coverflow.c's splash at rest, on a 1920 x 1080 screen
    if centred:
        w = min(1100.0, 1920 * 0.6)
        h = w * word.height / word.width
        top = 1080 * 0.5 - (h + 54.0) * 0.5
    else:
        h = min(1080 * 0.6, 680.0, 1920 * 0.7 * word.height / word.width)
        w = h * word.width / word.height
        top = 1080 * 0.5 - h * 0.5 - 40.0
    shot = splash.convert("RGBA")
    shot.alpha_composite(word.resize((round(w), round(h)), Image.LANCZOS), (round(960 - w / 2), round(top)))
    if caption:
        d = ImageDraw.Draw(shot)
        if font:  # sized as text.c sizes it
            f = ImageFont.truetype(str(font), 1000)
            f = ImageFont.truetype(str(font), 26 * 1000 / sum(f.getmetrics()))
            d.text((960, top + h + 28), caption, font=f, anchor="ma", fill=colour)
        else:
            f = ImageFont.truetype(str(body_font), 26)
            l, t, r, b = f.getbbox(caption)
            d.text((960 - (r - l) / 2 - l, top + h + 28 - t), caption, font=f, fill=colour)
    return shot.convert("RGB").resize((3840, 2160), Image.LANCZOS)
