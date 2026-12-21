#!/usr/bin/env bash
# Control clarity (2026-12-21): a knob is named by its on-screen label ("turn LEVEL"), never by a number. Knob numbers (T1-T4, B1-B4,
# "KNOB 3", "knob 6") match nothing on the panel since the floating frame dropped the position tags. Counts them in device text and in
# docs; fails above the ceiling, which only goes down (lower it when you fix one). docs/CONTROLS.md lists every knob's label.
cd "$(dirname "$0")/../.."
ceiling=15
uses=$( { grep -rnE '"[^"]*\b([TB][1-4]|KNOB [0-9])\b[^"]*"' firmware/src/app firmware/src/gfx firmware/src/views --include='*.cpp' --include='*.h' | grep -vE '^[^:]+:[0-9]+:\s*//';
          grep -rniE '\bknob [0-9]\b' docs --include='*.md'; } )
n=$(printf '%s' "$uses" | grep -c . || true)
[ -n "$uses" ] && printf '%s\n' "$uses"
echo "numbered knobs in device text and docs: $n (ceiling $ceiling)"
[ "$n" -lt "$ceiling" ] && echo "below the ceiling: lower it to $n in tests/lint/knob_names.sh"
[ "$n" -le "$ceiling" ]
