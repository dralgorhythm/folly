#!/usr/bin/env bash
# CI's package install: tools/ci_apt.sh PACKAGE...
# A stalled mirror held main's ARM job for its whole 30 minutes on 2026-12-22, with every merge behind it. So the network part gets
# three tries of at most three minutes each, and only then does the install run, from what was downloaded.
set -eu
get() { sudo timeout -k 10 180 apt-get -o Acquire::Retries=2 -o Acquire::http::Timeout=20 -o Acquire::https::Timeout=20 "$@"; }
for try in 1 2 3; do
    if get update && get install -y --no-install-recommends --download-only "$@"; then
        exec sudo apt-get install -y --no-install-recommends "$@"
    fi
    echo "::warning::apt: try $try failed or stalled"
done
echo "::error::apt: the packages did not download in three tries"
exit 1
