"""The engines and Worlds the firmware has, read from its registries (engines/Registry.cpp, worlds/Registry.cpp), so that a new one is a row there
and no list in the tools. A row inside an #if is staged: the default build hasn't got it, so the factory's briefs can't name it yet."""
import os, re
from collections import namedtuple

SRC = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "firmware", "src")
Unit = namedtuple("Unit", "name id file staged flags")   # name: as the player reads it; id: its core::unit name; file: its source; staged: the option its row waits for, or ""; flags: an engine's


def flat(path):
    """A source file as one line with no comments: a pattern reads it the same however it is laid out."""
    with open(path, encoding="utf-8") as f:
        text = re.sub(r'("(?:[^"\\\n]|\\.)*")|//[^\n]*|/\*.*?\*/', lambda m: m[1] or " ", f.read(), flags=re.S)
    return re.sub(r"\s*([{}])\s*", r"\1", re.sub(r"\s+", " ", text))


def units(folder):
    """Every row of a folder's registry, in its order. ValueError: a row whose file or descriptor is not where they all are."""
    at = os.path.join(SRC, folder)
    with open(os.path.join(at, "Registry.cpp"), encoding="utf-8") as f:
        rows = re.search(r"kRows\[\] = \{(.*?)\n?\};", f.read(), re.S)
    files = {f[:-4].lower(): os.path.join(at, f) for f in os.listdir(at) if f.endswith(".cpp")}
    out, staged = [], ""
    for m in re.finditer(r"^#(if|endif)\b *(\w*)|&(\w+)::kDesc", rows.group(1) if rows else "", re.M):
        if m[1]:
            staged = m[2] if m[1] == "if" else ""
            continue
        path = files.get(m[3])
        text = flat(path) if path else ""
        desc = re.search(r'Desc kDesc\s*=\s*\{\s*(?:core::)?unit::(\w+),\s*"([^"]+)"(.*)', text, re.S)
        if not desc:
            raise ValueError("%s/Registry.cpp: %s::kDesc was not read from %s" % (folder, m[3], path or "a file of its name"))
        flags = re.search(r'(k\w+(?: \| k\w+)*),\{\{"', desc[3]) if folder == "engines" else None
        out.append(Unit(desc[2], desc[1], path, staged, frozenset(flags[1].split(" | ")) if flags else frozenset()))
    if not out:
        raise ValueError("%s/Registry.cpp: no kRows was read" % folder)
    return out


def engines():
    return units("engines")


def worlds():
    return [w for w in units("worlds") if w.id != "Transport"]


ONE_NOTE = tuple(e.name for e in engines() if "kOneObject" in e.flags)   # one object that rings: a new note takes the last one's place
