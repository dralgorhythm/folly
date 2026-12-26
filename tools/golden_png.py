#!/usr/bin/env python3
"""The screen references from raw grey (.pgm) to PNG, pixel for pixel: tools/golden_png.py [tests/app/golden]

Each tests/app/golden/<state>.pgm becomes <state>.png (8-bit grey, no loss), is read back and compared with the pixels it came from, and only then is
the .pgm removed. The .hash files are not touched: screens_golden_test must pass on the result as it stands, which shows that the pictures are what
the firmware draws. Run once, when the references changed format; kept so that the step can be made again on a later main in a minute."""
import glob, os, struct, sys, zlib

W, H = 960, 540


def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def png(grey):
    rows = b"".join(b"\0" + grey[y * W:(y + 1) * W] for y in range(H))
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 0, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b"")


def pixels(data):   # of a PNG this tool wrote
    at, z = 8, b""
    while at < len(data):
        n, kind = struct.unpack(">I4s", data[at:at + 8])
        if kind == b"IDAT": z += data[at + 8:at + 8 + n]
        at += 12 + n
    rows = zlib.decompress(z)
    assert all(rows[y * (W + 1)] == 0 for y in range(H))
    return b"".join(rows[y * (W + 1) + 1:(y + 1) * (W + 1)] for y in range(H))


def main():
    folder = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "tests", "app", "golden")
    before = after = n = 0
    for path in sorted(glob.glob(os.path.join(folder, "*.pgm"))):
        raw = open(path, "rb").read()
        head = b"P5\n%d %d\n255\n" % (W, H)
        if not raw.startswith(b"P5") or len(raw) < W * H: sys.exit(f"{path}: not a {W}x{H} P5")
        grey = raw[len(raw) - W * H:]
        if len(raw) - W * H > len(head) + 8: sys.exit(f"{path}: a header longer than expected")
        out = png(grey)
        if pixels(out) != grey: sys.exit(f"{path}: the PNG does not read back as the picture")
        open(path[:-4] + ".png", "wb").write(out)
        os.remove(path)
        before += len(raw); after += len(out); n += 1
    print(f"{n} pictures: {before} B of .pgm are {after} B of .png, each read back and the same pixel for pixel")


if __name__ == "__main__":
    main()
