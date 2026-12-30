#!/usr/bin/env python3
"""Writes web/www/install.html from docs/INSTALL.txt.
    make_install_page.py             write the page
    make_install_page.py --before-release FILE   write FILE, the page without a download, for before this version is out
                                                 (tools/make_site_zip.sh)
    make_install_page.py --check     exit 1 if the page is stale, or if a page calls this release a beta
"""
import glob, html, json, os, re, subprocess, sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
read = lambda name: open(os.path.join(ROOT, name), encoding="utf-8").read()
VERSION = read("docs/VERSION.txt").strip()
REPO = "https://github.com/dralgorhythm/folly"
RELEASE = f"{REPO}/releases/download/v{VERSION}"  # the tag docs/RELEASE.md makes
ZIP = f"{RELEASE}/folly-{VERSION}-install.zip"
SOURCE = f"{REPO}/tree/v{VERSION}"  # the GPL: this very version's source, beside its download
text = read("docs/INSTALL.txt").replace("@VERSION@", VERSION).replace("@FILE@", VERSION.replace(".", "_"))
blocks = [b.strip("\n") for b in re.split(r"\n\s*\n", text) if b.strip()]
blocks.pop(0)  # the title: the page has its own

out, opened = [], False


def close():
    global opened
    if opened:
        out.append("  </section>")
    opened = False


for b in blocks:
    lines = b.split("\n")
    if len(lines) == 1 and lines[0].replace("macOS", "MACOS") == lines[0].replace("macOS", "MACOS").upper() and re.search("[A-Z]", lines[0]):
        close()
        warn = lines[0].startswith("PLEASE READ")
        out.append('  <section class="box%s"><h2 class="box-head">%s</h2>' % (" warn" if warn else "", html.escape(lines[0].capitalize().replace("macos", "macOS").replace("windows", "Windows"))))
        opened = True
    elif re.match(r"\d+\. ", lines[0]):
        out.append('    <ol class="steps">' + "".join("<li>%s</li>" % html.escape(re.sub(r"^\d+\. ", "", l)) for l in lines) + "</ol>")
    elif lines[0].startswith("- "):
        out.append('    <ul class="steps">' + "".join("<li>%s</li>" % html.escape(re.sub(r"\s{2,}", ": ", l[2:])) for l in lines) + "</ul>")
    else:
        if not opened:
            out.append('  <section class="box">')
            opened = True
        out.append("    <p>%s</p>" % html.escape(" ".join(lines)))
close()

# the start page's three drawings of the job
SHOWN = {"i-copy": "Copy the card", "i-put": "Add two things", "i-on": "Switch on"}
drawn = subprocess.run(["node", "--input-type=module", "-e", f'import D from "./web/guide/draw.mjs"; console.log(JSON.stringify({json.dumps(list(SHOWN))}.map((n) => D[n]())))'],
                       cwd=ROOT, capture_output=True, text=True)
if drawn.returncode:
    sys.exit("FAILED: install page: web/guide/draw.mjs drew nothing (Node 22 or newer is needed)\n" + drawn.stderr)
put = '  <div class="put">' + "".join(f"<figure>{svg}<figcaption>{says}</figcaption></figure>" for svg, says in zip(json.loads(drawn.stdout), SHOWN.values())) + "</div>"

page = """<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<link rel="icon" type="image/png" href="img/icon.png">
<title>Install Folly, custom firmware for the Drumboy Pro</title>
<meta name="description" content="How to put Folly, free custom firmware, on a Randomwaves Drumboy Pro with its SD card, and how to go back to the original firmware.">
<link rel="stylesheet" href="site.css">
</head>
<body class="site">
<a class="skip" href="#top">Skip to the page</a>
<header id="bar" class="menubar"></header>
<main id="top" class="wrap">
  <section class="heading"><h1>Install Folly</h1></section>
  <section class="box">
    <p>These steps are for the Randomwaves Drumboy Pro, a drum machine. Folly replaces its firmware, the software it runs.</p>
    <p>Without a Drumboy Pro there is nothing to install. <a href="online.html">Play Folly in your browser</a>.</p>
  </section>
%s
  <section class="box">
    <p>The download is a zip file. In it are the firmware, which is one .bin file, a FOLLY folder with its sounds and pictures, and these instructions. Your samples are already on your Drumboy's card and are not changed. Read the steps below first.</p>
    <p class="btns"><a class="btn go" id="download" href="%s">Download Folly %s</a></p>
    <p>Its <a id="source" href="%s">source code</a> is on GitHub.</p>
  </section>
%s
  <section class="box"><h2 class="box-head">It is on. Now what?</h2><p><a href="online.html#play-it">The first minute</a>, in your browser. Then <a href="manual.html#play">the manual</a>.</p></section>
</main>
<script src="site.js"></script>
</body>
</html>
""" % (put, ZIP, VERSION, SOURCE, "\n".join(out))
PAGE = "web/www/install.html"
if "--before-release" in sys.argv:
    offer = page[page.index("    <p>The download is a zip file."):page.index("  </section>", page.index('id="source"'))]
    wait = f"""    <p id="wait">Folly {VERSION} is not out yet. These are the steps for when it is. Until then, <a href="online.html">play it in your browser</a>.</p>
    <p>Its <a id="source" href="{REPO}">source code</a> is on GitHub.</p>
"""
    open(sys.argv[sys.argv.index("--before-release") + 1], "w", encoding="utf-8").write(page.replace(offer, wait))
    sys.exit()
if "--check" not in sys.argv:
    open(os.path.join(ROOT, PAGE), "w", encoding="utf-8").write(page)
    sys.exit(print(PAGE))
wrong = [] if read(PAGE) == page else [f"{PAGE} is not what docs/INSTALL.txt makes: tools/make_install_page.py"]
said = ["README.md", "docs/INSTALL.txt", "docs/RELEASE.md"] + [os.path.relpath(f, ROOT) for d in ("web/guide/*", "web/manual/*.*", "web/www/install.html", "web/www/online.html", "web/www/*.js") for f in glob.glob(os.path.join(ROOT, d))]
for name in said:  # not the generated pages; Nemesis had betas, and the lines that credit it say so
    wrong += [f"{name}:{n}: calls this release a beta" for n, line in enumerate(read(name).split("\n"), 1) if re.search(r"\bbeta", line, re.I) and "Nemesis" not in line]
for w in wrong:
    print(f"FAILED: install page: {w}")
print(f"install page: Folly {VERSION}" + ("" if wrong else ", ok"))
sys.exit(bool(wrong))
