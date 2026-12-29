#!/usr/bin/env bash
# The checks that need no board. A pull request waits for --quick and the ARM build; main runs the rest after every merge (.github/workflows/ci.yml).
#   tools/check_all.sh           all of it: before a release
#   tools/check_all.sh --quick   what a pull request waits for: the host tests that share one build of the firmware, and the content's data; every sound measured too when it changes a
#                                preset, a kit or a sample
#   tools/check_all.sh --text    only what reads files and needs nothing built: seconds (tools/merge_pr.py runs it on the tree a merge would make)
#   tools/check_all.sh --part rest   what --quick leaves to main: the tests that need a build of their own or are slow (tools/test_part.py names them),
#                                every sound measured, the checkers' own self-tests. Run it when you change one of those
#   --part gate-1, --part gate-2   --quick in two halves, as CI runs it: the second has tests only
#   --allow-skip                 a full run passes with a step skipped for a missing toolchain or source (without it, a skip fails the run)
set -u
cd "$(dirname "$0")/.."
quick=0; text=0; allow_skip=0; part=
while [ $# -gt 0 ]; do
    a=$1; shift
    case "$a" in
        --quick) quick=1; part=gate ;;
        --text) quick=1; text=1 ;;
        --part) quick=1; part=${1:-}; shift; case "$part" in gate|gate-1|gate-2|rest|measure) ;; *) echo "--part gate, gate-1, gate-2, rest or measure, not '$part'"; exit 2 ;; esac ;;
        --allow-skip) allow_skip=1 ;;
        *) echo "unknown option: $a (--quick, --text, --part, --allow-skip)"; exit 2 ;;
    esac
done
fail=0
half=$part; part=${part%-?}   # the halves of the gate are the gate, but for the tests they build and run
# a full-run step that cannot run here: a failure, unless --allow-skip says a partial run is what was meant
skip() { echo "skipped: $*"; [ $allow_skip = 1 ] || { echo "FAILED: a step was skipped (pass --allow-skip to accept it)"; fail=1; }; }
# like runf, but shows the last $1 lines of the output
runt() { local n=$1; shift; local out; out=$("$@" 2>&1); local rc=$?; printf '%s\n' "$out" | tail -n "$n"; [ $rc = 0 ] || { echo "FAILED ($rc): $*"; fail=1; }; }
# what --text leaves out: a line that needs a program built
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

# main as this change left it, or in CI's checkout of a pull request the main it is merged into
base_of() { git merge-base origin/main HEAD 2>/dev/null || { git rev-parse -q --verify HEAD^2 >/dev/null && git rev-parse HEAD^1; }; }
if [ $text = 0 ]; then
step "host tests (tests/build)"
[ -e tests/build/CMakeCache.txt ] || ! command -v ninja >/dev/null || export CMAKE_GENERATOR=${CMAKE_GENERATOR:-Ninja}   # a new build directory: Ninja finds what to do in half the time
run cmake -S tests -B tests/build >/dev/null
only=; pick=
if base=$(base_of); then CHANGED=$(git diff --name-only "$base"); export CHANGED; fi   # a test this change edits runs, wherever test_part.py has it
if [ -n "$part" ]; then
    { only=$(python3 tools/test_part.py tests/build ${half/measure/sounds} programs) && pick=$(python3 tools/test_part.py tests/build ${half/measure/sounds} ctest); } || { fail=1; finish; }
    only="--target $only"
fi
runf "error:|multiple definition|undefined reference|FAILED|\*\*\*" cmake --build tests/build -j"$(sysctl -n hw.ncpu 2>/dev/null || nproc)" $only
mkdir -p content/data/banks
if [ ! -f content/data/banks/BANKS.NPK ]; then echo "baking PRISM's card banks (content/data/banks/BANKS.NPK)"; runf "banks" tests/build/bake_banks content/data/wavetables content/data/banks/BANKS.NPK; fi
# what takes minutes: every sound rendered on its role's phrase, or its answer kept (tools/kept.py)
export KEPT_ANSWERS=${KEPT_ANSWERS:-$PWD/.kept}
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
measure_sounds() { measure_presets; measure_places; python3 tools/kept.py clean; }
self_tests() { for t in tools/deck.py tools/starters.py tools/phrases.py tools/feature_sets.py tools/card_kits.py tools/kept.py tools/bake_pack.py tools/sample_pack.py web/tools/make_manual_page.py web/tools/stamp.py web/tools/find.py tools/doc_refs.py tools/board_checks.py tools/board_probe.py tools/qemu_kernels.py tools/merge_trial.py tools/merge_pr.py tools/preset_owner_lint.py tools/step_doors_lint.py tools/stepped_lines_lint.py tools/release_notes.py; do
    if [ "$part" = gate ] && ! printf '%s\n' "${CHANGED:-}" | grep -qxF "$t"; then continue; fi   # (the gate: a tool this change edits, or main goes red after the merge, #2020)
    runf "reported|FAILED|MISSED|self-test" python3 $t --self-test; done; }
if [ "$part" = measure ]; then step "the sounds, measured"; measure_sounds; finish; fi
# 180 s a test, twice what the slowest takes on CI: one that loops for ever is stopped and named (tests/CMakeLists.txt gives two slow ones longer)
runf "tests passed|tests failed|Failed|FAIL|Timeout|^golden:|host (build|tests) cost" python3 tools/run_tests.py tests/build --timeout 180 -j"$(sysctl -n hw.ncpu 2>/dev/null || nproc)" $pick
[ "$half" != gate-2 ] || finish
if [ "$half" = gate ] && printf '%s\n' "${CHANGED:-}" | grep -qE '^content/(engines|kits|packs)/'; then
    step "every sound, because this changes a preset, a kit or a sample (its place, its LOUD and its level follow from it)"
    runf "error:|multiple definition|undefined reference|FAILED|\*\*\*" cmake --build tests/build -j"$(sysctl -n hw.ncpu 2>/dev/null || nproc)" --target $(python3 tools/test_part.py tests/build sounds programs)
    measure_sounds
fi
if [ "$part" = gate ]; then step "the own tests of the checkers this changes"; self_tests; fi
if [ "$part" = rest ]; then
    step "every sound (content/engines, content/kits, content/packs: each one's level and place)"; measure_sounds
    step "the checkers' own tests"; self_tests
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
step "the twelve Starters (each Starter's brief: sounds, worlds, lanes against the firmware; StarterTable.inc is what it bakes)"
runf "starters:|FAILED" python3 tools/starters.py check
step "the factory phrases (content/phrases: KINDs, hits, notes, the palette's thirds, a phrase per Starter; PhraseTable.inc is what it bakes)"
runf "phrases:|FAILED" python3 tools/phrases.py check

if [ -z "$part" ] && [ $text = 0 ]; then
    step "the sounds (each one's level and place), and the checkers' own tests"
    measure_sounds; self_tests
fi

step "every feature has sounds that show it (docs/PRESET_STRATEGY.md; what is owed: content/data/owed_sets.txt)"
runf "feature_sets:" python3 tools/feature_sets.py check $nobuild

step "data packs (content/packs/*: PACK.NPK is what src bakes to and reads back; damaged packs refused)"
runf "." python3 tools/bake_pack.py check
runf "sky:|FAILED" python3 tools/bake_sky.py check   # the Constellation world's star table (firmware/src/worlds/ConstellationSky.inc)
if [ $text = 0 ]; then tmp=$(mktemp -d); runf "world scenes|no unit|no PRISM|card files" python3 tools/make_sd_content.py "$tmp"; rm -rf "$tmp"; fi   # a release card has every piece, or this fails

step "generated tables (PRISM wavetables: firmware/src/engines/PrismTables.inc is what tools/gen_prism_tables.py makes)"
runf "FAILED|differs" python3 tools/gen_prism_tables.py --check

step "the manual (web/manual and the firmware's own tables make both pages; every key, knob and page they name exists)"
runf "FAILED|manual:" python3 web/tools/make_manual_page.py --check
node -e 'process.exit(parseInt(process.versions.node) < 22 ? 1 : 0)' 2>/dev/null || { echo "FAILED: the site's pages need Node 22 or later, and this is $(node --version 2>/dev/null || echo "a machine without it") (nodejs.org)"; fail=1; }
runf "FAILED|start page:" node web/tools/make_start_page.mjs --check   # the site's start page, from web/guide and the same facts
runf "FAILED|install page:" python3 tools/make_install_page.py --check   # the install page, from docs/INSTALL.txt

step "preset files"
tmp=$(mktemp -d); mkdir "$tmp/all"
cp content/*/*.PRS "$tmp/all/"
runf "." python3 tools/prs.py check "$tmp/all" --renamed   # everything the card is given together: no id or name twice
built runf "FAILED" python3 tools/prism_presets.py --check   # PRISM's own presets (content/prism, N-C4)
rm -rf "$tmp"

step "tools run as the pages write them, tools/NAME.py (one with a #! line is executable)"
for f in $(git ls-files tools web/tools tests | grep -E '\.(py|sh)$'); do
    IFS= read -r -n 2 head < "$f"; [ "$head" != '#!' ] || [ -x "$f" ] || { echo "FAILED: chmod +x $f"; fail=1; }
done

step "what comments point at (tools/doc_refs.py: a named doc exists, nothing needs a file outside the repo)"
runf "doc_refs:|FAILED" python3 tools/doc_refs.py

step "the releases' notes (docs/releases: each in the one format)"
runf "release notes:|FAILED" python3 tools/release_notes.py --check

step "the board's checks (tools/board_checks.py: an option that passed on a card is on, and nothing waits for a card that has been played)"
runf "board_checks:|FAILED" python3 tools/board_checks.py

step "whose a preset is (tools/preset_owner_lint.py: only presetOwner and prs.owner know the numbers)"
runf "preset_owner:|FAIL" python3 tools/preset_owner_lint.py

step "a step's doors (tools/step_doors_lint.py: only app/Model.h names a step's note_ and flags_, and only the files it lists, each with its reason, call the raw note and marks doors; the rest read and write positions, app/Spelling.h)"
runf "step_doors:|FAIL" python3 tools/step_doors_lint.py

step "lines that step (tools/stepped_lines_lint.py: a sound is drawn with Canvas::line; the files that call curve or columns say what for)"
runf "stepped_lines:|FAIL" python3 tools/stepped_lines_lint.py

step "layout (tools/format.py)"
runf "format:" python3 tools/format.py --check

step "memset over a class (the cast hides the compiler's class-memaccess warning, and the members' defaults are lost: write x = T())"
if grep -rnE 'memset *\( *(\( *void *\*|static_cast *< *void)' firmware/src web/src --include=*.h --include=*.cpp; then echo "FAILED: memset through a void* cast"; fail=1; fi

if [ $quick = 0 ]; then
    step "the website (web/test: the WASM play-through and kernels, then the pages with real pointer events in headless Chrome)"
    if command -v emcmake >/dev/null; then   # the play-through in WASM against the host's hit-list goldens (tests/play)
        [ -d build-play ] || run emcmake cmake -S tests/play -B build-play >/dev/null
        runf "error:" cmake --build build-play --target play_run -j"$(sysctl -n hw.ncpu 2>/dev/null || nproc)"
        runt 4 node web/test/play.mjs build-play/play_run.js
    else skip "no emcmake (Emscripten) for the WASM play-through (tests/play)"; fi
    if command -v emcmake >/dev/null; then   # the world and engine kernels in WASM against the host's goldens (tests/kernels.cmake)
        [ -d build-kernels ] || run emcmake cmake -S tests -B build-kernels >/dev/null
        runf "error:" cmake --build build-kernels -j"$(sysctl -n hw.ncpu 2>/dev/null || nproc)"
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
    if [ -d firmware/build ]; then runt 8 cmake --build firmware/build; else skip "no firmware/build (see docs/BOARD_TESTING.md for the toolchain)"; fi
fi
finish
