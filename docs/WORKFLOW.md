# How changes go in

`main` is what works: the checks pass on it. Changes go in through a branch and a pull request. CI (`.github/workflows/ci.yml`) runs on every push and pull request to `main`: `tools/check_all.sh --quick` (the host tests, the preset files and the preset-editor schema check), the ARM build (its memory table is in the log), and the WASM build with the web tests in headless Chrome. Only the DSP fork check needs the private `ref/upstream`, so run the full `tools/check_all.sh` yourself before a release.

1. **Branch** from an up-to-date `main`: `git switch main && git pull && git switch -c <kind>/<short-name>`. Kinds: `feature/`, `fix/`, `docs/`, `workflow/`.
2. **Commit** in steps that make sense on their own. The message says what changed and why; the first line is the summary.
3. **Check** before pushing: `tools/check_all.sh` (the host tests, the preset files, the DSP fork against upstream, the website in headless Chrome, the ARM build; a skipped step fails the run unless `--allow-skip`), or `tools/check_all.sh --quick` for the host tests and the preset files only. If a change moves the firmware's memory use (`--print-memory-usage`: RAM_D1 is the tight one, flash is not), say so in the PR.
4. **Push** the branch and open a pull request against `main` (`gh pr create`). The template lists what to say and what was checked.
5. **Review**: if the issue names a reviewer (architecture for a contract, audit for a gate or manifest line, demo for feel, board for an SD row), they review before merge; otherwise CI is the review. Before merging, the PR's base must equal `main`'s head: rebase and let CI rerun if it doesn't.
6. **Merge** with `tools/merge_pr.py N` when CI is green and any named review is done (it refuses a red check, a conflict or a red `main`; a moved `main` needs no rebase): a squash merge, so `main` gets one commit per pull request.

What GitHub cannot enforce here: branch protection needs a paid plan for a private repository, so "no direct pushes to `main`" is a rule we keep, not a setting. Tests must build on Linux as well as macOS (include `<math.h>` and the like yourself); `tools/check_all.sh` does not catch that, a build on another system does.
