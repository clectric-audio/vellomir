#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 clectric.audio
"""The calibration mode (app/cal.c), which only a test version has: what it says is true, and it changes nothing.
    python3 tests/cal_test.py HOST_SIMULATOR TEST_VERSION'S_SIMULATOR OUT_DIR
(the second one where it was built: which version it is stands in the app.h two folders up)

  off          a test version is like the other one, picture for picture and sample for sample
  on           the picture beside the words is the same, and so is the music, also when it is switched on or off (its
               buttons are a touch, though, like all others: what had been left alone comes near again)
  the strip    every setting (but BLUETOOTH, here and in the list: it is not built in) in every place, whatever sets it,
               and every button: its name as docs/SETTINGS.md has it, the number that the app has, and the one it starts
               from; read from the pixels, letter by letter
  the list     all that is not as it starts, and nothing else: a line more at a time, up to all there is, on as many
               pages as it takes; and the version
  the buttons  HOME with OCT+ or OCT-, whichever goes down first: the octave, the place and what the strip says stay
  a release    has no words with the same buttons and no letters in it, and a test version cannot have its number

OUT_DIR gets sheets to look at: strip.png, list.png. Needs Pillow; some seconds."""
import array
import itertools
import random
import re
import subprocess
import sys
import zlib
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tests")]
import scene_test                                       # noqa: E402  (its simple reader of writing)
import settings_doc                                     # noqa: E402
import words                                            # noqa: E402

SIZE = 240
STRIP = 212                                             # the strip begins here
TILE = 208                                              # and the row of tiles that it begins in here
SETS, STARTS = settings_doc.table()
NUMBER = {k: n for n, k in enumerate(SETS, 1)}
SENT = [k for k in SETS if SETS[k]["cc"] and k != "S_ENV"]          # what a controller sets
APP = (ROOT / "app/app.c").read_text()
NOTES = re.findall(r'"([A-Z ]+)"', re.search(r"NOTE_NAME\[12\] = \{(.*?)\};", APP, re.S)[1])
ON = ["press HOME", "tap OCT+", "release HOME"]         # (84 ms)
BACK = ["press HOME", "tap OCT-", "release HOME"]
LOOK = ["wait 60", "picture"]
failed = []
pages_read = {}                                         # (most pages of the list come up more than once)


def check(ok, what, wrong=()):
    if not ok or wrong:
        failed.append(what)
    print(("  ok   " if ok and not wrong else "  FAIL ") + what + "".join(f"\n         {w}" for w in wrong[:12]))


def run(host, name, script):
    """runs the script; each line "picture" in it is one -> the pictures (each a list of rows of colours), the sound"""
    d = OUT / name
    d.mkdir(parents=True, exist_ok=True)
    n = script.count("picture")
    number = iter(range(n))
    lines = ["wav sound.wav", *(f"fbdump {next(number)}.px" if s == "picture" else s for s in script), "wavstop"]
    (d / "script.txt").write_text("\n".join(lines) + "\n")
    with open(d / "log.txt", "w") as log:
        code = subprocess.run([host, str(d / "script.txt"), str(d)], stdout=log, stderr=log, check=False).returncode
    if code:
        said = [s for s in (d / "log.txt").read_text().splitlines() if "FAIL" in s or s.startswith("line")]
        raise SystemExit(f"{name}: the simulator says\n" + "\n".join(said[:20]))
    pictures = []
    for i in range(n):
        file = d / f"{i}.px"
        px = array.array("H", file.read_bytes())
        px.byteswap()
        pictures.append([px[y * SIZE:(y + 1) * SIZE] for y in range(SIZE)])
        file.unlink()
    sound = (d / "sound.wav").read_bytes()
    (d / "sound.wav").unlink()
    return pictures, sound


def image(picture):
    return Image.frombytes("RGB", (SIZE, SIZE), b"".join(row.tobytes() for row in picture), "raw", "BGR;16")


def sheet(name, pictures, columns):
    im = Image.new("RGB", (columns * 250 - 10, -(-len(pictures) // columns) * 250 - 10), (50, 50, 50))
    for i, p in enumerate(pictures):
        im.paste(image(p), (i % columns * 250, i // columns * 250))
    im.resize((2 * im.width, 2 * im.height), Image.NEAREST).save(OUT / name)


# ----------------------------------------------------------------- reading ---
def looks():
    """{what a letter looks like: which one it is}: its rows, as wide as it is"""
    out = {}
    for letter, rows in words.letters().items():
        rows = [f"{int(r, 32):05b}" for r in rows]
        wide = max(r.rfind("1") for r in rows) + 1
        out[tuple(r[:wide] for r in rows)] = letter
    assert len(out) == len(words.letters()), "two letters look the same"
    return out


LETTER = looks()
WIDE = {" ": 3, **{letter: len(look[0]) for look, letter in LETTER.items()}}
# (it reads with the app's own letters, so it cannot see that one of them is wrong: that takes a look at all of them)
assert zlib.crc32(repr(words.letters()).encode()) == 0xf186a466, "other letters: look at them, then put their sum here"


def read(picture, top=0):
    """all that is written from row top on, where there is nothing else -> [(x, y, size, what, each letter's light)]"""
    out, y = [], top
    while y < SIZE:
        if not any(picture[y]):
            y += 1
            continue
        end = next((e for e in range(y, SIZE) if not any(picture[e])), SIZE)
        size, rest = divmod(end - y, 9)
        assert size in (1, 2) and not rest, f"no line of writing: rows {y} to {end - 1}"
        band = picture[y:end]
        assert band[::size] == band[size - 1::size], f"row {y}: letters that are not {size} times as large"
        lit = [any(row[x] for row in band) for x in range(SIZE)] + [False]
        x = gap = 0
        while x < SIZE:
            if not lit[x]:
                x, gap = x + 1, gap + 1
                continue
            stop = lit.index(False, x)
            look = tuple("".join("01"[row[i] > 0] for i in range(x, stop, size)) for row in band[::size])
            light = {row[i] >> 5 & 63 for row in band for i in range(x, stop) if row[i]}
            assert look in LETTER and len(light) == 1, f"row {y}, column {x}: no letter\n" + "\n".join(look)
            if not out or out[-1][1] != y or gap > 5 * size:            # (another line, or one in the next column)
                out.append((x, y, size, [], []))
            else:
                assert gap in (size, 5 * size), f"row {y}, column {x}: {gap} pixels between two letters"
            out[-1][3].append(" " * (gap == 5 * size) + LETTER[look])
            out[-1][4].append(light.pop())
            x, gap = stop, 0
        y = end
    return [(x, y, size, "".join(what), light) for x, y, size, what, light in out]


def strip(picture):
    lines = read(picture, STRIP)
    assert len(lines) == 1, f"the strip has {len(lines)} lines"
    return lines[0]


def listed(picture):
    """a page of the list -> its title, its lines from first to last, how large they are"""
    key = b"".join(row.tobytes() for row in picture)
    if key not in pages_read:
        title, *lines = read(picture)
        lines.sort(key=lambda s: (s[0] > 100, s[1]))
        assert len({size for _, _, size, _, _ in lines}) == 1, "lines of two sizes"
        pages_read[key] = title[3], [what for _, _, _, what, _ in lines], lines[0][2]
    return pages_read[key]


# --------------------------------------------------------------- what is so ---
def say(k, v):
    """value v of setting k in the app's words"""
    if k == "S_ENV":
        return str(v + 1)
    if k == "S_ROOT":
        return NOTES[v]
    return ("OFF", "ON")[v] if (SETS[k]["lo"], SETS[k]["hi"]) == (0, 1) else str(v)


def start(k, e):
    return STARTS[e].get(k, SETS[k]["d"]) if SETS[k]["own"] else SETS[k]["d"]


def line(k, v, e):
    return f"{SETS[k]['name']} {say(k, v)} ({say(k, start(k, e))})"


def size_of(lines):
    """large letters, where there is room for them"""
    return 2 if len(lines) <= 8 and max(2 * sum(WIDE[c] + 1 for c in one) for one in lines) <= 230 else 1


def taken(k, at):
    """the value that the app takes a controller's 0 to 127 for"""
    return SETS[k]["lo"] + (at * (SETS[k]["hi"] - SETS[k]["lo"]) + 63) // 127


def send(k, v):
    return f"midi B0 {SETS[k]['cc']:02X} {next(at for at in range(128) if taken(k, at) == v):02X}"


def go(e):
    return [f"midi C0 {e:02X} 00", "wait 100"]


# -------------------------------------------------------------------- tests ---
def in_use():
    """a while of everything: places, knobs, buttons and keys, stopped and playing; and a while of nothing"""
    out = ["wait 200", "picture"]
    for use in (["turn K4 4"], ["turn SELECT -3"], ["tap PLAY"], ["key 9 down 90", "wait 300", "key 9 up"],
                ["turn PRESET 1"], ["press EDIT", "turn K1 -5", "release EDIT"], ["tap SEQ"], ["master 3500"],
                ["tap GLO"], ["turn PRESET 1"], ["tap ARP"], ["key 4 down 60"], ["wait 900", "key 4 up"], ["tap HOME"],
                ["tap SAVE"], ["turn PRESET -2"]):
        out += [*use, *["wait 280", "picture"] * 4]
    return out + ["wait 3000", "picture"] * 12


def alike(a, b):
    """the same rows, give or take two steps of a colour: a row of tiles with words on it can go a bit sooner"""
    return all(abs((p >> at & 31) - (q >> at & 31)) < 3
               for one, other in zip(a, b) if one != other for p, q in zip(one, other) for at in (0, 6, 11))


def the_same():
    """the same things done with the mode and without it. It is switched on or off while the music plays, a note is held
    and a knob's shape is up, where without it that time goes by"""
    def script(first, last):
        times = [f"wait {60 + 84 * (n - len(presses) // 3)}" for n, presses in ((4, first), (2, last))]
        return ["wait 5000", "tap PLAY", "midi 90 3C 50", "wait 3000", *first, times[0], "picture", "midi 80 3C 00",
                "tap PLAY", *in_use(), "turn K4 1", *last, times[1], "picture", "turn K4 1", "wait 9000", "picture"]
    jobs = {name: POOL.submit(run, host, name, script(first, last)) for name, host, first, last in (
        ("plain", HOST, [], []), ("off", TEST, [], []), ("strip", TEST, ON, BACK), ("list", TEST, ON * 2, BACK * 2),
        ("strip-off", TEST, ON + BACK, []), ("list-off", TEST, ON * 2 + BACK * 2, []),
        ("oct-first", TEST, ["press OCT+", "tap HOME", "release OCT+"], BACK))}
    pictures, sound = ({name: job.result()[i] for name, job in jobs.items()} for i in (0, 1))
    off = pictures["off"]
    check(off == pictures["plain"] and sound["off"] == sound["plain"], "off: a test version is like the other one "
          f"({len(off)} pictures, {len(sound['off']) >> 20} MB of sound)")
    above = [(a[:STRIP], b[:STRIP]) for a, b in zip(pictures["strip"][:-2], off)]
    check(all(a[:TILE] == b[:TILE] and alike(a, b) for a, b in above), "the strip: the picture above it is the same")
    check(all(strip(p)[3] for p in pictures["strip"][:-2]) and all(listed(p)[1] for p in pictures["list"][:-2]),
          "the strip and the list always say something")
    check(all(map(alike, pictures["oct-first"], pictures["strip"])) and sound["oct-first"] == sound["strip"],
          "OCT+ a moment before HOME: the same picture and the same music")
    for name, n in (("strip", 2), ("list", 2), ("strip-off", len(off)), ("list-off", len(off))):
        same = all(map(alike, pictures[name][-n:], off[-n:])) and pictures[name][-1] == off[-1]
        what = f"the {name.replace('-', ' and ')}{' again' * (n > 2)}"
        check(same and sound[name] == sound["off"], what + ": the music is the same, and once it is off the picture is "
              "as if it had never been on")


def the_strip(e):
    """every setting in place e, at its least, its most and between"""
    some = [(k, taken(k, at)) for k in SENT for at in (0, 127, 60)]
    script = ["wait 4500", *go(e), *ON]
    for k, v in some:
        script += [send(k, v), *LOOK, f"expect set.{NUMBER[k]} {v}"]
    pictures, _ = run(TEST, f"strip{e + 1}", script)
    wrong = []
    for (k, v), picture in zip(some, pictures):
        x, _, size, text, light = strip(picture)
        if text != line(k, v, e) or size != size_of([text]):
            wrong.append(f"{text} in letters of size {size}, where {line(k, v, e)} should be")
            continue
        a, b = len(SETS[k]["name"].replace(" ", "")), len(say(k, start(k, e)).replace(" ", "")) + 2
        name, number, begin = set(light[:a]), set(light[a:-b]), set(light[-b:])
        if not len(name) == len(number) == len(begin) == 1 or not min(number) > min(name) > min(begin):
            wrong.append(f"{text}: the number is not the lightest, and the start the darkest")
        if x + max(i for row in picture[STRIP:] for i, c in enumerate(row) if c) > SIZE:
            wrong.append(f"{text}: too near the edge")
    check(True, f"place {e + 1}: {len(some)} strips say what the app has, and where it starts", wrong)
    return pictures


def panel():
    """every control on the panel, where docs/SETTINGS.md says it is, and every button's word"""
    turn = {"SELECT": "SELECT", "ALGORITHM": "ALGO", "PRESETS": "PRESET", **{f"KNOB{n}": f"K{n}" for n in range(1, 5)}}
    script, want = ["wait 4500", *ON], []
    for k, where in settings_doc.WHERE.items():
        held, _, what = where.rpartition(" held + ")
        if where == "REC held":                         # (Bluetooth: not built in)
            continue
        use = {"a key": ["key 2 down 90", "wait 100", "key 2 up"], "OCT-, OCT+": ["tap OCT+"]}.get(what) or (
            [f"turn {turn[what]} 1"] if what in turn else [f"tap {what}"])
        script += [*([f"press {held}"] if held else []), *use, *([f"release {held}"] if held else []), *LOOK]
        want.append(r"PLACE 2 \(1\)" if k == "S_ENV" else re.escape(SETS[k]["name"]) + r" [-A-Z0-9 ]+ \([-A-Z0-9 ]+\)")
    for use, what in ((["tap PLAY"], "PLAY"), (["tap PLAY"], "STOP"), (["tap SEQ"], r"NEW [1-9]\d*"),
                      (["tap SAVE"], "SAVED"), (["tap HOME"], "HOME"),
                      (["turn K4 1", "flash_fail 1", "tap SAVE", "flash_fail 0"], "SAVE FAILED"),
                      (["master 4096"], "LEVEL 100"), (["master 2000"], "LEVEL 49"), (["master 0"], "LEVEL 0"),
                      (["press FX"], r"BEAT ON \(ON\)"), (["release FX"], r"BEAT OFF \(ON\)"),
                      # OCT- down first, and the strip off and on again. What is used last comes before that, after it,
                      # after HOME too, and between OCT- and OCT+ (then it is the list, and back)
                      (["master 3500", "press OCT-", "tap HOME", "release OCT-", *ON], "LEVEL 85"),
                      (["press OCT-", "master 2000", "tap HOME", "release OCT-", *ON], "LEVEL 49"),
                      (["press OCT-", "tap HOME", "turn K4 1", "tap HOME", "release OCT-", *ON], r"WEAR \d+ \(\d+\)"),
                      (["press OCT-", "turn K2 1", "press OCT+", "tap HOME", "release OCT+", "release OCT-", *BACK],
                       r"TONE \d+ \(\d+\)")):
        script += [*use, *LOOK]
        want.append(what)
    pictures, _ = run(TEST, "panel", script)
    said = [strip(p)[3] for p in pictures]
    check(True, f"{len(said)} knobs and buttons say what they do",
          [f"{a} where {b} should be" for a, b in zip(said, want) if not re.fullmatch(b, a)])
    return pictures


def in_columns(changed):
    """the list for these changes, {(place or None for everywhere, setting or NEW): value}: 17 lines in a page's left
    column and 16 in the right one, each with its place at the top, and none with a place alone at its end"""
    columns = [[]]
    for e in (*range(len(STARTS)), None):
        heading = "EVERYWHERE" if e is None else f"PLACE {e + 1}"
        lines = [line(k, changed[e, k], e or 0) for k in SENT if (e, k) in changed] + ["NEW"] * ((e, "NEW") in changed)
        for i, one in enumerate(lines):
            more = [one] if i else [heading, one]
            if len(columns[-1]) + len(more) > 17 - (len(columns) - 1) % 2:
                columns.append([])
                more = [heading, one]
            columns[-1] += more
    return columns


def on_pages(changed):
    columns = in_columns(changed)
    pages = [sum(columns[i:i + 2], []) for i in range(0, len(columns), 2)]
    return [p + [f"PAGE {i} OF {len(pages)}"] * (len(pages) > 1) or ["AS IT CAME"] for i, p in enumerate(pages, 1)]


def edges(columns):
    """where a list as long as this could go wrong: large letters just have room, or not any more; a column ends early,
    for a heading that would stand alone (0: a left one, 1: a right one); the last one is just full (0: a left one, 1:
    the first page's right one, 3: the second's)"""
    out = {n for n in (8, 9) if n == sum(map(len, columns))}
    for i, column in enumerate(columns):
        full, last = len(column) == 17 - i % 2, i == len(columns) - 1
        if full == last:
            out.add(("full", i if i % 2 else 0) if full else ("early", i % 2))
    return out


def in_order():
    """all that can be changed, one after the other, in an order that has all of these on its way"""
    every = [(e, k) for e in range(len(STARTS)) for k in (*(k for k in SENT if SETS[k]["own"]), "NEW")] + \
        [(None, k) for k in SENT if not SETS[k]["own"]]
    value = {(e, k): k == "NEW" or SETS[k]["hi" if start(k, e or 0) != SETS[k]["hi"] else "lo"] for e, k in every}
    for seed in itertools.count():
        order = random.Random(seed).sample(every, len(every))
        lists = [{one: value[one] for one in order[:n]} for n in range(len(order) + 1)]
        if {8, 9, ("early", 0), ("early", 1), ("full", 0), ("full", 1), ("full", 3)} <= \
                set().union(*(edges(in_columns(some)) for some in lists)):
            return lists


def the_list():
    """it is up all the time, and has a line more after each change"""
    version = re.search(r'#define TEST_VERSION "([^"]+)"', (Path(TEST).parents[2] / "app.h").read_text())[1]
    lists, script, want, here = in_order(), ["wait 4500", *ON, *ON], [], 0
    for some in lists:
        if some:
            e, k = [*some][-1]
            script += go(e) if e not in (None, here) else []
            here = here if e is None else e
            script += ["tap SEQ"] if k == "NEW" else [send(k, some[e, k])]
        pages = on_pages(some)                          # (from the first to the last, where it ends, and back)
        script += [*LOOK, *[*ON, *LOOK] * len(pages), *[*BACK, *LOOK] * (len(pages) - 1)]
        want += [(here, page, size_of(sum(pages, []))) for page in pages + pages[::-1]]
    script += ["tap SAVE", "flash_dump out:flash", *ON * len(pages), *LOOK]
    want.append((here, pages[-1], 1))
    left = {(e, k): v for (e, k), v in some.items() if k == "NEW" or e == here}
    for e in {e for e, k in some} - {None, here}:       # (what was changed in the other places is put back)
        script += go(e) + [send(k, start(k, e)) for k in SENT if (e, k) in some] + ["wait 60"]
    script += go(here) + [send(k, start(k, 0)) for k in SENT if (None, k) in some] + LOOK
    want.append((here, on_pages(left)[-1], 1))
    pictures, _ = run(TEST, "list", script)
    wrong, seeds = [], {}
    for picture, (e, page, large) in zip(pictures, want):
        title, lines, size = listed(picture)
        for i, one in enumerate(lines):
            if re.fullmatch(r"NEW \d+", one):
                heading = next(s for s in lines[i::-1] if s.startswith("PLACE "))
                seeds.setdefault(heading, set()).add(int(one[4:]))
        if (title, [re.sub(r"^NEW \d+$", "NEW", one) for one in lines], size) != \
                (f"TEST {version} PLACE {e + 1}", page, large):
            wrong.append(f"{title} {lines} in letters of size {size}, where {page} should be in place {e + 1}")
    check(True, f"the list: {len(lists)} of them, from none to {sum(map(len, in_columns(some)))} lines, on "
          f"{len(want)} pages", wrong)
    kept = b"".join(one.to_bytes(4, "little") for _, s in sorted(seeds.items()) for one in s)
    check(len(kept) == 4 * len(STARTS) and kept in (OUT / "list/flash").read_bytes(),
          "NEW's numbers are those that SAVE keeps")
    first = {len(page): i for i, (_, page, _) in reversed([*enumerate(want)])}
    return [pictures[i] for i in (0, first[8], first[9], first[18], first[33], -7, -6, -5, -1)]


def the_buttons():
    """HOME and OCT+ or OCT- in every way they can be pressed -> what is on the screen, and nothing else moves"""
    said = line("S_WEAR", 41, 0)
    script = ["wait 4500", "tap OCT+", send("S_WEAR", 41), "wait 60"]
    ways = (("HOME OCT+ -OCT+ -HOME", said), ("OCT+ HOME -HOME -OCT+", "list"), ("HOME OCT- -OCT- -HOME", said),
            ("OCT- HOME -OCT- -HOME", "off"), ("OCT- HOME -HOME -OCT-", "off"), ("OCT+ HOME -OCT+ -HOME", said),
            ("HOME OCT+ OCT- -OCT+ -OCT- -HOME", said), ("OCT+ OCT- HOME -HOME -OCT- -OCT+", "list"),
            ("HOME OCT+ -HOME HOME -HOME -OCT+", "list"), ("HOME OCT- -OCT- OCT- -OCT- OCT- -OCT- -HOME", "off"),
            ("OCT- OCT+ HOME -HOME -OCT- -OCT+", said), ("OCT+ HOME -HOME OCT- -OCT+ HOME -HOME -OCT-", said),
            ("HOME 2500 OCT- -OCT- 2500 -HOME", "off"))
    for way, _ in ways:
        for one in way.split():
            script.append(f"wait {one}" if one.isdigit() else f"release {one[1:]}" if one[0] == "-" else f"press {one}")
        script += [f"expect set.{NUMBER['S_OCTAVE']} 1", "expect away 1", *LOOK]
    octave = f"expect set.{NUMBER['S_OCTAVE']} "
    script += [*ON, "tap HOME", *LOOK, "expect away 0", "tap OCT-", *LOOK, octave + "0"]
    # while OCT+ stays down each HOME is a step on, and OCT- does what it always does, whichever of the two went first
    for down, was in ((["press OCT+", "tap HOME"], 0), (["press HOME", "press OCT+", "release HOME"], -1)):
        script += [*down, octave + f"{was}", "tap OCT-", octave + f"{was - 1}",
                   "tap HOME", octave + f"{was - 1}", *LOOK, "release OCT+"]
    # the octave that is put back is the one that is kept; and a button that was down before the start moved nothing
    script += ["press OCT+", "wait 40000", octave + "-1", "tap HOME", octave + "-2", "wait 40000",
               "reboot", "wait 4500", octave + "-2", "picture", "tap HOME", octave + "-2", "release OCT+"]
    want = [what for _, what in ways] + ["HOME", line("S_OCTAVE", 0, 0), "list", "list", "off"]
    pictures, _ = run(TEST, "buttons", script)
    seen = []
    for p in pictures:
        what = "off" if scene_test.row_of_signs(image(p)) < 3 else "writing that cannot be read"
        for look in (lambda p: strip(p)[3], lambda p: listed(p) and "list"):
            try:
                what = look(p)
            except (AssertionError, ValueError, IndexError):
                pass
        seen.append(what)
    wrong = [f"{i}: {a} where {b} should be" for i, (a, b) in enumerate(zip(seen, want)) if a != b]
    check(True, f"HOME with OCT+ or OCT- in {len(ways)} ways; HOME alone and OCT- alone do what they always do; and "
          "after a restart it is off", wrong)


def a_release():
    """the same buttons, and time for the shapes of the controls to go: some of those are rows of dots"""
    script = ["wait 4500", *(["wait 4500", "picture"] + ON) * 4, "wait 4500", "picture"]
    signs = {name: [scene_test.row_of_signs(image(p)) for p in run(host, name, script)[0]]
             for name, host in (("release", HOST), ("test", TEST))}
    check(max(signs["release"]) < 3, "a release: no words with these buttons")
    check(signs["test"][0] < 3 <= min(signs["test"][1:]), "(which the same look finds in a test version)")
    moved = f"expect set.{NUMBER['S_OCTAVE']} 1"
    run(HOST, "release-buttons", ["wait 4500", send("S_WEAR", 41), "wait 60", "press HOME", "tap OCT+", moved,
                                  "expect away 1", "release HOME", "wait 60", moved, "expect away 0"])
    check(True, "a release: OCT+ moves the octave there, and HOME goes home, as ever")
    found = [subprocess.run([sys.executable, str(ROOT / "tools/words.py"), *args], stdout=subprocess.DEVNULL,
                            check=False).returncode for args in ([HOST], ["--test", TEST], [TEST], ["--test", HOST])]
    check(found == [0, 0, 1, 1], "a release: no letters in it; and in a test version they are found")
    compiles = []
    for defined in ((), ("APP_VERSION",), ("TEST_VERSION",), ("APP_VERSION", "TEST_VERSION")):
        compiler = ["cc", "-fsyntax-only", "-DPLAT_HOST", f"-I{ROOT / 'fm1-base/include'}", "-x", "c",
                    *(f'-D{d}="1.2.0"' for d in defined), str(ROOT / "app/app.h")]
        compiles.append(subprocess.run(compiler, stderr=subprocess.DEVNULL, check=False).returncode == 0)
    check(compiles == [True, True, True, False], "a test version cannot have a release's number")


def main():
    the_same()
    strips = [the_strip(e) for e in range(len(STARTS))]
    sheet("strip.png", [*panel(), *strips[2][-6:]], 8)
    sheet("list.png", the_list(), 3)
    the_buttons()
    a_release()
    print(f"{len(failed)} failed" if failed else "all good")
    return 1 if failed else 0


if __name__ == "__main__":
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    HOST, TEST, OUT = str(Path(sys.argv[1]).resolve()), str(Path(sys.argv[2]).resolve()), Path(sys.argv[3]).resolve()
    OUT.mkdir(parents=True, exist_ok=True)
    for old in OUT.glob("*.png"):
        old.unlink()
    with ThreadPoolExecutor(4) as POOL:
        sys.exit(main())
