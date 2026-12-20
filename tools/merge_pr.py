#!/usr/bin/env python3
"""Squash-merge a PR on its own green: no rebase onto a moved main, no rerun.

    tools/merge_pr.py 123          merge #123 when every check on its head is green and main is not red
    tools/merge_pr.py 123 --fix    the same while main is red (the PR fixes it)

The PR gate is a smoke check (ci.yml: T0-T3, about 5 minutes). It tested the PR against main as it was at the PR's last push;
if main moved since, the PR still merges unless GitHub reports a conflict. Main then runs every tier whose inputs have not passed
yet, once per batch of merges, and a red main reverts the PR that broke it (tools/main_red.py). So the only refusals are: a check
not green, a conflict, or main red with nothing landed since the red run (an auto-revert counts as something landed).
Needs `gh` signed in.
"""
import json, subprocess, sys

REPO = "dralgorhythm/drumboy-nemesis"
GREEN = ("success", "skipped", "neutral")


def api(*args):
    return json.loads(subprocess.run(["gh", "api", *args], check=True, capture_output=True, text=True).stdout or "{}")


def main_red(main_head):
    """The red run's URL when main's last finished CI run (not a PR's) failed on main's current head, else None."""
    runs = api(f"repos/{REPO}/actions/workflows/ci.yml/runs?branch=main&status=completed&per_page=20")["workflow_runs"]
    for r in runs:
        if r["event"] == "pull_request" or r["conclusion"] == "cancelled":
            continue
        return r["html_url"] if r["conclusion"] == "failure" and r["head_sha"] == main_head else None
    return None


def main(argv):
    args = [a for a in argv if a != "--fix"]
    if len(args) != 1:
        sys.exit(__doc__)
    n, fix = args[0], "--fix" in argv
    pr = api(f"repos/{REPO}/pulls/{n}")
    if pr["state"] != "open":
        sys.exit(f"#{n} is {pr['state']}")
    head, base = pr["head"]["sha"], pr["base"]["ref"]
    if pr.get("mergeable") is False:
        sys.exit(f"#{n} conflicts with {base}: merge {base} into the branch, push, and merge after its CI is green")
    checks = api(f"repos/{REPO}/commits/{head}/check-runs?per_page=100")["check_runs"]
    bad = [c["name"] for c in checks if c["status"] != "completed" or c["conclusion"] not in GREEN]
    if not checks or bad:
        sys.exit(f"#{n}: checks not green on {head[:7]}: {', '.join(bad) or 'none ran'}")
    main_head = api(f"repos/{REPO}/git/ref/heads/{base}")["object"]["sha"]
    red = main_red(main_head) if base == "main" else None
    if red and not fix:
        sys.exit(f"main is red at {main_head[:7]} ({red}) and nothing has landed since: wait for the revert or a fix "
                 "(a PR that fixes it merges with --fix)")
    api("-X", "PUT", f"repos/{REPO}/pulls/{n}/merge", "-f", "merge_method=squash", "-f", f"sha={head}")
    print(f"#{n} squash-merged onto {base} {main_head[:7]}")


if __name__ == "__main__":
    main(sys.argv[1:])
