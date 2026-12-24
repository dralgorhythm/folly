#!/usr/bin/env python3
"""Main's CI went red: revert the PR that broke it, or say who might have (ci.yml's main-red job).

    tools/main_red.py RUN_ID [CONFIRM]   in a full clone of main (fetch-depth 0), with GH_TOKEN allowed to push, comment and dispatch

PRs merge on a smoke gate without rebasing (tools/merge_pr.py), and main runs every tier once per batch, so a red main run covers
every commit since the last green one. The failing tiers (gate, rest, arm, wasm, browser) are read off the failed jobs; the commits in
the range that changed one of those tiers' inputs (tools/ci_changes.py, the same hashes CI skips by) are the suspects.
  first red        nobody is named yet: start a confirm run on main (CONFIRM = the failing tiers). Only the tiers that fail again there
                   count, so a flake (a T4 site test reverted the innocent #464) ends in a green main, not a revert.
  one suspect      (confirm run) git revert it on main, tell its PR, and start CI on main (a push by the Actions token starts no workflow)
  none or several  open (or add to) the "main is red" issue with the run and the suspects; a fix merges with merge_pr.py --fix
  main moved       the confirm run tests main as it is by then, and its range reaches that far
  batches          main keeps one pending run: one started while the confirm run waits replaces it, and its own red starts a new
                   confirm. It converges because merge_pr.py refuses merges while main is red.
  still red        an hourly run of a commit or of failing tiers the open issue already names says nothing new, so it starts nothing
  runner died      (shutdown signal, cancelled step) start CI on main again instead of blaming a PR; twice in a row is an issue
                   (exit code 143 is any SIGTERM, so a step killed by its own time limit also gets that one free run)
"""
import json, os, re, subprocess, sys, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ci_changes  # noqa: E402

REPO = os.environ.get("GITHUB_REPOSITORY", "dralgorhythm/drumboy-nemesis")
HASH = {"gate": "host", "rest": "host"}   # both parts of the host tests are built from the same files
INFRA = re.compile(r"runner has received a shutdown signal|The operation was canceled|lost communication with the server|exit code 143\b|the packages did not download")


def gh(*args, raw=False):
    """A read is tried three times (one failed read on 2026-12-22 left a red main without its issue); a write once, or it could post twice."""
    for wait in ((5, 20, 0) if "POST" not in args else (0,)):
        r = subprocess.run(["gh", "api", *args], capture_output=True, text=True)
        if r.returncode == 0:
            return r.stdout if raw else json.loads(r.stdout or "{}")
        print(f"gh api {args[-1] if len(args) == 1 else args[2]}: {r.stderr.strip()}", file=sys.stderr)
        time.sleep(wait)
    raise subprocess.CalledProcessError(r.returncode, r.args, r.stdout, r.stderr)


def git(*args):
    return subprocess.run(["git", *args], check=True, capture_output=True, text=True).stdout.strip()


def job_notes(job_id):
    """A job's annotations (needs checks:read): a killed runner says so there ("exit code 143"). Not its log: this workflow's token never got one
    while the run was going (17 of 17 tries, two minutes each)."""
    try:
        return "\n".join(a["message"] for a in gh(f"repos/{REPO}/check-runs/{job_id}/annotations?per_page=50"))
    except subprocess.CalledProcessError as e:   # (then it is judged as an ordinary failure)
        print(f"no annotations for job {job_id}: {e.stderr.strip()}")
        return ""


def failed_tiers(jobs):
    tiers, infra = set(), True
    for j in jobs:
        if j["conclusion"] != "failure" or j["name"].startswith("revert on red"):
            continue
        infra = infra and bool(INFRA.search(job_notes(j["id"])))
        failed_steps = [s["name"] for s in j.get("steps", []) if s["conclusion"] == "failure"]
        if j["name"].startswith("check_all rest"):
            tiers.add("rest")
        elif j["name"].startswith("check_all") or j["name"].startswith("changes"):
            tiers.add("gate")
        elif j["name"].startswith("firmware"):
            tiers.add("arm")
        elif j["name"].startswith("web"):
            tiers.add("browser" if any("Chrome" in s for s in failed_steps) else "wasm")
    return tiers, infra and bool(tiers)


def last_green(head):
    runs = gh(f"repos/{REPO}/actions/workflows/ci.yml/runs?branch=main&status=success&per_page=50")["workflow_runs"]
    for r in runs:
        if r["event"] != "pull_request" and subprocess.run(["git", "merge-base", "--is-ancestor", r["head_sha"], head]).returncode == 0:
            return r["head_sha"]
    return None


def reported(head, tiers):
    """Does the open "main is red" issue name this commit, or these tiers, already? Merges go on while only a tier no pull request runs is red (merge_pr.py), so the
    hourly run meets the same fault on a new commit each time."""
    for i in gh(f"repos/{REPO}/issues?state=open&labels=main-red&per_page=1"):
        said = [i] + gh(f"repos/{REPO}/issues/{i['number']}/comments?per_page=100")
        named = set(re.findall(r"^Main's CI failed in the ([\w, ]+) tier", "\n".join(s["body"] or "" for s in said), re.M))
        return any(head[:7] in (s["body"] or "") for s in said) or tiers <= {t for n in named for t in n.split(", ")}
    return False


def suspects(green, head, tiers):
    out = []
    for c in git("rev-list", "--first-parent", "--reverse", f"{green}..{head}").split():
        before, after = ci_changes.tier_hashes(f"{c}^"), ci_changes.tier_hashes(c)
        if any(before[HASH.get(t, t)] != after[HASH.get(t, t)] for t in tiers):
            out.append(c)
    return out


def dispatch(confirm=""):
    gh("-X", "POST", f"repos/{REPO}/actions/workflows/ci.yml/dispatches", "-f", "ref=main", "-f", f"inputs[confirm]={confirm}")


def issue(body):
    open_ = gh(f"repos/{REPO}/issues?state=open&labels=main-red&per_page=1")
    if open_:
        gh("-X", "POST", f"repos/{REPO}/issues/{open_[0]['number']}/comments", "-f", f"body={body}")
        print(f"added to issue #{open_[0]['number']}")
    else:
        made = gh("-X", "POST", f"repos/{REPO}/issues", "-f", "title=main is red", "-f", f"body={body}", "-f", "labels[]=main-red")
        print(f"opened issue #{made['number']}")


def revert(c, tiers, url):
    subject = git("log", "-1", "--format=%s", c)
    pr = re.search(r"\(#(\d+)\)\s*$", subject)
    msg = (f'Revert "{subject}"\n\nIt broke the {", ".join(sorted(tiers))} tier(s) on main ({url}) and no other PR since the last '
           "green main touched them. Re-land it with the fix in a new PR. (tools/main_red.py)")
    for _ in range(4):
        git("fetch", "-q", "origin", "main")
        git("checkout", "-q", "-B", "revert", "origin/main")
        if subprocess.run(["git", "revert", "--no-edit", c], capture_output=True).returncode != 0:
            subprocess.run(["git", "revert", "--abort"], capture_output=True)
            return False
        git("commit", "--amend", "-q", "-m", msg)
        if subprocess.run(["git", "push", "-q", "origin", "HEAD:main"], capture_output=True).returncode == 0:
            break
    else:
        return False
    if pr:
        gh("-X", "POST", f"repos/{REPO}/issues/{pr.group(1)}/comments", "-f",
           f"body=Reverted on main by {git('rev-parse', '--short', 'HEAD')}: main's CI went red in the {', '.join(sorted(tiers))} "
           f"tier(s) after this merged, and no other PR in the range touched them ({url}). Fix it and open a new PR.")
    print(f"reverted {c[:7]} {subject}")
    return True


def main(argv):
    if len(argv) not in (1, 2):
        sys.exit(__doc__)
    confirm = set(filter(None, (argv[1] if len(argv) > 1 else "").split(",")))
    run = gh(f"repos/{REPO}/actions/runs/{argv[0]}")
    url, head = run["html_url"], run["head_sha"]
    tiers, infra = failed_tiers(gh(f"repos/{REPO}/actions/runs/{argv[0]}/jobs?per_page=100")["jobs"])
    if not confirm and reported(head, tiers):
        print(f"the open issue names {head[:7]} or {', '.join(sorted(tiers))} already")
        return
    if infra:
        if confirm:
            return issue(f"Main's CI runner died twice in a row at {head[:7]}: {url}\n\nSo far a test out of memory was the likely cause each time: look at "
                         "what the newest tests hold (tools/run_tests.py stops one at 2 GB and names it). Owner: the integrator thread.")
        print("the runner died: starting CI on main again"); return dispatch("infra")
    if not confirm:
        print(f"red in {', '.join(sorted(tiers))}: confirming with a second run before naming a PR")
        return dispatch(",".join(sorted(tiers)))
    if "infra" not in confirm:
        tiers &= confirm   # only a failure seen twice names anyone
    if not tiers:
        return issue(f"Main's CI failed again at {head[:7]}, but not in the tier(s) that failed first ({', '.join(sorted(confirm))}): "
                     f"{url}\n\nTwo different failures: a flake on top of a real break? Owner: the integrator thread.")
    green = last_green(head)
    found = suspects(green, head, tiers) if green else []
    if len(found) == 1 and revert(found[0], tiers, url):
        return dispatch()
    names = "\n".join(f"- {c[:7]} {git('log', '-1', '--format=%s', c)}" for c in found) or "- none found (a runner image change?)"
    issue(f"Main's CI failed in the {', '.join(sorted(tiers)) or 'unknown'} tier(s) at {head[:7]}: {url}\n\n"
          f"Commits since the last green main ({(green or 'none')[:7]}) that changed those tiers' inputs:\n{names}\n\n"
          "Owner: the integrator thread fixes it in ONE PR merged with `tools/merge_pr.py N --fix` (or names another owner here). "
          "Other PRs don't carry a copy of the fix: they wait, then merge once a main run is green.")


if __name__ == "__main__":
    if not sys.argv[1:] or not sys.argv[1].isdigit():
        sys.exit(__doc__)
    main(sys.argv[1:])
