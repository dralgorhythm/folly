#!/usr/bin/env python3
"""Squash-merge a PR only when CI tested what lands: its base is main's head and every check on its head is green.

    tools/merge_pr.py 123

CI skips tiers by path and input hash, and push-to-main runs T0 + T1 only, so a PR tested against an old main could
land a combination nobody built. When main moved, this refuses: rebase onto main, push, let CI rerun, then merge.
Needs `gh` signed in.
"""
import json, subprocess, sys

REPO = "dralgorhythm/drumboy-nemesis"


def api(*args):
    return json.loads(subprocess.run(["gh", "api", *args], check=True, capture_output=True, text=True).stdout or "{}")


def main(argv):
    if len(argv) != 1:
        sys.exit(__doc__)
    n = argv[0]
    pr = api(f"repos/{REPO}/pulls/{n}")
    head, base = pr["head"]["sha"], pr["base"]["ref"]
    main_head = api(f"repos/{REPO}/git/ref/heads/{base}")["object"]["sha"]
    behind = api(f"repos/{REPO}/compare/{main_head}...{head}")["behind_by"]
    if behind:
        sys.exit(f"#{n} is {behind} commit(s) behind {base} ({main_head[:7]}): rebase onto {base}, push, and merge after CI reruns")
    checks = api(f"repos/{REPO}/commits/{head}/check-runs?per_page=100")["check_runs"]
    bad = [c["name"] for c in checks if c["status"] != "completed" or c["conclusion"] not in ("success", "skipped", "neutral")]
    if not checks or bad:
        sys.exit(f"#{n}: checks not green on {head[:7]}: {', '.join(bad) or 'none ran'}")
    api("-X", "PUT", f"repos/{REPO}/pulls/{n}/merge", "-f", "merge_method=squash", "-f", f"sha={head}")
    print(f"#{n} squash-merged at base {main_head[:7]}")


if __name__ == "__main__":
    main(sys.argv[1:])
