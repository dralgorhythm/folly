#!/usr/bin/env python3
"""Squash-merge a PR on its own green: no rebase onto a moved main, no rerun.

    tools/merge_pr.py 123          merge #123 when every check on its head is green and main is not red
    tools/merge_pr.py 123 --fix    the same while main is red (the PR fixes it)

The PR gate is a smoke check (ci.yml: T0-T3, about 5 minutes). It tested the PR against main as it was at the PR's last push;
if main moved since, the PR still merges unless GitHub reports a conflict. Main then runs every tier whose inputs have not passed
yet, once per batch of merges, and a red main reverts the PR that broke it (tools/main_red.py). So the only refusals are: a check
not green, a conflict, a conflict it would cause for the head of a hot-file queue, or a red main: from a failed main run until a later main run finishes green, so a revert or a fix shows
green before anything else lands.
Two PRs that pass alone can still break main together. When main has moved past the PR, tools/merge_trial.py looks at the tree the merge would
make: the checks that need no build (check_all.sh --text), and main's free memory less what this PR adds. About 10 seconds.
Right of way (docs/WORKFLOW.md, hot files): an open PR labelled `right-of-way` is the head of a hot-file queue; the integrator sets
and clears the label. Another PR waits for it only if a trial merge (git merge-tree, a second) says that landing first would put the head in
conflict. Sharing a file is not enough, and a head that conflicts with main already holds nobody.
Needs `gh` signed in, and git 2.40 or later.
"""
import json, subprocess, sys, time

import merge_trial
from merge_trial import REPO, api, git, trial

GREEN = ("success", "skipped", "neutral")
HOLD_LABEL = "right-of-way"


def held_by(n, base):
    """The first open right-of-way PR that merges cleanly now and would conflict once n is in, and where; else None. A head that conflicts
    already has to merge the base in and run again anyway, so it holds nobody."""
    heads = [p for p in api(f"repos/{REPO}/issues?state=open&labels={HOLD_LABEL}&per_page=20") if "pull_request" in p and str(p["number"]) != str(n)]
    if not heads:
        return None
    ref = {"base": f"refs/heads/{base}", str(n): f"refs/pull/{n}/head", **{str(h["number"]): f"refs/pull/{h['number']}/head" for h in heads}}
    got = git("fetch", "-q", "--no-write-fetch-head", "origin", *(f"+{r}:refs/merge_pr/{k}" for k, r in ref.items()))
    if got.returncode:
        sys.exit(f"the trial merge needs the branches: {got.stderr.strip()}")
    at = {k: f"refs/merge_pr/{k}" for k in ref}
    tree, conflicts = trial(at["base"], at[str(n)])
    if conflicts:
        sys.exit(f"#{n} conflicts with {base} in {', '.join(conflicts[:4])}: merge {base} into the branch, push, and merge after its CI is green")
    after = git("commit-tree", tree, "-p", at["base"], "-m", f"#{n} squashed").stdout.strip()
    for h in heads:
        head = at[str(h["number"])]
        if not trial(at["base"], head)[1]:
            shared = trial(after, head)[1]
            if shared:
                return h, shared
    return None


def main_red():
    """The red run's URL when main's newest CI run with a verdict failed, else None. A run still going has one as soon as any of its jobs fails:
    main merged twice more on 2026-12-22 while a failed job waited for the rest of its run. (Not a PR's run, not one cancelled in the queue.)"""
    runs = api(f"repos/{REPO}/actions/workflows/ci.yml/runs?branch=main&per_page=30")["workflow_runs"]
    for r in runs:
        if r["event"] == "pull_request" or r["conclusion"] == "cancelled":
            continue
        if r["status"] == "completed":
            return r["html_url"] if r["conclusion"] == "failure" else None
        if r["status"] == "in_progress" and any(j["conclusion"] == "failure" for j in api(f"repos/{REPO}/actions/runs/{r['id']}/jobs?per_page=50")["jobs"]):
            return r["html_url"]
    return None


def main(argv):
    args = [a for a in argv if a != "--fix"]
    if len(args) != 1:
        sys.exit(__doc__)
    n, fix = args[0], "--fix" in argv
    pr = api(f"repos/{REPO}/pulls/{n}")
    for _ in range(5):   # GitHub computes mergeable lazily: null until it has tried the merge
        if pr.get("mergeable") is not None:
            break
        time.sleep(2)
        pr = api(f"repos/{REPO}/pulls/{n}")
    if pr["state"] != "open":
        sys.exit(f"#{n} is {pr['state']}")
    head, base = pr["head"]["sha"], pr["base"]["ref"]
    if pr.get("mergeable") is False:
        sys.exit(f"#{n} conflicts with {base}: merge {base} into the branch, push, and merge after its CI is green")
    checks = api(f"repos/{REPO}/commits/{head}/check-runs?per_page=100")["check_runs"]
    bad = [(c["name"], c["conclusion"] if c["status"] == "completed" else c["status"]) for c in checks
           if c["status"] != "completed" or c["conclusion"] not in GREEN]
    if not checks:
        sys.exit(f"#{n}: no checks ran on {head[:7]} (a PR that conflicts with {base} gets no CI: merge {base} in)")
    if bad:
        red = [f"{name} ({why})" for name, why in bad if why not in ("cancelled", "queued", "in_progress", "pending", "waiting")]
        wait = [f"{name} ({why})" for name, why in bad if why in ("queued", "in_progress", "pending", "waiting")]
        if red:
            sys.exit(f"#{n}: RED on {head[:7]}: {', '.join(red)}")
        if wait:
            sys.exit(f"#{n}: still running on {head[:7]}: {', '.join(wait)}: retry when they finish (nothing to fix, no merge of {base} needed)")
        sys.exit(f"#{n}: CANCELLED, not red, on {head[:7]}: {', '.join(n_ for n_, _ in bad)}: a newer push superseded the run, or rerun "
                 f"just those jobs (gh api -X POST repos/{REPO}/actions/runs/RUN/rerun-failed-jobs). No merge of "
                 f"{base} needed.")
    hold = held_by(n, base)
    if hold:
        h, shared = hold
        sys.exit(f"#{n} holds: #{h['number']} ({h['title'][:60]}) has right of way, and this would put it in conflict in {', '.join(shared[:4])}"
                 f"{' and more' if len(shared) > 4 else ''}. Retry after it lands; merge {base} in only if the retry reports a conflict (docs/WORKFLOW.md, hot files).")
    main_head = api(f"repos/{REPO}/git/ref/heads/{base}")["object"]["sha"]
    red = main_red() if base == "main" else None
    if red and not fix:
        issues = api(f"repos/{REPO}/issues?state=open&labels=main-red&per_page=1")
        sys.exit(f"main is red ({red}{', ' + issues[0]['html_url'] if issues else ''}): merges wait until a main run finishes "
                 "green. One owner fixes it (the integrator, unless the issue names another), in one PR merged with --fix: "
                 "don't copy the fix into your PR, just retry after main is green.")
    if base == "main":
        for _ in range(3):   # again if main moved while it was being looked at
            wrong = merge_trial.findings(n)
            if wrong:
                sys.exit(f"#{n} passes alone and would break main as it is now: {wrong}")
            seen, main_head = main_head, api(f"repos/{REPO}/git/ref/heads/{base}")["object"]["sha"]
            if seen == main_head:
                break
    r = subprocess.run(["gh", "api", "-X", "PUT", f"repos/{REPO}/pulls/{n}/merge", "-f", "merge_method=squash", "-f", f"sha={head}"],
                       capture_output=True, text=True)
    if r.returncode:
        why = r.stdout.strip() or r.stderr.strip()
        if "not mergeable" in why or "conflict" in why.lower():
            sys.exit(f"#{n} conflicts with {base}: merge {base} into the branch, push, and merge after its CI is green")
        sys.exit(f"#{n}: GitHub refused the merge: {why}")
    print(f"#{n} squash-merged onto {base} {main_head[:7]}")


if __name__ == "__main__":
    main(sys.argv[1:])
