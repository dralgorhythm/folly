#!/usr/bin/env python3
"""Squash-merge a PR on its own green: no rebase onto a moved main, no rerun.

    tools/merge_pr.py 123          merge #123 when every check on its head is green and main is not red
    tools/merge_pr.py 123 --fix    the same while main is red (the PR fixes it), then every check on main
    tools/merge_pr.py --self-test  who holds whom, on a small repository made for it

The PR gate is a light one (ci.yml). It tested the PR against main as it was at the PR's last push; if main moved since, the PR still merges unless GitHub
reports a conflict, and main's own run on that commit has the last word. So the only refusals are: a branch from a fork, a check not green, a conflict, a
conflict it would cause for the head of a hot-file queue, or a red main (HOLDS: in what a PR runs too).
A fork's branch is refused because the next step runs its code here, and its author can edit what the checks check: a maintainer reads it and merges it on GitHub.
Two PRs that pass alone can still break main together. When main has moved past the PR, tools/merge_trial.py looks at the tree the merge would
make: the checks that need no build (check_all.sh --text), and main's free memory less what this PR adds. About 10 seconds.
Right of way (docs/WORKFLOW.md, hot files): an open PR labelled `right-of-way` is the head of a hot-file queue; the integrator sets
and clears the label. Another PR waits for it only if a trial merge (git merge-tree, a second) says that landing first would give the head
a conflict it doesn't have. Sharing a file is not enough. A head that conflicts with main already keeps its turn while somebody is on it (REPAIR_MIN):
#1180 lost three green runs on 2026-12-23, then its turn to a PR that landed while it was being put right. Of several heads the lowest number goes first, so
two can't hold each other, as #1180 and #1191 did.
Needs `gh` signed in, and git 2.40 or later.
"""
import datetime, json, os, subprocess, sys, tempfile, time

import merge_trial
from merge_trial import REPO, api, git, trial

GREEN = ("success", "skipped", "neutral")
HOLD_LABEL = "right-of-way"
# The jobs whose failure on main stops merges: what a pull request runs too, so while they are red every new branch is. A fault that only main's longer checks
# see (the tests the gate leaves out, the web build, Chrome) has its "main is red" issue and an owner, and work goes on beside it.
HOLDS = ("changes", "check_all gate", "firmware")
REPAIR_MIN = 45   # a head in conflict holds others this long after it was last touched (a push, a comment, the label), so a forgotten one holds nobody


def ahead_of(n, heads, now):
    """The heads #n waits for, first in line first: all of them, or for a head those with a lower number. With each, whether it holds while in conflict."""
    n = int(n)
    first = sorted((h for h in heads if h["number"] != n), key=lambda h: h["number"])
    if any(h["number"] == n for h in heads):
        first = [h for h in first if h["number"] < n]
    return [(h, (now - datetime.datetime.fromisoformat(h["updated_at"].replace("Z", "+00:00"))).total_seconds() < REPAIR_MIN * 60) for h in first]


def new_conflicts(base, after, head, in_repair):
    """The files in which a merge (base becomes after) makes work for the head: conflicts it didn't have, and changes to a file it has in conflict."""
    had = set(trial(base, head)[1])
    if had and not in_repair:
        return []
    changed = set(git("diff", "--name-only", "--no-renames", base, after).stdout.splitlines())
    return sorted(set(trial(after, head)[1]) - had | had & changed)


def held_by(n, base):
    """The first right-of-way PR that n has to wait for, and in which files; else None."""
    heads = [p for p in api(f"repos/{REPO}/issues?state=open&labels={HOLD_LABEL}&per_page=20") if "pull_request" in p]
    ahead = ahead_of(n, heads, datetime.datetime.now(datetime.timezone.utc))
    if not ahead:
        return None
    ref = {"base": f"refs/heads/{base}", str(n): f"refs/pull/{n}/head", **{str(h["number"]): f"refs/pull/{h['number']}/head" for h, _ in ahead}}
    got = git("fetch", "-q", "--no-write-fetch-head", "origin", *(f"+{r}:refs/merge_pr/{k}" for k, r in ref.items()))
    if got.returncode:
        sys.exit(f"the trial merge needs the branches: {got.stderr.strip()}")
    at = {k: f"refs/merge_pr/{k}" for k in ref}
    tree, conflicts = trial(at["base"], at[str(n)])
    if conflicts:
        sys.exit(f"#{n} conflicts with {base} in {', '.join(conflicts[:4])}: merge {base} into the branch, push, and merge after its CI is green")
    after = git("commit-tree", tree, "-p", at["base"], "-m", f"#{n} squashed").stdout.strip()
    for h, in_repair in ahead:
        shared = new_conflicts(at["base"], after, at[str(h["number"])], in_repair)
        if shared:
            return h, shared
    return None


def red_run(runs, jobs_of):
    """The first of main's runs, newest first, in which a job of HOLDS failed or was cut short that no newer run has passed, else None. A run that skipped a job says nothing of it."""
    passed = set()
    for r in runs:
        for j in jobs_of(r):
            hold = next((h for h in HOLDS if j["name"].startswith(h)), None)
            if hold and hold not in passed and j["conclusion"] in ("failure", "cancelled", "timed_out"):
                return r
            if hold and j["conclusion"] == "success":
                passed.add(hold)
        if len(passed) == len(HOLDS):
            break
    return None


def main_red():
    """The red run's URL, else None. A run still going counts as soon as one of its jobs has failed."""
    runs = [r for r in api(f"repos/{REPO}/actions/workflows/ci.yml/runs?branch=main&per_page=100")["workflow_runs"] if r["event"] != "pull_request"]
    red = red_run(runs, lambda r: api(f"repos/{REPO}/actions/runs/{r['id']}/jobs?per_page=50")["jobs"])
    return red and red["html_url"]


def self_test():
    now = datetime.datetime(2026, 12, 23, 2, 30, tzinfo=datetime.timezone.utc)
    heads = [{"number": k, "updated_at": f"2026-12-23T0{t}:00Z"} for k, t in ((1191, "2:19"), (1180, "1:30"))]
    line = [[(h["number"], fresh) for h, fresh in ahead_of(n, heads, now)] for n in ("1230", "1191", "1180")]
    ok = line == [[(1180, False), (1191, True)], [(1180, False)], []]
    ran = lambda **jobs: [{"name": {"gate": "check_all gate", "arm": "firmware (ARM)"}[k], "conclusion": v} for k, v in jobs.items()] + [{"name": "changes", "conclusion": "success"}]
    for runs, red in (([ran(gate="skipped", arm="skipped"), ran(gate="failure", arm="success")], 1), ([ran(gate="success", arm="skipped"), ran(gate="failure", arm="success")], None),
                      ([ran(gate="success", arm="success"), ran(gate="failure", arm="failure")], None), ([ran(gate=None, arm="failure")], 0), ([ran(gate="cancelled", arm="success")], 0)):
        ok &= red_run(runs, lambda r: r) is (None if red is None else runs[red])
    here = os.getcwd()
    with tempfile.TemporaryDirectory() as tmp:
        os.chdir(tmp)
        try:
            git("init", "-q")

            def commit(parent, **files):   # a commit on top of parent with these files changed
                git("read-tree", parent) if parent else git("read-tree", "--empty")
                for name, text in files.items():
                    blob = subprocess.run(["git", "hash-object", "-w", "--stdin"], input=text, capture_output=True, text=True).stdout.strip()
                    git("update-index", "--add", "--cacheinfo", f"100644,{blob},{name}")
                tree = git("write-tree").stdout.strip()
                return git("-c", "user.name=t", "-c", "user.email=t@localhost", "commit-tree", tree, *(("-p", parent) if parent else ()), "-m", "x").stdout.strip()
            root = commit(None, ledger="1\n", kit="1\n", other="1\n")
            head = commit(root, ledger="2\n", kit="2\n")
            moved = commit(root, ledger="3\n")   # main has moved: the head is in conflict in ledger
            ok &= new_conflicts(root, commit(root, other="4\n"), head, True) == []
            ok &= new_conflicts(root, commit(root, kit="4\n"), head, False) == ["kit"]          # a clean head holds, touched lately or not
            ok &= new_conflicts(moved, commit(moved, other="4\n"), head, True) == []
            ok &= new_conflicts(moved, commit(moved, kit="4\n"), head, True) == ["kit"]         # in repair: one more file to put right
            ok &= new_conflicts(moved, commit(moved, ledger="4\n"), head, True) == ["ledger"]   # in repair: the file it is putting right moves again
            ok &= new_conflicts(moved, commit(moved, kit="4\n"), head, False) == []             # forgotten: holds nobody
        finally:
            os.chdir(here)
    print("merge_pr self-test: " + ("a head keeps its turn, a forgotten one doesn't, and two can't hold each other" if ok else f"FAILED: {line}"))
    return 0 if ok else 1


def main(argv):
    if argv == ["--self-test"]:
        sys.exit(self_test())
    args = [a for a in argv if a != "--fix"]
    if len(args) != 1 or not args[0].isdigit():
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
    if merge_trial.from_fork(pr):
        sys.exit(f"#{n} {merge_trial.FORK}")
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
    if not any(c["name"] == "gate" for c in checks):   # listed last, once the others have ended; a branch from before it has none
        sys.exit(f"#{n}: no `gate` on {head[:7]}: retry when its run ends, or merge {base} in if the branch is older than that job")
    hold = held_by(n, base)
    if hold:
        h, shared = hold
        sys.exit(f"#{n} holds: #{h['number']} ({h['title'][:60]}) has right of way, and this would give it a conflict to put right in {', '.join(shared[:4])}"
                 f"{' and more' if len(shared) > 4 else ''}. Retry after it lands; merge {base} in only if the retry reports a conflict (docs/WORKFLOW.md, hot files).")
    main_head = api(f"repos/{REPO}/git/ref/heads/{base}")["object"]["sha"]
    red = main_red() if base == "main" else None
    issue = next((i["html_url"] for i in api(f"repos/{REPO}/issues?state=open&labels=main-red&per_page=1")), None) if base == "main" else None
    if red and not fix:
        sys.exit(f"main is red ({red}{', ' + issue if issue else ''}): merges wait until a main run finishes "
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
    if issue and not fix:   # red in what holds no merge: the longer checks
        print(f"main is red in a check that holds no merge, the integrator's to put right unless it names another: {issue}")
    if fix and base == "main":   # the push runs only what the fix touches, and the job that was red may not be among it
        subprocess.run(["gh", "api", "-X", "POST", f"repos/{REPO}/actions/workflows/ci.yml/dispatches", "-f", "ref=main"], check=True)
        print("started everything on main")


if __name__ == "__main__":
    main(sys.argv[1:])
