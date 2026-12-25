#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 clectric.audio
"""What the site (docs/index.html) shows, into docs/site: the orange FM-1 (fm1.webp, out of docs/img/fm1.png), what its
screen shows and what it plays (fm1.mp4), the picture that goes with a link to it (share.jpg) and a small logo (icon.png).
  tools/site.py                                   the pictures
  tools/site.py app/build/host/vellomir_host      the pictures and the film
Make them again when the pictures or the sound have changed. Needs Pillow, and ffmpeg for the film."""
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
CROP = (60, 85, 2340, 1515)                     # of docs/img/fm1.png: index.html puts the film where the screen is in this
WIDE = 2000                                     # the picture's width
FPS, SECONDS, STOP = 20, 72, 64                 # the film: PLAY is pressed at its start and at STOP, and it goes out softly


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


def main():
    if len(sys.argv) > 2 or sys.argv[1:2] in (["-h"], ["--help"]):
        sys.exit(__doc__)
    site, img = ROOT / "docs/site", ROOT / "docs/img"
    site.mkdir(exist_ok=True)
    im = Image.open(img / "fm1.png").convert("RGB").crop(CROP)
    im.resize((WIDE, round(WIDE * im.height / im.width)), Image.LANCZOS).save(site / "fm1.webp", quality=86, method=6)
    Image.open(img / "hero.png").convert("RGB").resize((1200, 600), Image.LANCZOS).save(site / "share.jpg", quality=88)
    Image.open(img / "logo.png").resize((96, 96), Image.LANCZOS).save(site / "icon.png", optimize=True)
    if len(sys.argv) == 2:
        film(str(Path(sys.argv[1]).resolve()), site / "fm1.mp4")
    for f in sorted(site.iterdir()):
        print(f"docs/site/{f.name}  {f.stat().st_size} B")


if __name__ == "__main__":
    main()
