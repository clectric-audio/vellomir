#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 clectric.audio
"""What the site (docs/index.html, docs/controls/index.html) shows, into docs/site: the orange FM-1 (fm1.webp, out of
docs/img/fm1.png) and its parts from close by, each for the dark and for the light look, what its screen shows and what it
plays (fm1.mp4), the picture that goes with a link to it (share.jpg) and a small logo (icon.png).
  tools/site.py                                   the pictures
  tools/site.py app/build/host/vellomir_host      the pictures and the film
  tools/site.py --check                           fails when a picture is not made from docs/img as it is now, when a page
                                                  shows something that is not there, or when the page of the controls does
                                                  not name the ones that the FM-1 in the pictures has
Make them again when the pictures or the sound have changed. Needs Pillow, and ffmpeg for the film."""
import re
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter

from pictures import BUTTONS, KNOBS, OCTAVE, SCREEN

DOCS = Path(__file__).resolve().parent.parent / "docs"
SITE, IMG = DOCS / "site", DOCS / "img"
PAGES = ["index.html", "controls/index.html"]
CROP = (60, 85, 2340, 1515)                     # of docs/img/fm1.png: index.html puts the film where the screen is in this
WIDE = 2000                                     # the picture's width
# parts of the FM-1 from close by, for the page of the controls: how much is seen, width and height, in its middle what the
# lamp is on, from x0, y0 to x1, y1, and how much less of that the light look has, where something else is close to it. In
# tools/pictures.py's units
PARTS = {"place": ((496, 262), (50, 40, 252, 262), 0), "sound": ((496, 262), (580, 42, 1036, 146), 0),
         "layers": ((496, 262), (598, 194, 1019, 263), 6), "home": ((496, 262), (598, 265, 1019, 334), 6),
         "keys": ((1057, 262), (43, 392, 1061, 616), 6)}
FM1_AT = 764, 329, 360 / SCREEN[2]              # in fm1.png: the screen's corner, and pixels in a unit (pictures.front)
FPS, SECONDS, STOP = 20, 104, 95               # the film: PLAY is pressed at its start and at STOP, and it goes out softly


def film(host, out):
    s = ["wait 9000", "master 4096", "wav take.wav", "tap PLAY"]
    for i in range(SECONDS * FPS):
        s += [f"shot {i:05d}.png", f"wait {1000 // FPS}"] + (["tap PLAY"] if i == STOP * FPS else [])
    with tempfile.TemporaryDirectory() as d:
        (Path(d) / "script.txt").write_text("\n".join(s + ["wavstop"]) + "\n")
        subprocess.run([host, f"{d}/script.txt", d], check=True, stdout=subprocess.DEVNULL)
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-framerate", str(FPS), "-i", f"{d}/%05d.png", "-i", f"{d}/take.wav",
                        "-vf", "hqdn3d=3:2:6:6,scale=360:360:flags=bicubic", "-c:v", "libx264", "-preset", "slow", "-crf", "24",
                        "-pix_fmt", "yuv420p", "-c:a", "aac", "-b:a", "128k", "-shortest", "-movflags", "+faststart",
                        "-map_metadata", "-1", str(out)], check=True)


def part(fm1, size, lit, less, light):
    """one part of the FM-1 in the light of a lamp. For the dark look: on black, and what is round the part is nearly dark.
    For the light one: only the part, and where the lamp's light ends the page shows through"""
    x, y, k = FM1_AT
    w, h = (round(n * k) for n in size)
    middle = x + ((lit[0] + lit[2]) / 2 - SCREEN[0]) * k, y + ((lit[1] + lit[3]) / 2 - SCREEN[1]) * k
    half = (lit[2] - lit[0]) * k / 2, (lit[3] - lit[1]) * k / 2

    def shine(dx, dy, corner, bright, soft):
        im = Image.new("L", (w, h))
        ImageDraw.Draw(im).rounded_rectangle((w / 2 - dx, h / 2 - dy, w / 2 + dx, h / 2 + dy), corner * k, fill=bright)
        return im.filter(ImageFilter.GaussianBlur(soft * k))
    x, y = round(middle[0] - w / 2), round(middle[1] - h / 2)
    im = fm1.crop((x, y, x + w, y + h))
    if light:
        im.putalpha(shine(half[0] - less * k, half[1] - less * k, 18, 255, 3))
        return im
    lamp, little = shine(*half, 26, 255, 6.5), shine(w / 2 - 26 * k, h / 2 - 26 * k, 40, 30, 13)
    return Image.composite(im, Image.new("RGB", (w, h)), ImageChops.lighter(lamp, little))


def pictures():
    """[(file, picture, how it is saved)]"""
    whole = Image.open(IMG / "fm1.png").convert("RGB")
    fm1, webp = whole.crop(CROP), dict(quality=86, method=6)
    return [("fm1.webp", fm1.resize((WIDE, round(WIDE * fm1.height / fm1.width)), Image.LANCZOS), webp),
            *((f"{n}{look}.webp", part(whole, *p, bool(look)), webp) for look in ("", "-light") for n, p in PARTS.items()),
            ("share.jpg", Image.open(IMG / "hero.png").convert("RGB").resize((1200, 600), Image.LANCZOS), dict(quality=88)),
            ("icon.png", Image.open(IMG / "logo.png").convert("RGB").resize((96, 96), Image.LANCZOS), dict(optimize=True))]


def afar(im):
    """a picture on white, from afar, where one cannot see what a lossy file has changed"""
    im = im.convert("RGBA")
    return Image.alpha_composite(Image.new("RGBA", im.size, "white"), im).convert("RGB").reduce(8)


def check():
    bad = []
    for page in PAGES:
        text = (DOCS / page).read_text().replace("https://vellomir.clectric.audio/", "/")
        for f in sorted(set(re.findall(r'(?:src|srcset|href|content)="([^":]+/[^": ]*)"', text))):
            if not (DOCS / f[1:] if f[0] == "/" else (DOCS / page).parent / f).exists():
                bad.append(f"docs/{page} asks for {f}, which is not there")
    has = {name for *_, name in KNOBS + OCTAVE + BUTTONS}
    named = set(re.findall(r"[A-Z]{3,}[+-]?", " ".join(re.findall("<dt>(.*?)</dt>", text))))
    if has != named:
        bad.append("docs/controls/index.html: the FM-1 in the pictures has other controls: " + " ".join(sorted(has ^ named)))
    for name, im, _ in pictures():
        if (SITE / name).exists():
            now = Image.open(SITE / name)
            through = [i.convert("RGBA").getchannel("A") for i in (now, im)]    # (a file keeps this as it is)
            if now.size != im.size or ImageChops.difference(*through).getextrema()[1] > 2 or \
                    max(m for _, m in ImageChops.difference(afar(now), afar(im)).getextrema()) > 24:
                bad.append(f"docs/site/{name} is not made from docs/img as it is now: tools/site.py")
    return "\n".join(bad) or None


def main():
    if len(sys.argv) > 2 or sys.argv[1:2] in (["-h"], ["--help"]):
        sys.exit(__doc__)
    if sys.argv[1:] == ["--check"]:
        sys.exit(check())
    SITE.mkdir(exist_ok=True)
    for name, im, how in pictures():
        im.save(SITE / name, **how)
    if len(sys.argv) == 2:
        film(str(Path(sys.argv[1]).resolve()), SITE / "fm1.mp4")
    for f in sorted(SITE.iterdir()):
        print(f"docs/site/{f.name}  {f.stat().st_size} B")


if __name__ == "__main__":
    main()
