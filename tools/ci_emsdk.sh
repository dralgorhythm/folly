#!/usr/bin/env bash
# CI's Emscripten, for T3 and the cache that warm.yml fills: tools/ci_emsdk.sh   (installs into .emsdk unless the job restored it, and puts it on the PATH)
# Always in the same folder. The compiler's own path is in every command ccache looks up, and the action used before unpacked the SDK into a new random
# folder each run (and downloaded it each time, 40 to 50 s): nothing one run compiled was ever a hit in the next.
set -eu
VERSION=7.0.5   # bump it deliberately; this file's hash is in the cache's key
AT=$PWD/.emsdk
if [ ! -f "$AT/complete" ]; then
    rm -rf "$AT"
    git -c advice.detachedHead=false clone -q --depth 1 --branch "$VERSION" https://github.com/emscripten-core/emsdk.git "$AT"
    "$AT/emsdk" install "$VERSION" >/dev/null
    "$AT/emsdk" activate "$VERSION" >/dev/null
    rm -rf "$AT/downloads" "$AT/.git"
    touch "$AT/complete"
fi
printf '%s\n' "$AT" "$AT/upstream/emscripten" >> "${GITHUB_PATH:-/dev/stdout}"
"$AT/upstream/emscripten/emcc" --version | head -1
