#!/usr/bin/env bash
# The website as a zip for a static host: web/www without the bench (a local page, it needs web/serve.py's /api).
#   tools/make_site_zip.sh [out.zip]     default: ./folly-website.zip
set -eu
cd "$(dirname "$0")/.."
name=folly-website.zip
out=$(cd "$(dirname "${1:-$name}")" && pwd)/$(basename "${1:-$name}")
for f in drumboy.wasm drumboy_hr.wasm data/prs.bin data/banks/index.bin data/samples/index.bin data/kits.bin "downloads/folly-$(cat docs/VERSION.txt)-install.zip" downloads/folly-manual.pdf film/play-it.mp4; do
    [ -e "web/www/$f" ] || { echo "no web/www/$f: build the web version, tools/make_install_zip.sh, tools/make_manual.sh and web/tools/film.py first"; exit 1; }
done
python3 web/tools/make_manual_page.py --release
node web/tools/make_start_page.mjs --release
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp -RL web/www/. "$tmp/"
cp LICENSE "$tmp/COPYING.txt"
printf '\n\nThis website was built from commit %s of that source code.\n' "$(tools/commit.sh)" >> "$tmp/LICENSES.txt"
rm -f "$tmp/bench.html"
rm -f "$out"
tools/zip_same.sh "$tmp" "$out"
ls -l "$out"
