#!/usr/bin/env python3
"""Squash-merge a PR only when CI tested what lands: every check on its head is green, and either its base is main's head
or nothing main gained since touches a tier the PR touches.

    tools/merge_pr.py 123        (run in a clone of the repo: it fetches main and the PR's head)

CI skips tiers by path and input hash, and push-to-main runs T0 + T1 only, so a PR tested against an old main could
land a combination nobody built. A stale base is accepted only per tier (tools/ci_changes.py): for each of host (every
non-docs file, one tier because a header on main and a .cpp in the PR can move any golden), ARM, WASM and browser, main's
new commits and the PR must not both change that tier's inputs, and main's own CI must be green on its head. So a
docs-only merge never forces a rebase, while two C++ PRs stay serial. Otherwise: rebase onto main, push, rerun, merge.
Needs `gh` signed in.
"""
import json, subprocess, sys, types

REPO = "dralgorhythm/drumboy-nemesis"


def api(*args):
    return json.loads(subprocess.run(["gh", "api", *args], check=True, capture_output=True, text=True).stdout or "{}")


def green(sha):
    runs = api(f"repos/{REPO}/commits/{sha}/check-runs?per_page=100")["check_runs"]
    return bool(runs) and all(c["status"] == "completed" and c["conclusion"] in ("success", "skipped", "neutral") for c in runs)


def main_tiers(main_head):
    """tools/ci_changes.py as main has it at main_head, not this checkout's copy: a stale clone must not judge with stale tiers."""
    src = subprocess.run(["git", "show", f"{main_head}:tools/ci_changes.py"], capture_output=True, text=True, check=True).stdout
    mod = types.ModuleType("ci_changes")
    exec(compile(src, "ci_changes.py (main)", "exec"), mod.__dict__)
    return mod


def stale_base_clash(n, head, main_head, base="main"):
    """Why a stale base can't merge as is (a tier both sides change, or main not green), or None."""
    subprocess.run(["git", "fetch", "-q", "origin", base, f"pull/{n}/head"], check=True)
    ci_changes = main_tiers(main_head)
    if not hasattr(ci_changes, "tier_hashes"):
        return "main's tools/ci_changes.py has no per-tier rule yet"
    fork = subprocess.run(["git", "merge-base", head, main_head], capture_output=True, text=True, check=True).stdout.strip()
    at = {r: ci_changes.tier_hashes(r) for r in (fork, head, main_head)}
    both = [t for t in at[fork] if at[fork][t] != at[head][t] and at[fork][t] != at[main_head][t]]
    if both:
        return f"main's new commits and the PR both change the {', '.join(both)} tier(s)"
    if not green(main_head):
        return f"main's CI is not green on {main_head[:7]}"
    return None


def main(argv):
    if len(argv) != 1:
        sys.exit(__doc__)
    n = argv[0]
    pr = api(f"repos/{REPO}/pulls/{n}")
    head, base = pr["head"]["sha"], pr["base"]["ref"]
    main_head = api(f"repos/{REPO}/git/ref/heads/{base}")["object"]["sha"]
    behind = api(f"repos/{REPO}/compare/{main_head}...{head}")["behind_by"]
    if behind:
        clash = stale_base_clash(n, head, main_head, base)
        if clash:
            sys.exit(f"#{n} is {behind} commit(s) behind {base} ({main_head[:7]}) and {clash}: rebase onto {base}, push, "
                     "and merge after CI reruns")
        print(f"#{n} is {behind} commit(s) behind {base}, but no tier is changed by both: merging without a rebase")
    checks = api(f"repos/{REPO}/commits/{head}/check-runs?per_page=100")["check_runs"]
    bad = [c["name"] for c in checks if c["status"] != "completed" or c["conclusion"] not in ("success", "skipped", "neutral")]
    if not checks or bad:
        sys.exit(f"#{n}: checks not green on {head[:7]}: {', '.join(bad) or 'none ran'}")
    api("-X", "PUT", f"repos/{REPO}/pulls/{n}/merge", "-f", "merge_method=squash", "-f", f"sha={head}")
    print(f"#{n} squash-merged at base {main_head[:7]}")


if __name__ == "__main__":
    main(sys.argv[1:])
