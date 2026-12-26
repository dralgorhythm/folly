#!/usr/bin/env bash
# The effects' knobs (#1429): app/FxParams.h changes most days, and a header that includes it makes every file above that header compile again.
# A header asks app/FxSettings.h (what a song stores, and each knob's row); where it only names a type, a forward declaration does.
cd "$(dirname "$0")/../.."
hits=$(grep -rn '^ *# *include *"app/FxParams.h"' firmware/src web/src tests --include='*.h' | grep -v '^tests/ref/')
if [ -n "$hits" ]; then
    printf '%s\n' "$hits"
    echo "a header includes app/FxParams.h: include app/FxSettings.h (or forward-declare), and FxParams.h in the .cpp that needs it"
    exit 1
fi
echo "FxParams.h: no header includes it"
