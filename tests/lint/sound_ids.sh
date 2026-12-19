#!/usr/bin/env bash
# S02 (#122): state is keyed by sound id (app::kSounds), not by part. kParts may appear only in the model and the project file code,
# which still lay out Project::parts. Prints every other use and fails if there is one.
cd "$(dirname "$0")/../.."
allowed='^(firmware/src/app/Model\.(h|cpp)|firmware/src/app/ProjectFile\.cpp):|^tests/app/test_app\.cpp:[0-9]+:.*version < 6 \? 3 : kParts'   # the file test: a version 6+ file has kParts parts
uses=$(grep -rnwE 'kParts' firmware/src web/src tests --include='*.h' --include='*.cpp' | grep -vE "$allowed")
n=$(printf '%s' "$uses" | grep -c . || true)
[ -n "$uses" ] && printf '%s\n' "$uses"
echo "kParts uses outside model and file code: $n"
[ "$n" = 0 ]
