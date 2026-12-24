#!/usr/bin/env python3
"""Runner-minutes per merged PR: every CI run of the PR's branch, plus main's runs that started on its merge commit (the checks and caches run once for several merges).

    tools/ci_minutes.py 109 107 ...      those PRs
    tools/ci_minutes.py --last 10        the last 10 merged PRs

Minutes are billed per job, each rounded up to a whole minute; skipped jobs cost nothing. Needs `gh` signed in.
Reported in the slice report so the integrator can weigh streams by cost per useful signal.
"""
import json, math, statistics, subprocess, sys
from datetime import datetime

REPO = "dralgorhythm/drumboy-nemesis"


def api(path):
    return json.loads(subprocess.run(["gh", "api", path], check=True, capture_output=True, text=True).stdout)


def t(s):
    return datetime.fromisoformat(s.replace("Z", "+00:00"))


def run_minutes(run_id):
    jobs = api(f"repos/{REPO}/actions/runs/{run_id}/jobs?per_page=100")["jobs"]
    return sum(math.ceil((t(j["completed_at"]) - t(j["started_at"])).total_seconds() / 60)
               for j in jobs if j.get("started_at") and j.get("completed_at") and j["conclusion"] != "skipped")


def pr_minutes(n):
    pr = api(f"repos/{REPO}/pulls/{n}")
    runs = api(f"repos/{REPO}/actions/runs?branch={pr['head']['ref']}&event=pull_request&per_page=100")["workflow_runs"]
    runs = [r for r in runs if t(r["created_at"]) >= t(pr["created_at"]) and
            (not pr["merged_at"] or t(r["created_at"]) <= t(pr["merged_at"]))]
    if pr["merge_commit_sha"]:
        runs += api(f"repos/{REPO}/actions/runs?head_sha={pr['merge_commit_sha']}&branch=main")["workflow_runs"]
        runs = [r for r in runs if r["event"] != "schedule"]   # (on a quiet main the hourly run comes again and again)
    return sum(run_minutes(r["id"]) for r in runs), len(runs)


def main(argv):
    if argv[:1] == ["--last"]:
        k = int(argv[1])
        closed = api(f"repos/{REPO}/pulls?state=closed&sort=updated&direction=desc&per_page=100")
        nums = [p["number"] for p in sorted((p for p in closed if p["merged_at"]), key=lambda p: p["merged_at"])][-k:]
    elif argv:
        nums = [int(a) for a in argv]
    else:
        sys.exit(__doc__)
    per = []
    for n in nums:
        m, r = pr_minutes(n)
        per.append(m)
        print(f"#{n}: {m} runner-minutes over {r} run(s)")
    print(f"median {statistics.median(per)} runner-minutes per merged PR over {len(per)} PR(s)")


if __name__ == "__main__":
    main(sys.argv[1:])
