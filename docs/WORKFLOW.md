# How changes go in

`main` is what works: the checks pass on it. Changes go in through a branch and a pull request. CI (`.github/workflows/ci.yml`) runs the tiers a change can affect; the `verify-and-ship` skill says which and how to read them.

1. **Branch** from an up-to-date `main`: `git switch main && git pull && git switch -c <kind>/<short-name>`. Kinds: `feature/`, `fix/`, `docs/`, `workflow/`.
2. **Commit** in steps that make sense on their own. The message says what changed and why; the first line is the summary.
3. **Check** before pushing: `tools/check_all.sh --quick` (the host tests and the preset files; `--text` is its five seconds that need no build), and `tools/arm_check.py --seed` when firmware code changed (CI's ARM job here: memory, instruction counts, the ledger's lines). `tools/check_all.sh` adds the website in Chrome.
4. **Push** the branch and open a pull request against `main`. The template lists what to say and what was checked.
5. **Review**: if the issue names a reviewer (architecture for a contract, audit for a gate or manifest line, demo for feel, board for an SD row), they review before merge; otherwise CI is the review. The PR merges on its own green; main's batch run and auto-revert catch a stale base.
6. **Merge** with `tools/merge_pr.py N` when CI is green and any named review is done (it refuses a red check, a conflict, a red `main`, or a pair that would break it: `tools/merge_trial.py`; a moved `main` needs no rebase): a squash merge, so `main` gets one commit per pull request.

What GitHub cannot enforce here: branch protection needs a paid plan for a private repository, so "no direct pushes to `main`" is a rule we keep, not a setting. Tests must build on Linux as well as macOS (include `<math.h>` and the like yourself); `tools/check_all.sh` does not catch that, a build on another system does.
