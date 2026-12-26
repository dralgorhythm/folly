#!/bin/sh
# The firmware with every option that is OFF in firmware/CMakeLists.txt turned ON, built and linked once: code that waits for a board run is compiled by
# no other check, and breaks unseen until its card is built. Nobody runs this image, but what it packs (memory/Packed.h) is unpacked in an emulated core. A new option is in it by being declared.
# It need not fit the board's flash: no card holds every option at once, and a feature should not have to make room for that.
# What cards do run, DBOY_BOARD_SESSION, must fit: the ledger's FLASH floor keeps the room for it free in every pull request. So that is built too, and
# fails when it takes more than the floor less 1 KB on top of a player's build.
#   tools/staged_build.sh [build directory] [a player's image]      (the ARM compiler on PATH, ARM_GNU_ROOT as for the normal build)
set -eu
cd "$(dirname "$0")/.."
out=${1:-firmware/build-staged}
player=${2:-firmware/build/dboy_cathode.bin}
on=$(sed -nE 's/^option\((DBOY_[A-Z0-9_]+) .* OFF\).*/\1/p' firmware/CMakeLists.txt)
mkdir -p "$out"
if cmake -S firmware -B "$out" -DDBOY_FLASH_KB=1152 $(printf -- '-D%s=ON ' $on) > "$out/log" 2>&1 && cmake --build "$out" -j"$(getconf _NPROCESSORS_ONLN)" >> "$out/log" 2>&1; then
    echo "staged options: all $(echo "$on" | wc -l) on, builds: $(($(wc -c < "$out/dboy_cathode.bin") / 1024)) KB, where the board has 896 (it need not fit)"
    python3 tools/pack_image.py "$out/dboy_cathode.elf" --check
else
    grep -E -A6 "error|undefined reference|overflowed|multiple definition" "$out/log" | head -60 || tail -40 "$out/log"
    echo "FAIL staged options: the firmware does not build with all of them on (tools/staged_build.sh): $(echo $on)"
    exit 1
fi

card=$out-card
mkdir -p "$card"
if cmake -S firmware -B "$card" -DDBOY_BOARD_SESSION=ON -DDBOY_SEQ_CYCLES=ON > "$card/log" 2>&1 && cmake --build "$card" -j"$(getconf _NPROCESSORS_ONLN)" >> "$card/log" 2>&1; then
    room=$(sed -nE 's/^\| FLASH \| ([0-9]+) \|.*/\1/p' docs/LEDGER.md)
    more=$(($(wc -c < "$card/dboy_cathode.bin") - $(wc -c < "$player")))
    echo "a card's build: $more B more than a player's, $((room - 1024)) may (the FLASH floor in docs/LEDGER.md less 1 KB)"
    [ "$more" -le "$((room - 1024))" ] || { echo "FAIL a card's build: take old runs out of board/Session.cpp, or raise the floor"; exit 1; }
else
    tail -40 "$card/log"
    echo "FAIL a card's build does not build or fit (DBOY_BOARD_SESSION, tools/staged_build.sh)"
    exit 1
fi
