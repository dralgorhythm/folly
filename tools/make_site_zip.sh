#!/usr/bin/env bash
# The website as a zip for a static host: web/www without the bench (a local page, it needs web/serve.py's /api).
#   tools/make_site_zip.sh [--php] [out.zip]     default: ./folly-website.zip, or ./folly-website-php.zip
# --php: for a host that runs PHP and cannot be told which headers to send (tools/make_site_php.py)
set -eu
cd "$(dirname "$0")/.."
php=0; name=folly-website.zip
if [ "${1:-}" = "--php" ]; then php=1; name=folly-website-php.zip; shift; fi
out=$(cd "$(dirname "${1:-$name}")" && pwd)/$(basename "${1:-$name}")
for f in drumboy.wasm drumboy_hr.wasm data/prs.bin data/banks/index.bin data/samples/index.bin data/kits.bin downloads/folly-beta-2-install.zip downloads/folly-manual.pdf film/play-it.mp4; do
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
[ $php = 0 ] || python3 tools/make_site_php.py "$tmp"
rm -f "$out"
tools/zip_same.sh "$tmp" "$out"
ls -l "$out"
