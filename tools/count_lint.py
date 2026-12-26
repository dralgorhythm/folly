#!/usr/bin/env python3
"""The count lint (audit-plan §1.1): no literal count outside firmware/src/core/Capacity.h and core/capacity/.

    tools/count_lint.py BASE [HEAD]          lint the lines BASE..HEAD adds; exit 1 on a finding
    tools/count_lint.py --waivers [HEAD]     list every `// count-ok:` waiver in the tree (for the slice report)
    tools/count_lint.py --local-caps BASE [HEAD]   list added `constexpr ... k* = N;` under worlds/, engines/, views/

It also refuses `memset((void*)&x, ...)`: the cast silences the compiler where x has defaults of its own (firmware/CMakeLists.txt,
class-memaccess), and the defaults are lost. Write `x = T()`, or `new (&x) T()` for a large one.

min/max clamps are not linted: their literals are value ranges (MIDI 127, a 0..1 knob), not counts.

A finding is a literal array size (`T x[16]`, `std::array<T, 16>`) or a literal for/while bound (`i < 16`) of 2 or more, on
an added line of firmware or web C++. A line passes if it names its count (`cap::kLanes`, or a constexpr), defines a
named constant (`constexpr int kTaps = 16;` or `static const T kTable[6] = {...}` inside a unit's own file is fine:
DSP table sizes), or carries
`// count-ok: <reason>`. cap::kFacesPerKey never sizes storage: an array of it fails too. The vendored DSP fork and the board's HAL are not ours and are not linted.
"""
import re, subprocess, sys

LINTED = re.compile(r"^(firmware/src|web/src)/.*\.(h|hpp|c|cc|cpp)$")
EXEMPT = ("firmware/src/core/Capacity.h", "firmware/src/core/capacity/")   # the capacities: the one file, and the narrow ones beside it
WAIVER = re.compile(r"//\s*count-ok:\s*\S")
NAMED = re.compile(r"^\s*(#\s*define\b|enum\b|(static\s+)?(inline\s+)?constexpr\b|(static\s+)?const\s+[\w:<>]+\s+k[A-Z]\w*\s*[\[=])")
# not a type before a name (an index expression), or a text buffer (a byte size, not a count of things)
NOT_TYPES = {"return", "case", "else", "delete", "sizeof", "throw", "co_return", "goto", "char"}
ARRAY = re.compile(r"\b([A-Za-z_][\w:]*)\s*[*&]?\s+[*&]?\s*[A-Za-z_]\w*\s*\[\s*(\d+)\s*\]")
STD_ARRAY = re.compile(r"\barray\s*<[^<>]*,\s*(\d+)\s*>")
# capacities that must never size storage (architecture-contracts §8: faces per key is a soft display limit, not a bound)
NOT_STORAGE = re.compile(r"\b([A-Za-z_][\w:]*)\s*[*&]?\s+[*&]?\s*[A-Za-z_]\w*\s*\[\s*(?:cap::)?(kFacesPerKey)\s*\]")
CAST_CLEAR = re.compile(r"\bmemset\s*\(\s*(\(\s*void\s*\*\s*\)|static_cast\s*<\s*void\s*\*\s*>)")
LOOP = re.compile(r"\bfor\s*\([^;]*;[^;]*?(?:<|<=|!=|>|>=)\s*(\d+)\s*[;)]")
WHILE = re.compile(r"\bwhile\s*\([^)]*?(?:<|<=|!=|>|>=)\s*(\d+)\s*\)")
# a capacity named inside a unit (allowed: DSP table sizes) in the folders the redesign adds: listed for the wave audit
LOCAL_CAP = re.compile(r"^(firmware/src/(worlds|engines|views)/)")
LOCAL_CONST = re.compile(r"\bconstexpr\b[^=;]*\bk[A-Z]\w*\s*(?:\[[^\]]*\])?\s*=\s*\d+\s*;")


def findings(line):
    code = line.split("//", 1)[0]
    if WAIVER.search(line) or NAMED.match(code):
        return []
    out = [f"array size {m.group(2)}" for m in ARRAY.finditer(code)
           if m.group(1) not in NOT_TYPES and int(m.group(2)) >= 2]
    out += [f"array size {n}" for n in STD_ARRAY.findall(code) if int(n) >= 2]
    out += [f"storage sized by {m.group(2)}" for m in NOT_STORAGE.finditer(code) if m.group(1) not in NOT_TYPES]
    out += [f"loop bound {n}" for n in LOOP.findall(code) + WHILE.findall(code) if int(n) >= 2]
    return out


def git(*args):
    return subprocess.run(["git", *args], check=True, capture_output=True, text=True).stdout


def added_lines(base, head):
    path, ln = None, 0
    for l in git("diff", "-U0", "--no-color", base, head).splitlines():
        if l.startswith("+++ "):
            path = l[6:] if l.startswith("+++ b/") else None
        elif l.startswith("@@"):
            ln = int(re.search(r"\+(\d+)", l).group(1))
        elif l.startswith("+") and path:
            yield path, ln, l[1:]
            ln += 1


def local_capacities(base, head):
    """Added `constexpr ... kName = <integer>;` lines under worlds/, engines/ and views/: allowed, but the wave audit reads each."""
    return [f"{p}:{n}: {t.strip()}" for p, n, t in added_lines(base, head) if LOCAL_CAP.match(p) and LOCAL_CONST.search(t)]


def waivers(head):
    out = git("grep", "-n", "-E", r"//\s*count-ok:", head, "--", "firmware/src", "web/src") if \
        subprocess.run(["git", "grep", "-q", "-E", r"//\s*count-ok:", head, "--", "firmware/src", "web/src"]).returncode == 0 else ""
    return [l.split(":", 1)[1] for l in out.splitlines()]


def main(argv):
    if argv[:1] == ["--local-caps"]:
        caps = local_capacities(argv[1], argv[2] if len(argv) > 2 else "HEAD")
        print(f"{len(caps)} capacity constant(s) named inside a unit under worlds/, engines/, views/")
        for c in caps:
            print("  " + c)
        return 0
    if argv[:1] == ["--waivers"]:
        w = waivers(argv[1] if len(argv) > 1 else "HEAD")
        print(f"{len(w)} count-ok waiver(s)")
        for l in w:
            path, ln, text = l.split(":", 2)
            print(f"  {path}:{ln}: {text.split('count-ok:', 1)[1].strip()}")
        return 0
    if not argv:
        sys.exit(__doc__)
    bad = 0
    for path, ln, text in added_lines(argv[0], argv[1] if len(argv) > 1 else "HEAD"):
        if LINTED.match(path) and not path.startswith(EXEMPT):
            if CAST_CLEAR.search(text.split("//", 1)[0]):
                print(f"{path}:{ln}: memset behind a void* cast drops the type's defaults: x = T(), or new (&x) T()\n    {text.strip()}")
                bad += 1
            for f in findings(text):
                print(f"{path}:{ln}: literal {f}: name it in core/Capacity.h (cap::k...), a constexpr in this unit, "
                      f"or add // count-ok: <reason>\n    {text.strip()}")
                bad += 1
    print(f"count lint: {bad} finding(s)")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
