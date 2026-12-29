# How changes go in

`main` is what works. Changes reach it through a branch and a pull request, checked by CI (`.github/workflows/ci.yml`). The `verify-and-ship` skill says how to build, test and read a red check.

**If you're outside the team**, work in a fork and skip the steps that need write access: a maintainer answers in the pull request and merges it.

1. **Branch** from an up-to-date `main`: `git switch main && git pull && git switch -c <kind>/<short-name>`. Kinds: `feature/`, `fix/`, `docs/`, `workflow/`.
2. **Commit** in steps that make sense on their own. The message says what changed and why.
3. **Check** before pushing: `tools/format.py` lays out the C++, then `tools/check_all.sh --quick`, and `tools/arm_check.py --seed` when firmware code changed.
4. **Push** the branch and open a pull request against `main`: what changed, why, how it was tested.
5. **Review**: when the issue names a reviewer, they review before the merge. Otherwise CI is the review.
6. **Merge** with `tools/merge_pr.py N`, a squash merge. It refuses a red check, a conflict, a red `main`, or a pull request that would break `main` as it is now. A moved `main` needs no rebase.

Never push to `main` directly. Tests must build on Linux as well as macOS: include `<math.h>` and the like yourself, because a Mac does not notice a missing one.

## Finding work

Planned work is in GitHub Issues. A milestone is a release (`docs/RELEASE.md`) or an outcome a player or a builder would notice.

- **Take one** without the label `taken` or `blocked`, from the milestone nearest to done. Add `taken` and your name in its Owner line, or say in a comment that you have it.
- **An issue says** what to change, what proves it (Done when), what it waits on, and who has it. It waits on another issue or a fact, never on a date.
- **The pull request closes it:** `Closes #N`, or `Part of #N` when more follows. Progress and questions go in the issue as comments.
- **If you find something else**, search the issues first, then open one with the same four parts. A fix that is smaller than its issue goes straight into a pull request.
- **Issues are public:** no private links or files, no personal remarks, no costs.

## When several changes are in flight

The issue labelled `queue` holds the merge order: read it before you merge. When `main` is red, the repair and its owner stand at its top.

- **Hot files:** `app/Sequencer.*`, `app/Transport.h`, `app/Ui.*`, `app/modes/Views.*`, each picture in `tests/app/golden/`, `tests/play/scripts` and `golden`, `web/www/web-state.js`.
  Several pull requests may be open on one. The one labelled `right-of-way` goes first: `merge_pr.py` holds another only when landing it would give the first a new conflict.
- **A generated file is made again after a merge, never merged by hand:** goldens with `DBOY_UPDATE_GOLDEN=1`, `web-state.js` with
  `tests/build/web_state > web/www/web-state.js`, the manual's facts with `DBOY_UPDATE_GOLDEN=1 tests/build/manual_facts_test`.
- **`docs/LEDGER.md`:** write only the rows your change moved. A row in conflict takes main's value plus your own delta.
