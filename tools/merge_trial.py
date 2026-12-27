#!/usr/bin/env python3
"""What would main be with this PR in it? Nothing merged; seconds, or about a minute when both sides changed what the host tests build.

    tools/merge_trial.py 123          says what is wrong with main plus #123, or that nothing is; tools/merge_pr.py asks the same before it merges
    tools/merge_trial.py --self-test  the memory ratchet's own print is read back, and a sum under a floor is reported

Two PRs can each be green and be red together. Three looks at the tree a merge would make:
  text    check_all.sh --text on that tree (a check one PR added against content another added; a generated file neither made)
  memory  main's free bytes less what the PR adds, against docs/LEDGER.md's floors. Nothing is linked: the ARM jobs' own tables are added up,
          from the last commit on main that was linked, plus each PR merged since, plus this one.
  tests   the few host tests that pairs have broken (TESTS), built and run here, when the PR and main's merges since both changed code or content.
          Its worktree stays in .git/merge-trial, so the next trial builds only what changed.
A level, an audio golden and the rest of the tests are still main's own run to find.
No look blames a PR for what main already has wrong, told apart by the exact line: a line both share hides a second fault behind it. But a test main
already fails stops the merge all the same: main is red, whether or not its run has said so. What can't be compared is said and not guessed: it never stops a merge.
"""
import json, os, re, shutil, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mem_ratchet  # noqa: E402  (its ledger reader is the one home of the table's format)

# owner/name of this clone's origin, so a renamed repository needs only `git remote set-url`
REPO = "/".join(re.split("[/:]", re.sub(r"(\.git)?/?$", "", subprocess.run(["git", "-C", os.path.dirname(os.path.abspath(__file__)), "remote", "get-url", "origin"],
                                                                          capture_output=True, text=True).stdout.strip()))[-2:])
ARM_JOB = "firmware (ARM"   # ci.yml's ARM job, by the start of its name
# The host tests that failed on main and on neither PR (2026-12-20 to 22: a saved field against a stored song, a word against its frame, pictures,
# a control's list, a changed signature). A new kind of pair adds its test here, if it builds from what these build already.
TESTS = ["project_file_v10", "text_fit", "screens_golden", "controls", "app"]
LIMIT_S = 150   # for building them, and again for running them: a cold build is about a minute; a build cut short goes on from there next time
BUILT = re.compile(r"^(firmware/(src|dsp)|content|tests)/")
FAR = 30   # commits of main to look back over for one that was linked


def api(*args):
    return json.loads(subprocess.run(["gh", "api", *args], check=True, capture_output=True, text=True).stdout or "{}")


FORK = "comes from a fork: read the change, then squash-merge it on GitHub. Nothing of it is run here"


def from_fork(pr):
    """A trial runs the scripts and tests a branch carries, on this machine: only this repository's own. (A deleted fork has no repo.)"""
    return (pr["head"]["repo"] or {}).get("full_name") != pr["base"]["repo"]["full_name"]


def git(*args):
    return subprocess.run(["git", *args], capture_output=True, text=True)


def trial(ours, theirs):
    """(tree, files in conflict) of merging two commits, without touching the working tree."""
    r = git("merge-tree", "--write-tree", "--name-only", "--no-messages", ours, theirs)
    if r.returncode not in (0, 1):
        sys.exit(f"the trial merge failed: {r.stderr.strip()}")
    tree, *names = r.stdout.split("\n")
    return tree, [f for f in names if f]


def text_errors(commit):
    """The findings of check_all.sh --text on a commit, in a scratch worktree."""
    with tempfile.TemporaryDirectory() as tmp:
        at = os.path.join(tmp, "tree")
        r = git("worktree", "add", "-q", "--detach", at, commit)
        if r.returncode:
            sys.exit(f"no worktree for the trial merge: {r.stderr.strip()}")
        try:
            r = subprocess.run(["bash", "tools/check_all.sh", "--text"], cwd=at, capture_output=True, text=True)
        finally:
            git("worktree", "remove", "--force", at)
    lines = [x for x in (r.stdout + r.stderr).splitlines() if "FAILED" in x and x != "SOME CHECKS FAILED"]
    if r.returncode and not lines:
        print(f"text: not compared, the checks stopped on {commit[:7]} without naming a fault:\n  " + "\n  ".join((r.stdout + r.stderr).splitlines()[-5:]))
    return lines if r.returncode else []


def both_built(tip, head):
    """Did main's merges since the branch point and the PR each change something the host tests are built from or read?"""
    base = git("merge-base", tip, head).stdout.strip()
    return all(any(BUILT.match(f) for f in git("diff", "--name-only", base, side).stdout.splitlines()) for side in (tip, head))


def test_errors(commit):
    """What TESTS say of a commit: the failing ones or the compiler's errors, [] for nothing; None: they can't be built here."""
    at = os.path.join(os.path.abspath(git("rev-parse", "--git-common-dir").stdout.strip()), "merge-trial")
    r = git("-C", at, "checkout", "-q", "--force", "--detach", commit) if os.path.exists(os.path.join(at, ".git")) else \
        git("worktree", "add", "-q", "--force", "--detach", at, commit)
    if r.returncode:
        print(f"tests: not compared, no worktree: {r.stderr.strip()}")
        return None

    def run(*args):   # timeout ends make's children too
        return subprocess.run(["timeout", "-k", "5", str(LIMIT_S), *args], cwd=at, capture_output=True, text=True)

    def stopped(what, r):
        print(f"tests: not compared, {what} " + (f"took over {LIMIT_S} s" if r.returncode in (124, 137) else "stopped:\n  " + "\n  ".join((r.stdout + r.stderr).splitlines()[-5:])))
    if not (shutil.which("cmake") and shutil.which("timeout")):
        print("tests: not compared, no cmake or no timeout command here")
        return None
    r = run("cmake", "-S", "tests", "-B", "tests/build")
    if r.returncode:
        return stopped("cmake", r)
    r = run("cmake", "--build", "tests/build", f"-j{os.cpu_count()}", "--target", *(t + "_test" for t in TESTS))
    if r.returncode:
        errors = list(dict.fromkeys(re.sub(r"^.*/merge-trial/", "", x) for x in (r.stdout + r.stderr).splitlines() if re.search(r": error: |undefined reference", x)))
        return ["does not compile: " + x for x in errors] or stopped("the build", r)
    r = run("ctest", "--test-dir", "tests/build", f"-j{os.cpu_count()}", "-R", f"^({'|'.join(TESTS)})$")
    return stopped("the run", r) if r.returncode in (124, 137) else failed_tests(r.stdout)


def failed_tests(out):
    """ctest's closing list of what failed, a line each."""
    return [f"host test {x} fails" for x in re.findall(r"^\s+\d+ - (\S+) \(", out, re.M)]


def table(log):
    """{region: (used, delta, free)} from the memory ratchet's table in a job's log, {} without one."""
    return {m[1]: (int(m[2]), int(m[3]), int(m[4])) for m in re.finditer(r"\b([A-Z][A-Z0-9_]+) +\d+ +(\d+) +([+-]\d+) +(-?\d+) +(?:\d+|-) +(?:\d+|-) ", log)}


def linked(sha):
    """The memory table of a commit's ARM job. None: no job, one that made no table, or GitHub gave no answer. {}: the job was skipped, so the commit adds nothing."""
    skipped = False
    try:
        runs = api(f"repos/{REPO}/commits/{sha}/check-runs?per_page=100")["check_runs"]
    except subprocess.CalledProcessError:
        return None
    for run in runs:
        if run["name"].startswith(ARM_JOB):
            skipped |= run["conclusion"] == "skipped"
            if run["conclusion"] in ("success", "failure"):
                found = table(subprocess.run(["gh", "api", f"repos/{REPO}/actions/jobs/{run['id']}/logs"], capture_output=True, text=True).stdout)
                if found:
                    return found
    return {} if skipped else None


def pr_linked(n):
    try:
        return linked(api(f"repos/{REPO}/pulls/{n}")["head"]["sha"])
    except subprocess.CalledProcessError:
        return None


def main_memory(tip):
    """({region: (used, free)} of main at tip, a note on where it comes from), or (None, why not)."""
    log = [x.split(" ", 1) for x in git("log", "--first-parent", f"-{FAR}", "--format=%H %s", tip).stdout.splitlines()]
    since = []
    with ThreadPoolExecutor(8) as ex:
        for at in range(0, len(log), 8):
            for (sha, title), t in zip(log[at:at + 8], ex.map(lambda c: linked(c[0]), log[at:at + 8])):
                if not t:
                    since.append((sha, title))
                    continue
                prs = [re.search(r"\(#(\d+)\)$", x[1]) for x in since]
                if not all(prs):
                    return None, "a commit since main's last link names no PR"
                adds = list(ex.map(lambda m: pr_linked(m[1]), prs))
                if None in adds:
                    return None, f"#{prs[adds.index(None)][1]} has no link to read"
                more = {r: sum(a[r][1] for a in adds if r in a) for r in t}
                return {r: (used + more[r], free - more[r]) for r, (used, _, free) in t.items()}, f"main's link at {sha[:7]} and {len(since)} merges since"
    return None, f"no link in main's last {FAR} commits"


def memory_errors(have, adds, floors, itcm_budget):
    """The ledger's rules 2 to 4 (tools/mem_ratchet.py) on sums. have: main_memory's; adds: this PR's table."""
    out = []
    for region, (used, free) in have.items():
        more = adds.get(region, (0, 0, 0))[1]
        floor = floors.get(region, (None, None))[0]
        if more > 0 and floor is not None and free - more < floor:
            out.append(f"{region}: main has {free} B free and this adds {more} B, which leaves {free - more} B, under the floor of {floor} B")
        if more > 0 and region == "ITCMRAM" and used + more > itcm_budget:
            out.append(f"{region}: main uses {used} B and this adds {more} B, over the budget of {itcm_budget} B")
    return out


def findings(n):
    """What is wrong with main plus #n, as text, or "" for nothing."""
    r = git("fetch", "-q", "--no-write-fetch-head", "origin", "+refs/heads/main:refs/remotes/origin/main", f"+refs/pull/{n}/head:refs/merge_pr/{n}")
    if r.returncode:
        sys.exit(f"the trial merge needs the branches: {r.stderr.strip()}")
    tip, head = (git("rev-parse", x).stdout.strip() for x in ("origin/main", f"refs/merge_pr/{n}"))
    return look(n, tip, head)


def look(n, tip, head):
    if git("merge-base", "--is-ancestor", tip, head).returncode == 0:
        print(f"#{n} has all of main in it: its own checks saw what main will be")
        return ""
    tree, conflicts = trial(tip, head)
    if conflicts:
        return f"it conflicts in {', '.join(conflicts[:4])}"
    who = ("-c", "user.name=trial", "-c", "user.email=trial@localhost")
    commit = git(*who, "commit-tree", tree, "-p", tip, "-m", f"#{n} squashed").stdout.strip()
    both = both_built(tip, head)
    if both:
        print(f"tests: building {', '.join(TESTS)} on main plus #{n} (about a minute the first time)", flush=True)
    with ThreadPoolExecutor(4) as ex:
        tests = ex.submit(test_errors, commit) if both else None
        text, main_has, adds = ex.submit(text_errors, commit), ex.submit(main_memory, tip), ex.submit(linked, head)
        errs, (have, note), adds = text.result(), main_has.result(), adds.result()
        failing = tests.result() if tests else None
    if errs:
        old = text_errors(tip)
        mine = [e for e in errs if e not in old]
        if not mine:
            print("main fails these already, so they are not this PR's:\n  " + "\n  ".join(errs))
        errs = mine + ["-> merge main into the branch, put it right there and push"] * bool(mine)
    if failing:
        print("tests: main plus this PR fails; looking at main alone", flush=True)
        old = test_errors(tip) or []
        mine, theirs = [e for e in failing if e not in old], [e for e in failing if e in old]
        errs += mine[:5] + [f"... and {len(mine) - 5} more like these"] * (len(mine) > 5) + ["-> merge main into the branch, put it right there and push"] * bool(mine)
        errs += theirs[:5] + ["-> main fails that already without this PR: don't merge on top of it and don't repair it here. The integrator has a red main; retry when it is green"] * bool(theirs)
    elif failing is not None:
        print("tests: they pass")
    if have and adds is not None:
        with tempfile.NamedTemporaryFile("w", suffix=".md") as f:
            f.write(git("show", f"{tree}:docs/LEDGER.md").stdout)
            f.flush()
            floors = mem_ratchet.ledger(f.name)
        with tempfile.NamedTemporaryFile("w", suffix=".py") as f:
            f.write(git("show", f"{tree}:tools/gen_itcm.py").stdout)
            f.flush()
            short = memory_errors(have, adds, floors, mem_ratchet.itcm_budget(f.name))
        errs += short + ["-> give the bytes back in this PR, or ask the integrator: merging main in changes nothing"] * bool(short)
        flash = have.get("FLASH", (0, 0))[1]
        print(f"memory: about {flash} B of flash free on main ({note}); this adds {adds.get('FLASH', (0, 0))[1]} B")
    else:
        print(f"memory: not compared ({note if not have else 'the PR has no link to read'})")
    return "\n  ".join([""] + errs) if errs else ""


def self_test():
    link = "{:>16}: {:>10} B {:>10} B {:>6}%\n".format
    with tempfile.TemporaryDirectory() as tmp:
        for name, used in (("base", 5000), ("pr", 5300)):
            with open(os.path.join(tmp, name), "w") as f:
                f.write(link("FLASH", used, 9000, "50.00") + link("ITCMRAM", 100, 200, "50.00"))
        with open(os.path.join(tmp, "ledger"), "w") as f:
            f.write("| Region | Floor | Growth |\n|---|---|---|\n| FLASH | 3000 | 8192 |\n| ITCMRAM | - | - |\n")
        log = subprocess.run([sys.executable, mem_ratchet.__file__, f"{tmp}/base", f"{tmp}/pr", "--ledger", f"{tmp}/ledger"], cwd=os.path.join(
            os.path.dirname(os.path.abspath(__file__)), ".."), capture_output=True, text=True).stdout
        floors = mem_ratchet.ledger(f"{tmp}/ledger")
    adds = table("2026-12-22T00:00:00.0000000Z " + log.replace("\n", "\n2026-12-22T00:00:00.0000000Z "))   # as a job's log has it
    ok = adds == {"FLASH": (5300, 300, 3700), "ITCMRAM": (100, 0, 100)}
    ok &= not memory_errors({"FLASH": (5700, 3300)}, adds, floors, 200) and len(memory_errors({"FLASH": (5701, 3299)}, adds, floors, 200)) == 1
    ok &= not memory_errors({"FLASH": (8000, 1000)}, {"FLASH": (0, -5, 0)}, floors, 200)   # under the floor, and this PR gives some back
    ok &= failed_tests("50% tests passed, 1 tests failed out of 4\n\nThe following tests FAILED:\n\t 24 - project_file_v10 (Failed)\nErrors while running CTest\n") == ["host test project_file_v10 fails"]
    ours = {"full_name": "a/b"}
    ok &= [from_fork({"head": {"repo": h}, "base": {"repo": ours}}) for h in (ours, {"full_name": "c/b"}, None)] == [False, True, True]
    print("merge_trial self-test: " + ("the ratchet's table and its floors reported" if ok else f"FAILED: {adds}\n{log}"))
    return 0 if ok else 1


if __name__ == "__main__":
    if sys.argv[1:] == ["--self-test"]:
        sys.exit(self_test())
    if len(sys.argv) != 2 or not sys.argv[1].isdigit():
        sys.exit(__doc__)
    if from_fork(api(f"repos/{REPO}/pulls/{sys.argv[1]}")):
        sys.exit(f"#{sys.argv[1]} {FORK}")
    wrong = findings(sys.argv[1])
    print(f"main plus #{sys.argv[1]}: " + (wrong or "nothing wrong that this can show"))
    sys.exit(1 if wrong else 0)
