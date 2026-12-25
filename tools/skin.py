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
FIVE = ["body", "key", "knob", "led", "bezel"]
ALL = ["body", "label", "bed", "key", "hi", "lo", "keyText", "knob", "mark", "bezel", "lcd", "ink", "led", "ledOff"]


def leb(n):
    out = bytearray()
    while True:
        n, b = n >> 7, n & 0x7F
        out.append(b | (0x80 if n else 0))
        if not n:
            return bytes(out)


def unleb(d, i):
    n = s = 0
    while True:
        b = d[i]
        n |= (b & 0x7F) << s
        i, s = i + 1, s + 7
        if not b & 0x80:
            return n, i


def sections(d):
    """a WebAssembly module's sections: [(id, its custom name or None, all its bytes)]"""
    if d[:8] != b"\0asm\x01\0\0\0":
        raise SystemExit("not a WebAssembly module")
    out, i = [], 8
    while i < len(d):
        kind, (n, j) = d[i], unleb(d, i + 1)
        name = None
        if kind == 0:
            k, a = unleb(d, j)
            name = d[a:a + k].decode()
        out.append((kind, name, d[i:j + n]))
        i = j + n
    return out


def custom(name, body):
    b = leb(len(name)) + name.encode() + body
    return b"\0" + leb(len(b)) + b


def picture(path):
    p = ROOT / path
    d = p.read_bytes()
    if not (d[:8] == b"\x89PNG\r\n\x1a\n" or d[:3] == b"\xff\xd8\xff"):
        raise SystemExit(f"{path}: neither PNG nor JPEG")
    if len(d) > 4 << 20:
        raise SystemExit(f"{path}: over 4 MiB")
    return d


def skin():
    """the skin's sections, from RemoteFM1Metadata.json"""
    s = json.loads((ROOT / "RemoteFM1Metadata.json").read_text()).get("skin")
    if not s:
        raise SystemExit("RemoteFM1Metadata.json has no skin")
    dim, theme = s.get("dim", 0), s.get("theme")
    if not 0 <= dim <= 0.8:
        raise SystemExit("skin.dim: 0 to 0.8")
    if theme is not None and (sorted(theme) not in (sorted(FIVE), sorted(ALL))
                              or not all(re.fullmatch("#[0-9A-Fa-f]{6}", c) for c in theme.values())):
        raise SystemExit("skin.theme: the five colours, or all fourteen, each #RRGGBB")
    head = {"skin": 1, "dim": dim} | ({"theme": theme} if theme else {})
    out = [custom("rfm1.skin", json.dumps(head, separators=(",", ":")).encode())]
    for key, name in (("background", "rfm1.skin.background"), ("landscape", "rfm1.skin.background.landscape")):
        if key in s:
            out.append(custom(name, picture(s[key])))
    return out


def main():
    src, dst = sys.argv[1:3]
    d = Path(src).read_bytes()
    parts = [b for _, name, b in sections(d) if not (name or "").startswith("rfm1.skin")]
    if not any(name == "rfm1" for _, name, _ in sections(d)):
        raise SystemExit(f"{src}: no rfm1 section: not an .rfm1")
    out = d[:8] + b"".join(parts + skin())
    Path(dst).write_bytes(out)
    print(f"{dst}  {len(out)} B, the skin {len(out) - 8 - sum(map(len, parts))} B of it")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    main()
