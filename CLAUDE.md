# CLAUDE.md

**Read `AGENTS.md` first** — it is the canonical contract for working in this repo
(what Nemesis is, the one-codebase/two-targets invariant, the non-negotiables, the
house style, and the skill + doc index). This file only adds Claude-Code-specifics;
it deliberately does not restate AGENTS.md.

## Claude Code notes

- **Skills** live in `.claude/skills/*`. Pull in the relevant one before acting:
  `verify-and-ship` (build/test/PR), `solid-refactor` (decomposition),
  `embedded-perf` (budgets & cost model), `viewport-redesign` (the play-first UI work),
  `add-a-kernel` (a new world or engine).
- **Before you say "done":** run `tools/check_all.sh` (or `--quick` for a fast inner
  loop) and keep the golden screen gate green. See `verify-and-ship`.
- **Fast inner loop:** build + run the host tests under `tests/build`; prototype UI
  and logic in the browser/WASM target, then confirm on ARM. The two targets share
  one C++ source — never fork behaviour between them.
- **Stay token-lean.** This repo values one canonical home per fact; point at the
  `docs/` file or the C++ table rather than copying it into a new place.
