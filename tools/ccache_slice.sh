#!/bin/sh
# A compiler launcher that compiles one slice of the build and leaves an empty file for the rest: SLICE of SLICES, by the object's name.
# warm.yml fills the host compile cache with four of these side by side. Nothing it builds can link: set CMAKE_CXX_LINKER_LAUNCHER=true.
out=; prev=
for a in "$@"; do [ "$prev" = -o ] && out=$a; prev=$a; done
[ $(($(printf %s "$out" | cksum | cut -d' ' -f1) % SLICES)) = "$SLICE" ] && exec ccache "$@"
: > "$out"
