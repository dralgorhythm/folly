#!/usr/bin/env bash
# The commit a package is made from, in full, and a + if files were changed after it. The image says the same, shorter (firmware/cmake/build_id.cmake).
set -eu
cd "$(dirname "$0")/.."
if grep -qE '^[0-9a-f]{40}$' .commit; then cat .commit; exit; fi   # a source package: git archive wrote it
echo "$(git rev-parse HEAD)$([ -z "$(git status --porcelain --untracked-files=no)" ] || echo +)"
