#!/usr/bin/env bash
# CI's package install: tools/ci_apt.sh arm|host|web [keep]   (all that T2, T1 or T3 needs; keep: fill .ci-debs too)
# A stalled mirror held main's ARM job for its whole 30 minutes on 2026-12-22, with every merge behind it. So the network part gets
# three tries of at most three minutes each, and only then does the install run, from what was downloaded.
# An hour later a slow mirror turned main red all the same, and at 07:12 it held a cache-warming job for 7 minutes. So the packages come from .ci-debs
# when it is there: warm.yml fills it on main and the jobs restore it, under a key of the runner's image and this file. Anything wrong with it, and
# the network is used.
set -eu
ARM="cmake make ccache gcc-arm-none-eabi libnewlib-arm-none-eabi libstdc++-arm-none-eabi-newlib qemu-system-arm"
WHEEL=
HOST="cmake g++ ninja-build python3 ccache"
WEB=ccache   # emsdk brings the rest
KEEP=$PWD/.ci-debs
keep=0
[ "${2:-}" = keep ] && keep=1
case "$1" in arm) WHEEL=unicorn==2.1.4; set -- $ARM ;; host) WHEEL=clang-format==18.1.8; set -- $HOST ;; web) set -- $WEB ;; *) echo "arm, host or web, not $1"; exit 2 ;; esac
wheel() { [ -z "$WHEEL" ] || python3 -m pip install -q --break-system-packages --no-deps "$@" "$WHEEL"; }   # tools/boot_check.py (tools/arm_check.py names the same); tools/format.py
if [ -f "$KEEP/complete" ] && ls "$KEEP"/*.deb >/dev/null 2>&1; then
    # no sources and no lists: apt would otherwise fetch the same version from the mirror
    if sudo apt-get -o Dir::Etc::SourceList=/dev/null -o Dir::Etc::SourceParts=/dev/null -o Dir::State::Lists="$(mktemp -d)" \
            install -y --no-install-recommends "$KEEP"/*.deb && wheel --no-index --find-links "$KEEP"; then exit 0; fi
    echo "::warning::.ci-debs did not install: using the network"
fi
# The packages as they came, but for the C and C++ libraries: those carry a copy for every ARM core, 2.6 GB unpacked, and unpacking them was most of the
# install. Repacked with the board's core alone (tools/arm_check.py drops the same) they are 28 MB instead of 535.
fill() {
    rm -rf "$KEEP"; mkdir "$KEEP"
    find /var/cache/apt/archives -maxdepth 1 -name '*.deb' -exec cp {} "$KEEP"/ \;   # (none, if the image has them all)
    for deb in "$KEEP"/libnewlib-arm-none-eabi_*.deb "$KEEP"/libstdc++-arm-none-eabi-newlib_*.deb; do
        [ -f "$deb" ] || continue
        dpkg-deb -R "$deb" "$KEEP/open"
        find "$KEEP/open" -type d \( -path '*/arm/v[0-9]*' -o -path '*/thumb/*' ! -path '*/thumb/v7e-m+dp' ! -path '*/thumb/v7e-m+dp/hard*' \) -prune -exec rm -rf {} +
        dpkg-deb --root-owner-group -b "$KEEP/open" "$deb" >/dev/null
        rm -rf "$KEEP/open"
    done
    [ -z "$WHEEL" ] || python3 -m pip download -q --no-deps -d "$KEEP" "$WHEEL"
    touch "$KEEP/complete"
}
get() { sudo timeout -k 10 180 apt-get -o Acquire::Retries=2 -o Acquire::http::Timeout=20 -o Acquire::https::Timeout=20 "$@"; }
for try in 1 2 3; do
    if get update && get install -y --no-install-recommends --download-only "$@"; then
        if [ $keep = 1 ]; then fill; fi   # before the install: apt may clear its own copies after it
        wheel
        exec sudo apt-get install -y --no-install-recommends "$@"
    fi
    echo "::warning::apt: try $try failed or stalled"
done
echo "::error::apt: the packages did not download in three tries"
exit 1
