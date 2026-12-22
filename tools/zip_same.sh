#!/usr/bin/env bash
# Zips a folder so that the same files give the same zip: in name order, with one date and no owners.   tools/zip_same.sh FOLDER OUT.zip (absolute)
set -eu
cd "$1"
export TZ=UTC
find . -exec touch -h -d 1980-01-02 {} +
find . -type f | LC_ALL=C sort | zip -qX9 "$2" -@
