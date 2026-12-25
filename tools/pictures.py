#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 clectric.audio
"""The pictures of the orange FM-1, and the skin: what RemoteFM1 shows behind the FM-1 it draws. The FM-1 here is our
own drawing, an SVG made from the numbers below; Chromium turns it into pixels. The skin is made of the logo's shapes.

  app/build/host/vellomir_host tools/pictures.txt OUT     takes a screen of each environment in the simulator
  tools/pictures.py OUT/env1.png OUT/env2.png OUT/env3.png
                                writes the pictures in docs/img that SIZES names, with these screens, 240 x 240
  tools/pictures.py --check     fails when a picture is missing, broken, too big or not of its size, when the skin, the
                                logo beside the FM-1 or the names on it are old ones, or when what RemoteFM1 writes on
                                the skin could not be read

The same screens and the same Chromium give the same bytes. Another version of Chromium may draw a little differently,
so --check cannot compare the FM-1 itself, and it does not know the screens: look at them. Needs Pillow; to draw, also
node and playwright."""
import base64
import io
import json
import math
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from PIL import Image, ImageChops, ImageOps

import logo

ROOT = Path(__file__).resolve().parent.parent
IMG = ROOT / "docs/img"
SIZES = {"fm1.png": (2400, 1600), "hero.png": (2560, 1280), "screens.png": (2400, 960),
         "skin.png": (2048, 1232), "skin-tall.png": (1232, 2048)}
MOST = 1500000                                  # bytes in one picture
NAME = (122, 640, 878)                          # where hero.png shows the name and the logo: x, the middle's y, width

# ------------------------------------------------------------------ the FM-1 ---
# The case is 1104 x 670 units, x and y from its upper left corner. Knobs, keys and buttons: their middle.
CASE = (0, 0, 1104, 670, 60)                    # x, y, width, height, corner; so are the next two
GLASS = (287, 51, 260, 264, 38)                 # the black frame round the screen
WELLS = [(65, 287, 171, 55, 12), (590, 188, 437, 154, 22), (43, 383, 1017, 241, 40)]
SCREEN = (322, 86.5, 190)                       # x, y, width
KNOBS = [(92, 107, "LEVEL"), (210, 107, "TEMPO"), (92, 225, "PLACE"), (210, 225, "DRIFT"),
         (622, 107, "NOTES"), (745, 107, "TONE"), (869, 107, "SPACE"), (993, 107, "WEAR")]
OCTAVE = [(107, 314, "OCT-"), (192, 314, "OCT+")]
BUTTONS = [(636 + 69 * i, y, name)
           for y, row in ((229, "BEAT BASS PAD LOOPS VOICE AIR"), (299, "HOME SAVE PULSE NEW PLAY KEEP"))
           for i, name in enumerate(row.split())]
UPPER = [(117 + 62 * i, 450) for i in (0, 1, 2, 4, 5, 7, 8, 9, 11, 12, 14)]     # the keys
LOWER = [(86 + 62 * i, 558) for i in range(16)]
HOLES = [(117 + 62 * i, 504) for i in (3, 6, 10, 13)] + [(636 + 69 * 2.5, 264)]
LIT_BUTTONS = "BEAT BASS PAD LOOPS VOICE AIR PLAY".split()
# by their x, how bright: the four keys that pictures.txt holds, and a loop's note far up
LIT_KEYS = {148: 1, 396: 1, 520: 1, 675: 1, 892: 0.5}
PRINT, INK = "#FFF8F2", "#2E1B17"               # the names on the case, on a button
LIGHT, HALO = "#FFF0E2", "#FF8A4A"              # a light, and what it spreads around it
GLOW = "#%02X%02X%02X" % logo.FACE              # what stands on black gives off a little of the logo's orange

# the printed letters: their width, and one line drawn with a round pen, 10 high
LETTERS = {ch: (float(width), line) for ch, width, line in (row.split(" ", 2) for row in """\
A 7 M0 10V3.5A3.5 3.5 0 0 1 7 3.5V10M0 6.8H7
B 7 M0 0V10H4.4A2.6 2.6 0 0 0 4.4 4.8H0M4.2 4.8A2.4 2.4 0 0 0 4.2 0H0
C 7 M6.6 0H3.5A3.5 3.5 0 0 0 0 3.5V6.5A3.5 3.5 0 0 0 3.5 10H6.6
D 7 M0 0V10H3.5A3.5 3.5 0 0 0 7 6.5V3.5A3.5 3.5 0 0 0 3.5 0Z
E 6 M6 0H0V10H6M0 4.9H5.2
F 6 M6 0H0V10M0 5H5.2
H 7 M0 0V10M7 0V10M0 5H7
I 0 M0 0V10
K 7 M0 0V10M6.6 0L0 5.6M2.2 4L7 10
L 5.6 M0 0V10H5.6
M 8.4 M0 10V0L4.2 6L8.4 0V10
N 7 M0 10V0L7 10V0
O 7 M3.5 0A3.5 3.5 0 0 1 7 3.5V6.5A3.5 3.5 0 0 1 0 6.5V3.5A3.5 3.5 0 0 1 3.5 0Z
P 7 M0 10V0H4A2.9 2.9 0 0 1 4 5.8H0
R 7 M0 10V0H4.2A2.8 2.8 0 0 1 4.2 5.6H0M4 5.6L7 10
S 6.5 M6.4 0H2.6A2.45 2.45 0 0 0 2.6 4.9H4A2.55 2.55 0 0 1 4 10H.2
T 7 M0 0H7M3.5 0V10
U 7 M0 0V6.5A3.5 3.5 0 0 0 7 6.5V0
V 7.2 M0 0L3.6 10L7.2 0
W 10.4 M0 0L2.6 10L5.2 1.5L7.8 10L10.4 0
Y 7 M0 0L3.5 5L7 0M3.5 5V10
- 5.5 M.5 5H5
+ 6 M0 5H6M3 2V8""".splitlines())}


def text(s, x, y, size, pen, colour, more=""):
    """s printed with its middle at x, y"""
    k, at, out = size / 10, 0, ""
    for ch in s:
        out += f'<path transform="translate({at:.1f})" d="{LETTERS[ch][1]}"/>'
        at += LETTERS[ch][0] + 3.2
    return (f'<g transform="translate({x - (at - 3.2) * k / 2:.2f} {y - size / 2}) scale({k})" stroke="{colour}" '
            f'stroke-width="{pen / k:.2f}" fill="none" stroke-linecap="round" stroke-linejoin="round" {more}>{out}</g>')


def box(x, y, w, h, r, fill, more=""):
    return f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{r}" fill="{fill}" {more}/>'


def centred(x, y, w, h, r, fill, more=""):
    """a box with its middle at x, y"""
    return box(x - w / 2, y - h / 2, w, h, r, fill, more)


def gradient(name, stops, x1=0, y1=0, x2=0, y2=1):
    """from top to bottom unless told otherwise; stops: where, colour, how solid"""
    return (f'<linearGradient id="{name}" x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}">' + "".join(
        f'<stop offset="{at}" stop-color="{c}" stop-opacity="{a}"/>' for at, c, a in stops) + "</linearGradient>")


def blur(d):
    return (f'<filter id="blur{d}" x="-2" y="-2" width="5" height="5" color-interpolation-filters="sRGB">'
            f'<feGaussianBlur stdDeviation="{d}"/></filter>')


def relief(name, width, shift, light, shade, soft=0):
    """makes a shape stand out: light on its upper edge, shade on its lower one (each a colour and how solid)"""
    def edge(dy, colour, solid, out):
        return (f'<feOffset in="b" dy="{dy}" result="o"/><feComposite in="s" in2="o" operator="out" result="e"/>'
                f'<feFlood flood-color="{colour}" flood-opacity="{solid}"/>'
                f'<feComposite in2="e" operator="in" result="{out}"/>')
    return (f'<filter id="{name}" x="-.2" y="-.2" width="1.4" height="1.4" color-interpolation-filters="sRGB">'
            f'<feGaussianBlur in="SourceGraphic" stdDeviation="{soft}" result="g"/>'
            f'<feGaussianBlur in="SourceAlpha" stdDeviation="{soft}" result="s"/>'
            f'<feGaussianBlur in="SourceAlpha" stdDeviation="{width}" result="b"/>'
            + edge(-shift, *shade, "dark") + edge(shift, *light, "lit") +
            '<feMerge><feMergeNode in="g"/><feMergeNode in="dark"/><feMergeNode in="lit"/></feMerge></filter>')


# what everything is made of, under a soft light from above
DEFS = "".join([
    blur(1.6), blur(3), blur(5), blur(9),
    gradient("side", [(0, "#E09A74", 1), (.1, "#A95D40", 1), (.8, "#8E4A30", 1), (1, "#4E2314", 1)]),
    gradient("face", [(0, "#BB6A49", 1), (.6, "#C4744F", 1), (1, "#B96745", 1)]),
    '<radialGradient id="room" cx=".5" cy=".62" r=".66"><stop offset="0" stop-color="#FFD9BE" stop-opacity=".1"/>'
    '<stop offset=".6" stop-color="#C2724D" stop-opacity="0"/>'
    '<stop offset="1" stop-color="#7A2A18" stop-opacity=".26"/></radialGradient>',
    gradient("shadow", [(0, "#8A3220", .75), (.35, "#8A3220", .5), (1, "#8A3220", 0)]),
    gradient("mat", [(0, "#8E5347", 1), (.5, "#874A3F", 1), (1, "#78433A", 1)]),
    gradient("skirt", [(0, "#97604F", 1), (.16, "#7E4A3D", 1), (.7, "#64352A", 1), (1, "#3E1B12", 1)]),
    gradient("cap", [(0, "#9A6153", 1), (.5, "#93594D", 1), (1, "#884E42", 1)]),
    gradient("rim", [(0, "#B5ADA6", 1), (.25, "#4A4643", 1), (.6, "#121111", 1), (1, "#2E2B29", 1)], .3, 0, .6, 1),
    gradient("knob", [(0, "#2B2928", 1), (1, "#121111", 1)], .2, 0, .7, 1),
    gradient("sheen", [(0, "#FFF", .075), (.3, "#FFF", .02), (.55, "#FFF", 0)], .2, 0, .4, 1),
    relief("side-relief", 1.2, 1.6, ("#FFD2B0", .75), ("#200A04", .6)),
    relief("face-relief", 1.0, 1.2, ("#FFD9BD", .5), ("#3A170B", .35)),
    relief("glass-relief", .8, 1.0, ("#6B625C", .6), ("#000", .3)),
    relief("mat-relief", 1.6, 2.2, ("#D9A491", .32), ("#2A100A", .4)),
    relief("skirt-relief", 2.2, 3.0, ("#D9A28E", .2), ("#1E0A06", .5), 1.0),
    relief("cap-relief", 1.3, 1.8, ("#F2BFA9", .36), ("#2E120B", .38), .35),
    relief("slot-relief", .8, 1.2, ("#000", .8), ("#B07C6C", .5))])


def caps(places, w, h, r):
    """keys or buttons, w x h with corners r: they grow out of the soft mat they are part of"""
    out = [centred(x, y + 7, w + 10, h + 11, r + 5, "#260C07", 'opacity=".76" filter="url(#blur5)"') for x, y in places]
    out += [centred(x + 31, y + 11, 6, 74, 3, "#1E0805", 'opacity=".75" filter="url(#blur1.6)"')
            for x, y in places if (x + 62, y) in places]                        # the deep gap between two keys
    for x, y in places:
        out.append(centred(x, y + .5, w + 8, h + 13, r + 4, "url(#skirt)", 'filter="url(#skirt-relief)"'))
        out.append(centred(x, y, w, h, r, "url(#cap)", 'filter="url(#cap-relief)"'))
    return "".join(out)


def key_light(x, y, h, on):
    """a key's light, h high; on: 0 dark .. 1"""
    out = centred(x, y, 7.6, h, 3.8, "#2F3130", 'filter="url(#slot-relief)"')
    if on:
        out += centred(x, y, 22, h + 14, 11, HALO, f'opacity="{.7 * on}" filter="url(#blur9)"')
        out += centred(x, y, 10, h + 2, 5, "#FF9F63", f'opacity="{on}" filter="url(#blur1.6)"')
        out += centred(x, y, 7.6, h, 3.8, LIGHT if on == 1 else "#E8935F")
    return out


def button_name(x, y, name):
    if name not in LIT_BUTTONS:
        return text(name, x, y, 9, 2.1, INK)
    return text(name, x, y, 9, 3.2, HALO, 'opacity=".9" filter="url(#blur3)"') + text(name, x, y, 9, 2.1, LIGHT)


def knob(x, y, name, teeth=26):
    out = (f'<g transform="translate({x} {y})"><circle cy="3" r="27.5" fill="#1A0804" opacity=".85" '
           'filter="url(#blur1.6)"/><circle r="26" fill="#0A0909"/>')
    for a, side in ((2 * math.pi * i / teeth, side) for i in range(teeth) for side in (-1, 1)):
        b, c, s = a + side * math.pi / teeth, math.cos(a + side), math.sin(a + side)
        t = max(0, -.5 * c - .87 * s) ** 1.6 + max(0, .75 * c - .66 * s) ** 3 / 2       # how it catches the two lamps
        p = " ".join(f"{r * math.cos(q):.2f},{r * math.sin(q):.2f}" for r, q in ((26, a), (23.6, b), (20, b), (20, a)))
        out += f'<polygon points="{p}" fill="rgb({13 + 74 * t:.0f},{12 + 71 * t:.0f},{12 + 68 * t:.0f})"/>'
    out += '<circle r="20.6" fill="#0A0909"/><circle r="20" fill="url(#rim)"/><circle r="18.8" fill="url(#knob)"/>'
    if name == "LEVEL":                         # only this one has an end, and so a mark; the others turn for ever
        out += box(-2.6, -19.4, 5.2, 9, 1.2, PRINT, 'transform="rotate(-32)"')
    return out + "</g>" + text(name, x, y - 51, 11, 1.6, PRINT)


def screen(png, px):
    """the screen in its black frame, showing the picture png; px: how wide it will be, in pixels"""
    im, b, (x, y, w) = Image.open(png).convert("RGB"), io.BytesIO(), SCREEN
    if im.size != (240, 240):
        sys.exit(f"{png}: a screen is 240 x 240, not {im.width} x {im.height}")
    im.resize((1920, 1920), Image.NEAREST).resize((px, px), Image.BOX).save(b, "PNG")   # its points stay sharp squares
    return (box(*GLASS, "#070707", 'filter="url(#glass-relief)"') +
            f'<image x="{x}" y="{y}" width="{w}" height="{w}" style="image-rendering:pixelated" '
            f'href="data:image/png;base64,{base64.b64encode(b.getvalue()).decode()}"/>' + box(*GLASS, "url(#sheen)"))


def fm1(png, px):
    """the whole FM-1"""
    face = (6, 5, 1092, 658, 55)
    out = [box(*CASE, "url(#side)", 'filter="url(#side-relief)"'),
           box(*face, "url(#face)", 'filter="url(#face-relief)"'), box(*face, "url(#room)")]
    out += [box(-21, 0, 42, 82, 21, "url(#shadow)", f'filter="url(#blur5)" transform="translate({x} {y}) rotate({a})"')
            for x, y, _ in KNOBS for a in (40, -40)]    # two lamps, so each knob has two shadows
    out += [knob(*k) for k in KNOBS]
    x, y, w, h, r = GLASS
    out += [box(x - 1, y, w + 2, h + 3, r + 2, "#E09A76", 'opacity=".6"'), screen(png, px)]
    for i, ((x, y, w, h, r), inside) in enumerate(zip(WELLS, (
            caps([p[:2] for p in OCTAVE], 58, 37, 7), caps([p[:2] for p in BUTTONS], 53, 55, 9),
            caps(UPPER, 49, 98, 24.5) + caps(LOWER, 49, 98, 24.5)))):
        out += [box(x - 1.2, y - 1, w + 2.4, h + 3.6, r + 2, "#E5A17E", 'opacity=".75"'),
                box(x - 1.2, y - 1.6, w + 2.4, h + 2.6, r + 1.4, "#210C07"),
                f'<clipPath id="well{i}">{box(x, y, w, h, r, "#000")}</clipPath><g clip-path="url(#well{i})">',
                box(x, y, w, h, r, "url(#mat)", 'filter="url(#mat-relief)"'), inside, "</g>"]
    out += [f'<circle cx="{x}" cy="{y + .8}" r="3.9" fill="#B07A6A" opacity=".5"/>'
            f'<circle cx="{x}" cy="{y}" r="3.7" fill="#0E0302"/>' for x, y in HOLES]
    out += [button_name(*b) for b in OCTAVE + BUTTONS]
    out += [key_light(x, y + 1, 58, LIT_KEYS.get(x, 0)) for x, y in LOWER + UPPER[-1:]]
    out += [key_light(x, y - 9, 32, LIT_KEYS.get(x, 0)) for x, y in UPPER[:-1]]     # short: there is room for a name
    return "".join(out)


# --------------------------------------------------------- the FM-1's pictures ---
SHOOT = """const { chromium } = require('playwright'), [width, height] = process.argv.slice(1).map(Number);
(async () => {
  const b = await chromium.launch(), p = await b.newPage({ viewport: { width, height }, deviceScaleFactor: 2 });
  await p.setContent('<style>*{margin:0}svg{display:block}</style>' + require('fs').readFileSync(0, 'utf8'));
  process.stdout.write(await p.screenshot());
  await b.close();
})();"""


def placed(body, px, x, y):
    """body so large that its screen is px pixels wide, with the screen's corner at x, y"""
    k = px / SCREEN[2]
    return f'<g transform="translate({x - SCREEN[0] * k} {y - SCREEN[1] * k}) scale({k})">{body}</g>'


def drawn(w, h, body, glow):
    """body on black, in the soft warm light that the shapes in glow give off (a little noise hides its steps)"""
    black = box(0, 0, w, h, 0, "#000")
    svg = (f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}"><defs>{DEFS}'
           f'<filter id="glow" x="0" y="0" width="{w}" height="{h}" filterUnits="userSpaceOnUse" '
           'color-interpolation-filters="sRGB">'
           '<feGaussianBlur stdDeviation="56" result="b"/><feTurbulence type="fractalNoise" baseFrequency=".8"/>'
           '<feColorMatrix values="1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 0 0 0 0 1" result="n"/>'
           '<feComposite in="b" in2="n" operator="arithmetic" k2=".27" k3=".01" k4="-.008"/></filter></defs>'
           f'{black}<g filter="url(#glow)">{black}{glow}</g>{body}</svg>')
    shot = subprocess.run(["node", "-e", SHOOT, str(w), str(h)], input=svg.encode(), stdout=subprocess.PIPE, check=True)
    b = io.BytesIO()
    Image.open(io.BytesIO(shot.stdout)).convert("RGB").reduce(2).save(b, "PNG", optimize=True)
    return b.getvalue()


def front(png):
    at = 360, 764, 329
    return drawn(*SIZES["fm1.png"], placed(fm1(png, at[0]), *at), placed(box(*CASE, GLOW), *at))


def name_box():
    """where hero.png shows vellomir.svg: x, y, width, height"""
    x, middle, w = NAME
    with Image.open(IMG / "vellomir.png") as im:
        h = round(w * im.height / im.width)
    return x, middle - h // 2, w, h


def hero(png):
    """the name beside the FM-1"""
    at, (x, y, w, h) = (216, 1522, 357), name_box()
    name = base64.b64encode((IMG / "vellomir.svg").read_bytes()).decode()
    return drawn(*SIZES["hero.png"], placed(fm1(png, at[0]), *at) +
                 f'<image x="{x}" y="{y}" width="{w}" height="{h}" href="data:image/svg+xml;base64,{name}" '
                 'style="mix-blend-mode:lighten"/>', placed(box(*CASE, GLOW), *at))


def screens(pngs):
    at = [(480, 215 + 745 * i, 240) for i in range(3)]
    return drawn(*SIZES["screens.png"], "".join(placed(screen(p, a[0]), *a) for p, a in zip(pngs, at)),
                 "".join(placed(box(*GLASS, GLOW), *a) for a in at))


# ------------------------------------------------------------------- the skin ---
RINGS = [(20, 1.12), (64, .3), (112, .1), (160, .03)]   # from the rim in: width, how bright
# where RemoteFM1 writes straight on the skin, the row at the top and the knobs' names: in a window of width x height
# points the box from x0, y0 to x1, y1. A tablet and a phone, on their side and upright
WRITTEN = [(1194, 834, (48, 34, 1146, 211)), (834, 1194, (40, 34, 794, 222)),
           (844, 390, (65, 18, 780, 91)), (390, 844, (16, 58, 374, 326))]


def tone(t):
    """0 black, 1 the logo's orange in shade, 2 plain, 3 lit"""
    tones, i = (logo.BLACK, logo.SHADE, logo.FACE, logo.LIT), min(int(t), 2)
    return tuple(round(a + (b - a) * (t - i)) for a, b in zip(tones[i], tones[i + 1]))


def skin(w, h):
    """The logo's case with its cut corners, as large as the window and cut in steps like a stone: rich at the rim,
    nearly black behind the panel. RemoteFM1 crops it to fill the window: a tablet (1.43:1) shows x 142..1906 of the
    wide one, a phone on its side (2.16:1) y 143..1089. The corners' cut keeps the bright rim off what RemoteFM1 writes
    (WRITTEN) and the usual windows (4:3, 1.43, 1.52, 16:10, 16:9 and longer) from cutting a star in two.
    The only place free in every window is between two knobs, where a small logo would be in the way: there is none."""
    p = logo.cut_box(0, 0, w, h, 220)
    out, corners = [], logo.grown(p, -RINGS[0][0])
    for width, level in RINGS:
        inner, edge = logo.grown(p, -width), logo.grown(p, -2)
        for i, n in enumerate(logo.normals(p)):
            j, t = (i + 1) % 8, n[0] * logo.LIGHT[0] + n[1] * logo.LIGHT[1]
            out.append(([p[i], p[j], inner[j], inner[i]], tone(level * (1 + .62 * t))))
            if t > 0:                           # an edge towards the light glints
                out.append(([p[i], p[j], edge[j], edge[i]], tone(min(2.9, level * (1.7 + 1.5 * t)))))
        p = inner
    out.append((p, tone(.012)))
    for i, r in ((7, 18), (3, 18), (4, 15)):    # left above, right below, below
        out += logo.star(*corners[i], r, 1.2 * r)
    return logo.png(out, w, h, 3)


# ------------------------------------------------------------------- the rest ---
PANEL = "MASTER SELECT PRESETS ALGO K1 K2 K3 K4 OCT- OCT+ FX SEL ENV LFO EDIT GLO HOME SAVE ARP SEQ PLAY REC".split()
ROLES = "body label bed key hi lo keyText knob mark bezel lcd ink led ledOff".split()      # what the skin colours


def contrast(a, b):
    """of two colours, "#RRGGBB": 1 none .. 21; letters need 4.5"""
    def light(c):
        v = [int(c[i:i + 2], 16) / 255 for i in (1, 3, 5)]
        return sum(k * (x / 12.92 if x <= .04045 else ((x + .055) / 1.055) ** 2.4)
                   for k, x in zip((.2126, .7152, .0722), v))
    lo, hi = sorted((light(a), light(b)))
    return (hi + .05) / (lo + .05)


def up_to_date(name, im):
    """as far as it can be told: the skin is made here, hero.png shows the logo"""
    if name.startswith("skin"):
        return im.tobytes() == Image.open(io.BytesIO(skin(*im.size))).tobytes()
    if name != "hero.png":
        return True
    x, y, w, h = name_box()                     # seen from afar, as Chromium draws an edge a little differently
    far = (i.resize((w // 8, h // 8), Image.BOX)
           for i in (im.crop((x, y, x + w, y + h)), Image.open(IMG / "vellomir.png")))
    return max(most for _, most in ImageChops.difference(*far).getextrema()) < 60


def faults():
    """what has to be made again or put right, a line for each"""
    for name, size in SIZES.items():
        try:
            with Image.open(IMG / name) as im:
                im.load()                       # reads all of it: a file cut short fails here
                if im.size != size or (IMG / name).stat().st_size > MOST:
                    yield f"docs/img/{name}: must be {size[0]} x {size[1]}, at most {MOST} bytes"
                elif not up_to_date(name, im):
                    yield f"docs/img/{name}: an old one, make the pictures again"
        except OSError:
            yield f"docs/img/{name}: missing or broken"
    meta = json.loads((ROOT / "RemoteFM1Metadata.json").read_text())
    labels, s = meta.get("labels"), meta.get("skin", {})
    names = dict(zip(PANEL, (k[2] for k in KNOBS + OCTAVE + BUTTONS)))
    if labels and labels.get("knobs", {}) | labels.get("buttons", {}) != names:
        yield "RemoteFM1Metadata.json: its labels are not the names in the pictures"
    if (s.get("background"), s.get("landscape")) != ("docs/img/skin-tall.png", "docs/img/skin.png"):
        yield "RemoteFM1Metadata.json: the skin's pictures are docs/img/skin-tall.png and docs/img/skin.png"
    theme = s.get("theme", {})
    if set(theme) != set(ROLES):
        yield "RemoteFM1Metadata.json: the skin's theme needs " + " ".join(ROLES)
        return
    for a, b, least in (("label", "body", 4.5), ("keyText", "key", 4.5), ("led", "hi", 4.5), ("hi", "key", 1.8)):
        if contrast(theme[a], theme[b]) < least:    # hi: a button that is on, a key that is held
            yield f"RemoteFM1Metadata.json: the skin's {a} on {b} needs a contrast of {least}"
    for w, h, place in WRITTEN:
        name = "skin.png" if w > h else "skin-tall.png"
        seen = ImageOps.fit(Image.open(io.BytesIO(skin(*SIZES[name]))), (w, h)).crop(place).getcolors(w * h)
        if min(contrast(theme["label"], "#%02X%02X%02X" % c) for _, c in seen) < 4.5:
            yield f"docs/img/{name}: too light to write on in a window of {w} x {h}"


def check():
    bad = list(faults())
    print("\n".join(bad) or "the pictures are up to date, as far as this can tell, and what is on the skin can be read")
    return bool(bad)


def main():
    pngs = sys.argv[1:]
    if pngs == ["--check"]:
        return check()
    if len(pngs) != 3:
        sys.exit(__doc__)
    with ThreadPoolExecutor() as pool:
        made = {"fm1.png": pool.submit(front, pngs[0]), "hero.png": pool.submit(hero, pngs[0]),
                "screens.png": pool.submit(screens, pngs)}
        made |= {name: pool.submit(skin, *SIZES[name]) for name in ("skin.png", "skin-tall.png")}
    for name, data in made.items():
        (IMG / name).write_bytes(data.result())
        print(f"docs/img/{name}  {len(data.result())} B")
    (IMG / "screen.png").write_bytes(Path(pngs[0]).read_bytes())    # the screenshot that app/fm1.toml names
    return check()


if __name__ == "__main__":
    sys.exit(main())
