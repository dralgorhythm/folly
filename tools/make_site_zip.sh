#!/usr/bin/env bash
# The website as a zip for a static host: web/www as built.
#   tools/make_site_zip.sh [--before-release] [out.zip]     default: ./folly-website.zip
# --before-release: the version in docs/VERSION.txt is not out. No page offers its download, and the manual may say that it is a draft.
set -eu
cd "$(dirname "$0")/.."
name=folly-website.zip
before=
[ "${1:-}" != --before-release ] || { before=1; shift; }
out=$(cd "$(dirname "${1:-$name}")" && pwd)/$(basename "${1:-$name}")
for f in drumboy.wasm data/{prs,banks/index,samples/index,kits}.bin downloads/folly-{manual,cheat-sheet,cheat-sheet-letter}.pdf film/world-owls.mp4; do
    [ -e "web/www/$f" ] || { echo "no web/www/$f: build the web version, tools/make_manual.sh and web/tools/film.py first"; exit 1; }
done
if [ "$before" ]; then python3 web/tools/make_manual_page.py; else python3 web/tools/make_manual_page.py --release; fi
node web/tools/make_start_page.mjs --release ${before:+--before-release}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp -RL web/www/. "$tmp/"
rm -f "$tmp"/downloads/*-install.zip   # the page links to the release's
rm -f "$tmp"/cheat-sheet.{html,css}   # only what its PDFs are printed from
[ -z "$before" ] || python3 tools/make_install_page.py --before-release "$tmp/install.html"
cp LICENSE "$tmp/COPYING.txt"
printf '\n\nThis website was built from commit %s of that source code.\n' "$(tools/commit.sh)" >> "$tmp/LICENSES.txt"
python3 web/tools/find.py "$tmp"
python3 web/tools/stamp.py "$tmp"
rm -f "$out"
tools/zip_same.sh "$tmp" "$out"
ls -l "$out"
