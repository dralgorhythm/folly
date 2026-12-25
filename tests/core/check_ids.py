#!/usr/bin/env python3
"""The append-only id check (contract §0; audit-plan "Registries"). Holds every committed id list to main's copy:
  - the unit:: list in firmware/src/core/Id.h with the pictures' numbers in firmware/src/core/PictureId.h (one run of numbers in two files:
    a new id in either is above every id main has in both, and a name may move between them with its number), and the purpose:: list in firmware/src/core/Random.h: `constexpr UnitId Name = N;`, ids unique, above 0 and rising;
    every name main has keeps its id (a retired unit keeps its line)
  - enums that files and scripts store by value (ENUMS: app::Key, core::Origin, app::Source ...), `enum class` or plain: main's list is a prefix.
    A plain enum's closing count (kSources) is no value and is left out
  - tables a file stores a row number of (TABLES: a scale is a row of app::kScales, a loop's length a row of kSliceBeats): main's rows are a
    prefix. A scale's name is not held, its notes are: the row number means the notes, on the screen it may be called anything
  - the deck (content/deck/cards.json): main's cards, each with its number and its key, are a prefix of the tree's own of main's numbers.
    tools/deck.py check holds that they run 1..N; this holds that they are still main's
  - tests/core/ids/*.ids, one `<key> <name>` line per id: main's lines are a prefix; keys unique
  - whose a unit's number is (tools/id_ranges.py): main's are 1..999; a build that is not main's takes one from 20000..20999, which need not rise
    and which main refuses (check_ranges()); the thousand above each range is their cast sheets' file numbers (gfx/Cast.h kCast), never a unit.
    A name may move from a kept number to one of main's (the build's unit was merged), and no other way
  - factory presets (content/engines/presets.json, and each card file `content/<set>/<number> <name>.PRS`): main holds none from 32600..32767,
    which are a build's own (check_presets()). Here, because a pull request waits for this test and not for tools/engine_presets.py check
Run from anywhere: check_ids.py <repo root>. `--self-test` runs the rules on built-in cases.
"Main" is the base branch (base_branch(): the PR's base, so v10 PRs are held to v10); on CI (GITHUB_ACTIONS) it is fetched, and a missing base fails; a run is held to a fixed base (pushed_before(): a PR's base.sha, the last commit main passed on). Locally origin/main is used if present, else the check is skipped."""
import json
import os, re, subprocess, sys, tempfile

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../tools"))
import id_ranges  # noqa: E402

UNITS = "firmware/src/core/Id.h"
PICTURES = "firmware/src/core/PictureId.h"   # the same namespace and the same run of numbers: check_shared()
CAST = "firmware/src/gfx/Cast.h"             # kCast: a cast sheet's file number is its unit's id + kCast (check_ranges())
PRESETS = "content/engines/presets.json"     # the presets tools/engine_presets.py makes card files of (check_presets())
# Lists of named constants: (file, namespace, type). Same rules as units: unique, above 0, rising, a name keeps its value.
LISTS = [(UNITS, "unit", "UnitId"), ("firmware/src/core/Random.h", "purpose", "uint8_t")]
ENUMS = [("firmware/src/app/PanelState.h", "Key"), ("firmware/src/core/InputEvent.h", "InputKind"),
         ("firmware/src/core/NoteEvent.h", "Origin"), ("firmware/src/core/Probe.h", "ProbeKind"), ("firmware/src/core/Probe.h", "Why"),
         ("firmware/src/core/Landing.h", "LandKind"), ("firmware/src/core/Landing.h", "LandGrid"), ("firmware/src/app/Roles.h", "Role"), ("firmware/src/app/Model.h", "MoveKind"),
         ("firmware/src/app/Cards.h", "CardSuit"), ("firmware/src/app/Cards.h", "CardSlot"), ("firmware/src/app/Cards.h", "CardDo"),
         ("firmware/src/app/Cards.h", "CardTarget")]
# Plain enums a song stores the value of: a lane's source and its ways (Model.h), the sampler's settings and the places of the SLICE and LOOP
# pages' values in their stored page (Params.h). Not here: app::Cond, whose values are written out and whose kCondBasic moves when a kind is added
ENUMS += [("firmware/src/app/Model.h", n) for n in ("Source", "PhraseRate", "Combine", "EnergyResponse", "QGrid", "Advance", "LockStep", "TempRelease", "TempLand")]
ENUMS += [("firmware/src/app/Params.h", n) for n in ("SlicePage", "SliceMode", "SliceFit", "LoopPage", "LoopAuto", "LoopUnit", "LoopCurve")]
TABLES = [("firmware/src/app/Theory.h", "kScales"), ("firmware/src/app/Params.h", "kSliceBeats")]
DECK = "content/deck/cards.json"
IDS_DIR = "tests/core/ids"


def strip_comments(s):
    return re.sub(r"//[^\n]*|/\*.*?\*/", "", s, flags=re.S)


def parse_units(text, ns="unit", typ="UnitId"):
    m = re.search(r"namespace\s+" + ns + r"\s*\{(.*?)\}", strip_comments(text), re.S)
    body = m.group(1) if m else ""
    rows = re.findall(r"constexpr\s+" + typ + r"\s+(\w+)\s*=\s*(\w+)\s*;", body)
    lost = [n for n in re.findall(r"constexpr\s+" + typ + r"\s+(\w+)\s*=", body) if n not in dict(rows)]
    if lost:
        raise ValueError(f"{ns}::{', '.join(lost)}: an id is one plain number, `constexpr {typ} Name = N;` (a sum or a name hides it from this check)")
    return [(n, int(v, 0)) for n, v in rows]


ENUM = r"enum\s+(?:class\s+)?"   # `enum class Name` or a plain `enum Name : uint8_t`


def parse_enum(text, name):
    m = re.search(ENUM + name + r"\b[^{;]*\{(.*?)\}", strip_comments(text), re.S)
    if not m:
        return None
    items = [e.strip() for e in m.group(1).split(",") if e.strip()]
    if any("=" in e for e in items):
        raise ValueError(f"enum {name}: values are positional; an explicit `=` hides a renumbering")
    if items and re.fullmatch(r"k[A-Z]\w*", items[-1]):   # a plain enum's count of itself (kSources): it moves with every new value
        items.pop()
    return [e for e in items if e != "Count"]


def parse_table(text, name):
    """The rows of `name[...] = { ... }`, each without its spaces and its words in quotes: what a stored row number stands for."""
    s = strip_comments(text)
    m = re.search(r"\b" + name + r"\s*\[[^\]]*\]\s*=\s*\{", s)
    if not m:
        return None
    rows, depth, start, i = [], 1, m.end(), m.end()
    while depth and i < len(s):
        c = s[i]
        if c == '"':
            i = s.index('"', i + 1)
        elif c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
        if (c == "," and depth == 1) or not depth:
            rows.append(re.sub(r'"[^"]*"\s*,?|\s+', "", s[start:i]))
            start = i + 1
        i += 1
    if depth:
        raise ValueError(f"{name}: its rows have no end")
    return [r for r in rows if r]


def deck_cards(text):
    """Main's cards of a deck, as (number, key): a card of a build's own (tools/id_ranges.py CARDS_KEPT) is not held to main's."""
    cards = json.loads(text).get("cards", [])
    return [(str(c.get("id")), str(c.get("key"))) for c in cards
            if not (isinstance(c.get("id"), int) and id_ranges.within(c["id"], id_ranges.CARDS_KEPT))]


def parse_ids(text):
    rows = [l.split() for l in text.splitlines() if l.strip() and not l.lstrip().startswith("#")]
    for r in rows:
        if len(r) != 2:
            raise ValueError(f"`{' '.join(r)}`: a line is `<key> <name>`")
    return [tuple(r) for r in rows]


def kept(v):
    return id_ranges.within(v, id_ranges.UNITS_KEPT)


def check_ranges(units, main, what="unit"):
    """Whose each number of the unit lists is (tools/id_ranges.py). `main`: the tree is headed for main, which holds no kept number."""
    errs = []
    (lo, hi), (klo, khi) = id_ranges.UNITS_MAIN, id_ranges.UNITS_KEPT
    for n, v in units:
        if kept(v):
            if main:
                errs.append(f"{what} {n} = {v}: {klo}..{khi} are kept for builds that are not main's. Ask for one of main's numbers in the pull request (docs/CHANGING.md, Numbers)")
        elif v and not id_ranges.within(v, id_ranges.UNITS_MAIN):
            errs.append(f"{what} {n} = {v}: main's ids are {lo}..{hi} and a build of your own takes one from {klo}..{khi}; the {id_ranges.CAST} numbers above each are their cast sheets' files (docs/CHANGING.md, Numbers)")
    return errs


def moved_ok(was, now):
    """A name's number changed: right only from a kept one to one of main's (a build's unit was merged, and the build takes main's number)."""
    return kept(was) and id_ranges.within(now, id_ranges.UNITS_MAIN)


def check_units(old, new, what="unit"):
    errs, seen, last = [], {}, 0
    for n, v in new:
        if v == 0:
            errs.append(f"{what} {n} = 0: 0 is kNoUnit")
        if v in seen:
            errs.append(f"{what} {n} reuses id {v} of {seen[v]}")
        seen.setdefault(v, n)
        if kept(v):   # a number of a build that is not main's: main's lines land around it, so it has no place in the order
            continue
        if last and v <= last:
            errs.append(f"{what} {n} = {v}: a new id goes at the end, above every id before it")
        last = v
    have = dict(new)
    for n, v in old or []:
        if n not in have:
            errs.append(f"{what} {n} ({v}) was removed: keep its line, marked retired")
        elif have[n] != v and not moved_ok(v, have[n]):
            errs.append(f"{what} {n} was renumbered {v} -> {have[n]}")
    return errs


def check_shared(old, parts, what="unit", main=False):
    """Lists that share one run of numbers (`parts`, a list per file), against main's ids in all of them (`old`, or None)."""
    errs = [e for part in parts for e in check_units(None, part, what) + check_ranges(part, main, what)]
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
        elif have[n] != v and not moved_ok(v, have[n]):
            errs.append(f"{what} {n} was renumbered {v} -> {have[n]}")
    top = max((v for v in was.values() if not kept(v)), default=0)
    errs += [f"{what} {n} = {v}: a new id is above every id of both files ({top} is taken)" for n, v in have.items() if n not in was and v <= top and not kept(v)]
    return errs


def preset_numbers(root):
    """Every factory preset number the tree holds, with where: presets.json's ids, and the number a card file's name starts with."""
    with open(os.path.join(root, PRESETS)) as f:
        out = [(p.get("id"), f"{PRESETS}: {p.get('name')}") for p in json.load(f).get("presets", [])]
    for d, _, files in os.walk(os.path.join(root, "content")):
        for name in files:
            m = re.match(r"(\d+) .*\.PRS$", name, re.I)
            if m:
                out.append((int(m.group(1)), os.path.relpath(os.path.join(d, name), root)))
    return out


def check_presets(numbers, main):
    lo, hi = id_ranges.PRESETS_KEPT
    return [f"preset {v} ({where}): {lo}..{hi} are kept for builds that are not main's. Ask for main's numbers in the pull request (docs/PRESETS_AND_WAVETABLES.md)"
            for v, where in numbers if main and isinstance(v, int) and id_ranges.within(v, id_ranges.PRESETS_KEPT)]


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
    r = subprocess.run(["git", "-C", root, "grep", "-q", "-E", r"enum\s+(class\s+)?" + name + r"\b", ref, "--", "firmware/src"],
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
            errs += check_shared(old if any(olds) else None, [new, parse_units(read(PICTURES), ns, typ)], ns, id_ranges.for_main())
            cast = re.search(r"constexpr\s+core::UnitId\s+kCast\s*=\s*(\d+)\s*;", read(CAST))
            if not cast or int(cast.group(1)) != id_ranges.CAST:
                errs.append(f"{CAST}: kCast is not {id_ranges.CAST}, which tools/id_ranges.py keeps free above each range of unit ids")
            continue
        old = at(root, ref, path)
        errs += check_units(parse_units(old, ns, typ) if old else None, new, ns)
    errs += check_presets(preset_numbers(root), id_ranges.for_main())
    for path, name in ENUMS:
        new = parse_enum(read(path), name)
        if new is None:
            errs.append(f"{path}: enum {name} not found")
            continue
        old = at(root, ref, path)
        if old is None and ref and moved(root, ref, name):
            errs.append(f"enum {name} is on main but not at {path}: it moved; update ENUMS so its history is kept")
            continue
        errs += check_prefix(parse_enum(old, name) if old else None, new, f"{name} ({path})")
    for path, name in TABLES:
        new = parse_table(read(path), name)
        if not new:
            errs.append(f"{path}: the table {name} was not found; if it moved, update TABLES so its history is kept")
            continue
        old = at(root, ref, path)
        errs += check_prefix(parse_table(old, name) if old else None, new, f"{name} ({path}; a file stores the row's number)")
    old = at(root, ref, DECK)
    errs += check_prefix(deck_cards(old) if old else None, deck_cards(read(DECK)), f"{DECK} (a song stores a card's number: main's cards keep their number and key)")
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
    scales = 'inline constexpr Scale kScales[] = {   // (a note)\n    {"OFF", 0, {}},\n    {"MAJOR", 4, {0, 2, 4, 5}},\n    {"MINOR", 4, {0, 2, 3, 5}},\n};\nint after[] = {9};'
    deck = lambda *a: json.dumps({"cards": [{"id": a[i], "key": a[i + 1], "name": "x"} for i in range(0, len(a), 2)]})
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
        ("kept: a build's own number, among main's lines", check_shared(u("constexpr UnitId A = 1;"),
                                                                 [u("constexpr UnitId A = 1;\nconstexpr UnitId Mine = 20417;\nconstexpr UnitId B = 2;"), u("constexpr UnitId Pic = 20003;")]), False),
        ("kept: main's next id after a build's own was merged in", check_shared(u("constexpr UnitId A = 1;\nconstexpr UnitId Mine = 20417;"),
                                                                        [u("constexpr UnitId A = 1;\nconstexpr UnitId Mine = 20417;\nconstexpr UnitId B = 2;"), []]), False),
        ("kept: headed for main", check_shared(u("constexpr UnitId A = 1;"), [u("constexpr UnitId A = 1;\nconstexpr UnitId Mine = 20417;"), []], main=True), True),
        ("kept: a picture headed for main", check_shared(u("constexpr UnitId A = 1;"), [u("constexpr UnitId A = 1;"), u("constexpr UnitId Pic = 20999;")], main=True), True),
        ("kept: used twice", check_shared(None, [u("constexpr UnitId Mine = 20417;"), u("constexpr UnitId Pic = 20417;")]), True),
        ("kept: renumbered", check_shared(u("constexpr UnitId Mine = 20417;"), [u("constexpr UnitId Mine = 20418;"), []]), True),
        ("kept: merged, the build takes main's number", check_shared(u("constexpr UnitId A = 1;\nconstexpr UnitId Mine = 20417;"), [u("constexpr UnitId A = 1;\nconstexpr UnitId Mine = 2;"), []]), False),
        ("kept: merged, onto a number another unit has", check_shared(u("constexpr UnitId A = 1;\nconstexpr UnitId B = 2;\nconstexpr UnitId Mine = 20417;"),
                                                              [u("constexpr UnitId A = 1;\nconstexpr UnitId B = 2;\nconstexpr UnitId Mine = 2;"), []]), True),
        ("kept: moved to another kept number", check_shared(u("constexpr UnitId Mine = 20417;"), [u("constexpr UnitId Mine = 20500;"), []]), True),
        ("kept: one of main's moved to a kept number", check_shared(u("constexpr UnitId A = 1;\nconstexpr UnitId B = 2;"), [u("constexpr UnitId A = 1;\nconstexpr UnitId B = 20002;"), []]), True),
        ("kept: its line removed", check_shared(u("constexpr UnitId A = 1;\nconstexpr UnitId Mine = 20417;"), [u("constexpr UnitId A = 1;"), []]), True),
        ("presets: a kept number in a build of its own", check_presets([(141, "a"), (32600, "b")], False), False),
        ("presets: a kept number headed for main", check_presets([(141, "a"), (32767, "b")], True), True),
        ("presets: main's own on main", check_presets([(141, "a"), (32599, "b")], True), False),
        ("ranges: main's own stay as they are on main", check_shared(None, [u("constexpr UnitId A = 1;\nconstexpr UnitId B = 999;"), []], main=True), False),
        ("ranges: a cast sheet's number", check_shared(None, [u("constexpr UnitId A = 1000;"), []]), True),
        ("ranges: a kept unit's cast sheet", check_shared(None, [u("constexpr UnitId A = 21000;"), []]), True),
        ("ranges: nobody's", check_shared(None, [u("constexpr UnitId A = 5000;"), []]), True),
        ("ranges: purposes have none", check_units(None, parse_units("namespace purpose { constexpr uint8_t P = 200; }", "purpose", "uint8_t"), "purpose"), False),
        ("purposes: renumbered", check_units(parse_units("namespace purpose { constexpr uint8_t P = 1; }", "purpose", "uint8_t"),
                                             parse_units("namespace purpose { constexpr uint8_t P = 2; }", "purpose", "uint8_t"), "purpose"), True),
        ("enum: append", check_prefix(["A", "B"], parse_enum("enum class K { A, B, C, Count };", "K"), "K"), False),
        ("enum: insert", check_prefix(["A", "B"], parse_enum("enum class K { A, X, B, Count };", "K"), "K"), True),
        ("enum: rename", check_prefix(["A", "B"], parse_enum("enum class K { A, C };", "K"), "K"), True),
        ("plain enum: append before its count", check_prefix(parse_enum("enum S : uint8_t { A, B, kSs };", "S"), parse_enum("enum S : uint8_t { A, B, C, kSs };   // append-only", "S"), "S"), False),
        ("plain enum: insert", check_prefix(parse_enum("enum S : uint8_t { A, B, kSs };", "S"), parse_enum("enum S : uint8_t { A, X, B, kSs };", "S"), "S"), True),
        ("plain enum: no count, a value removed", check_prefix(parse_enum("enum S : uint8_t { A, B, C };", "S"), parse_enum("enum S : uint8_t { A, B };", "S"), "S"), True),
        ("plain enum: not the one a longer name starts with", [] if parse_enum("enum SliceMode : uint8_t { A };", "Slice") is None else ["found"], False),
        ("plain enum: a forward declaration is not the list", [] if parse_enum("enum S : uint8_t;\nenum S : uint8_t { A, B };", "S") == ["A", "B"] else ["wrong"], False),
        ("table: a row appended", check_prefix(parse_table(scales, "kScales"), parse_table(scales.replace("};", '    {"NEW", 2, {0, 7}},\n};'), "kScales"), "t"), False),
        ("table: a row put in the middle", check_prefix(parse_table(scales, "kScales"), parse_table(scales.replace('{"MINOR"', '{"NEW", 2, {0, 7}},\n    {"MINOR"'), "kScales"), "t"), True),
        ("table: a scale's notes changed", check_prefix(parse_table(scales, "kScales"), parse_table(scales.replace("{0, 2, 3, 5}", "{0, 2, 4, 5}"), "kScales"), "t"), True),
        ("table: a scale called something else", check_prefix(parse_table(scales, "kScales"), parse_table(scales.replace('"MINOR"', '"AEOLIAN, SAD"'), "kScales"), "t"), False),
        ("table: plain numbers, two swapped", check_prefix(parse_table("static const uint8_t kB[kN] = {1, 2, 4};", "kB"), parse_table("static const uint8_t kB[kN] = {1, 4, 2};", "kB"), "t"), True),
        ("table: plain numbers, one more", check_prefix(parse_table("static const uint8_t kB[kN] = {1, 2, 4};", "kB"), parse_table("static const uint8_t kB[kN] = {1, 2, 4, 8};", "kB"), "t"), False),
        ("table: read as its rows", [] if parse_table(scales, "kScales") == ["{0,{}}", "{4,{0,2,4,5}}", "{4,{0,2,3,5}}"] else ["wrong"], False),
        ("deck: a card appended", check_prefix(deck_cards(deck(1, "S01", 2, "D01")), deck_cards(deck(1, "S01", 2, "D01", 3, "M01")), "d"), False),
        ("deck: two of main's cards trade places", check_prefix(deck_cards(deck(1, "S01", 2, "D01")), deck_cards(deck(1, "D01", 2, "S01")), "d"), True),
        ("deck: main's last card gone, its number given again", check_prefix(deck_cards(deck(1, "S01", 2, "D01")), deck_cards(deck(1, "S01", 2, "M01")), "d"), True),
        ("deck: main's last card gone", check_prefix(deck_cards(deck(1, "S01", 2, "D01")), deck_cards(deck(1, "S01")), "d"), True),
        ("deck: a build's own card, then main gains one", check_prefix(deck_cards(deck(1, "S01", 2, "D01")), deck_cards(deck(1, "S01", 2, "D01", 10417, "S90")), "d"), False),
        ("deck: main's new card lands before a build's own", check_prefix(deck_cards(deck(1, "S01", 2, "D01")), deck_cards(deck(1, "S01", 2, "D01", 10417, "S90")), "d")
         + check_prefix(deck_cards(deck(1, "S01", 2, "D01", 3, "M01")), deck_cards(deck(1, "S01", 2, "D01", 3, "M01", 10417, "S90")), "d"), False),
        ("deck: a number twice", check_prefix(None, deck_cards(deck(1, "S01", 1, "D01")), "d"), True),
        ("ids: append", check_prefix([("Cathode.0", "cutoff")], parse_ids("Cathode.0 cutoff\nCathode.1 res\n"), "p"), False),
        ("ids: renamed", check_prefix([("Cathode.0", "cutoff")], parse_ids("Cathode.0 freq\n"), "p"), True),
        ("ids: removed", check_prefix([("Cathode.0", "cutoff"), ("Cathode.1", "res")], parse_ids("Cathode.1 res\n"), "p"), True),
        ("ids: reused key", check_prefix(None, parse_ids("Cathode.0 a\nCathode.0 b\n"), "p"), True),
    ]
    with tempfile.TemporaryDirectory() as tmp:   # for_main(): what a CI run's event says of its repository
        def ci(event):
            with open(os.path.join(tmp, "event.json"), "w") as f:
                f.write(event)
            return id_ranges.for_main({"GITHUB_ACTIONS": "true", "GITHUB_EVENT_PATH": f.name})
        told = [("main: the repository main lives in", ci('{"repository": {"fork": false}}'), True), ("main: a fork's own CI", ci('{"repository": {"fork": true}}'), False),
                ("main: an event that does not say", ci('{"schedule": "0 * * * *"}'), False), ("main: no event", ci("{"), False),
                ("main: somebody's own machine", id_ranges.for_main({}), False)]
        cases += [(n, [] if got == want else ["wrong"], False) for n, got, want in told]
    try:
        parse_enum("enum class K { A = 3 };", "K")
        cases.append(("enum: explicit value", [], True))
    except ValueError:
        pass
    try:
        u("constexpr UnitId A = 1;\nconstexpr UnitId Mine = 20000 + 417;")
        cases.append(("units: a number this check cannot read", [], True))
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
