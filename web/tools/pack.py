#!/usr/bin/env python3
"""Packs files the page loads (gzip), each beside itself as NAME.packed, for web/www/engine-worker.js to unpack. Not
called .gz: some hosts say so in a header, and the browser would unpack it first.

    python3 web/tools/pack.py FILE ...
"""
import gzip, sys


def pack(path):
    with open(path, "rb") as f:
        packed = gzip.compress(f.read(), 9, mtime=0)
    with open(path + ".packed", "wb") as f:
        f.write(packed)
    return len(packed)


if __name__ == "__main__":
    for path in sys.argv[1:]:
        print(f"{path}.packed: {pack(path)} bytes")
