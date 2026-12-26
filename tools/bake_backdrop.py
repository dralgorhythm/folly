#!/usr/bin/env python3
"""Bakes a world backdrop PNG from the visual package into the card's stored format (gfx/Backdrop.h: "NBD1", 4 bits a pixel, raw).
A sheet of figures (OUT_cast.nbd, gfx/Cast.h) is stored without the rows at its end that are the same as the one before them.

    bake_backdrop.py SRC.png OUT.nbd        writes OUT.nbd; prints its size, art pixel and the frame hash
    bake_backdrop.py SRC.png --hash         only the frame hash
    bake_backdrop.py --self-test            the refusals, on made-up colours (no Pillow needed: ctest bake_backdrop_rules)

Refuses a picture that is not 960 x 540, has more than 16 colours, has a colour that is not an exact RGB565 value, or would store over 40 KB. The art pixel is the largest of 3, 2, 1 that the picture
is drawn in exactly. The frame hash is FNV-1a (32-bit) over the 960 x 540 RGB565 pixels, little-endian, row-major, worked out from the PNG
itself and not from the stored file: tests/board/test_backdrop.cpp holds the firmware's raster to it (the bit-identical golden).
On the card the file goes to /FOLLY/BD/bdNNNNN.nbd, NNNNN the world's unit id or the picture's number (five digits) (firmware/src/core/Id.h, PictureId.h). Needs Pillow and numpy."""
import argparse, struct, sys

W, H, MAX_COLOURS, MAX_BYTES, HEADER = 960, 540, 16, 40 * 1024, 44

def rgb565(c):
    """gfx::rgb565: rounded, not truncated."""
    r, g, b = (int(v) for v in c)
    return (((r * 31 + 127) // 255) << 11) | (((g * 63 + 127) // 255) << 5) | ((b * 31 + 127) // 255)

def exact(c):
    """The colour is one RGB565 value as the kit shows it (nemkit._snap_arr)."""
    return all(int(v) == round(round(int(v) * bits / 255) * 255 / bits) for v, bits in zip(c, (31, 63, 31)))

def colour_problem(cols):
    """Why these distinct colours cannot be a backdrop, or None."""
    if len(cols) > MAX_COLOURS:
        return f"{len(cols)} colours; the limit is {MAX_COLOURS}"
    bad = [tuple(int(v) for v in c) for c in cols if not exact(c)]
    if bad:
        return f"{len(bad)} colours are not exact RGB565 values, e.g. #{bad[0][0]:02x}{bad[0][1]:02x}{bad[0][2]:02x}"
    return None

def load(path):
    import numpy as np
    from PIL import Image
    a = np.array(Image.open(path).convert("RGB"))
    if a.shape[:2] != (H, W):
        sys.exit(f"{path}: must be {W}x{H}, is {a.shape[1]}x{a.shape[0]}")
    cols = np.unique(a.reshape(-1, 3), axis=0)
    problem = colour_problem(cols)
    if problem:
        sys.exit(f"{path}: {problem}")
    return a, cols

def frame_hash(a):
    import numpy as np
    px = ((a[..., 0].astype(np.uint32) * 31 + 127) // 255 << 11) | ((a[..., 1].astype(np.uint32) * 63 + 127) // 255 << 5) | \
         ((a[..., 2].astype(np.uint32) * 31 + 127) // 255)
    h = 2166136261
    for byte in px.astype("<u2").tobytes():
        h = ((h ^ byte) * 16777619) & 0xFFFFFFFF
    return h

def art_pixel(a):
    import numpy as np
    for s in (3, 2, 1):
        if W % s == 0 and H % s == 0 and (W // s) % 2 == 0:
            small = a[::s, ::s]
            if np.array_equal(np.repeat(np.repeat(small, s, 0), s, 1), a):
                return s
    return 1

def bake(a, cols):
    import numpy as np
    s = art_pixel(a)
    small = a[::s, ::s]
    pal = sorted(rgb565(c) for c in cols)   # a fixed order: the same picture always bakes to the same bytes
    order = {v: i for i, v in enumerate(pal)}
    idx = np.array([order[rgb565(c)] for c in small.reshape(-1, 3)], dtype=np.uint8)
    packed = (idx[0::2] | (idx[1::2] << 4)).astype(np.uint8)
    h, w = small.shape[:2]
    head = b"NBD1" + struct.pack("<BBHHH", s, len(pal), 0, w, h) + struct.pack("<16H", *(pal + [0] * (MAX_COLOURS - len(pal))))
    assert len(head) == HEADER
    return head + packed.tobytes(), s

def trim(data):
    """The same picture without the rows at its end that repeat the last one stored, and their number in its header."""
    w, h = struct.unpack_from("<HH", data, 8)
    half = w // 2
    rows = [data[HEADER + y * half:HEADER + (y + 1) * half] for y in range(h)]
    n = h
    while n > 1 and rows[n - 2] == rows[h - 1]:
        n -= 1
    return data[:6] + struct.pack("<H", h - n) + data[8:HEADER + n * half]

def self_test():
    shown = lambda v, bits: round(round(v * bits / 255) * 255 / bits)   # every exact value of one channel
    ok = [(shown(i * 8, 31), shown(i * 4, 63), shown(255 - i * 8, 31)) for i in range(16)]
    assert len(set(ok)) == 16 and colour_problem(ok) is None, "16 exact colours pass"
    assert "limit is 16" in (colour_problem(ok + [(shown(200, 31), 0, 0)]) or ""), "a 17th colour is refused"
    assert "not exact" in (colour_problem([(1, 0, 0)]) or ""), "a red between two RGB565 steps is refused"
    assert "not exact" in (colour_problem([(0, 2, 0)]) or ""), "a green between two steps is refused"
    assert all(exact((v, v, v)) for v in (0, 255)), "black and white are exact"
    assert rgb565((255, 255, 255)) == 0xFFFF and rgb565((0, 0, 0)) == 0, "gfx::rgb565"
    sheet = b"NBD1" + struct.pack("<BBHHH", 1, 2, 0, 4, 5) + bytes(32) + bytes([1, 0, 0, 1, 0, 0, 0, 0, 0, 0])   # 4 x 5, blank from its third row on
    assert trim(sheet) == sheet[:6] + b"\x02\x00" + sheet[8:-4], "the blank rows go, but for the first of them"
    full = sheet[:-1] + b"\x01"
    assert trim(full) == full, "a sheet used down to its last row stays whole"
    print("bake_backdrop rules: ok")

def main():
    if sys.argv[1:] == ["--self-test"]:
        return self_test()
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("src")
    ap.add_argument("out", nargs="?")
    ap.add_argument("--hash", action="store_true", help="print only the frame hash")
    o = ap.parse_args()
    a, cols = load(o.src)
    if o.hash or not o.out:
        print(f"{frame_hash(a):08x}")
        return
    data, s = bake(a, cols)
    if o.out.endswith("_cast.nbd"):
        data = trim(data)
    if len(data) > MAX_BYTES:
        sys.exit(f"{o.src}: stores as {len(data)} bytes at a {s} px art pixel; the limit is {MAX_BYTES} (draw it at 3 px art pixels)")
    with open(o.out, "wb") as f:
        f.write(data)
    print(f"{o.out}: {len(data)} bytes, art pixel {s}, {len(cols)} colours, frame {frame_hash(a):08x}")

if __name__ == "__main__":
    main()
