#!/usr/bin/env bash
# The Folly manual as a PDF, web/www/downloads/folly-manual.pdf, and the cheat sheet beside it, on A4 and on US Letter.
#   tools/make_manual.sh
# The page and its pictures come first, from web/tools/make_manual_page.py (which also says what is stale). Headless Chrome then prints the page: once to find
# what page each chapter falls on, and again with those numbers in the contents. Needs node, python3, Chrome (CHROME= picks the binary) and poppler's pdfinfo.
# Headless Chrome only, always with --mute-audio, one at a time, and always closed afterwards: the owner must never hear it.
set -eu
cd "$(dirname "$0")/.."
for tool in node python3 pdfinfo; do command -v "$tool" >/dev/null || { echo "$tool is needed"; exit 1; }; done

# one headless Chrome at a time
while pgrep -f 'Google Chrome --[h]eadless' >/dev/null; do echo "another headless Chrome is running, waiting"; sleep 5; done

python3 web/tools/make_manual_page.py --check
port=$((8700 + RANDOM % 90))
python3 web/serve.py "$port" >/dev/null 2>&1 &
server=$!
trap 'kill "$server" 2>/dev/null || true; pkill -f "user-data-dir=.*nemesis-manual-" 2>/dev/null || true' EXIT
for _ in $(seq 1 50); do curl -s -o /dev/null "http://localhost:$port/manual.html" && break; sleep 0.1; done

node tools/make_manual.mjs "http://localhost:$port/"
ls -l web/www/downloads/*.pdf
