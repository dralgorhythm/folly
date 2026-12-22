#!/usr/bin/env python3
"""Which tiers a PR run already proved on exactly main's inputs (ci.yml's changes job, on main only).

    tools/ci_proven.py IMAGE TIER=KEY ...     prints <tier>_proven=true|false lines (append them to $GITHUB_OUTPUT)

A PR's pass markers live in its own Actions-cache scope, which main cannot read, so main re-ran tiers whose inputs a PR had just
passed: 10 of 37 merges on 2026-12-21 landed a tree identical to their last green PR run. A PR run that passes T1 or T3 also
uploads an artifact named like its marker (pass-<tier>-<inputs hash>-<image>); artifacts are readable repo-wide. Same name =
same inputs on the same runner image, so the tier is proven. T2 is not offered: main's ARM job keeps main's last link, which a
skip would leave behind. Needs GH_TOKEN with actions:read. Any API error answers false (the tier runs).
A fork's pull request runs its own copy of the workflow and may upload any name, so only artifacts of this repository's own branches count.
"""
import json, os, subprocess, sys

REPO = os.environ.get("GITHUB_REPOSITORY", "dralgorhythm/drumboy-nemesis")


def own(artifact):
    run = artifact.get("workflow_run") or {}
    return run.get("head_repository_id") is not None and run["head_repository_id"] == run.get("repository_id")


def proven(name):
    try:
        out = subprocess.run(["gh", "api", f"repos/{REPO}/actions/artifacts?name={name}&per_page=5"],
                             check=True, capture_output=True, text=True, timeout=30).stdout
        return any(not a.get("expired") and own(a) for a in json.loads(out).get("artifacts", []))
    except Exception as e:   # (no answer is never a pass)
        print(f"ci_proven: {name}: {e}", file=sys.stderr)
        return False


def main(argv):
    if len(argv) < 2:
        sys.exit(__doc__)
    image = argv[0]
    for arg in argv[1:]:
        tier, key = arg.split("=", 1)
        ok = bool(key) and proven(f"pass-{tier}-{key}-{image}")
        print(f"{tier}_proven={'true' if ok else 'false'}")
        print(f"ci_proven: {tier} {'proven by a PR run, skipped' if ok else 'runs'}", file=sys.stderr)


if __name__ == "__main__":
    main(sys.argv[1:])
