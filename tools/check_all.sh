#!/usr/bin/env bash
# Everything that is checked before a change goes in, on this computer: the host tests, the preset files, the DSP fork, the ARM build. CI runs --quick plus the ARM and WASM builds (.github/workflows/ci.yml).
#   tools/check_all.sh           all of it
#   tools/check_all.sh --quick   the host tests and the preset files only (a few minutes; ctest runs one test per core)
#   tools/check_all.sh --text    only what reads files and needs nothing built: seconds (tools/merge_pr.py runs it on the tree a merge would make)
#   tools/check_all.sh --part tests|content|audio|sounds   one of the parts of --quick, as CI runs them side by side (tools/test_part.py says what is in each).
#                                audio and sounds share the measuring of every sound; --part measure is both their shares and no test (warm-sounds.yml)
#   --allow-skip                 a full run passes with a step skipped for a missing toolchain or source (without it, a skip fails the run)
set -u
cd "$(dirname "$0")/.."
quick=0; text=0; allow_skip=0; part=
while [ $# -gt 0 ]; do
    a=$1; shift
    case "$a" in
        --quick) quick=1 ;;
        --text) quick=1; text=1 ;;
        --part) quick=1; part=${1:-}; shift; case "$part" in tests|content|audio|sounds|measure) ;; *) echo "--part tests, content, audio, sounds or measure, not '$part'"; exit 2 ;; esac ;;
        --allow-skip) allow_skip=1 ;;
        *) echo "unknown option: $a (--quick, --text, --part, --allow-skip)"; exit 2 ;;
    esac
done
fail=0
# a full-run step that cannot run here: a failure, unless --allow-skip says a partial run is what was meant
skip() { echo "skipped: $*"; [ $allow_skip = 1 ] || { echo "FAILED: a step was skipped (pass --allow-skip to accept it)"; fail=1; }; }
# like runf, but shows the last $1 lines of the output
runt() { local n=$1; shift; local out; out=$("$@" 2>&1); local rc=$?; printf '%s\n' "$out" | tail -n "$n"; [ $rc = 0 ] || { echo "FAILED ($rc): $*"; fail=1; }; }
# what a --text run leaves out: a line that needs tests/build or measures, and the checkers' own self-tests (one commit can't break them for another)
[ $text = 1 ] && nobuild=--no-build || nobuild=
built() { [ $text = 1 ] || "$@"; }
# each step says how long it took, when that is worth knowing
took() { [ $((SECONDS - since)) -lt 5 ] || echo "   ($((SECONDS - since)) s)"; since=$SECONDS; }
since=0
step() { took; printf '\n== %s\n' "$1"; }
run() { "$@" || { echo "FAILED: $*"; fail=1; return 1; }; }
# runs a command, shows only the lines of its output that match $1, as they come, and fails if the command did
runf() { local pat=$1; shift; "$@" 2>&1 | grep --line-buffered -E "$pat"; local rc=${PIPESTATUS[0]}; [ $rc = 0 ] || { echo "FAILED ($rc): $*"; fail=1; }; }
finish() { took; echo; [ $fail = 0 ] && echo "ALL CHECKS PASSED" || echo "SOME CHECKS FAILED"; exit $fail; }

if [ $text = 0 ]; then
step "host tests (tests/build)"
[ -e tests/build/CMakeCache.txt ] || ! command -v ninja >/dev/null || export CMAKE_GENERATOR=${CMAKE_GENERATOR:-Ninja}   # a new build directory: Ninja finds what to do in half the time
run cmake -S tests -B tests/build >/dev/null
only=; pick=
if [ -n "$part" ]; then
    { only=$(python3 tools/test_part.py tests/build ${part/measure/sounds} programs) && pick=$(python3 tools/test_part.py tests/build ${part/measure/sounds} ctest); } || { fail=1; finish; }
    only="--target $only"
fi
runf "error|FAILED|\*\*\*" cmake --build tests/build -j"$(sysctl -n hw.ncpu 2>/dev/null || nproc)" $only
mkdir -p content/data/banks
if [ ! -f content/data/banks/BANKS.NPK ]; then echo "baking PRISM's card banks (content/data/banks/BANKS.NPK)"; runf "banks" tests/build/bake_banks content/data/wavetables content/data/banks/BANKS.NPK; fi
# what takes minutes: every sound rendered on its role's phrase, or its answer kept (tools/kept.py). CI says for itself what it keeps: its run of main measures everything
[ -n "${GITHUB_ACTIONS:-}" ] || export KEPT_ANSWERS=${KEPT_ANSWERS:-$PWD/.kept}
measure_presets() {
    runf "engine_presets:.*(ok|FAILED|E[0-9]|not)|reported|FAILED|kept answers" python3 tools/engine_presets.py check --self-test
    runf "card_levels:|kept answers" python3 tools/card_levels.py check   # every other preset on its role's level too (B14)
    runf "FAILED|level|kept answers" python3 tools/sample_pack.py levels check   # each pack file's level is what it measures (A6)
}
measure_places() {
    runf "sound_places:|kept answers" python3 tools/sound_places.py check   # and where the shelf has it, dark to bright and short to long (W5)
    runf "sound_notes:|kept answers" python3 tools/sound_notes.py check --self-test   # in tune, in its octave, and its weight where its role has it (#1447)
    runf "card_kits:|FAILED|kept answers" python3 tools/card_kits.py check   # the card's kits: the data, each sound's level
}
measure_sounds() { measure_presets; measure_places; [ -n "${GITHUB_ACTIONS:-}" ] || python3 tools/kept.py clean; }
if [ "$part" = sounds ]; then step "the sounds, measured"; measure_places; finish; fi
if [ "$part" = measure ]; then step "the sounds, measured"; measure_sounds; finish; fi
runf "tests passed|tests failed|Failed|FAIL|^golden:|host (build|tests) cost" python3 tools/run_tests.py tests/build -j"$(sysctl -n hw.ncpu 2>/dev/null || nproc)" $pick
[ "$part" = tests ] && finish   # the content job does the rest
if [ "$part" = audio ]; then
    step "the sounds, measured"
    if [ "${SOUNDS:-true}" = true ]; then measure_presets; else echo "no sound changed, and main's were measured"; fi   # (ci.yml says)
    finish
fi

step "the page's reading of wb_state (web/www/web-state.js is what web/src/WebState.def makes)"
tmp=$(mktemp -d)
if tests/build/web_state > "$tmp/ws.js"; then
    if cmp -s "$tmp/ws.js" web/www/web-state.js; then echo "web/www/web-state.js matches web/src/WebState.def"; else echo "FAILED: web/www/web-state.js differs from WebState.def: tests/build/web_state > web/www/web-state.js"; fail=1; fi
else echo "FAILED: tests/build/web_state"; fail=1; fi
rm -rf "$tmp"
fi

step "the factory deck (content/deck/cards.json: ids, face lengths, slots, firmware names, plain lines)"
runf "." python3 tools/deck.py check
built runf "reported|FAILED" python3 tools/deck.py --self-test
step "the twelve Starters (each Starter's brief: sounds, worlds, lanes against the firmware; StarterTable.inc is what it bakes)"
runf "starters:|FAILED" python3 tools/starters.py check
built runf "reported|FAILED" python3 tools/starters.py --self-test
step "the factory phrases (content/phrases: KINDs, hits, notes, the palette's thirds, a phrase per Starter; PhraseTable.inc is what it bakes)"
runf "phrases:|FAILED" python3 tools/phrases.py check
built runf "reported|FAILED" python3 tools/phrases.py --self-test

# The measuring checks run when something that could change a sound's level did, so the rest of the work does not wait for them; always on main.
sounds_changed() {
    local base; base=$(git merge-base origin/main HEAD 2>/dev/null) ||
        { git rev-parse -q --verify HEAD^2 >/dev/null && base=$(git rev-parse -q --verify HEAD^1); } || return 0   # CI's checkout of a PR: main with the PR merged in
    [ "$base" = "$(git rev-parse HEAD)" ] && git diff --quiet HEAD && return 0
    git diff --name-only "$base" | python3 tools/ci_changes.py --sounds   # the rule that gives CI its sounds job
}

step "the sounds (content/engines, content/kits, content/packs: the data against the engines, the files it bakes, each one's level and place)"
if [ $text = 1 ]; then echo "left out: they measure"
elif [ "$part" = content ]; then echo "left to --part audio and sounds"
elif sounds_changed; then measure_sounds
else echo "no sound changed since main: main checked them"; fi

step "every feature has sounds that show it (docs/PRESET_STRATEGY.md; what is owed: content/data/owed_sets.txt)"
runf "feature_sets:" python3 tools/feature_sets.py check $nobuild
built runf "FAILED|MISSED" python3 tools/feature_sets.py --self-test

step "the measuring tools' own tests"
built runf "reported|FAILED" python3 tools/card_kits.py --self-test
built runf "self-test" python3 tools/kept.py --self-test

step "data packs (content/packs/*: PACK.NPK is what src bakes to and reads back; damaged packs refused)"
runf "." python3 tools/bake_pack.py check
built runf "reported|FAILED" python3 tools/bake_pack.py --self-test
built runf "reported|FAILED" python3 tools/sample_pack.py --self-test   # the sample packs' rules (bake_pack.py check runs them on content/packs)
runf "sky:|FAILED" python3 tools/bake_sky.py check   # the Constellation world's star table (firmware/src/worlds/ConstellationSky.inc)
if [ $text = 0 ]; then tmp=$(mktemp -d); runf "world scenes|no unit|no PRISM|card files" python3 tools/make_sd_content.py "$tmp"; rm -rf "$tmp"; fi   # a release card has every piece, or this fails

step "generated tables (PRISM wavetables: firmware/src/engines/PrismTables.inc is what tools/gen_prism_tables.py makes)"
runf "FAILED|differs" python3 tools/gen_prism_tables.py --check

step "the manual (web/manual and the firmware's own tables make both pages; every key, knob and page they name exists)"
runf "FAILED|manual:" python3 web/tools/make_manual_page.py --check
built runf "reported|FAILED" python3 web/tools/make_manual_page.py --self-test
runf "FAILED|start page:" node web/tools/make_start_page.mjs --check   # the site's start page, from web/guide and the same facts
runf "FAILED|install page:" python3 tools/make_install_page.py --check   # the install page, from docs/INSTALL.txt

step "preset files"
tmp=$(mktemp -d); mkdir "$tmp/all"
for d in content/presets content/presets2 content/synthwave content/techno content/synthpop content/trance content/ebm content/royksopp content/delerium content/voice content/prism content/engines; do ls "$d"/*.PRS >/dev/null 2>&1 && cp "$d"/*.PRS "$tmp/all/"; done
runf "." python3 tools/prs.py check "$tmp/all" --renamed   # everything the card is given together: no id or name twice
built runf "FAILED" python3 tools/prism_presets.py --check   # PRISM's own presets (content/prism, N-C4)
runf "FAIL" python3 tools/factory_prism.py --check   # the firmware's own lanes as PRISM (content/prism-migrated -> app/FactoryPrism.h, N-C5)
runf "FAIL" python3 tools/cathode_swap.py --check   # the card library: each passing translation in its folder, no CATHODE file left (N-C5)
rm -rf "$tmp"
runf "FAIL" python3 tools/check_ref.py   # the CATHODE reference (tests/ref) is the translator's alone: no firmware, web or other target links it

step "what comments point at (tools/doc_refs.py: a design rule has its row in docs/DESIGN.md, a named doc exists, nothing needs a file outside the repo)"
runf "doc_refs:|FAILED" python3 tools/doc_refs.py
built runf "reported|FAILED" python3 tools/doc_refs.py --self-test

step "the board's checks (tools/board_checks.py: an option that passed on a card is on, and nothing waits for a card that has been played)"
runf "board_checks:|FAILED" python3 tools/board_checks.py
built runf "self-test" python3 tools/board_checks.py --self-test
built runf "self-test" python3 tools/qemu_kernels.py --self-test   # when a kernel's row has to be written

step "change manifest (a changed golden or a looser docs/LEDGER.md needs a new docs/manifest/ entry; committed changes only)"
if base=$(git merge-base origin/main HEAD 2>/dev/null); then run python3 tools/check_manifest.py "$base"; else echo "no origin/main here: CI checks it on the pull request"; fi

step "what a merge would make of main (tools/merge_trial.py reads the memory ratchet's own table)"
built runf "reported|FAILED" python3 tools/merge_trial.py --self-test
built runf "self-test" python3 tools/merge_pr.py --self-test

step "whose a preset is (tools/preset_owner_lint.py: only presetOwner and prs.owner know the numbers)"
runf "preset_owner:|FAIL" python3 tools/preset_owner_lint.py
built runf "self-test" python3 tools/preset_owner_lint.py --self-test

step "count lint (no literal count outside firmware/src/core/Capacity.h unless // count-ok: <reason>; committed changes only)"
if base=$(git merge-base origin/main HEAD 2>/dev/null); then run python3 tools/count_lint.py "$base"; else echo "no origin/main here: CI checks it on the pull request"; fi

if [ $quick = 0 ]; then
    step "the website (web/test: the WASM play-through and kernels, then the pages with real pointer events in headless Chrome)"
    if command -v emcmake >/dev/null; then   # the play-through in WASM against the host's hit-list goldens (tests/play)
        [ -d build-play ] || run emcmake cmake -S tests/play -B build-play >/dev/null
        runf "error" cmake --build build-play --target play_run -j"$(sysctl -n hw.ncpu 2>/dev/null || nproc)"
        runt 4 node web/test/play.mjs build-play/play_run.js
    else skip "no emcmake (Emscripten) for the WASM play-through (tests/play)"; fi
    if command -v emcmake >/dev/null; then   # the world and engine kernels in WASM against the host's goldens (tests/kernels.cmake)
        [ -d build-kernels ] || run emcmake cmake -S tests -B build-kernels >/dev/null
        runf "error" cmake --build build-kernels -j"$(sysctl -n hw.ncpu 2>/dev/null || nproc)"
        runf "tests passed|tests failed|Failed|FAIL" ctest --test-dir build-kernels --output-on-failure
    else skip "no emcmake (Emscripten) for the WASM kernels (tests/kernels.cmake)"; fi
    [ -d build-web ] && run cmake --build build-web -j"$(sysctl -n hw.ncpu 2>/dev/null || nproc)"   # (else these test the last engine built, not this code)
    if [ -f web/www/drumboy.wasm ]; then
        [ -f web/www/data/kits.bin ] || runf "." python3 web/tools/make_data.py   # (a fresh clone has no data/)
        runt 6 node web/test/banks.cjs   # a card-bank preset against the host's golden
        runt 10 node web/test/samples.cjs   # the card's samples, and GRAIN in tune on them
        python3 web/serve.py 8799 >/dev/null 2>&1 &
        srv=$!
        sleep 1
        if kill -0 $srv 2>/dev/null; then
            runt 6 node web/test/site.mjs http://localhost:8799/
            kill $srv
        else echo "FAILED: web/serve.py did not start: is port 8799 taken?"; fail=1; fi
    else skip "no web/www/drumboy.wasm (the web build: see web/CMakeLists.txt)"; fi
    step "firmware (ARM)"
    if [ -d firmware/build ]; then runt 8 cmake --build firmware/build; else skip "no firmware/build (see docs/BRINGUP.md for the toolchain)"; fi
fi
finish
