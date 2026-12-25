#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The screen rule: no words, letters or numbers, ever. The simulator runs every control, MIDI, Bluetooth, saving and a
restart, with a picture after each and one of the boot screen; in each one the only thing lit is one round shape, and it
moves. The app's source draws no text either, and the platform's own screens are sent to bars.

    screen_test.py HOST_SIMULATOR OUT_DIR
"""
import re
import subprocess
import sys
from pathlib import Path

from PIL import Image

APP = Path(__file__).resolve().parent.parent
RADIUS = 30
BUTTONS = "FX SEL ENV LFO EDIT GLO HOME SAVE ARP SEQ PLAY REC OCT- OCT+".split()
ENCODERS = "SELECT ALGO PRESET K1 K2 K3 K4".split()
failed = 0


def check(ok, what):
    global failed
    failed += not ok
    print(("  ok   " if ok else "  FAIL ") + what)


def shape(path):
    """the picture's lit pixels as one disc -> (its middle, None), or (None, what is wrong)"""
    im = Image.open(path).convert("RGB")
    if im.size != (240, 240):
        return None, f"{im.size}, not the screen's 240 x 240"
    px = im.load()
    lit = [(x, y) for y in range(240) for x in range(240) if max(px[x, y]) > 0]
    if not lit:
        return None, "nothing on the screen"
    x0, x1 = min(x for x, _ in lit), max(x for x, _ in lit)
    y0, y1 = min(y for _, y in lit), max(y for _, y in lit)
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    if any(abs(d - 2 * RADIUS) > 3 for d in (x1 - x0 + 1, y1 - y0 + 1)):
        return None, f"lit from {x0},{y0} to {x1},{y1}: more than the shape"
    for y in range(240):
        for x in range(240):
            r = ((x - cx) ** 2 + (y - cy) ** 2) ** 0.5
            if (r < RADIUS - 2 and min(px[x, y]) < 248) or (r > RADIUS + 2 and max(px[x, y])):
                return None, f"pixel {x},{y} is not the shape's"
    return (cx, cy), None


def main(host, out):
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    for f in out.glob("*.png"):
        f.unlink()
    lines, shots = [], []

    def shot(name):
        shots.append(name)
        lines.append(f"shot {name}.png")

    lines += ["splashshot splash.png", "wait 600"]
    shot("start")
    for i in range(8):                                   # once round
        lines.append("wait 1000")
        shot(f"round{i}")
    for i, b in enumerate(BUTTONS):
        lines += [f"press {b}", "wait 60"]
        shot(f"button{i}")
        lines += [f"release {b}", "wait 60"]
        shot(f"button{i}_after")
    for i, e in enumerate(ENCODERS):
        lines += [f"turn {e} 1", "wait 60"]
        shot(f"encoder{i}")
    lines += ["key 7 down 100 80", "wait 600"]
    shot("key")
    lines += ["key 7 up", "midi 90 3C 64", "wait 60"]
    shot("midi")
    lines += ["midi 80 3C 00", "master 4096", "wait 60"]
    shot("master")
    lines += ["ble connect", "wait 700"]
    shot("bluetooth")
    lines += ["press REC", "wait 1100", "release REC", "wait 60"]
    shot("bluetooth_off")
    lines += ["tap SAVE", "wait 60", "reboot", "splashshot splash2.png", "wait 600"]
    shot("restarted")
    script = out / "screen.txt"
    script.write_text("\n".join(lines) + "\n")
    r = subprocess.run([host, str(script), str(out)], capture_output=True, text=True)
    check(r.returncode == 0, "the simulator ran" + ("" if r.returncode == 0 else ":\n" + r.stdout + r.stderr))
    where = {}
    for name in ["splash", *shots, "splash2"]:
        f = out / f"{name}.png"
        where[name], wrong = shape(f) if f.exists() else (None, "no picture")
        if wrong:
            check(False, f"{name}: {wrong}")
    if not failed:
        check(True, f"{len(where)} pictures: one round shape and nothing else")
        way = [where[f"round{i}"] for i in range(8)]
        steps = [((a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2) ** 0.5 for a, b in zip(way, way[1:])]
        check(min(steps) > 30, f"it moves ({min(steps):.0f} pixels or more a second)")
    src = re.sub(r"/\*.*?\*/", "", (APP / "app.c").read_text(), flags=re.S)
    found = sorted(set(re.findall(r"\b(?:cv_text\w*|draw_text\w*|text_w|sys_box|sys_text|FONT_\w+)\b", src)))
    check(not found, "app.c draws no text" + (f": {' '.join(found)}" if found else ""))
    head = (APP / "app.h").read_text()
    for d in ("APP_SPLASH", "APP_SYS_TEXT"):
        check(bool(re.search(rf"^#define {d}\b", head, re.M)), f"app.h: {d}, so the platform's own text isn't drawn")
    return 1 if failed else 0


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    sys.exit(main(*sys.argv[1:]))
