#!/usr/bin/env python3
"""Which CI tiers a change needs (the `changes` job, T0 of .github/workflows/ci.yml).

    tools/ci_changes.py BASE [HEAD]     prints key=value lines (append them to $GITHUB_OUTPUT)
    tools/ci_changes.py --all [HEAD]    a nightly or manual run: every tier
    tools/ci_changes.py --self-test     the docs rule on a scratch repo (a ctest)

host     T1: the host tests. Runs on any change that is not docs-only; never filtered
         further by path (a change in one file moves other areas' float renders).
arm      T2: the ARM link and memory ratchet, when an input of the ARM binary changed.
wasm     T3: the WASM build and web tests, when an input of the WASM binaries changed (on a PR, ci.yml asks for more).
browser  T4: the site in headless Chrome, likewise.
*_key    the hash of that tier's inputs at HEAD (host_key too: main's batched runs skip T1 by it); a job that passes stores a marker under it,
         so a later push with the same inputs skips the tier (ci.yml, "pass markers"). ci.yml adds the runner
         image to every marker key, and pins emsdk and lists itself as an input, so a toolchain change reruns.

A tier's inputs are hashed from git's own object ids (git ls-tree), so "changed" means the
bytes the tier builds from changed, not a guess from the diff's paths.
"""
import hashlib, re, subprocess, sys

# Read by people and agents only: a change to nothing else stops at T0.
# docs/LEDGER.md is an input of the ARM tier (the memory ratchet), so it still runs that tier.
DOCS = re.compile(r"^(research/|\.claude/|docs/|LICENSE)|\.md$")
# ...except the docs the gates read: the ledger (memory ratchet, screen budgets, kernel rows). It is a host
# input, so a ledger-only change runs T1, and merge_pr.py's stale-base rule sees main's ledger change as a host change.
# The manual too: first_time plays its chapters.
GATED = ("docs/LEDGER.md", "web/manual/manual.md")


def docs_only_path(path):
    return bool(DOCS.search(path)) and path not in GATED

# Every tier reruns when the CI itself changes.
CI = [".github/workflows/ci.yml", "tools/ci_changes.py", "tools/ci_apt.sh"]

# What each costly tier builds or reads. "!" drops a path under an earlier entry.
TIERS = {
    "arm": ["firmware", "docs/LEDGER.md", "tools/mem_ratchet.py", "tools/mem_owners.py", "tools/qemu_kernels.py", "tools/itcm_cover.py", "tools/boot_check.py", "tools/stack_check.py", "tools/sample_room.py", "tools/pack_image.py", "tools/squeeze.cpp", "tools/staged_build.sh", "tools/gen_itcm.py", "tools/slice_report.py", "tests/qemu",
            "content/kits/card.json"],   # what a card kit costs is measured on the ARM build (tools/board_cost.py --kits)
    "wasm": ["web", "firmware/src", "!firmware/src/board", "!firmware/src/codec",
             "!firmware/src/main.cpp", "!firmware/src/board.cpp", "firmware/dsp",
             "tests/CMakeLists.txt", "tests/share_reach.py", "tests/app", "tests/midi", "tests/play", "content", "tools/prs.py", "tools/bake_banks.cpp", "tools/ci_emsdk.sh",
             "tools/card_files.py", "tools/card_kits.py", "tools/starters.py", "tools/engine_presets.py", "tools/phrase_level.py", "tools/phrases.py",
             "tools/kept.py", "tools/sound_places.py", "tests/engines"],
}
# The site runs drumboy.wasm, so a change to anything it is built from reruns them too.
TIERS["browser"] = list(TIERS["wasm"])
# The kernel tests run in WASM against the host's goldens (tests/kernels.cmake); drumboy.wasm is not built from them, so not T4.
TIERS["wasm"] += ["tests/kernels.cmake", "tests/core", "tests/worlds"]


def git(*args):
    return subprocess.run(["git", *args], check=True, capture_output=True, text=True).stdout


def inputs_hash(rev, spec):
    keep = [p for p in spec + CI if not p.startswith("!")]
    drop = tuple(p[1:] for p in spec if p.startswith("!"))
    lines = [l for l in git("ls-tree", "-r", rev, "--", *keep).splitlines()
             if not (path := l.split("\t", 1)[1]).startswith(drop)
             and (not path.endswith(".md") or path in keep)]
    return hashlib.sha256("\n".join(lines).encode()).hexdigest()[:20]


def host_hash(rev):
    """T1's inputs: every file that is not docs-only (the host build reaches nearly everything, so it is one tier)."""
    lines = [l for l in git("ls-tree", "-r", rev).splitlines() if not docs_only_path(l.split("\t", 1)[1])]
    return hashlib.sha256("\n".join(lines).encode()).hexdigest()[:20]


def tier_hashes(rev):
    return {"host": host_hash(rev), **{t: inputs_hash(rev, spec) for t, spec in TIERS.items()}}


def self_test():
    import os, tempfile
    global git
    with tempfile.TemporaryDirectory() as d:
        real = git
        git = lambda *a: subprocess.run(["git", "-C", d, *a], check=True, capture_output=True, text=True).stdout
        try:
            git("init", "-q")
            def commit(path, text):
                os.makedirs(os.path.dirname(os.path.join(d, path)) or d, exist_ok=True)
                open(os.path.join(d, path), "w").write(text)
                git("add", path)
                git("-c", "user.name=t", "-c", "user.email=t@t", "commit", "-qm", path)
                return git("rev-parse", "HEAD").strip()
            a = commit("tests/x.cpp", "1")
            b = commit("docs/LEDGER.md", "1")
            c = commit("docs/x.md", "1")
            e = commit("docs/NOTES.md", "1")
            f = commit("research/plan.md", "1")
            assert host_hash(a) != host_hash(b), "the ledger is a host input"
            assert host_hash(b) == host_hash(c) == host_hash(e) == host_hash(f), "other docs are not"
            assert not docs_only_path("docs/LEDGER.md") and not docs_only_path("web/manual/manual.md") and docs_only_path("docs/NOTES.md") and docs_only_path("tools/README.md")
        finally:
            git = real
    print("ci_changes self-test: ok")


def main(argv):
    if argv == ["--self-test"]:
        return self_test()
    full = argv[:1] == ["--all"]
    if full:
        argv = argv[1:]
    if not argv and not full:
        sys.exit(__doc__)
    base = None if full else argv[0]
    head = argv[1] if len(argv) > 1 else "HEAD"
    changed = [] if full else git("diff", "--name-only", base, head).splitlines()
    docs_only = not full and all(docs_only_path(f) for f in changed)
    out = {"docs_only": docs_only, "host": not docs_only, "host_key": host_hash(head)}
    for tier, spec in TIERS.items():
        key = inputs_hash(head, spec)
        out[tier] = full or key != inputs_hash(base, spec)
        out[f"{tier}_key"] = key
    for k, v in out.items():
        print(f"{k}={str(v).lower() if isinstance(v, bool) else v}")
    print(f"changes: {len(changed)} file(s); " + ", ".join(f"{t}={out[t]}" for t in ["host", *TIERS]),
          file=sys.stderr)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
