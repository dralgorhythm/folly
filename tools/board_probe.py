#!/usr/bin/env python3
"""The first look at a Drumboy through the debug probe, and a copy of its whole flash. It only reads.

    board_probe.py look                                attach; print the chip, its protection and who is running
    board_probe.py backup DIR [--bin INSTALLED.bin]    copy all 1 MB twice, compare, and save it in DIR; with --bin, also
                                                       check that this build is the one on the board
    board_probe.py --self-test                         against a made-up board: no probe, no OpenOCD

Any build may be on the board. STOP the music before a backup. The bootloader in the first 128 KB came with the unit and
is not ours to publish, so DIR may not be inside this repository. Only `mdw` and `dump_image` reach OpenOCD from here: a
locked chip is left alone, since unlocking one erases it, bootloader included. Power-cycle the board afterwards: attaching
leaves the chip's debug clocks on. Wiring: docs/BOARD_TESTING.md, Tier 1.
"""
import hashlib, json, os, re, socket, struct, sys, tempfile, threading, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import board_script as bs

ROOT = os.path.abspath(os.path.join(HERE, ".."))
FLASH, SIZE, APP, PIECE = 0x08000000, 0x100000, 0x08020000, 0x10000
IDCODE, FLASH_KB, OPTSR, WPSN, VTOR = 0x5C001000, 0x1FF1E880, 0x5200201C, 0x52002038, 0xE000ED08
OPEN = 0xAA   # OPTSR's protection byte


class ReadOnly(bs.Ocd):
    def cmd(self, c):
        if not re.fullmatch(r"mdw 0x[0-9a-fA-F]+ \d+|dump_image \S+ 0x[0-9a-f]+ \d+", c):
            raise bs.Fail("not sent, this tool only reads: " + c)
        return super().cmd(c)


def look(ocd):
    chip = ocd.read_words(IDCODE, 1)[0]
    if chip & 0xFFF != 0x483:
        raise bs.Fail("this is not an STM32H723 (IDCODE %08x)" % chip)
    opt = ocd.read_words(OPTSR, 1)[0]
    rdp = opt >> 8 & 0xFF
    print("chip %08x  optsr %08x  protection %02x (%s)" % (chip, opt, rdp, "open" if rdp == OPEN else "LOCKED"))
    if rdp != OPEN:
        raise bs.Fail("the chip is locked. Stop here: unplug the probe and power-cycle. Never unlock it: that erases the bootloader")
    kb, wpsn, vtor = ocd.read_words(FLASH_KB, 1)[0] & 0xFFFF, ocd.read_words(WPSN, 1)[0], ocd.read_words(VTOR, 1)[0]
    who = "Folly or the stock firmware" if vtor == APP else "the bootloader" if vtor in (0, FLASH) else "unknown"
    print("flash %d KB  write protection %02x (ff: none)  running from %08x (%s)" % (kb, wpsn & 0xFF, vtor, who))
    if kb * 1024 != SIZE:
        raise bs.Fail("%d KB of flash, not the 1024 this tool copies" % kb)
    return dict(idcode=chip, optsr=opt, wpsn=wpsn, vtor=vtor)


def read(ocd, start, size):
    return b"".join(ocd.dump(a, min(PIECE, start + size - a)) for a in range(start, start + size, PIECE))


def same(found, path):
    want = open(path, "rb").read()
    n = next((i for i, (a, b) in enumerate(zip(found, want)) if a != b), None)
    if n is not None or len(found) < len(want):
        raise bs.Fail("%s is not the build on the board: they differ at %08x" % (path, APP + (len(found) if n is None else n)))
    print("the board runs %s, all %d bytes" % (path, len(want)))


def same_image(ocd, path):
    same(read(ocd, APP, os.path.getsize(path)), path)


def backup(ocd, folder, installed=None):
    folder = os.path.realpath(folder)
    if os.path.commonpath([folder, os.path.realpath(ROOT)]) == os.path.realpath(ROOT):
        raise bs.Fail("%s is inside the repository: keep the copy somewhere private" % folder)
    out = os.path.join(folder, "drumboy-flash.bin")
    if os.path.exists(out):
        raise bs.Fail("%s is there already: it stays as it is" % out)
    regs = look(ocd)
    copies = []
    for k in 1, 2:
        t0 = time.time()
        copies.append(read(ocd, FLASH, SIZE))
        print("copy %d: %d bytes in %.0f s" % (k, SIZE, time.time() - t0), flush=True)
    if copies[0] != copies[1]:
        raise bs.Fail("the two copies differ, nothing saved: check the wires, and that the music is stopped")
    stack, start = struct.unpack_from("<II", copies[0])
    if stack >> 24 not in (0x20, 0x24, 0x30, 0x38) or not FLASH <= start < APP:
        raise bs.Fail("no bootloader in the first sector (it starts %08x %08x), nothing saved" % (stack, start))
    os.makedirs(folder, exist_ok=True)
    open(out, "wb").write(copies[0])
    sha = lambda b: hashlib.sha256(b).hexdigest()
    json.dump(dict({k: "%08x" % v for k, v in regs.items()}, read=time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), sha256=sha(copies[0]), bootloader_sha256=sha(copies[0][:APP - FLASH])),
              open(os.path.join(folder, "drumboy-flash.json"), "w"), indent=1)
    print("saved %s\nsha256 %s" % (out, sha(copies[0])))
    if installed:
        same(copies[0][APP - FLASH:], installed)


class FakeBoard:
    """OpenOCD's telnet port over a made-up flash: it echoes, answers and prompts as 0.12 does."""

    def __init__(self, flash, optsr=0x0306AAD0, flaky=False):
        self.flash, self.words, self.flaky, self.dumps, self.seen = flash, {IDCODE: 0x10016483, FLASH_KB: 1024, OPTSR: optsr, WPSN: 0xFF, VTOR: APP}, flaky, 0, []
        self.srv = socket.create_server(("127.0.0.1", 0))
        bs.PORT = self.srv.getsockname()[1]
        threading.Thread(target=self.serve, daemon=True).start()

    def serve(self):
        c, _ = self.srv.accept()
        c.sendall(b"\xff\xfb\x03\xff\xfe\x01Open On-Chip Debugger\r\n\r> ")
        for line in c.makefile("r"):
            f = line.split()
            self.seen.append(f[0])
            a = int(f[-2], 16)
            answer = "dumped"
            if f[0] == "mdw":
                answer = "0x%08x: %08x " % (a, self.words[a])
            else:
                self.dumps += 1
                piece = bytearray(self.flash[a - FLASH:a - FLASH + int(f[-1])])
                if self.flaky and self.dumps == 20:
                    piece[5] ^= 1
                open(f[1], "wb").write(piece)
            c.sendall((line.strip() + "\r\n" + answer + "\r\n\r> ").encode())


def self_test():
    app = bytes(range(1, 252)) * 800
    boot = struct.pack("<II", 0x20020000, 0x08000301) + b"\x11" * 5000
    good = (boot.ljust(APP - FLASH, b"\xff") + app).ljust(SIZE, b"\xff")
    bad = []
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, "app.bin")
        open(path, "wb").write(app)
        wrong = os.path.join(tmp, "other.bin")
        open(wrong, "wb").write(app[:-1] + b"\0")
        cases = [
            ("a good board", dict(flash=good), path, None),
            ("a locked chip", dict(flash=good, optsr=0x0306BBD0), path, "locked"),
            ("a bit that flips between the copies", dict(flash=good, flaky=True), path, "differ, nothing saved"),
            ("another build on the board", dict(flash=good), wrong, "not the build"),
            ("an empty first sector", dict(flash=b"\xff" * (APP - FLASH) + good[APP - FLASH:]), path, "no bootloader"),
        ]
        for i, (what, board, installed, want) in enumerate(cases):
            fake, folder, said = FakeBoard(**board), os.path.join(tmp, str(i)), None
            ocd = ReadOnly()
            try:
                backup(ocd, folder, installed)
            except bs.Fail as e:
                said = str(e)
            saved = os.path.exists(os.path.join(folder, "drumboy-flash.bin"))
            if (want is None) != (said is None) or want and want not in said or saved != (installed == wrong or want is None):
                bad.append("%s: %s, %ssaved" % (what, said, "" if saved else "not "))
            if want == "locked" and "dump_image" in fake.seen:
                bad.append("a locked chip was read on")
            for c in "flash write_image x 0x08000000", "reset run", "mww 0x52002008 1", "mdw 0x0 1; halt", "stm32h7x unlock 0":
                try:
                    ocd.cmd(c)
                    bad.append("sent: " + c)
                except bs.Fail:
                    pass
            ocd.close()
        if open(os.path.join(tmp, "0", "drumboy-flash.bin"), "rb").read() != good:
            bad.append("the saved copy is not the flash")
        for folder, want in (os.path.join(ROOT, "x"), "inside the repository"), (os.path.join(tmp, "0"), "there already"):
            try:
                backup(None, folder)
                bad.append("took " + folder)
            except bs.Fail as e:
                if want not in str(e):
                    bad.append(str(e))
    for e in bad:
        print("FAILED self-test: " + e)
    print("board_probe self-test: %s" % ("%d wrong" % len(bad) if bad else "%d boards, no write sent" % len(cases)))
    return 1 if bad else 0


def main(argv):
    if argv == ["--self-test"]:
        return self_test()
    if argv != ["look"] and not (argv[:1] == ["backup"] and (len(argv) == 2 or len(argv) == 4 and argv[2] == "--bin")):
        print(__doc__)
        return 2
    ocd = ReadOnly()
    try:
        look(ocd) if argv[0] == "look" else backup(ocd, argv[1], argv[3] if len(argv) == 4 else None)
    finally:
        ocd.close()
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv[1:]))
    except bs.Fail as e:
        sys.exit("FAILED " + str(e))
