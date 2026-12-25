# How changes go in

`main` is what works: the checks pass on it. Changes go in through a branch and a pull request. CI (`.github/workflows/ci.yml`) runs the tiers a change can affect; the `verify-and-ship` skill says which and how to read them.

**From outside the team?** Work in a fork, and skip the steps that need write access: a maintainer answers in the pull request and merges it. Where a page here names the integrator, a deputy or a thread, that is someone the maintainer asks, not you.

1. **Branch** from an up-to-date `main`: `git switch main && git pull && git switch -c <kind>/<short-name>`. Kinds: `feature/`, `fix/`, `docs/`, `workflow/`.
2. **Commit** in steps that make sense on their own. The message says what changed and why; the first line is the summary.
3. **Check** before pushing: `tools/check_all.sh --quick` (the host tests and the preset files; `--text` is its five seconds that need no build), and `tools/arm_check.py --seed` when firmware code changed (CI's ARM job here: memory, instruction counts, the ledger's lines). `tools/check_all.sh` adds the website in Chrome.
4. **Push** the branch and open a pull request against `main`. The template lists what to say and what was checked.
5. **Review**: if the issue names a reviewer (architecture for a contract, audit for a gate or a looser budget, demo for feel, board for an SD row), they review before merge; otherwise CI is the review. The PR merges on its own green; main's run, at most once an hour, and auto-revert catch a stale base.
6. **Merge** with `tools/merge_pr.py N` when CI is green and any named review is done (it refuses a red check, a conflict, a red `main`, or a pair that would break it: `tools/merge_trial.py`; a moved `main` needs no rebase): a squash merge, so `main` gets one commit per pull request.

## Finding work

Planned work is in GitHub Issues, and nowhere else. A milestone is an outcome a player or a builder would notice; it is done when its issues are.

- **Take one:** an open issue without the label `taken` or `blocked`, from the milestone nearest to done. Add `taken` and write who you are in its Owner line.
- **An issue says** what to change, what proves it (Done when), what it waits on, and who has it. It waits on another issue or a fact, never on an hour: when that has happened, take `blocked` off.
- **The pull request closes it:** `Closes #N` in the template's Issue line, or `Part of #N` when more follows. Progress, numbers and questions go in the issue as comments.
- **Found something else?** Search the issues first, then open one with the same four parts. A fix that is smaller than its issue goes straight into a pull request.
- **Write for a stranger.** Issues are public when the repository is: no private links or files, no personal remarks, no costs.

## When several changes are in flight

The integrator holds the order in the issue labelled `queue`; read it before you merge. When `main` is red, the repair and its owner stand at its top: look there before you start one. An issue names the hot files it touches.

- **Hot files:** `app/Sequencer.*`, `app/Transport.h`, `app/Ui.*`, `app/modes/Views.*`, each picture in `tests/app/golden/` (a file, not the folder),
  `tests/play/scripts` and `golden`, `web/www/web-state.js`. Several PRs may be open on one: most don't touch the same lines. The queue's head
  carries the `right-of-way` label, and `merge_pr.py` holds another PR only when a trial merge says it would give the head a conflict to put right, also
  while the head is being repaired. With several heads the lowest number goes first; take a label off to change that. Say in the
  PR which hot files it edits.
- **A generated file is made again after a merge, never merged by hand:** goldens with `DBOY_UPDATE_GOLDEN=1`, `web-state.js` with
  `tests/build/web_state > web/www/web-state.js`, the manual's facts with `DBOY_UPDATE_GOLDEN=1 tests/build/manual_facts_test`.
- **`docs/LEDGER.md` is not hot**. Re-seed your own rows in the PR. A row in conflict takes main's value plus your own delta.
  A one-off raise needs a note to the integrator before the PR goes up; the integrator restores the budget after it lands.
- **Several PRs per thread are fine**, on `claude/<thread>-<topic>` branches.

What GitHub cannot enforce here: branch protection needs a paid plan for a private repository, so "no direct pushes to `main`" is a rule we keep, not a setting. Tests must build on Linux as well as macOS (include `<math.h>` and the like yourself); `tools/check_all.sh` does not catch that, a build on another system does.
