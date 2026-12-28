#!/usr/bin/env python3
"""Packs files the page loads (gzip), each beside itself as NAME.packed: web/www/engine-worker.js unpacks them, so what a visit costs does not hang on what
the host compresses. Not called .gz: some hosts then say so in a header, and the browser would unpack it before the page does.

    python3 web/tools/pack.py FILE ..."""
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
