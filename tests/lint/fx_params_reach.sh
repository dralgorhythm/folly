#!/usr/bin/env bash
# The effects' knobs (#1429): app/FxParams.h changes most days, and a header that includes it makes every test above that header compile again
# (it was nearly half of them). A header asks app/FxSettings.h: what a song stores, and fxTop, fxListed and fxName.
cd "$(dirname "$0")/../.."
hits=$(grep -rn '#include "app/FxParams.h"' firmware/src web/src --include='*.h')
if [ -n "$hits" ]; then
    printf '%s\n' "$hits"
    echo "a header includes app/FxParams.h: include app/FxSettings.h, and FxParams.h in the .cpp that needs it"
    exit 1
fi
echo "FxParams.h: no header includes it"
