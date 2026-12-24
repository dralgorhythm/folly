#!/usr/bin/env python3
"""The append-only id check (contract §0; audit-plan "Registries"). Holds every committed id list to main's copy:
  - the unit:: list in firmware/src/core/Id.h with the pictures' numbers in firmware/src/core/PictureId.h (one run of numbers in two files:
    a new id in either is above every id main has in both, and a name may move between them with its number), and the purpose:: list in firmware/src/core/Random.h: `constexpr UnitId Name = N;`, ids unique, above 0 and rising;
    every name main has keeps its id (a retired unit keeps its line)
  - enums that files and scripts store by value (app::Key, core::InputKind, core::Origin, core::ProbeKind, core::Why): main's list is a prefix
  - tests/core/ids/*.ids, one `<key> <name>` line per id: main's lines are a prefix; keys unique
Run from anywhere: check_ids.py <repo root>. `--self-test` runs the rules on built-in cases.
"Main" is the base branch (base_branch(): the PR's base, so v10 PRs are held to v10); on CI (GITHUB_ACTIONS) it is fetched, and a missing base fails; a run is held to a fixed base (pushed_before(): a PR's base.sha, the last commit main passed on). Locally origin/main is used if present, else the check is skipped."""
import json
import os, re, subprocess, sys

UNITS = "firmware/src/core/Id.h"
PICTURES = "firmware/src/core/PictureId.h"   # the same namespace and the same run of numbers: check_shared()
# Lists of named constants: (file, namespace, type). Same rules as units: unique, above 0, rising, a name keeps its value.
LISTS = [(UNITS, "unit", "UnitId"), ("firmware/src/core/Random.h", "purpose", "uint8_t")]
ENUMS = [("firmware/src/app/PanelState.h", "Key"), ("firmware/src/core/InputEvent.h", "InputKind"),
         ("firmware/src/core/NoteEvent.h", "Origin"), ("firmware/src/core/Probe.h", "ProbeKind"), ("firmware/src/core/Probe.h", "Why"),
         ("firmware/src/core/Landing.h", "LandKind"), ("firmware/src/core/Landing.h", "LandGrid"), ("firmware/src/app/Roles.h", "Role"), ("firmware/src/app/Model.h", "MoveKind"),
         ("firmware/src/app/Cards.h", "CardSuit"), ("firmware/src/app/Cards.h", "CardSlot"), ("firmware/src/app/Cards.h", "CardDo"),
         ("firmware/src/app/Cards.h", "CardTarget")]
IDS_DIR = "tests/core/ids"


def strip_comments(s):
    return re.sub(r"//[^\n]*|/\*.*?\*/", "", s, flags=re.S)


def parse_units(text, ns="unit", typ="UnitId"):
    m = re.search(r"namespace\s+" + ns + r"\s*\{(.*?)\}", strip_comments(text), re.S)
    body = m.group(1) if m else ""
    return [(n, int(v, 0)) for n, v in re.findall(r"constexpr\s+" + typ + r"\s+(\w+)\s*=\s*(\w+)\s*;", body)]


def parse_enum(text, name):
    m = re.search(r"enum\s+class\s+" + name + r"\b[^{]*\{(.*?)\}", strip_comments(text), re.S)
    if not m:
        return None
    items = [e.strip() for e in m.group(1).split(",") if e.strip()]
    if any("=" in e for e in items):
        raise ValueError(f"enum {name}: values are positional; an explicit `=` hides a renumbering")
    return [e for e in items if e != "Count"]


def parse_ids(text):
    rows = [l.split() for l in text.splitlines() if l.strip() and not l.lstrip().startswith("#")]
    for r in rows:
        if len(r) != 2:
            raise ValueError(f"`{' '.join(r)}`: a line is `<key> <name>`")
    return [tuple(r) for r in rows]


def check_units(old, new, what="unit"):
    errs, seen = [], {}
    for i, (n, v) in enumerate(new):
        if v == 0:
            errs.append(f"{what} {n} = 0: 0 is kNoUnit")
        if v in seen:
            errs.append(f"{what} {n} reuses id {v} of {seen[v]}")
        seen.setdefault(v, n)
        if i and v <= new[i - 1][1]:
            errs.append(f"{what} {n} = {v}: a new id goes at the end, above every id before it")
    have = dict(new)
    for n, v in old or []:
        if n not in have:
            errs.append(f"{what} {n} ({v}) was removed: keep its line, marked retired")
        elif have[n] != v:
            errs.append(f"{what} {n} was renumbered {v} -> {have[n]}")
    return errs


def check_shared(old, parts, what="unit"):
    """Lists that share one run of numbers (`parts`, a list per file), against main's ids in all of them (`old`, or None)."""
    errs = [e for part in parts for e in check_units(None, part, what)]
    seen = {}
    for part in parts:
        for n, v in part:
            if v in seen and seen[v] != n:
                errs.append(f"{what} {n} reuses id {v} of {seen[v]}")
            seen[v] = n
    have = {n: v for part in parts for n, v in part}
    was = dict(old or [])
    for n, v in was.items():
        if n not in have:
            errs.append(f"{what} {n} ({v}) was removed: keep its line, marked retired")
        elif have[n] != v:
            errs.append(f"{what} {n} was renumbered {v} -> {have[n]}")
    top = max(was.values(), default=0)
    errs += [f"{what} {n} = {v}: a new id is above every id of both files ({top} is taken)" for n, v in have.items() if n not in was and v <= top]
    return errs


def check_prefix(old, new, what):
    errs = []
    keys = [r[0] if isinstance(r, tuple) else r for r in new]
    dup = {k for k in keys if keys.count(k) > 1}
    if dup:
        errs.append(f"{what}: {', '.join(sorted(dup))} used twice")
    if old is not None and new[:len(old)] != old:
        errs.append(f"{what}: an entry main has was removed, moved or renamed; only append")
    return errs


def base_branch():
    """The branch the lists are held to: a PR's base (main, or the v10 cutover branch), else the pushed branch, else main.
    v10 is held to v10, not main: main gains ids between the daily main-into-v10 merges, and a v10 PR can't carry them."""
    return os.environ.get("GITHUB_BASE_REF") or os.environ.get("GITHUB_REF_NAME") or "main"


def pushed_before():
    """The fixed base this CI run is held to: on a push, the commit before the push (github.event.before); on a pull request,
    the base commit its merge ref was built on (pull_request.base.sha); on main, which runs on a clock and so covers several merges,
    the last commit main passed on (MAIN_GREEN, from ci.yml). None for new branches or outside an event."""
    if os.environ.get("GITHUB_EVENT_NAME") in ("schedule", "workflow_dispatch"):
        return os.environ.get("MAIN_GREEN") or None
    try:
        with open(os.environ.get("GITHUB_EVENT_PATH", "")) as f:
            ev = json.load(f)
    except (OSError, ValueError):
        return None
    sha = ev.get("before") if os.environ.get("GITHUB_EVENT_NAME") == "push" else (ev.get("pull_request") or {}).get("base", {}).get("sha")
    return sha if sha and sha.strip("0") else None


def git_main(root):
    branch = base_branch()
    def ok(ref):
        return subprocess.run(["git", "-C", root, "rev-parse", "--verify", "-q", ref + "^{commit}"],
                              capture_output=True).returncode == 0
    if os.environ.get("GITHUB_ACTIONS"):
        before = pushed_before()
        # Held to a fixed base, never the moving branch: a later merge's new ids would read as "removed" in an earlier
        # run (d5cd663 vs N07 on main; PR 362 vs DUCK's colour ids). Falls back to the branch tip without an event.
        subprocess.run(["git", "-C", root, "fetch", "-q", "--no-tags", "--depth=1", "origin", before or branch], capture_output=True)
        if ok("FETCH_HEAD"):
            return "FETCH_HEAD"
        return None
    if ok(f"origin/{branch}"):
        return f"origin/{branch}"
    return None


def at(root, ref, path):
    if ref is None:
        return None
    r = subprocess.run(["git", "-C", root, "show", f"{ref}:{path}"], capture_output=True, text=True)
    return r.stdout if r.returncode == 0 else None   # not on main yet: nothing to hold it to


def moved(root, ref, name):   # the enum exists somewhere under firmware/src on main
    r = subprocess.run(["git", "-C", root, "grep", "-q", "-E", r"enum\s+class\s+" + name + r"\b", ref, "--", "firmware/src"],
                       capture_output=True)
    return r.returncode == 0


def run(root):
    ref = git_main(root)
    if ref is None and os.environ.get("GITHUB_ACTIONS"):
        print("FAIL could not fetch main to compare the id lists with")
        return 1
    read = lambda p: open(os.path.join(root, p)).read()
    errs = []
    for path, ns, typ in LISTS:
        new = parse_units(read(path), ns, typ)
        if not new:
            errs.append(f"{path}: namespace {ns} has no `constexpr {typ} Name = N;` lines")
        if path == UNITS:   # with the pictures' numbers, as one list
            olds = [at(root, ref, f) for f in (UNITS, PICTURES)]
            old = [x for o in olds if o for x in parse_units(o, ns, typ)]
            errs += check_shared(old if any(olds) else None, [new, parse_units(read(PICTURES), ns, typ)], ns)
            continue
        old = at(root, ref, path)
        errs += check_units(parse_units(old, ns, typ) if old else None, new, ns)
    for path, name in ENUMS:
        new = parse_enum(read(path), name)
        if new is None:
            errs.append(f"{path}: enum class {name} not found")
            continue
        old = at(root, ref, path)
        if old is None and ref and moved(root, ref, name):
            errs.append(f"enum class {name} is on main but not at {path}: it moved; update ENUMS so its history is kept")
            continue
        errs += check_prefix(parse_enum(old, name) if old else None, new, f"{name} ({path})")
    d = os.path.join(root, IDS_DIR)
    for f in sorted(os.listdir(d)) if os.path.isdir(d) else []:
        if f.endswith(".ids"):
            p = f"{IDS_DIR}/{f}"
            old = at(root, ref, p)
            errs += check_prefix(parse_ids(old) if old else None, parse_ids(read(p)), p)
    for e in errs:
        print("FAIL", e)
    print(f"id lists {'held to ' + ref if ref else 'checked (no origin/main here: history SKIPPED)'}: {len(errs)} problem(s)")
    return 1 if errs else 0


def self_test():
    u = lambda s: parse_units("namespace unit {\n" + s + "\n}")
    base = u("constexpr UnitId Cathode = 1;\nconstexpr UnitId Sample = 2;  // retired")
    cases = [
        ("units: append", check_units(base, u("constexpr UnitId Cathode = 1;\nconstexpr UnitId Sample = 2;\nconstexpr UnitId Drum = 3;")), False),
        ("units: removed", check_units(base, u("constexpr UnitId Cathode = 1;")), True),
        ("units: renumbered", check_units(base, u("constexpr UnitId Cathode = 1;\nconstexpr UnitId Sample = 3;")), True),
        ("units: reused", check_units(None, u("constexpr UnitId A = 1;\nconstexpr UnitId B = 1;")), True),
        ("units: zero", check_units(None, u("constexpr UnitId A = 0;")), True),
        ("shared: a picture moves to its own file", check_shared(u("constexpr UnitId A = 1;\nconstexpr UnitId Pic = 2;\nconstexpr UnitId B = 3;"),
                                                         [u("constexpr UnitId A = 1;\nconstexpr UnitId B = 3;"), u("constexpr UnitId Pic = 2;")]), False),
        ("shared: new ids in both", check_shared(u("constexpr UnitId A = 1;"), [u("constexpr UnitId A = 1;\nconstexpr UnitId B = 3;"), u("constexpr UnitId Pic = 2;")]), False),
        ("shared: the same id in both", check_shared(None, [u("constexpr UnitId A = 1;"), u("constexpr UnitId Pic = 1;")]), True),
        ("shared: a new id under main's top", check_shared(u("constexpr UnitId A = 1;\nconstexpr UnitId B = 5;"),
                                                    [u("constexpr UnitId A = 1;\nconstexpr UnitId B = 5;"), u("constexpr UnitId Pic = 3;")]), True),
        ("shared: lost in the move", check_shared(u("constexpr UnitId A = 1;\nconstexpr UnitId Pic = 2;"), [u("constexpr UnitId A = 1;"), []]), True),
        ("shared: renumbered in the move", check_shared(u("constexpr UnitId A = 1;\nconstexpr UnitId Pic = 2;"), [u("constexpr UnitId A = 1;"), u("constexpr UnitId Pic = 3;")]), True),
        ("units: not rising", check_units(None, u("constexpr UnitId A = 2;\nconstexpr UnitId B = 1;")), True),
        ("purposes: renumbered", check_units(parse_units("namespace purpose { constexpr uint8_t P = 1; }", "purpose", "uint8_t"),
                                             parse_units("namespace purpose { constexpr uint8_t P = 2; }", "purpose", "uint8_t"), "purpose"), True),
        ("enum: append", check_prefix(["A", "B"], parse_enum("enum class K { A, B, C, Count };", "K"), "K"), False),
        ("enum: insert", check_prefix(["A", "B"], parse_enum("enum class K { A, X, B, Count };", "K"), "K"), True),
        ("enum: rename", check_prefix(["A", "B"], parse_enum("enum class K { A, C };", "K"), "K"), True),
        ("ids: append", check_prefix([("Cathode.0", "cutoff")], parse_ids("Cathode.0 cutoff\nCathode.1 res\n"), "p"), False),
        ("ids: renamed", check_prefix([("Cathode.0", "cutoff")], parse_ids("Cathode.0 freq\n"), "p"), True),
        ("ids: removed", check_prefix([("Cathode.0", "cutoff"), ("Cathode.1", "res")], parse_ids("Cathode.1 res\n"), "p"), True),
        ("ids: reused key", check_prefix(None, parse_ids("Cathode.0 a\nCathode.0 b\n"), "p"), True),
    ]
    try:
        parse_enum("enum class K { A = 3 };", "K")
        cases.append(("enum: explicit value", [], True))
    except ValueError:
        pass
    bad = [n for n, errs, want in cases if bool(errs) != want]
    for n in bad:
        print("FAIL self-test", n)
    print(f"{len(cases)} self-test cases, {len(bad)} failed")
    return 1 if bad else 0


if __name__ == "__main__":
    if "--self-test" in sys.argv:
        sys.exit(self_test())
    sys.exit(run(os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "../.."))))
