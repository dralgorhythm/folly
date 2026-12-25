#!/usr/bin/env bash
# No key on the panel says OK, SHIFT or REC (control ergonomics, 2026-12-21: a player told to press OK could not find it). Text on the device that
# names one of them shows its printed symbol: GLYPH_OK, GLYPH_SHIFT, GLYPH_REC (app/Fmt.h). Fails on "OK ..." or "SHIFT + ..." in a string the
# device draws. The panel map (KeyMap.h nameOf) is where the names and symbols are shown side by side.
cd "$(dirname "$0")/../.."
hits=$(grep -rnE '"([^"]* )?(OK|SHIFT \+)( [^"]*)?"' firmware/src/app firmware/src/gfx --include='*.cpp' --include='*.h' \
           | grep -vE '^[^:]+:[0-9]+:\s*//|KeyMap\.h|#include')
if [ -n "$hits" ]; then
    printf '%s\n' "$hits"
    echo "a key named by a word that is not on it: use its symbol (app/Fmt.h GLYPH_OK, GLYPH_SHIFT)"
    exit 1
fi
echo "key names: the device names keys by what is printed on them"
