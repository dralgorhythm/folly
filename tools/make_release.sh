#!/usr/bin/env bash
# Makes and checks what a release hands out, in the one order that works in a clean clone, and says how long each step took (docs/RELEASE.md).
#   tools/make_release.sh             all of it: about 20 minutes on four cores
#   tools/make_release.sh --no-tests  without tools/check_all.sh, when it has just passed on this commit
# Publishes nothing. Leaves web/www/downloads/folly-VERSION-install.zip, folly-website.zip and folly-source.zip.
set -euo pipefail
cd "$(dirname "$0")/.."
tests=1
case "${1:-}" in "") ;; --no-tests) tests=0 ;; *) sed -n '2,5s/^# *//p' "$0"; exit 2 ;; esac
[ -z "$(git status --porcelain --untracked-files=no)" ] || { echo "commit the changes first: a package names the commit it is made from"; git status --short --untracked-files=no; exit 1; }
missing=
for t in cmake node ffmpeg pdfinfo zip unzip python3 "${CHROME:-google-chrome}"; do command -v "$t" >/dev/null || [ -x "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome" -a "$t" = google-chrome ] || missing="$missing $t"; done
[ -z "$missing" ] || { echo "needed first:$missing (CHROME= says where Chrome is)"; exit 1; }
logs=$(mktemp -d)
version=$(cat docs/VERSION.txt)
jobs=$(sysctl -n hw.ncpu 2>/dev/null || nproc)

step() {   # step NAME COMMAND...: its output goes to a file, shown only when it fails
    local name=$1 since=$SECONDS; shift
    printf '%-52s' "$name"
    if "$@" >"$logs/log" 2>&1; then printf '%5d s\n' $((SECONDS - since)); else echo "  FAILED"; grep -E 'FAIL|error:|rror [0-9]' "$logs/log" | tail -20; cp "$logs/log" release-failed.log; echo "all it said: release-failed.log"; exit 1; fi
}

step "the manual's pictures and its draft line" python3 web/tools/make_manual_page.py --release   # (the website step asks too, half an hour later)
if [ -z "${ARM_GNU_ROOT:-}" ]; then
    step "the ARM compiler CI uses" python3 -c 'import sys; sys.path.insert(0, "tools"); import arm_check; arm_check.toolchain()'
    ARM_GNU_ROOT=$(python3 -c 'import sys; sys.path.insert(0, "tools"); import arm_check; print(arm_check.toolchain())')
    export ARM_GNU_ROOT
fi
export PATH=$ARM_GNU_ROOT/bin:$PATH
if ! command -v emcmake >/dev/null; then
    step "Emscripten, at CI's version" tools/ci_emsdk.sh
    export PATH=$PWD/.emsdk:$PWD/.emsdk/upstream/emscripten:$PATH
fi
if [ -z "${CHROME:-}" ] && command -v google-chrome >/dev/null; then CHROME=$(command -v google-chrome); export CHROME; fi

# check_all.sh tests the firmware, the web version, the package and the PDF that are there, and a clean clone has none: they come first
if [ $tests = 1 ]; then
    step "the firmware, for the checks" bash -c "cmake -S firmware -B firmware/build && cmake --build firmware/build -j$jobs"
fi
step "the web version" bash -c "emcmake cmake -S web -B build-web && cmake --build build-web -j$jobs"
step "its presets, wavetables and samples" python3 web/tools/make_data.py
step "the card's package" tools/make_install_zip.sh
step "the manual as a PDF" tools/make_manual.sh
[ $tests = 0 ] || step "every check (tools/check_all.sh)" tools/check_all.sh
step "the filming tool" bash -c "cmake -S tests -B tests/build && cmake --build tests/build -j$jobs --target film_lessons"
step "the films and sounds of the start page" python3 web/tools/film.py
step "the website" tools/make_site_zip.sh folly-website.zip
step "the source of these binaries" git archive --prefix=folly/ -o folly-source.zip HEAD
step "both packages, checked" tools/release_check.py "web/www/downloads/folly-$version-install.zip" folly-website.zip
tail -2 "$logs/log"
# the source package has to be all of the source: what it makes is the same, byte for byte
from=$(mktemp -d)
step "the card's package again, from the source" bash -c "cd '$from' && unzip -q '$PWD/folly-source.zip' && cd folly && tools/make_install_zip.sh && cmp web/www/downloads/folly-$version-install.zip '$PWD/web/www/downloads/folly-$version-install.zip'"
rm -rf "$from" "$logs"
echo "made in $((SECONDS / 60)) min $((SECONDS % 60)) s, and nothing is published:"
ls -l "web/www/downloads/folly-$version-install.zip" folly-website.zip folly-source.zip
