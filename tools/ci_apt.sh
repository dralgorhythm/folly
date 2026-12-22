#!/usr/bin/env bash
# CI's package install: tools/ci_apt.sh PACKAGE...   or   tools/ci_apt.sh arm   (all the ARM job needs, kept in .arm-debs)
# A stalled mirror held main's ARM job for its whole 30 minutes on 2026-12-22, with every merge behind it. So the network part gets
# three tries of at most three minutes each, and only then does the install run, from what was downloaded.
# An hour later a slow mirror (67 MB of compiler) turned main red all the same. So the ARM packages come from .arm-debs when it is there: warm.yml
# fills it on main and the jobs restore it, under a key of the runner's image and this file. Anything wrong with it, and the network is used.
set -eu
ARM="cmake make ccache gcc-arm-none-eabi libnewlib-arm-none-eabi libstdc++-arm-none-eabi-newlib qemu-system-arm"
UNICORN=unicorn==2.1.4   # tools/boot_check.py; tools/arm_check.py names the same
KEEP=$PWD/.arm-debs
arm=0
[ "$1" = arm ] && { arm=1; set -- $ARM; }
wheel() { python3 -m pip install -q --break-system-packages --no-deps "$@" "$UNICORN"; }
if [ $arm = 1 ] && [ -f "$KEEP/complete" ] && ls "$KEEP"/*.deb >/dev/null 2>&1; then
    # no sources and no lists: apt would otherwise fetch the same version from the mirror
    if sudo apt-get -o Dir::Etc::SourceList=/dev/null -o Dir::Etc::SourceParts=/dev/null -o Dir::State::Lists="$(mktemp -d)" \
            install -y --no-install-recommends "$KEEP"/*.deb && wheel --no-index --find-links "$KEEP"; then exit 0; fi
    echo "::warning::.arm-debs did not install: using the network"
fi
get() { sudo timeout -k 10 180 apt-get -o Acquire::Retries=2 -o Acquire::http::Timeout=20 -o Acquire::https::Timeout=20 "$@"; }
for try in 1 2 3; do
    if get update && get install -y --no-install-recommends --download-only "$@"; then
        if [ $arm = 1 ]; then   # before the install: apt may clear its own copies after it
            rm -rf "$KEEP"; mkdir "$KEEP"
            find /var/cache/apt/archives -maxdepth 1 -name '*.deb' -exec cp {} "$KEEP"/ \;   # (none, if the image has them all)
            python3 -m pip download -q --no-deps -d "$KEEP" "$UNICORN"
            touch "$KEEP/complete"
            wheel --no-index --find-links "$KEEP"
        fi
        exec sudo apt-get install -y --no-install-recommends "$@"
    fi
    echo "::warning::apt: try $try failed or stalled"
done
echo "::error::apt: the packages did not download in three tries"
exit 1
