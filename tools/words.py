#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 clectric.audio
"""Looks into finished files for the calibration mode (app/cal.c: words and numbers on the screen), which only a test
version has (docs/DESIGN.md, Test versions). A file is an .rfm1, a .fwsc or a program, like the simulator.

  tools/words.py FILE...           fails when there is any of it in one of them: a release has none (tools/release.sh)
  tools/words.py --test FILE...    fails when one of them has not all of it (tools/test_version.sh)

It looks for the mode's letters, as app/cal.c has them now: without them nothing can be written. (The words themselves
are no sign: some are in every version, for a screen reader.) A file that it cannot read down to the program in it fails
too: every version has the settings' names, so they have to be there."""
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "fm1-base/tools"))
import fm1pkg_make as pkg                               # noqa: E402
import settings_doc                                     # noqa: E402  (which reads the settings' table)


def letters():
    """{letter: its nine rows, as app/cal.c has them}; not the ones that are blank"""
    src = re.sub(r"/\*.*?\*/", "", (ROOT / "app/cal.c").read_text(), flags=re.S)
    rows = re.findall(r'"(\w{9})"', re.search(r"CAL_LETTERS\[\] =(.*?);", src, re.S).group(1))
    assert len(rows) == ord("Z") - ord("(") + 1, "app/cal.c: the letters are not as this expects them"
    return {chr(ord("(") + i): r for i, r in enumerate(rows) if r != "0" * 9}


def program(file):
    """what runs: in a .fwsc it is behind the marks of the package's identity and a cipher (fm1-base, fm1pkg_make.py)"""
    data = file.read_bytes()
    if file.suffix != ".fwsc":
        return data
    raw = b"".join(data[i * 0x30:i * 0x30 + 0x2F] for i in range(20)) + data[20 * 0x30:]
    entry = bytearray(raw[0x40:0x90])
    pkg.enc(entry, 0, len(entry))
    at, size = struct.unpack_from("<II", entry, 8)
    area = bytearray(raw[at:at + size][0x4000:])
    pkg.sfc(area, 0, len(area), 0, pkg.KEY)
    return bytes(area)


def main(args):
    test = args[:1] == ["--test"]
    files = [Path(a) for a in args[test:]]
    if not files:
        raise SystemExit(__doc__)
    names = [s["name"].encode() for s in settings_doc.table()[0].values()]
    bad = 0
    for file in files:
        runs = program(file)
        n = sum(rows.encode() in runs for rows in letters().values())
        if not all(name in runs for name in names):
            what = "FAIL: it cannot be read, so nobody knows what is in it"
        elif test:
            what = f"{'' if n == len(letters()) else 'FAIL: '}{n} of the {len(letters())} letters are in it"
        elif n:
            what = f"FAIL: {n} letters of the calibration mode are in it. No release may have them"
        else:
            what = "no letters in it"
        bad += what.startswith("FAIL")
        print(f"{file}: {what}")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
