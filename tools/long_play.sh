#!/bin/sh
# Plays the whole instrument at random for a long time, with the address and undefined-behaviour checks on (tests/play/test_long_play.cpp): one
# player a core. Prints each seed that failed with the command that finds its shortest list of actions. CI plays a few seconds of the same.
#
#   tools/long_play.sh [minutes, 10] [first seed, the clock] [actions a session, 150]
set -eu
cd "$(dirname "$0")/.."
MINUTES=${1:-10} FIRST=${2:-$(($(date +%s) % 1000000 * 1000))} ACTIONS=${3:-150}
CORES=$(getconf _NPROCESSORS_ONLN) BUILD=build-long-play OUT=build-long-play/out
cmake -S tests -B "$BUILD" -DDBOY_LONG_PLAY=ON > /dev/null
cmake --build "$BUILD" -j"$CORES" --target long_play_test > "$BUILD/build.log" 2>&1 || { tail -30 "$BUILD/build.log"; exit 1; }
rm -rf "$OUT"
mkdir -p "$OUT"
END=$(($(date +%s) + MINUTES * 60))
PLAY="$BUILD/play/long_play_test"
for CORE in $(seq 0 $((CORES - 1))); do
    (
        SEED=$((FIRST + CORE * 10000000))
        while [ "$(date +%s)" -lt "$END" ]; do   # a process a batch: a sanitizer's stop ends only its own
            DBOY_SEEDS=1 "$PLAY" "$SEED" 10 "$ACTIONS" > "$OUT/$SEED.txt" 2>&1 || echo "$SEED" >> "$OUT/failed"
            SEED=$((SEED + 10))
        done
    ) &
done
wait
cat "$OUT"/*.txt | awk '/ sessions, /{s += $1; a += $3; t += $5} END {printf "%d sessions, %d actions, %.1f hours of sound\n", s, a, t / 3600}'
[ -f "$OUT/failed" ] || { echo "none failed"; exit 0; }
sort -n "$OUT/failed" | while read -r F; do
    grep -h "^FAIL\|runtime error\|^SUMMARY\|hung" "$OUT/$F.txt" || true
    SHRINKS=$(grep -ho "long_play_test shrink .*" "$OUT/$F.txt" || echo "long_play_test shrink $(grep "^seed" "$OUT/$F.txt" | tail -1 | cut -d' ' -f2) $ACTIONS")
    echo "$SHRINKS" | sed "s|^|    $BUILD/play/|"
done
exit 1
