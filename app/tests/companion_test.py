#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 clectric.audio
"""What a computer can do with vellomir over USB (app.h APP_FILE_OBJS, APP_PARAMS), in the host simulator through
fm1-base's tools/fm1_companion.py: every setting listed with its number and range, read and set; what is saved read as a
file, sent back and taken; a damaged or older file does no harm.
    python3 app/tests/companion_test.py HOST_SIMULATOR [OUT_DIR]"""
import struct
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "fm1-base/tools"))
C = __import__("fm1_companion")
fails = 0


def check(what, ok, got=""):
    global fails
    print(f"  {'ok  ' if ok else 'FAIL'} {what}" + (f": {got}" if not ok else ""))
    fails += not ok


def start(out):
    link = C.ServeLink([sys.argv[1], "--serve", str(out)])
    link.run(3500)
    return link, C.Client(link, tries=1)


def is_(link, what, v):
    r = link.cmd(f"expect {what} {v}")
    return not any("FAIL" in x for x in r), r


out = Path(sys.argv[2] if len(sys.argv) > 2 else tempfile.mkdtemp())
out.mkdir(parents=True, exist_ok=True)
link, c = start(out)

ps = c.params()
check("80 settings at most, numbered from 1", 0 < len(ps) <= 80 and [p["id"] for p in ps] == list(range(1, len(ps) + 1)),
      [p["id"] for p in ps])
check("each has its own short name", len({p["name"] for p in ps}) == len(ps) and all(0 < len(p["name"]) <= 12 for p in ps),
      [p["name"] for p in ps])
check("each starts inside its range", all(p["min"] <= p["default"] <= p["max"] for p in ps), ps)
check("a setting set", c.set(5, 77) == 77 and c.get([5]) == {5: 77}, c.get([5]))
check("the app has it", *is_(link, "set.5", 77))
check("no further than its range", c.set(5, 500) == 100, c.get([5]))

f = c.files()
check("one file, the settings", [x["name"] for x in f] == ["settings"], f)
c.set(2, 71)
link.run(40000)                                        # (left alone, it is saved by itself)
data = c.read(0)
magic, sets, envs = struct.unpack_from("<IBB", data)
check("saved by itself, the settings first", (magic, sets, envs) == (0x324D4C56, len(ps), 3) and data[8 + 1] == 71,
      data[:40].hex())
new = bytearray(data)
new[8 + 1] = 55
new[8 + 4] = 200                                       # out of its range: not taken
c.write(0, bytes(new))
check("a file sent back is taken at once", *is_(link, "set.2", 55))
check("what is out of range in it is not", *is_(link, "set.5", 40))
c.write(0, bytes(new[:8 + 20]))
check("a file cut short is not taken: as new", *is_(link, "set.2", 64))
old = struct.pack("<IBBBB", 0x324D4C56, 4, 2, 0, 0) + bytes([1, 60, 11, 12, 0, 61, 13, 14]) * 2 + bytes(8)
c.write(0, old)
check("a file with fewer settings and environments: what it has", is_(link, "set.1", 1)[0] and is_(link, "set.2", 61)[0]
      and is_(link, "set.4", 14)[0], "")
check("and the rest as new", *is_(link, "set.5", 50))
try:
    c.delete(0)
    check("the file cannot be deleted", False)
except C.CompanionError:
    check("the file cannot be deleted", True)
link.p.kill()
print(f"{fails} FAILED" if fails else "all ok")
sys.exit(1 if fails else 0)
