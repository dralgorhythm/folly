#!/usr/bin/env python3
"""Checks the two release packages before anybody else sees them (docs/RELEASE.md).

    tools/release_check.py INSTALL.zip SITE.zip

One clean commit in the image and in both LICENSES.txt; the firmware file as the stock bootloader wants it; the
licences, the notices and every sample pack's credits in place; and the name Nemesis only where it says whose work Folly
is built on.
"""
import os, re, struct, sys, zipfile, zlib

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
IMAGE = re.compile(r"Drumboy_Pro_Fw_[^/]*\.bin")  # any the stock bootloader would install
NOTICES = ("Randomwaves", "Ulf Sandfrost", "tonal", "STMicroelectronics", "Apache License", "FatFs", "Chakra Petch", "IBM Plex Mono", "newlib", "HYG database", "ESC-10", "Speech Commands", "Versilian")
WEB_NOTICES = ("Ulf Sandfrost", "tonal", "Emscripten", "musl", "Mansalva", "Rosario", "HYG database")
# the last two: a name in the code, a C++ type; ", which": the thanks on CREDITS, app/Thanks.h
CREDIT = re.compile(rb"(based on|modified version of|built on|came with) nemesis|and on nemesis by ulf|\0nemesis, which |window\.Nemesis|N7nemesis3dsp", re.I)
CREDIT_FILES = ("LICENSES.txt", "credits.html", "manual.html")  # whole texts about whose work it is
# a pack's CREDITS.TXT, as tools/sample_pack.py writes it
SOURCE = re.compile(r"^  \w+: (.+?) \(https?://.*?\), by .*?, licence (\S+)", re.M)
bad = []


def check(ok, what):
    if not ok:
        bad.append(what)


def text(z, name):
    return z.read(name).decode("utf-8").replace("\r\n", "\n") if name in z.namelist() else ""


def common(z, which, notices):
    """The commit a package says it is from."""
    licences = text(z, "LICENSES.txt")
    check(text(z, "COPYING.txt") == open(os.path.join(ROOT, "LICENSE"), encoding="utf-8").read(), f"{which}: COPYING.txt is not the GPL as in LICENSE")
    for n in notices:
        check(n in licences, f"{which}: LICENSES.txt does not name {n}")
    for name in z.namelist():
        if name.endswith((".zip", ".pdf", ".png", ".wav")) or name.rsplit("/", 1)[-1] in CREDIT_FILES:
            continue
        for m in re.finditer(rb"nemesis", z.read(name), re.I):
            near = z.read(name)[max(0, m.start() - 24):m.end() + 8]
            check(CREDIT.search(near), f"{which}: {name} says Nemesis: {near!r}")
    m = re.search(r"built from commit (\S+) of", licences)
    check(m and re.fullmatch(r"[0-9a-f]{40}", m.group(1)), f"{which}: made from files that no commit has, or from none: {m and m.group(1)}")
    return m.group(1) if m else ""


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    install, site = (zipfile.ZipFile(p) for p in sys.argv[1:])
    commit = common(install, "install", NOTICES)
    check(common(site, "site", WEB_NOTICES) == commit, "the two packages are from different commits")

    images = [n for n in install.namelist() if IMAGE.fullmatch(n)]
    check(len(images) == 1, f"install: {len(images)} firmware files at the top")
    for n in images:
        b = install.read(n)
        size, crc = struct.unpack("<II", b[28:36])
        check(b[:24] == b"RW_DRUMBOY_PRO_FIRMWARE " and size == len(b) - 36 and crc == zlib.crc32(b[36:]), f"install: {n} is not a whole package")
        check(commit[:12].encode() + b"\0" in b, f"install: the image does not hold the commit {commit[:12]}")
        check(n in text(install, "INSTALL.txt"), f"install: INSTALL.txt does not name {n}")
        print(f"{n}: commit {commit[:12]}, {size} bytes, CRC {crc:08x}")
    names = install.namelist()
    for pack in sorted({n.split("/")[2] for n in names if n.startswith("FOLLY/PACKS/") and n.count("/") > 2}):
        check(f"FOLLY/PACKS/{pack}/CREDITS.TXT" in names, f"install: the pack {pack} has no CREDITS.TXT")
        # LICENSES.txt names whoever's licence asks for it
        for source, licence in SOURCE.findall(text(install, f"FOLLY/PACKS/{pack}/CREDITS.TXT")):
            check(licence.startswith("CC0") or source.split(",")[0] in text(install, "LICENSES.txt"), f"install: LICENSES.txt does not name {source} ({licence}), which {pack} is made from")
    # a sample folder's first word is its pack
    for folder in sorted({n.split("/")[2] for n in names if n.startswith("FOLLY/SAMPLES/")}):
        check(f"FOLLY/PACKS/{folder.split()[0]}/CREDITS.TXT" in names, f"install: the samples in {folder} have no credits")
    for n in names:
        if n.startswith("FOLLY/SAMPLES/") and n.endswith(".wav"):
            folder, file = n.split("/")[2:]
            check(f"{folder}/{file} <- " in text(install, f"FOLLY/PACKS/{folder.split()[0]}/CREDITS.TXT"), f"install: no credit says what {n} is made from")
    # a player's folder in a release would replace the player's own
    beside = {n.split("/")[0] for n in names if "/" in n} - {"FOLLY"}
    check(not beside, f"install: {', '.join(sorted(beside))} beside FOLLY")
    for need in ("FOLLY/PHRASES/", "FOLLY/PRESETS/", "FOLLY/KITS/", "FOLLY/BD/"):
        check(any(n.startswith(need) for n in names), f"install: no {need}")
    # the files the firmware opens by name: without one it goes on and says nothing
    for need in ("FOLLY/KNOCK.TXT", "FOLLY/KITS/ALTS.TXT", "FOLLY/PACKS/PRISM/BANKS.NPK", "FOLLY/BD/SPLASH.NBD"):
        check(need in names, f"install: no {need}")

    for need in ("index.html", "credits.html", "manual.html", "drumboy.wasm", "fonts/OFL-Mansalva.txt", "fonts/OFL-Rosario.txt", "downloads/folly-manual.pdf", "downloads/folly-cheat-sheet.pdf", "downloads/folly-cheat-sheet-letter.pdf"):
        check(need in site.namelist(), f"site: no {need}")
    for src in re.findall(r'(?:data-src|data-quiet|data-a|poster)="([^"]*)"', text(site, "index.html")):
        check(src in site.namelist(), f"site: index.html plays {src}, which is not there")
    version = open(os.path.join(ROOT, "docs/VERSION.txt"), encoding="utf-8").read().strip()
    page, repo = text(site, "install.html"), "https://github.com/dralgorhythm/folly"
    check(f'href="{repo}/releases/download/v{version}/{os.path.basename(sys.argv[1])}"' in page, f"site: install.html does not offer {os.path.basename(sys.argv[1])} of the release v{version}")
    check(f'href="{repo}/tree/v{version}"' in page, f"site: install.html does not link the source of v{version}")
    check(not any(n.endswith("install.zip") for n in site.namelist()), "site: it holds a copy of the install package")

    for b in dict.fromkeys(bad):
        print("FAIL", b)
    print(f"{len(bad)} to fix" if bad else "both packages are ready to hand over")
    return bool(bad)


if __name__ == "__main__":
    sys.exit(main())
