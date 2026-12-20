#!/usr/bin/env python3
"""Squash-merge a PR on its own green: no rebase onto a moved main, no rerun.

    tools/merge_pr.py 123          merge #123 when every check on its head is green and main is not red
    tools/merge_pr.py 123 --fix    the same while main is red (the PR fixes it)

The PR gate is a smoke check (ci.yml: T0-T3, about 5 minutes). It tested the PR against main as it was at the PR's last push;
if main moved since, the PR still merges unless GitHub reports a conflict. Main then runs every tier whose inputs have not passed
yet, once per batch of merges, and a red main reverts the PR that broke it (tools/main_red.py). So the only refusals are: a check
not green, a conflict, or a red main: from a failed main run until a later main run finishes green, so a revert or a fix shows
green before anything else lands.
Needs `gh` signed in.
"""
import json, subprocess, sys, time

REPO = "dralgorhythm/drumboy-nemesis"
GREEN = ("success", "skipped", "neutral")


def api(*args):
    return json.loads(subprocess.run(["gh", "api", *args], check=True, capture_output=True, text=True).stdout or "{}")


def main_red():
    """The red run's URL when main's last finished CI run (not a PR's, not cancelled) failed, else None."""
    runs = api(f"repos/{REPO}/actions/workflows/ci.yml/runs?branch=main&status=completed&per_page=20")["workflow_runs"]
    for r in runs:
        if r["event"] == "pull_request" or r["conclusion"] == "cancelled":
            continue
        return r["html_url"] if r["conclusion"] == "failure" else None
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
    main_head = api(f"repos/{REPO}/git/ref/heads/{base}")["object"]["sha"]
    red = main_red() if base == "main" else None
    if red and not fix:
        issues = api(f"repos/{REPO}/issues?state=open&labels=main-red&per_page=1")
        sys.exit(f"main is red ({red}{', ' + issues[0]['html_url'] if issues else ''}): merges wait until a main run finishes "
                 "green. One owner fixes it (the integrator, unless the issue names another), in one PR merged with --fix: "
                 "don't copy the fix into your PR, just retry after main is green.")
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
