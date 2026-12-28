#!/usr/bin/env python3
"""Gives a copy of the site one version: every page asks for its styles, scripts, engine and data as NAME?v=HASH, the hash of all of them.
A browser keeps a file for some minutes after a visit (GitHub Pages: ten). Without this, a page of one publish can meet a script of the one before.

    python3 web/tools/stamp.py DIR      DIR: a copy of web/www, never web/www itself (tools/make_site_zip.sh)
    python3 web/tools/stamp.py --self-test"""
import hashlib, os, re, sys, tempfile

PAGE = re.compile(r'((?:src|href)="[\w-]+\.(?:js|css))(?=")')
# what a script loads: another module, the worker, the worklet, the lesson. (engine-worker.js hands its own version on to all that it loads)
SCRIPT = re.compile(r'((?:\bfrom |\bnew Worker\(|\baddModule\(|\bfetch\()"[\w./-]+\.(?:js|json))(?=")')


def stamp(folder):
    names = sorted(os.path.relpath(os.path.join(d, f), folder).replace(os.sep, "/") for d, _, files in os.walk(folder) for f in files)
    at = lambda n: os.path.join(folder, n)
    whole = hashlib.sha256()
    for n in names:
        if "/" not in n and n.endswith((".js", ".css", ".wasm", ".json")) or n.startswith("data/"):
            with open(at(n), "rb") as f:
                whole.update(f"{n}\0".encode() + hashlib.sha256(f.read()).digest())
    version, marks = whole.hexdigest()[:8], {}
    for n in names:
        rule = PAGE if n.endswith(".html") else SCRIPT if n.endswith(".js") and n != "drumboy.js" else None
        if "/" in n or not rule:
            continue
        with open(at(n), encoding="utf-8") as f:
            text, marks[n] = rule.subn(rf"\1?v={version}", f.read())
        with open(at(n), "w", encoding="utf-8") as f:
            f.write(text)
    return version, marks


def self_test():
    with tempfile.TemporaryDirectory() as d:
        files = {"online.html": '<link href="site.css"><script src="app.js"></script><a href="manual.html">', "site.css": "a{}", "drumboy.wasm": "1",
                 "app.js": 'import { $ } from "./app-dom.js";\nnew Worker("engine-worker.js"); addModule("sound-worklet.js"); fetch("lesson-play-it.json")'}
        def make():
            for n, t in files.items():
                with open(os.path.join(d, n), "w") as f:
                    f.write(t)
            return stamp(d)
        (one, marks), (same, _) = make(), make()
        page, script = (open(os.path.join(d, n)).read() for n in ("online.html", "app.js"))
        files["drumboy.wasm"] = "2"
        other, _ = make()
    good = one == same != other and marks == {"online.html": 2, "app.js": 4} and f'href="site.css?v={one}"' in page and 'href="manual.html"' in page and f'"./app-dom.js?v={one}"' in script
    print("stamp self-test:", "ok" if good else "FAILED")
    return not good


if __name__ == "__main__":
    if sys.argv[1:] == ["--self-test"]:
        sys.exit(self_test())
    version, marks = stamp(sys.argv[1])
    print(f"site version {version}: {sum(marks.values())} places in {len(marks)} files")
