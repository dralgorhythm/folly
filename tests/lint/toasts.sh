#!/usr/bin/env bash
# Toasts (#418, design 11.5): every toast is a row of the one table, app/Toasts.h, where a static_assert holds it to 4 words and 24
# characters. A toast built in code skips that check, so device code may only say a Toast id (with numbers, and a name from data such as
# a sample's, a preset's or a project's). Fails on: say("..."), a say() of a built string (.c_str()), a string literal as say()'s name,
# and the retired Cell::disabledMsg. Tests are not device code and may build toasts to check them.
cd "$(dirname "$0")/../.."
hits=$(grep -rnE 'say\("|say\([A-Za-z_.>-]*\.c_str\(\)\)|say\(Toast::[A-Za-z]+, *"|disabledMsg' firmware/src web/src \
           --include='*.cpp' --include='*.h' | grep -vE '^[^:]+:[0-9]+:\s*//')
if [ -n "$hits" ]; then
    printf '%s\n' "$hits"
    echo "toasts built outside app/Toasts.h: add a row to the table and say its id"
    exit 1
fi
echo "toasts: every one comes from app/Toasts.h"
