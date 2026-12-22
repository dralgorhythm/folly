#!/bin/sh
# A compiler launcher that compiles one slice of the build and leaves an empty file for the rest: SLICE of SLICES, by the object's name.
# warm.yml fills the host compile cache with four of these side by side. Nothing it builds can link: set CMAKE_CXX_LINKER_LAUNCHER=true.
# So the host build must not run a program it built (none today: tests/build's own tools run from ctest and check_all.sh).
out=; prev=
for a in "$@"; do [ "$prev" = -o ] && out=$a; prev=$a; done
[ -n "$out" ] || exec ccache "$@"   # a compiler probe
[ $(($(printf %s "$out" | cksum | cut -d' ' -f1) % SLICES)) = "$SLICE" ] && exec ccache "$@"
: > "$out"
