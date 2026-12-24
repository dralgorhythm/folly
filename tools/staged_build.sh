#!/bin/sh
# The firmware with every option that is OFF in firmware/CMakeLists.txt turned ON, built and linked once: code that waits for a board run is compiled by
# no other check, and breaks unseen until its card is built. Nobody runs this image, but what it packs (memory/Packed.h) is unpacked in an emulated core. A new option is in it by being declared.
# It need not fit the board's flash: no card holds every option at once, and a feature should not have to make room for that. What cards do run, DBOY_BOARD_SESSION,
# takes 20 KB (2026-12-23), and the ledger's FLASH floor of 24 KB keeps that free in every pull request.
#   tools/staged_build.sh [build directory]      (the ARM compiler on PATH, ARM_GNU_ROOT as for the normal build)
set -eu
cd "$(dirname "$0")/.."
out=${1:-firmware/build-staged}
on=$(sed -nE 's/^option\((DBOY_[A-Z0-9_]+) .* OFF\).*/\1/p' firmware/CMakeLists.txt)
mkdir -p "$out"
if cmake -S firmware -B "$out" -DDBOY_FLASH_KB=1152 $(printf -- '-D%s=ON ' $on) > "$out/log" 2>&1 && cmake --build "$out" -j"$(getconf _NPROCESSORS_ONLN)" >> "$out/log" 2>&1; then
    echo "staged options: all $(echo "$on" | wc -l) on, builds: $(($(wc -c < "$out/dboy_cathode.bin") / 1024)) KB, where the board has 896 (it need not fit)"
    python3 tools/pack_image.py "$out/dboy_cathode.elf" --check
    python3 tools/itcm_cover.py "$out/dboy_cathode.elf" --check   # DBOY_SMALL_SOUND's own ITCM list, which no other build links with
else
    grep -E -A6 "error|undefined reference|overflowed|multiple definition" "$out/log" | head -60 || tail -40 "$out/log"
    echo "FAIL staged options: the firmware does not build with all of them on (tools/staged_build.sh): $(echo $on)"
    exit 1
fi
