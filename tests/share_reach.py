#!/usr/bin/env python3
"""Which of the given macros each firmware source can read (tests/CMakeLists.txt, share_firmware_objects).

    share_reach.py OUT.cmake ROOT MACROS_FILE SOURCES_FILE [INCLUDE_DIRS_FILE]

A macro "reaches" a source when its name appears anywhere (code or comment: conservative) in the source or in a header it
includes, transitively, from the source's own folder, firmware/src, the DSP fork's include folders or any include directory
any test target passes (INCLUDE_DIRS_FILE: so a header a target's own folder supplies, such as tests/storage/hal, is scanned too). Writes one
set(_reach_<id> "M1;M2") line per source, <id> being CMake's MAKE_C_IDENTIFIER of the absolute path.
"""
import os, re, sys

INC = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.M)


def ident(path):
    s = re.sub(r"[^A-Za-z0-9_]", "_", path)
    return "_" + s if s[0].isdigit() else s


def main(out, root, macros_file, sources_file, include_dirs_file=None):
    macros = sorted(set(open(macros_file).read().split()))
    dirs = [os.path.join(root, d) for d in ("firmware/src", "firmware/dsp/include", "firmware/dsp/thirdparty/plaits")]
    if include_dirs_file:   # fail closed: every folder any target could resolve an include from
        dirs += [d for d in dict.fromkeys(open(include_dirs_file).read().split()) if os.path.isdir(d) and d not in dirs]
    text_of, closure_of = {}, {}

    def text(p):
        if p not in text_of:
            text_of[p] = open(p, errors="replace").read()
        return text_of[p]

    def closure(src):
        seen, todo = set(), [src]
        while todo:
            p = todo.pop()
            if p in seen:
                continue
            seen.add(p)
            for inc in INC.findall(text(p)):
                for d in [os.path.dirname(p), *dirs]:   # every match, not the first: which one a target sees depends on its flags
                    q = os.path.normpath(os.path.join(d, inc))
                    if os.path.isfile(q):
                        todo.append(q)
        return seen

    words = re.compile(r"\b(" + "|".join(map(re.escape, macros)) + r")\b") if macros else None
    hits_of = {}

    def hits(p):   # the macros one file names
        if p not in hits_of:
            hits_of[p] = set(words.findall(text(p))) if words else set()
        return hits_of[p]

    lines = []
    for src in sorted(set(open(sources_file).read().split())):
        seen = set().union(*(hits(f) for f in closure(src)))
        hit = [m for m in macros if m in seen]
        lines.append(f'set(_reach_{ident(src)} "{";".join(hit)}")')
    open(out, "w").write("\n".join(lines) + "\n")


if __name__ == "__main__":
    main(*sys.argv[1:])
