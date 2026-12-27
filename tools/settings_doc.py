#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 clectric.audio
"""docs/SETTINGS.md, every setting of vellomir in words, made from app/settings.h's table.

  tools/settings_doc.py            writes it
  tools/settings_doc.py --check    fails when it is not what the table gives"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DOC = ROOT / "docs/SETTINGS.md"
NOTE = ["C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"]
# where a setting is on the panel, by the names printed there
WHERE = {
    "S_ENV": "PRESETS", "S_TEMPO": "SELECT", "S_DRIFT": "ALGORITHM", "S_NOTES": "KNOB1", "S_TONE": "KNOB2",
    "S_SPACE": "KNOB3", "S_WEAR": "KNOB4", "S_ROOT": "HOME held + a key", "S_BEAT": "FX", "S_BASS": "SEL", "S_PAD": "ENV",
    "S_LOOPS": "LFO", "S_VOICE": "EDIT", "S_DUST": "GLO", "S_BEAT_LEVEL": "FX held + KNOB1", "S_BASS_LEVEL": "SEL held + KNOB1",
    "S_PAD_LEVEL": "ENV held + KNOB1", "S_LOOPS_LEVEL": "LFO held + KNOB1", "S_VOICE_LEVEL": "EDIT held + KNOB1",
    "S_DUST_LEVEL": "GLO held + KNOB1", "S_SWING": "ARP held + KNOB1", "S_KEYS_LEVEL": "HOME held + KNOB1",
    "S_OCTAVE": "OCT-, OCT+", "S_PULSE": "ARP", "S_KEEP": "REC", "S_BLE": "REC held",
}


def table():
    text = (ROOT / "app/settings.h").read_text()
    envs = int(re.search(r"ENVS = (\d+)", text).group(1))
    order = re.search(r"enum \{\s*S_ENV,.*?NSET", text, re.S).group(0)
    order = re.findall(r"\bS_\w+", re.sub(r"/\*.*?\*/", "", order, flags=re.S))
    row = re.compile(r'\[(S_\w+)\] = \{([^,]+), ([^,]+), ([^,]+), (\d+), (\d), "([^"]+)"\},\s*/\* (.+?) \*/')
    sets = {}
    for k, lo, hi, d, cc, own, name, what in row.findall(text):
        sets[k] = dict(lo=int(lo), hi=envs - 1 if "ENVS" in hi else int(hi), d=int(d), cc=int(cc), own=own == "1", name=name, what=what)
    assert list(sets) == order, "settings.h: the table is not in the enum's order"
    defs = re.search(r"ENV_DEF\[ENVS\]\[\d+\] = \{(.*?)\n\};", text, re.S).group(1)
    envdef = [{k: int(v) for k, v in re.findall(r"\{(S_\w+), (-?\d+)\}", line)} for line in defs.strip().splitlines()]
    assert len(envdef) == envs
    return sets, envdef


def value(k, s, v):
    if k == "S_ENV":
        return str(v + 1)
    if k == "S_ROOT":
        return NOTE[v]
    return ("off", "on")[v] if (s["lo"], s["hi"]) == (0, 1) else str(v)


def doc():
    sets, envdef = table()
    out = ["# Settings", "",
           "Every setting vellomir has. Made from `app/settings.h` by `tools/settings_doc.py`: change it there.", "",
           "A setting's number and its MIDI controller never change. New ones go at the end, 80 at most. RemoteFM1 prints the",
           "short names round the screen, and a screen reader says them. On the screen itself they are only in a test version",
           "([DESIGN.md](DESIGN.md)).", "",
           "A controller's 0 to 127 covers the setting's whole range, on any MIDI channel. Program changes 0 to "
           f"{len(envdef) - 1} choose the place.", "",
           'Where the table says "held + KNOB1", KNOB2, KNOB3 and KNOB4 do the same.', "",
           "| | Name | What it does | On the FM-1 | Range | Starts at | Controller |", "| --: | --- | --- | --- | --- | --- | --: |"]
    for n, (k, s) in enumerate(sets.items(), 1):
        start = [value(k, s, e.get(k, s["d"])) for e in envdef] if s["own"] else [value(k, s, s["d"])]
        start = start[0] if len(set(start)) == 1 else ", ".join(start)
        rng = f"{value(k, s, s['lo'])} to {value(k, s, s['hi'])}" if (s["lo"], s["hi"]) != (0, 1) else "off, on"
        what = s["what"][0].upper() + s["what"][1:] + ("" if s["own"] else " \\*")
        out.append(f"| {n} | {s['name']} | {what} | {WHERE.get(k, 'MIDI only')} | {rng} | {start} | {s['cc'] or 'none'} |")
    out += ["", "Each place keeps its own, except the settings marked \\*, which are the same everywhere. Where a place starts",
            "differently from the others, the three values are those of places 1, 2 and 3.", ""]
    return "\n".join(out)


def main():
    text = doc()
    if "--check" in sys.argv:
        if not DOC.exists() or DOC.read_text() != text:
            print("docs/SETTINGS.md: not what app/settings.h says: run tools/settings_doc.py")
            return 1
        return 0
    DOC.write_text(text)
    print(f"{DOC.relative_to(ROOT)}  {len(text)} B")
    return 0


if __name__ == "__main__":
    sys.exit(main())
