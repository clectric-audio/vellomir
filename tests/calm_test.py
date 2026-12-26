#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 clectric.audio
"""docs/DESIGN.md's rule, measured on what the host simulator plays: left alone, nothing in it stands out; touched, it
answers at once.
    python3 tests/calm_test.py HOST_SIMULATOR LISTEN OUT_DIR [MINUTES]

Each place is left alone for MINUTES (4) and listened to (tests/listen.c calm: its limits, and the approved sound). Then the
same music is played twice, once with one control used, and what comes right after is compared (listen differ; for the air,
which never strikes, between the notes: listen between). The simulator plays the same music each time, so the difference is
the control's."""
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HOST, LISTEN, OUT = (str(Path(a).resolve()) for a in sys.argv[1:4])
MINUTES = float(sys.argv[4]) if len(sys.argv) > 4 else 4
START = 48                                              # seconds of music before anything is recorded or used
# the sound as its owner has approved it (commit e1d59b6), each place left alone: LUFS, and each octave from 31 Hz in dB.
# When it is meant to change, what this test prints goes here
APPROVED = ["-17.4 -35.1 -20.8 -27.0 -27.3 -27.0 -29.9 -33.7 -38.8 -49.9 -59.9",
            "-17.4 -38.6 -21.1 -27.3 -25.6 -24.9 -32.8 -38.0 -44.3 -53.6 -62.9",
            "-16.3 -33.8 -19.8 -26.9 -26.0 -25.3 -29.6 -34.9 -38.5 -48.2 -58.5"]
KNOB = {"TEMPO": "SELECT", "DRIFT": "ALGO", "NOTES": "K1", "TONE": "K2", "SPACE": "K3", "WEAR": "K4"}


def play(name, place, before, use, seconds):
    """-> the recording's path: START seconds of music in this place, then what use does, recorded from there"""
    d = Path(OUT) / name
    d.mkdir(parents=True, exist_ok=True)
    script = ["wait 3000", "master 4096", *([f"turn PRESET {place}"] if place else []), *before, "tap PLAY",
              f"wait {START * 1000}", "wav take.wav", *use, f"wait {int(seconds * 1000)}", "wavstop"]
    (d / "script.txt").write_text("\n".join(script) + "\n")
    r = subprocess.run([HOST, str(d / "script.txt"), str(d)], capture_output=True, text=True)
    if r.returncode:
        raise SystemExit(f"{name}: the simulator failed\n{r.stdout[-2000:]}{r.stderr[-2000:]}")
    return str(d / "take.wav")


def listen(*a):
    r = subprocess.run([LISTEN, *map(str, a)], capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def alone(place):
    should = APPROVED[place].split() if MINUTES == 4 else []
    return listen("calm", play(f"alone{place + 1}", place, [], [], MINUTES * 60 + 1), 0, *should)


def used(case):
    """one control used in one place: what, the script before (both), the script that uses it, when to compare, how much"""
    place, what, before, use, frm, to, least = case
    a = LEFT[place, *before].result()
    b = play(f"p{place + 1}-{what.lower().replace(' ', '-')}", place, before, use, to + 0.5)
    code, text = listen("between" if what.startswith("DUST") else "differ", a, b, frm, to, least)
    return code, text.replace(b, f"place {place + 1}, {what}, {frm} to {to} s after")


def cases():
    for place in range(3):
        for knob, frm, to, least in (("TONE", 0.4, 3, 6), ("SPACE", 0.4, 5, 2), ("WEAR", 0.4, 5, 1.5), ("NOTES", 0.8, 8, 1.5),
                                     ("TEMPO", 0.4, 6, 1.5), ("DRIFT", 2, 14, 0.5)):
            yield place, f"{knob} down", [], [f"spin {KNOB[knob]} -100"], frm, to, least
            yield place, f"{knob} up", [], [f"spin {KNOB[knob]} 100"], frm, to, least
        for button, name, to, least in (("FX", "BEAT", 4, 2), ("SEL", "BASS", 6, 3), ("ENV", "PAD", 3, 2), ("LFO", "LOOPS", 4, 1.5),
                                        ("EDIT", "VOICE", 5, 0.7), ("GLO", "DUST", 2, 6)):
            yield place, f"{name} on", [f"tap {button}"], [f"tap {button}"], 0.8, to, least
            yield place, f"{name} off", [], [f"tap {button}"], 1.5, to + 3, least if name != "VOICE" else 0
        yield place, "a key", [], ["key 9 down 100"], 0.1, 0.9, 2
        yield place, "another place", [], [f"turn PRESET {1 if place < 2 else -1}"], 1, 6, 3
    yield 0, "MASTER down", [], ["master 1000"], 0.1, 3, 20


with ThreadPoolExecutor(max_workers=os.cpu_count() or 2) as pool:
    todo = list(cases())
    LEFT = {}                                           # the same music with nothing used, once for each beginning
    for c in todo:
        if (c[0], *c[2]) not in LEFT:
            name = "-".join([f"p{c[0] + 1}-left", *(x.split()[1].lower() for x in c[2])])
            LEFT[c[0], *c[2]] = pool.submit(play, name, c[0], c[2], [], max(x[5] for x in todo) + 0.5)
    results = [f.result() for f in [pool.submit(alone, i) for i in range(3)] + [pool.submit(used, c) for c in todo]]
for _, text in results:
    print(text.rstrip().replace(OUT + "/", ""))
fails = sum(code != 0 for code, _ in results)
print(f"{fails} FAILED" if fails else "all ok")
sys.exit(1 if fails else 0)
