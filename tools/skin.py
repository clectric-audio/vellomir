#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 clectric.audio
"""Puts vellomir's skin (RemoteFM1Metadata.json: the pictures behind RemoteFM1's FM-1 and its colours) into a built
.rfm1, as the format's description says: https://github.com/Quixotic7/remotefm1format (docs/CAPABILITIES.md, Skin).

  tools/skin.py IN.rfm1 OUT.rfm1       (the same file twice gives the same bytes)"""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "fm1-base/tools"))
import rfm1_pack                                        # noqa: E402  (reads and writes a module's sections)

COLOURS = "body label bed key hi lo keyText knob mark bezel lcd ink led ledOff"         # all of these, or these five:
FIVE = "body key knob led bezel"


def picture(path):
    data = (ROOT / path).read_bytes()
    if len(data) > 4 * 1024 * 1024 or not data.startswith((b"\x89PNG", b"\xff\xd8")):
        sys.exit(f"{path}: a skin's picture is a PNG or a JPEG, 4 MiB at most")
    return data


def skin():
    """the skin's sections, out of RemoteFM1Metadata.json"""
    want = json.loads((ROOT / "RemoteFM1Metadata.json").read_text())["skin"]
    if want["dim"] < 0 or want["dim"] > 0.8:
        sys.exit("a skin's dim is 0 to 0.8")
    if set(want["theme"]) not in (set(COLOURS.split()), set(FIVE.split())):
        sys.exit(f"a skin's theme has these colours: {COLOURS}, or only {FIVE}")
    for role, colour in want["theme"].items():
        if not re.fullmatch(r"#[\dA-Fa-f]{6}", colour):
            sys.exit(f"the theme's {role} is {colour}, and not #RRGGBB")
    head = json.dumps(dict(skin=1, dim=want["dim"], theme=want["theme"]), separators=(",", ":"))
    return (rfm1_pack.section("rfm1.skin", head.encode())
            + rfm1_pack.section("rfm1.skin.background", picture(want["background"]))
            + rfm1_pack.section("rfm1.skin.background.landscape", picture(want["landscape"])))


def main(src, dst):
    old = Path(src).read_bytes()
    new, at, seen = old[:8], 8, set()
    for kind, start, end in rfm1_pack.sections(old):
        name = "" if kind else rfm1_pack.name(old, start)[0]
        seen.add(name)
        if not name.startswith("rfm1.skin"):            # (an older skin goes)
            new += old[at:end]
        at = end
    if "rfm1" not in seen:
        sys.exit(f"{src}: it has no rfm1 section, so it is not an .rfm1")
    add = skin()
    Path(dst).write_bytes(new + add)
    print(f"{dst}  {len(new) + len(add)} B, the skin {len(add)} B of it")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
