#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 clectric.audio
"""The screen, as the host simulator shows it: calm light in one hue, a shape of its own for every control, and never
anything that looks like writing.
    python3 tests/scene_test.py HOST_SIMULATOR OUT_DIR

  the logo     there in the first picture as tools/logo.py draws it, its fourth knob behind the bolt; gone after
               3.5 s, or as soon as a control is used
  the places   a minute of each, stopped and playing: 3 to 14 % bright, no jump by itself and nothing that jumps out;
               each looks like no other; from one to another the new one is there after 0.3 s, the old one gone after
               1.5 s; what is off or was not played is not shown, what is turned down is dimmer
  the controls every setting (app/settings.h) and button in each place: no flash, a shape at once and like no other's,
               on unlike off; 4 s after the last touch the picture is as if nothing had been touched
  in a hurry   all of them, the keys and the places in quick succession, in any order: no flash, one shape at a time
  all of it    only the one hue, and no small signs side by side in a row, as writing has them
  the lights   as README.md has them: what is on is lit, the keys that fit glow; left alone, they go down, and no key
               glimmers for a note that nobody hears

OUT_DIR gets sheets to look at: places.png, controls.png, and what failed. Needs Pillow (10.1 or later); a minute or
two on four cores."""
import array
import os
import random
import re
import select
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont, ImageStat

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import logo                                             # noqa: E402  (the approved drawing)

SIZE = 240
STEP = 32                                               # ms from one picture to the next: the screen makes 30 a second
DARK, BRIGHT = 3.0, 14.0                                # per cent of full: how bright a place is
JUMP, FLASH = 0.5, 1.5                                  # per cent from one picture to the next: by itself, and touched
POP = 9.0                                               # the same for any 8 x 8 pixels, by itself
# the controls whose shapes are dots or keys side by side: a seed head, twelve places, a row of keys, steps, a dot that
# repeats, dots that hop, fall on a line or leave a ring, specks
ROWS = "NOTES ROOT KEYS_LEVEL OCTAVE PULSE SWING SNAP MIDI_NOTES MIDI_CLOCK DUST DUST_LEVEL".split()
failed = []
colours = set()


def check(ok, what):
    if not ok:
        failed.append(what)
    print(("  ok   " if ok else "  FAIL ") + what)


# ------------------------------------------------------------------- films ---
def film(name, script):
    """runs the script; each line "picture" in it is one -> the pictures, as they come"""
    d = OUT / name
    d.mkdir(parents=True, exist_ok=True)
    pipe = d / "pipe"
    pipe.unlink(missing_ok=True)
    os.mkfifo(pipe)
    lines = ["fbdump pipe" if line == "picture" else line for line in script]
    (d / "script.txt").write_text("\n".join(lines) + "\n")
    fd = os.open(pipe, os.O_RDWR)                       # (both ways: it stays open from one picture to the next)
    with open(d / "log.txt", "w") as log:
        run = subprocess.Popen([HOST, str(d / "script.txt"), str(d)], stdout=log, stderr=log)
        for _ in range(script.count("picture")):
            data = b""
            while len(data) < 2 * SIZE * SIZE:
                if select.select([fd], [], [], 1)[0]:
                    data += os.read(fd, 2 * SIZE * SIZE - len(data))
                elif run.poll() is not None:
                    raise SystemExit(f"{name}: the simulator stopped\n{(d / 'log.txt').read_text()[-2000:]}")
            px = array.array("H", data)
            px.byteswap()
            im = Image.frombytes("RGB", (SIZE, SIZE), px.tobytes(), "raw", "BGR;16")
            colours.update(c for _, c in im.getcolors(SIZE * SIZE))
            yield im
    os.close(fd)
    pipe.unlink()
    if run.wait():
        raise SystemExit(f"{name}: the simulator failed\n{(d / 'log.txt').read_text()[-2000:]}")


def running(ms, *first):
    """these lines, and so long, with a picture every STEP (as often as the screen has a new one; not less often while
    the lines run, which take a little time themselves)"""
    out, some = [], [f"wait {STEP}", "picture"]
    for line in first:
        if line.startswith("wait"):
            out += some * (int(line[5:]) // STEP)
        else:
            out += [line, "picture", f"wait {STEP // 2}", "picture"]
    return out + some * (ms // STEP)


def playing(e, *then):
    """in place e, it plays, and these lines"""
    return ["wait 5000", *([f"turn PRESET {e}"] if e else []), "wait 3000", "tap PLAY", *then]


def grey(im):
    return im.convert("L")


def bright(im, where=None):
    """per cent of full"""
    return ImageStat.Stat(grey(im), where).mean[0] / 2.55


def largest_step(light):
    return max(abs(a - b) for a, b in zip(light, light[1:]))


def apart(a, b):
    """how far two pictures are from each other: 0 the same .. 1"""
    return bright(ImageChops.difference(a, b)) / (bright(a) + bright(b))


def lines(im, r=10):
    """what is brighter than the wide soft light round it"""
    return ImageChops.subtract(grey(im), grey(im).filter(ImageFilter.BoxBlur(r)))


def mean(some):
    """many grey pictures in one"""
    each = Image.frombytes("L", (SIZE * SIZE, len(some)), b"".join(im.tobytes() for im in some))
    return Image.frombytes("L", (SIZE, SIZE), each.resize((SIZE * SIZE, 1), Image.BOX).tobytes())


# ----------------------------------------------------------------- writing ---
def row_of_signs(im):
    """What a simple reader of writing looks for: small shapes, each on its own, side by side on one line and about
    equally high -> how many are in the longest such row"""
    light = lines(im, 14)
    return max(row_in(*(light.point(lambda v: 255 * (v > least)).tobytes() for least in (level // 2, level)))
               for level in (14, 24, 40, 60, 90))


def row_in(seen, clear):
    """seen: where there is light; clear: where there is so much that the shape it belongs to counts"""
    boxes, above = [], []
    for y in range(SIZE):                               # the shapes: runs of light joined to those they touch above
        runs = []
        for m in re.finditer(b"\xff+", seen[y * SIZE:(y + 1) * SIZE]):
            x0, x1 = m.span()
            box = [x0, y, x1, y + 1, b"\xff" in clear[y * SIZE + x0:y * SIZE + x1]]
            for u0, u1, other in above:
                if u0 <= x1 and u1 >= x0:
                    while len(other) == 1:              # (it has become part of another one)
                        other = other[0]
                    if other is not box:
                        box[:] = [f(p, q) for f, p, q in zip((min, min, max, max, max), box, other)]
                        other[:] = [box]
            runs.append((x0, x1, box))
            boxes.append(box)
        above = runs
    signs = sorted(b[:4] for b in boxes if len(b) == 5 and b[4])
    signs = [b for b in signs if 6 <= b[3] - b[1] <= 60 and b[2] - b[0] <= 1.6 * (b[3] - b[1])]
    rows = []                                           # the longest row that ends with each: how many, how many wide
    for i, (x0, y0, x1, y1) in enumerate(signs):
        rows.append((0, 0))
        for j, (u0, v0, u1, v1) in enumerate(signs[:i]):
            low, high = sorted((y1 - y0, v1 - v0))
            on_line = min(abs(y1 - v1), abs(y0 - v0)) <= 1 + 0.1 * high     # (their feet or their heads)
            if high <= 1.6 * low and on_line and -1 <= x0 - u1 <= 0.5 * high:
                rows[i] = max(rows[i], rows[j])
        rows[i] = rows[i][0] + 1, rows[i][1] + (3 * (x1 - x0) >= y1 - y0)
    return max((n for n, wide in rows if wide > 1), default=0)       # (thin upright lines alone are no letters)


def letters():
    """the reader reads: words in the screen's own light are found, large and small -> what it misses"""
    missed = []
    for text in ("PLACE 2", "vellomir", "120", "TONE"):
        for size in (11, 13, 16, 26, 40):
            for light in (logo.FACE, logo.SHADE):
                im = Image.new("RGB", (SIZE, SIZE), (30, 12, 5))
                ImageDraw.Draw(im).text((20, 90), text, fill=light, font=ImageFont.load_default(size))
                if row_of_signs(im) < 3:
                    missed.append(f"{text!r} {size} high")
    return missed


# ---------------------------------------------------------------- the logo ---
def the_logo():
    k = logo.middle(SIZE, 200 / SIZE)

    def drawn(facets, colour=None):                     # what these facets cover, or the facets themselves
        over = 4
        im = Image.new("RGB", (SIZE * over, SIZE * over))
        for p, c in logo.placed(facets, *k):
            ImageDraw.Draw(im).polygon([(x * over, y * over) for x, y in p], fill=colour or c)
        return im.resize((SIZE, SIZE), Image.BOX)

    def only(facets, but):                              # the pixels these cover wholly, and those not at all
        white = (255, 255, 255)
        whole = ImageChops.subtract(grey(drawn(facets, white)), grey(drawn(but, white)))
        return whole.point(lambda v: 255 * (v > 250)).filter(ImageFilter.MinFilter(3))

    want = drawn(logo.logo())
    bolt = logo.grown(logo.BOLT, logo.BOLT_GROW)
    face, gap = ([(logo.grown(bolt, by), None)] for by in (-logo.BOLT_RIM, logo.BOLT_GAP))
    fourth = logo.knob(*logo.KNOBS[3])[:-1]
    sliver, hidden = only(fourth, gap), ImageChops.darker(only(fourth, []), only(face, []))
    case = only(logo.case()[:1], logo.case()[-1:] + gap)
    assert sliver.histogram()[255] > 50 and hidden.histogram()[255] > 100, "another logo: see to the fourth knob here"

    first = list(film("boot", ["picture", *running(4600)]))
    subprocess.run([HOST, "/dev/stdin", str(OUT)], input="splashshot splash.png\n", text=True,
                   stdout=subprocess.DEVNULL, check=True)
    splash = Image.open(OUT / "splash.png").convert("RGB")
    at = {ms: first[ms // STEP] for ms in range(0, 4500, 100)}
    off = 100 * apart(splash, want)
    check(off < 5, f"the logo is up at once, as tools/logo.py draws it ({off:.1f} % off)")
    stands = [im for ms, im in at.items() if ms <= 1900]
    check(max(apart(im, want) for im in stands) < 0.12, "it stands for two seconds")
    check(apart(at[400], at[1900]) > 0.004, "it moves a little")
    plain = bright(Image.new("RGB", (9, 9), logo.FACE))
    seen = [bright(im, sliver) for im in [splash, *stands]]
    check(min(seen) > 0.9 * bright(want, sliver), f"its fourth knob shows from behind the bolt ({min(seen):.0f} %)")
    seen = [ImageStat.Stat(grey(im), hidden).extrema[0][0] / 2.55 for im in [splash, *stands]]
    check(min(seen) > plain - 3, f"and is never in front of it (nothing there darker than {min(seen):.0f} %)")
    left = max(bright(at[ms], case) for ms in (3500, 3900, 4400)) / bright(want, case)
    step = largest_step([bright(im) for im in first])
    check(left < 0.2 and step <= FLASH, f"gone after 3.5 s ({100 * left:.0f} % of its light), without a flash (at most "
                                        f"{step:.1f} % a picture)")
    for what, use in (("a knob", ["midi B0 11 40"]), ("a layer", ["press FX", "release FX"]),
                      ("another place", ["midi B0 14 40"]), ("NEW", ["press SEQ", "release SEQ"])):
        cut = list(film(f"boot-{what.split()[-1]}", ["wait 1000", "picture", *running(1000, *use)]))
        left = bright(cut[-1], case) / bright(want, case)
        step = largest_step([bright(im) for im in cut])
        check(left < 0.25 and step <= FLASH, f"{what} cuts it short: a second later {100 * left:.0f} % of its light is "
                                             f"left; at most {step:.1f} % a picture")


# -------------------------------------------------------------- the places ---
def place(e):
    """a minute stopped, a minute playing -> (brightness of every picture, a picture a second, how much 8 x 8 pixels
    changed at most from each picture to the next) of each"""
    script = ["wait 5000", *([f"turn PRESET {e}"] if e else []), "wait 5000", *running(60000), "tap PLAY", "wait 5000",
              *running(60000)]
    light, some, pops, last = [], [], [], None
    for i, im in enumerate(film(f"place{e + 1}", script)):
        light.append(bright(im))
        if i % 31 == 0:
            some.append(im)
        small = grey(im).resize((SIZE // 8, SIZE // 8), Image.BOX)
        pops.append(ImageChops.difference(small, last or small).getextrema()[1] / 2.55)
        last = small
    n, m = len(light) // 2, len(some) // 2
    return (light[:n], some[:m], pops[:n]), (light[n:], some[m:], pops[n + 1:])


def change(e):
    """from this place to a neighbour while it plays -> which one; the pictures 0.3 s and 1.5 s later"""
    to = e + 1 if e < 2 else 1
    return to, list(film(f"change{e + 1}", playing(e, "wait 9000", f"turn PRESET {to - e}", "wait 300", "picture",
                                                   "wait 1200", "picture")))


def drawn(im):
    """what is drawn, without the haze: that is much the same in all places"""
    return lines(im, 20).filter(ImageFilter.BoxBlur(3))


def the_places(films, changes):
    sheet = Image.new("RGB", (6 * SIZE, 3 * SIZE))
    for e, both in enumerate(films):
        for (light, some, pops), what in zip(both, ("stopped", "playing")):
            name = f"place {e + 1}, {what}"
            step = largest_step(light)
            check(DARK <= min(light) and max(light) <= BRIGHT, f"{name}: {min(light):.1f} to {max(light):.1f} % bright")
            check(step <= JUMP and max(pops) <= POP, f"{name}: at most {step:.2f} % from a picture to the next, and "
                                                     f"{max(pops):.1f} % in any small part of it")
            row = [row_of_signs(im) > 2 for im in some]         # (writing stays; lights that happen to meet are gone
            read = [im for im, a, b in zip(some, row, row[1:]) if a and b]                          # a second later)
            check(not read, f"{name}: nothing like writing" + (f": {len(read)} pictures" if read else ""))
            for im in read[:1]:
                im.save(OUT / f"like-writing-{e + 1}-{what}.png")
        for i, (what, at) in enumerate(((0, 5), (0, 30), (0, 58), (1, 5), (1, 30), (1, 58))):
            sheet.paste(both[what][1][at], (i * SIZE, e * SIZE))
    sheet.save(OUT / "places.png")
    for k, what in enumerate(("stopped", "playing")):
        some = [[drawn(im) for im in both[k][1]] for both in films]
        looks = [mean(its[:len(its) // 2]) for its in some]
        for e, its in enumerate(some):
            off = [[100 * apart(im, look) for look in looks] for im in its[len(its) // 2:]]
            own, other = max(o[e] for o in off), min(o[i] for o in off for i in range(3) if i != e)
            check(other > 30 and all(o[i] > 1.1 * o[e] for o in off for i in range(3) if i != e),
                  f"place {e + 1}, {what}: like itself ({own:.0f} % off at most), like no other ({other:.0f} % at "
                  "least)")
    for e, (to, both) in enumerate(changes):            # (looks: how they look playing)
        for im, much, what in zip(both, (1.0, 1.3), ("the new one is there after 0.3", "the old one gone after 1.5")):
            old, new = (100 * apart(drawn(im), looks[i]) for i in (e, to))
            check(old > much * new, f"from place {e + 1} to {to + 1}: {what} s ({old:.0f} % off the old one's look, "
                                    f"{new:.0f} % off the new one's)")


def truth():
    """place 3, where only the loops and the player make rings at its sides now -> how much of the sides is lines, per
    cent: with the loops, without them; and of the left one while a key at the right is held and repeats"""
    left, right = (Image.new("L", (SIZE, SIZE)) for _ in "lr")
    ImageDraw.Draw(left).rectangle((0, 100, 48, 239), fill=255)
    ImageDraw.Draw(right).rectangle((192, 100, 239, 239), fill=255)

    def most(name, where, *script):
        script = ["wait 5000", "turn PRESET 2", "midi B0 6A 00", "midi B0 6B 00", *script]         # (no VOICE, no DUST)
        return max(bright(lines(im).point(lambda v: 255 * (v > 10)), side)           # (10: more than its grain)
                   for im in film(f"truth-{name}", script) for side in where)
    some = ["wait 250", "picture"] * 80
    return (most("loops", (left, right), "tap PLAY", "wait 9000", *some),
            most("none", (left, right), "midi B0 69 00", "tap PLAY", "wait 9000", *some),
            most("key", (left,), "midi B0 74 7F", "wait 4000", "key 24 down 110", *some[:32]))


def turned_down(e, what):
    """the BEAT (0), the LOOPS (3) or the player's keys (6) alone in place e -> how much of their light is left with
    their level at 10 and at 24 of 100 (they come with 70)"""
    key = ["key 9 down 90", "wait 300", "key 9 up"] if what == 6 else []
    some = [*[f"midi B0 {0x66 + n:02X} 00" for n in range(6) if n != what], "wait 9000",
            *[*key, *["wait 250", "picture"] * 10] * 6]
    left = [0.0] * 3
    for none, *each in zip(*(film(f"level{e + 1}-{what}-{v}", playing(e, f"midi B0 {0x6C + what:02X} {v:02X}", *some))
                             for v in (0, 13, 30, 89))):
        left = [s + bright(ImageChops.difference(none, im)) for s, im in zip(left, each)]
    return [s / max(left[2], 1e-9) for s in left[:2]]


# ------------------------------------------------------------ the controls ---
def uses():
    """every control: (name, what else may look like it, its script), in an order in which each has something to do"""
    def cc(n, v):
        return [f"midi B0 {int(n):02X} {v:02X}"]
    text = (ROOT / "app" / "settings.h").read_text()
    table = re.findall(r"\[S_(\w+)\] = \{\s*(-?\w+)[^,]*,\s*(-?\w+)[^,]*,\s*-?\w+\s*,\s*(\d+)\s*,", text)
    assert len(table) > 25, "app/settings.h does not look as it did"
    for name, lo, hi, n in table:
        family = name.removesuffix("_LEVEL")
        if name == "ENV" or n == "0":                   # (the picture itself changes; Bluetooth has its button)
            continue
        if (lo, hi) == ("0", "1"):
            yield f"{name} off", family, cc(n, 0)
            yield f"{name} on", family, cc(n, 127)
        else:
            yield f"{name} least", family, cc(n, 0)
            yield f"{name} most", family, cc(n, 127)
            yield f"{name} middle", family, cc(n, 60)
    for b, name in zip("FX SEL ENV LFO EDIT GLO".split(), "BEAT BASS PAD LOOPS VOICE DUST".split()):
        yield f"{name} button, off", name, [f"press {b}", f"release {b}"]
        yield f"{name} button, on", name, [f"press {b}", f"release {b}"]
    held = ["press REC", "wait 1600", "release REC"]
    look = ["press HOME", "press REC", "release REC", "release HOME"]
    yield "volume most", "volume", ["master 4000"]
    yield "volume least", "volume", ["master 300"]
    yield "volume middle", "volume", ["master 2500"]
    yield "looking", "looking", look
    yield "linked", "linked", look                      # (it finds the simulator's own device in half a second)
    yield "BLUETOOTH off", "BLUETOOTH", held
    yield "BLUETOOTH on", "BLUETOOTH", held
    yield "stop or play", "stop or play", ["press PLAY", "release PLAY"]     # (stop, where it plays)
    yield "play or stop", "play or stop", ["press PLAY", "release PLAY"]
    yield "saved", "saved", ["press SAVE", "release SAVE"]
    yield "not saved", "not saved", ["flash_fail 1", "press SAVE", "release SAVE"]
    yield "NEW", "", ["press SEQ", "release SEQ"]       # (no shape: the picture itself bursts, gathers, melts)
    yield "HOME", "", ["press HOME", "release HOME"]
    yield "another place", "", ["turn PRESET 1"]
    yield "and back", "", ["turn PRESET -1"]


def controls(e):
    """every control used in this place while it plays -> [(name, brightness of every picture, how many of them belong
    to the use, a few pictures)]"""
    all_uses = [(name, running(5000, *use)) for name, _, use in uses()]
    pictures = film(f"controls{e + 1}", playing(e, "wait 9000", "picture", *(line for _, u in all_uses for line in u)))
    out, last = [], bright(next(pictures))
    for name, use in all_uses:
        n = use.count("picture")
        first, some, light = n - 5000 // STEP, [], [last]
        for i in range(n):
            im = next(pictures)
            light.append(bright(im))
            if i - first in (3, 12, 30):
                some.append(im)
        out.append((name, light, first, some))
        last = light[-1]
    for _ in pictures:
        pass
    return out


def chord(keys, hard):
    return [f"key {k} down {hard}" for k in keys]


def keys(e):
    """one key to ten at once, soft and hard, at the darkest and the lightest TONE -> the largest steps"""
    chance, steps = random.Random(e), []
    script, names = [], []
    for tone in (0, 127):
        script += [f"midi B0 11 {tone:02X}", "wait 4000", "picture"]
        names += [None]
        for many, hard in ((1, 127), (2, 127), (4, 60), (4, 127), (10, 127)):
            some = chance.sample(range(27), many)
            part = [*running(600, *chord(some, hard)), *running(1500, *(f"key {k} up" for k in some))]
            script += part
            names += [f"{many} at {hard}, TONE {tone}"] * part.count("picture")
    light = [bright(im) for im in film(f"keys{e + 1}", playing(e, "wait 5000", *script))]
    for name in dict.fromkeys(n for n in names if n):
        first = names.index(name)
        steps.append((largest_step(light[first - 1:first + names.count(name)]), name))
    return max(steps)


def in_a_hurry(e):
    """everything a player can do, in any order, one thing 50 ms to 1.5 s after the other, for a minute -> the largest
    steps from a picture to the next, and what was done last"""
    chance = random.Random(10 + e)
    every = [use for _, _, use in uses()]
    again = [[*use, "wait 256", *use] for use in every if use[0] in ("press SEQ", "press HOME", "press PLAY")]
    after = [["master 4000", f"wait {ms}", *use]        # (the largest shape, and at once or soon another)
             for ms, use in ((192, ["midi B0 75 7F"]), (608, ["press FX", "release FX"]), (1504, ["midi B0 13 00"]))]
    script, names = [], []
    while script.count("picture") < 60000 // STEP:
        kind = chance.random()
        if kind < 0.15:
            some = chance.sample(range(27), chance.randint(1, 6))
            what = [*chord(some, chance.randint(40, 127)), "wait 160", *(f"key {k} up" for k in some)]
        elif kind < 0.25:                               # (another place, and back or on to the third)
            what = [f"midi B0 14 {chance.choice((0, 64, 127)):02X}"]
        else:
            what = chance.choice(after if kind < 0.35 else again if kind < 0.45 else every)
        part = running(chance.randint(48, 1500), *what)
        script += part
        names += [" ".join(what)] * part.count("picture")
    light = [bright(im) for im in film(f"hurry{e + 1}", playing(e, "wait 9000", "picture", *script))]
    return sorted(((abs(a - b), name) for a, b, name in zip(light, light[1:], names)), reverse=True)[:3], max(light)


def one_at_a_time():
    """another control is used while a shape stands, or while it melts -> how much of the old one's lines is left after
    two pictures"""
    left = []
    for old, use, new, then in (("volume", ["master 4000"], "KEEP", ["midi B0 75 7F"]),
                                ("DRIFT", ["midi B0 16 7F"], "OCTAVE", ["midi B0 73 00"]),
                                ("WEAR", ["midi B0 13 00"], "BASS", ["midi B0 67 7F"])):
        for ms in (608, 1696):
            name = f"{old} {ms} ms before {new}"
            both, alone = (list(film(f"{'after' if first else 'alone'}-{old}-{ms}", [
                "wait 60000", *first, "wait 608", "picture", f"wait {ms - 608}", *then, "wait 66", "picture"]))
                for first in (use, ["wait 64"]))
            stood, now, new_lines = (lines(im) for im in (both[0], both[1], alone[1]))
            mask = ImageChops.subtract(stood.point(lambda v: 255 * (v > 40)),
                                       new_lines.filter(ImageFilter.MaxFilter(5)).point(lambda v: 255 * (v > 6)))
            assert mask.histogram()[255] > 60, name
            left.append((bright(now, mask) / bright(stood, mask), name))
    return sorted(left, reverse=True)


def the_hurry(played, hurried, left):
    for e, (step, name) in enumerate(played):
        check(step <= FLASH, f"place {e + 1}: no flash from the keys (most: {name}, {step:.2f} % a picture)")
    for e, (steps, top) in enumerate(hurried):
        check(steps[0][0] <= FLASH and top <= BRIGHT, f"place {e + 1}: nor from all in quick succession (most: " +
              ", ".join(f"{step:.2f} % after {name}" for step, name in steps) + f"), and at most {top:.1f} % bright")
    check(left[0][0] < 0.12, "one shape at a time: of the old one's lines " +
          ", ".join(f"{100 * part:.0f} % ({name})" for part, name in left[:2]) + " at most are left after two pictures")


def the_controls(films):
    for e, film_ in enumerate(films):
        steps = [(largest_step(light), name) for name, light, _, _ in film_]
        steps.sort(reverse=True)
        check(steps[0][0] <= FLASH, f"place {e + 1}: no control flashes (most, from a picture to the next: " +
              ", ".join(f"{name} {step:.2f} %" for step, name in steps[:4]) + ")")
        name, top = max(((name, max(light)) for name, light, _, _ in film_), key=lambda x: x[1])
        check(top <= BRIGHT, f"place {e + 1}: nor is it too bright ({top:.1f} %: {name})")
        slow = [name for name, light, first, _ in film_
                if light[1 + first + 4000 // STEP] < 0.85 * min(light[0], light[-1])]
        check(not slow, f"place {e + 1}: as bright as before after 4 s" +
              (f", but not after {', '.join(slow)}" if slow else ""))
        read = [(name, some[1]) for name, _, _, some in film_
                if name.split()[0] not in ROWS and sum(row_of_signs(im) > 2 for im in some) > 1]
        check(not read, f"place {e + 1}: nothing like writing" +
              (f", but {', '.join(n for n, _ in read)}" if read else ""))
        for name, im in read:
            im.save(OUT / f"like-writing-{e + 1}-{name.replace(' ', '-')}.png")


def the_shapes():
    """each control's shape alone, in grey, against every other's"""
    all_uses = [u for u in uses() if u[1] and "button" not in u[0]]
    script = ["wait 60000"]                             # (stopped and left alone: the picture behind them is dark)
    for name, _, use in all_uses:
        script += [*use, "wait 66", "picture", "wait 284", "picture", *["wait 350", "picture"] * 2, "wait 3500"]
    pictures = list(film("shapes", script))
    middle = Image.new("L", (SIZE, SIZE))               # (without the arc along the edge: that alone is no shape)
    ImageDraw.Draw(middle).ellipse((16, 16, 224, 224), fill=255)
    shapes, names = [], []
    cols = 8
    rows = -(-len(all_uses) // cols)
    sheet = Image.new("RGB", (cols * (SIZE + 4), rows * (SIZE + 18)), (40, 40, 44))
    for i, (name, family, _) in enumerate(all_uses):
        four = pictures[4 * i:4 * i + 4]                # after two pictures; when it stands; twice more, as it moves
        x, y = i % cols * (SIZE + 4), i // cols * (SIZE + 18)
        sheet.paste(four[2], (x, y + 14))
        ImageDraw.Draw(sheet).text((x + 2, y), name, fill=(230, 230, 230))
        four = [ImageChops.darker(grey(im), middle).point(lambda v: 255 * (v > 28)) for im in four]
        shapes.append([im.filter(ImageFilter.MaxFilter(3)) for im in four])
        names.append((name, family))
    sheet.save(OUT / "controls.png")
    late = [n for (n, _), four in zip(names, shapes) if min(im.histogram()[255] for im in four[:2]) < 100]
    check(not late, "every control has a shape, and at once" + (f", but {', '.join(late)}" if late else ""))
    alike = []
    for i, (name, family) in enumerate(names):
        for j, (other, its) in enumerate(names[:i]):
            if family == its and not {name.split()[-1], other.split()[-1]} <= {"on", "off"}:
                continue                                # (a knob's values, a layer and its level: one shape)
            same = max(ImageChops.darker(a, b).histogram()[255] / max(1, ImageChops.lighter(a, b).histogram()[255])
                       for a in shapes[i][1:] for b in shapes[j][1:])
            alike.append((same, f"{name} and {other}"))
    alike.sort(reverse=True)
    check(alike[0][0] < 0.6, "each is clearly another, on and off too; most alike: " +
          ", ".join(f"{n} {100 * s:.0f} %" for s, n in alike[:4]))


def after(e):
    """a control that changes nothing in the picture is used, or not -> the picture 4 s later"""
    def take(name, use):                                # (within 6 s of the PLAY: later, the untouched one dims)
        return list(film(f"after{e + 1}-{name}", playing(e, "wait 1700", *use, "wait 4000", "picture")))[0]
    plain = take("nothing", ["wait 40"])
    return [(what, apart(plain, take(what, use))) for what, use in
            (("volume", ["master 3000"]), ("octave", ["midi B0 73 7F", "wait 40"]))]


# -------------------------------------------------------------- the lights ---
def the_lights():
    """as "leds" tells them: buttons lit; keys lit (#) or glowing (+)"""
    def told(name, e, *script):
        list(film(name, playing(e, *script)))
        return re.findall(r"leds: buttons(.*) \| white (\S+) black (\S+)", (OUT / name / "log.txt").read_text())

    (on, *keys), (less, *_), (left, *dark) = told("lights", 0, "wait 3000", "leds", "tap FX", "wait 300", "leds",
                                                  "wait 30000", "leds")
    check(on.split() == "FX SEL ENV LFO EDIT GLO PLAY".split() and "".join(keys).count("+") > 9,
          f"the lights: the six layers and PLAY ({on.strip()}), and the keys that fit glow")
    check(less.split() == "SEL ENV LFO EDIT GLO SAVE PLAY".split(),
          f"the BEAT off: its light too, and SAVE's is on ({less.strip()})")
    check(not left and "".join(dark).count("+") < 4, f"left alone, they go down ({left.strip() or 'no button is lit'})")
    # KEEP on and a note of yours: with all that place 2 has, then with LOOPS off, then with KEYS LEVEL at 0 too
    some = ["wait 31000", *["wait 250", "leds"] * 70]
    looks = ["+" in white + black for _, white, black in
             told("glimmer", 1, "midi B0 75 7F", "key 9 down 90", "wait 300", "key 9 up", *some, "midi B0 69 00", *some,
                  "midi B0 72 00", *some)]
    loops, kept, none = (sum(looks[n:n + 70]) for n in (0, 70, 140))
    check(loops > kept > 0 == none, f"and a key glimmers where a note of the loops comes round (at {loops} of 70 "
                                    f"looks), or one of yours ({kept}), but not where nobody hears it ({none})")


# ------------------------------------------------------------------- all ---
def no_text_drawn():
    """the app's source draws no text, and the platform's own is sent to app.c, which draws bars"""
    for f in ("app.c", "scene.c"):
        src = re.sub(r"/\*.*?\*/", "", (ROOT / "app" / f).read_text(), flags=re.S)
        found = sorted(set(re.findall(r"\b(?:cv_text\w*|draw_text\w*|text_w|sys_box|sys_text|FONT_\w+)\b", src)))
        check(not found, f"{f} draws no text" + (f": {' '.join(found)}" if found else ""))
    head = (ROOT / "app" / "app.h").read_text()
    for d in ("APP_SPLASH", "APP_SYS_TEXT"):
        check(bool(re.search(rf"^#define {d}\b", head, re.M)), f"app.h: {d}, so the platform's own text isn't drawn")


def off_hue(c):
    """how far a colour is from the one hue's line: black, in shade, plain, lit, nearly white"""
    line, best = [logo.BLACK, logo.SHADE, logo.FACE, logo.LIT, (255, 236, 222)], 999.0
    for a, b in zip(line, line[1:]):
        d = [q - p for p, q in zip(a, b)]
        t = min(1.0, max(0.0, sum((x - p) * u for x, p, u in zip(c, a, d)) / sum(u * u for u in d)))
        best = min(best, sum((x - p - t * u) ** 2 for x, p, u in zip(c, a, d)) ** 0.5)
    return best


def main():
    no_text_drawn()
    missed = letters()
    check(not missed, "the reader of writing reads" + (f", but not {', '.join(missed)}" if missed else ""))
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        places, used = ([pool.submit(job, e) for e in range(3)] for job in (place, controls))
        back, changes = ([pool.submit(job, e) for e in range(3)] for job in (after, change))
        played, hurried = ([pool.submit(job, e) for e in range(3)] for job in (keys, in_a_hurry))
        one, true = pool.submit(one_at_a_time), pool.submit(truth)
        quiet = [(f"place {e + 1}, {name} turned down", pool.submit(turned_down, e, what)) for e, what, name in
                 ((0, 3, "LOOPS"), (1, 3, "LOOPS"), (2, 3, "LOOPS"), (1, 0, "BEAT"), (1, 6, "the keys"))]
        the_logo()
        the_lights()
        the_shapes()
        the_places([p.result() for p in places], [c.result() for c in changes])
        loops, none, key = true.result()
        check(none < 0.1 * loops, f"place 3: no loops, no rings ({none:.1f} % of its sides; with them {loops:.1f} %)")
        check(key < 0.1 * loops, f"place 3: a key that is held is one note, though it repeats ({key:.1f} % elsewhere)")
        for what, job in quiet:
            little, less = job.result()
            check(0.02 < little < less < 0.75, f"{what}: {100 * less:.0f} % of the light, then {100 * little:.0f} %")
        the_controls([u.result() for u in used])
        the_hurry([k.result() for k in played], [h.result() for h in hurried], one.result())
        for e, b in enumerate(back):
            for what, d in b.result():
                check(d < 0.03, f"place {e + 1}: 4 s after the {what} the picture is as if untouched "
                                f"({100 * d:.1f} % off)")
    worst = max(colours, key=off_hue)
    check(off_hue(worst) < 12, f"{len(colours)} colours, all of the one hue (the farthest, {worst}: "
                               f"{off_hue(worst):.0f} of 255 off)")
    print(f"{len(failed)} failed" if failed else "all good")
    return 1 if failed else 0


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    HOST, OUT = str(Path(sys.argv[1]).resolve()), Path(sys.argv[2]).resolve()
    OUT.mkdir(parents=True, exist_ok=True)
    sys.exit(main())
