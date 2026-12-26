#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 clectric.audio
"""The clectric.audio logo as vellomir uses it, simplified, and the lettering of the name "vellomir" (pictures only:
the FM-1's screen never shows letters). Everything is made from the shapes below: straight-edged facets, a light side
and a dark side, in one hue on black.

  tools/logo.py            writes docs/img/logo.svg, logo.png, card.png (RemoteFM1's directory), vellomir.svg and
                           vellomir.png, the same two with nothing behind them (vellomir-transparent), for a page of any
                           colour, and app/logo.h (the splash's shapes)
  tools/logo.py --check    fails when one of them is not what the shapes give

Needs Pillow."""
import io
import math
import sys
from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parent.parent
BLACK = (0, 0, 0)
LIT, FACE, SHADE = (0xFF, 0xC9, 0xA6), (0xEC, 0x78, 0x40), (0x8E, 0x3D, 0x1B)   # one orange: lit, plain, in shade
LIGHT = (-0.55, -0.835)                         # where the light comes from

# the logo, in the units of its original drawing
BOX = (284.5, 230.5, 604.5, 550.5)              # the case, a square: the middle of its frame
FRAME, CUT, RIM = 30, 36, 14                    # the frame's width, its cut corners, the width of its facets
KNOB_R, KNOB_RIM, POINTER = 48, 11, 7
# the knobs: two by two, as far from each other as from the frame, both ways; only a sliver of the fourth shows from
# behind the bolt
KNOB_GAP = (BOX[2] - BOX[0] - FRAME - 4 * KNOB_R) / 3
COL = [BOX[0] + FRAME / 2 + KNOB_GAP + KNOB_R + i * (KNOB_GAP + 2 * KNOB_R) for i in (0, 1)]
ROW = [BOX[1] + FRAME / 2 + KNOB_GAP + KNOB_R + i * (KNOB_GAP + 2 * KNOB_R) for i in (0, 1)]
KNOBS = [(COL[0], ROW[0], 45), (COL[1], ROW[0], -45), (COL[0], ROW[1], 78), (COL[1], ROW[1], 123)]     # centre, where the
                                                # pointer points (degrees; the fourth's is behind the bolt)
BOLT = [(433.0, 574.2), (578.6, 352.1), (685.9, 351.2), (593.5, 474.4), (718.6, 453.8), (469.4, 774.9), (570.2, 554.6)]
BOLT_GROW, BOLT_RIM, BOLT_GAP = 5, 17, 19       # grown by, its facets' width, the black round it
STARS = [(741, 377, 38, 46), (662, 636, 48, 58), (376, 631, 35, 43)]    # centre, half width, half height
WAIST = 0.235                                   # how thick a star's middle is


def tone(n):
    """the colour of a facet whose outward normal is n"""
    t = n[0] * LIGHT[0] + n[1] * LIGHT[1]
    to = LIT if t > 0 else SHADE
    return tuple(int(f + (o - f) * abs(t) + 0.5) for f, o in zip(FACE, to))


def normals(p):
    s = 1 if sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(p, p[1:] + p[:1])) > 0 else -1
    out = []
    for a, b in zip(p, p[1:] + p[:1]):
        dx, dy = b[0] - a[0], b[1] - a[1]
        d = math.hypot(dx, dy)
        out.append((s * dy / d, -s * dx / d))
    return out


def grown(p, d):
    """the outline p moved out by d (in: d < 0), its corners kept sharp"""
    n, out = normals(p), []
    for i, q in enumerate(p):
        a, b = n[i - 1], n[i]
        mx, my = a[0] + b[0], a[1] + b[1]
        m = math.hypot(mx, my)
        c = (mx * a[0] + my * a[1]) / m
        out.append((q[0] + mx / m * d / c, q[1] + my / m * d / c))
    return out


def cut_box(x0, y0, x1, y1, c):
    return [(x0 + c, y0), (x1 - c, y0), (x1, y0 + c), (x1, y1 - c), (x1 - c, y1), (x0 + c, y1), (x0, y1 - c), (x0, y0 + c)]


def bevel(p, d, hole=False):
    """p's facets, d wide (inside it; a hole's outside it), then its face: [(outline, colour)]"""
    q, n, k = grown(p, d if hole else -d), normals(p), len(p)
    out = [] if hole else [(p, FACE)]
    for i in range(k):
        j = (i + 1) % k
        out.append(([p[i], p[j], q[j], q[i]], tone((-n[i][0], -n[i][1]) if hole else n[i])))
    return out + ([(p, BLACK)] if hole else [])


def star(x, y, w, h):
    tip = [(0, -h), (w, 0), (0, h), (-w, 0)]
    out = []
    for q in range(4):
        a, b = tip[q], tip[(q + 1) % 4]
        c = ((a[0] + b[0]) * WAIST, (a[1] + b[1]) * WAIST)
        for t, deg, s in ((a, 22, 1), (b, 68, -1)):
            r = math.radians(-90 + 90 * q + deg)
            out.append(([(x, y), (x + t[0], y + t[1]), (x + c[0], y + c[1])], tone((s * math.cos(r), s * math.sin(r)))))
    return out


def knob(x, y, deg, n=48):
    out = []
    for i in range(n):
        a, b = 2 * math.pi * i / n, 2 * math.pi * (i + 1) / n
        m = (a + b) / 2
        out.append(([(x, y), (x + KNOB_R * math.cos(a), y + KNOB_R * math.sin(a)),
                     (x + KNOB_R * math.cos(b), y + KNOB_R * math.sin(b))], tone((math.cos(m), math.sin(m)))))
    r = KNOB_R - KNOB_RIM
    out.append(([(x + r * math.cos(2 * math.pi * i / n), y + r * math.sin(2 * math.pi * i / n)) for i in range(n)], FACE))
    s, c, w = math.sin(math.radians(deg)), -math.cos(math.radians(deg)), POINTER
    a, b = (x + s * 2, y + c * 2), (x + s * (KNOB_R + 4), y + c * (KNOB_R + 4))
    back = [(a[0] + w * math.cos(t), a[1] + w * math.sin(t))
            for t in (math.atan2(c, s) + math.pi / 2 + math.pi * i / 8 for i in range(9))]
    out.append(([(b[0] + c * w, b[1] - s * w), (b[0] - c * w, b[1] + s * w)] + back, BLACK))
    return out


def case():
    x0, y0, x1, y1 = BOX
    h, d = FRAME / 2, FRAME * 0.29
    return bevel(cut_box(x0 - h, y0 - h, x1 + h, y1 + h, CUT + d), RIM) + \
        [(cut_box(x0 + h, y0 + h, x1 - h, y1 - h, CUT - d), BLACK)]


def bolt():
    b = grown(BOLT, BOLT_GROW)
    return [(grown(b, BOLT_GAP), BLACK)] + bevel(b, BOLT_RIM)


def logo():
    return case() + [f for k in KNOBS for f in knob(*k)] + bolt() + [f for s in STARS for f in star(*s)]


# the lettering: x-height 100, stems 31, cut corners: width, outlines, holes
LETTERS = {
    "v": (104, [[(0, 0), (34, 0), (52, 58), (70, 0), (104, 0), (70, 100), (34, 100)]], []),
    "e": (88, [[(18, 0), (70, 0), (88, 18), (88, 60), (31, 60), (31, 78), (88, 78), (88, 88), (76, 100), (18, 100), (0, 82),
                (0, 18)]], [[(31, 23), (58, 23), (58, 39), (31, 39)]]),
    "l": (46, [[(10, -50), (31, -50), (31, 77), (46, 77), (46, 100), (14, 100), (0, 86), (0, -40)]], []),
    "o": (94, [[(20, 0), (74, 0), (94, 20), (94, 80), (74, 100), (20, 100), (0, 80), (0, 20)]],
          [[(37, 25), (57, 25), (63, 31), (63, 69), (57, 75), (37, 75), (31, 69), (31, 31)]]),
    "m": (141, [[(0, 0), (123, 0), (141, 18), (141, 100), (110, 100), (110, 33), (102, 25), (86, 25), (86, 100), (55, 100),
                 (55, 33), (47, 25), (31, 25), (31, 100), (0, 100)]], []),
    "i": (31, [[(0, 0), (31, 0), (31, 100), (0, 100)]], []),
    "r": (66, [[(0, 0), (52, 0), (66, 14), (66, 34), (42, 34), (31, 45), (31, 100), (0, 100)]], []),
}
GAP, LETTER_RIM = 13, 8


def lettering(text="vellomir"):
    """the name's facets, its x-height 100 from y 0 down, and its width"""
    out, x = [], 0
    for ch in text:
        w, outer, holes = LETTERS[ch]
        part = [f for p in outer for f in bevel(p, LETTER_RIM)] + [f for p in holes for f in bevel(p, LETTER_RIM, True)]
        if ch == "i":
            part += star(15.5, -30, 24, 28)     # its dot: one of the logo's stars
        out += [([(x + a, b) for a, b in p], c) for p, c in part]
        x += w + GAP - (6 if ch == "v" else 0)
    return out, x - GAP


def placed(facets, k, dx, dy):
    return [([(dx + k * x, dy + k * y) for x, y in p], c) for p, c in facets]


def bounds(facets):
    p = [q for outline, c in facets if c != BLACK for q in outline]
    return min(x for x, _ in p), min(y for _, y in p), max(x for x, _ in p), max(y for _, y in p)


def middle(size, fill):
    """how the logo goes into the middle of a square: how much larger, moved by"""
    x0, y0, x1, y1 = bounds(logo())
    k = fill * size / max(x1 - x0, y1 - y0)
    return k, size / 2 - k * (x0 + x1) / 2, size / 2 - k * (y0 + y1) / 2


def icon(size, fill=0.88):
    """the logo in the middle of a square"""
    return placed(logo(), *middle(size, fill))


def lockup(h=420):
    """the name with the logo close after it, the foot of its case just under the word: facets and the picture's size"""
    k = h / 700
    word, w = lettering()
    lw = 1.72 * k
    x0, y0, x1, y1 = bounds(logo())
    top, after = h / 2 - k * (y0 + y1) / 2, 60 * k + w * lw + 30 * k
    foot = top + k * (BOX[3] + FRAME / 2 - RIM)
    return placed(word, lw, 60 * k, foot - 100 * lw) + placed(logo(), k, after - k * x0, top), \
        (int(after + k * (x1 - x0) + 45 * k), h)


def png(facets, w, h, over=6, clear=False):
    """the facets on black; or clear, on nothing, and then what is black in them is a hole"""
    black = (0, 0, 0, 0) if clear else BLACK
    im = Image.new("RGBA" if clear else "RGB", (w * over, h * over), black)
    d = ImageDraw.Draw(im)
    for p, c in facets:
        d.polygon([(x * over, y * over) for x, y in p], fill=black if c == BLACK else c)
    im = im.resize((w, h), Image.LANCZOS)
    b = io.BytesIO()
    im.save(b, "PNG", optimize=True)
    return b.getvalue()


def path(p):
    return "M" + "L".join(f"{x:.2f} {y:.2f}" for x, y in p) + "Z"


def paths(facets):
    return "\n".join('<path d="%s" fill="#%02X%02X%02X"/>' % (path(p), *c) for p, c in facets)


def cut_out(facets, w, h):
    """the facets with nothing behind them: a black shape is not painted, but cut out of all that was painted before it"""
    runs, black = [[]], []                      # what is painted before the first black shape, before the second, ...
    for p, c in facets:
        if c == BLACK:
            black.append((p, FACE))
            runs.append([])
        else:
            runs[-1].append((p, c))
    out = [f'<clipPath id="cut{i}"><path d="M0 0H{w}V{h}H0Z{path(p)}" clip-rule="evenodd"/></clipPath>'
           for i, (p, _) in enumerate(black)]
    for i, run in enumerate(runs):
        if run:
            x0, y0, x1, y1 = bounds(run)
            at = {j: bounds([black[j]]) for j in range(i, len(black))}
            cut = [j for j, (a, b, c, d) in at.items() if a < x1 and c > x0 and b < y1 and d > y0]
            out += [f'<g clip-path="url(#cut{j})">' for j in cut] + [paths(run)] + ["</g>"] * len(cut)
    return "\n".join(out)


def svg(facets, w, h, title, clear=False):
    """the facets on black; or clear, on nothing"""
    body = cut_out(facets, w, h) if clear else f'<rect width="{w}" height="{h}" fill="#000"/>\n{paths(facets)}'
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" role="img" aria-label="{title}">\n'
            f'{body}\n</svg>\n').encode()


def level(c):
    """a colour as light on the screen (app/scene.c): 0 black, 110 in shade, 175 plain, 232 lit"""
    if c == BLACK:
        return 0
    if c[2] >= FACE[2]:
        return round(175 + 57 * (c[2] - FACE[2]) / (LIT[2] - FACE[2]))
    return round(175 - 65 * (FACE[0] - c[0]) / (FACE[0] - SHADE[0]))


def header(size=240, tall=200):
    """app/logo.h: the logo for the FM-1's screen, which draws it at boot and moves its parts"""
    k, dx, dy = middle(size, tall / size)
    corners, facets = [], []
    for part, shape in enumerate([case(), bolt()] + [star(*s) for s in STARS]):
        for outline, c in placed(shape, k, dx, dy):
            outline = [(round(16 * x), round(16 * y)) for x, y in outline]
            corners += [f"{{{x}, {y}}}" for x, y in outline]
            rows = min(y for _, y in outline) // 16, min(max(y for _, y in outline) // 16, size - 1)
            facets.append(f"{{{len(outline)}, {level(c)}, {part}, {rows[0]}, {rows[1]}}}")
    knobs = [f"{{{round(16 * (dx + k * x))}, {round(16 * (dy + k * y))}, {deg / 360 - 0.25:.4f}f}}"
             for x, y, deg in KNOBS]
    r, rim, pointer = (round(16 * k * n) for n in (KNOB_R, KNOB_RIM, POINTER))

    def table(items):
        rows = ["   "]
        for i in items:
            if len(rows[-1]) + len(i) > 117:
                rows.append("   ")
            rows[-1] += f" {i},"
        return "\n".join(rows)
    return f"""/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clectric.audio */
/* The logo as the screen shows it at boot. Made by tools/logo.py from the shapes in it: change them there, not here.
 * Places in 1/16 pixel from the screen's upper left corner; light as scene.c has it: 0 black, 110 in shade, 175 plain,
 * 232 lit. */
#pragma once
#include <stdint.h>

/* the facets' corners, one facet after the other */
static const int16_t LOGO_CORNER[][2] = {{
{table(corners)}
}};
/* the facets in the order they are painted: how many corners; light; part: 0 the case, 1 the bolt and the black round
 * it, 2.. the stars; the first and the last row of pixels */
static const struct {{ uint8_t corners, light, part, y0, y1; }} LOGO_FACET[] = {{
{table(facets)}
}};
/* the knobs, painted after the case and before the bolt, which hides the fourth but for a sliver: the middle; where the
 * pointer points (turns, 0 to the right, clockwise) */
static const struct {{ int16_t x, y; float at; }} LOGO_KNOB[] = {{
{table(knobs)}
}};
/* a knob's radius, its rim's width, half its pointer's width */
enum {{ LOGO_KNOB_R = {r}, LOGO_KNOB_RIM = {rim}, LOGO_KNOB_POINTER = {pointer} }};
#define LOGO_LIGHT_X ({LIGHT[0]}f)          /* where the light comes from */
#define LOGO_LIGHT_Y ({LIGHT[1]}f)
""".encode()


def files():
    lock, size = lockup()
    big = [([(2 * x, 2 * y) for x, y in p], c) for p, c in lock]
    return {
        "docs/img/logo.svg": svg(icon(512), 512, 512, "clectric.audio"),
        "docs/img/logo.png": png(icon(1024), 1024, 1024, 4),
        "docs/img/card.png": png(icon(512), 512, 512),
        "docs/img/vellomir.svg": svg(lock, *size, "vellomir, by clectric.audio"),
        "docs/img/vellomir.png": png(big, 2 * size[0], 2 * size[1], 3),
        "docs/img/vellomir-transparent.svg": svg(lock, *size, "vellomir, by clectric.audio", clear=True),
        "docs/img/vellomir-transparent.png": png(big, 2 * size[0], 2 * size[1], 3, clear=True),
        "app/logo.h": header(),
    }


def main():
    bad = 0
    for name, data in files().items():
        f = ROOT / name
        if "--check" in sys.argv:
            if not f.exists() or f.read_bytes() != data:
                print(f"{name}: not what tools/logo.py makes")
                bad = 1
        else:
            f.parent.mkdir(parents=True, exist_ok=True)
            f.write_bytes(data)
            print(f"{name}  {len(data)} B")
    return bad


if __name__ == "__main__":
    sys.exit(main())
