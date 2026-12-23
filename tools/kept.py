"""What the sound benches (tests/build/card_kit, preset_lab) answered before, so that CI measures a sound again only when its answer can have changed.

    run([PROGRAM, ARGS...], STDIN)      (stdout, stderr, exit code), as subprocess.run gives them

With KEPT_ANSWERS=FOLDER an answer is kept there under a hash of all it comes from: the program's own bytes, its arguments, every line it is given and
every file those lines name. Any difference is another name, so nothing can be out of date. The two programs are linked without the code they cannot
reach (tests/CMakeLists.txt), so a change to the panel or a page leaves their bytes alone. Without the variable nothing is kept: your own machine
measures, and so does CI on main (ci.yml). What PRs read was measured on main too, by .github/workflows/warm-sounds.yml.
The two read no environment and no folder (--self-test looks). A new line that takes a file names it whole, at one of the places name()
looks. A kept answer has no stderr, so a bench says what matters on stdout or by failing (a failure is never kept).
An answer nobody asked for in KEEP_DAYS is deleted by `tools/kept.py clean`.
"""
import atexit, functools, hashlib, os, re, subprocess, sys, tempfile, time

KEEP_DAYS = 2
WRITES = ("write ", "play ", "song ", "bare ")   # these can leave a file behind, and then are never kept; to "-" they leave none
count = {"kept": 0, "measured": 0}


def content(path):
    s = os.stat(path)
    return content_at(path, s.st_mtime_ns, s.st_size, s.st_ino)


@functools.lru_cache(maxsize=None)
def content_at(path, *_):   # (read again once the file has changed: a tool may write one and measure it)
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def name(cmd, text):
    """The hash, or None when a line has a whole path that is no file read here: the bench may open it, so the answer is not one to keep."""
    h = hashlib.sha256(content(cmd[0]).encode())
    for part in cmd[1:]:
        h.update(b"\0" + part.encode())
    for line in text.splitlines():
        h.update(b"\n" + line.encode())
        files = [p for p in dict.fromkeys((line.split("\t")[-1], line.partition(" ")[2], line.split(" ", 2)[-1])) if os.path.isfile(p)]   # file <name>\t<path>, tags and banks <path>, sample <n> <path>
        for path in files:
            h.update(b"\0" + content(path).encode())
        if not files and any(part.startswith("/") for part in line.split()):
            return None
    return h.hexdigest()


def run(cmd, text=None):
    folder = os.environ.get("KEPT_ANSWERS")
    if folder and not sum(count.values()):
        atexit.register(lambda: print("kept answers: %(kept)d kept, %(measured)d measured" % count))
    text = text or ""
    writes = len(cmd) > 2 or any(l.startswith(WRITES) and not l.endswith(" -") for l in text.splitlines())
    known = name(cmd, text) if folder and not writes else None
    at = known and os.path.join(folder, known)
    if at and os.path.exists(at):
        os.utime(at)
        count["kept"] += 1
        with open(at) as f:
            return f.read(), "", 0
    r = subprocess.run(cmd, input=text, capture_output=True, text=True)
    count["measured"] += 1
    if at and r.returncode == 0:
        os.makedirs(folder, exist_ok=True)
        with open(at + ".new%d" % os.getpid(), "w") as f:
            f.write(r.stdout)
        os.replace(f.name, at)
    return r.stdout, r.stderr, r.returncode


def clean(folder):
    old = [e.path for e in os.scandir(folder) if e.stat().st_mtime < time.time() - KEEP_DAYS * 86400] if os.path.isdir(folder) else []
    for path in old:
        os.remove(path)
    print("kept answers: %d deleted" % len(old))


def hidden():
    """The benches that can read an environment variable or a folder: what they found there would be missing from the hash."""
    build = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "tests", "build")
    benches = [p for p in (os.path.join(build, n) for n in ("card_kit", "preset_lab")) if os.path.exists(p)] if sys.platform == "linux" else []
    return [p for p in benches if re.search(r" U (getenv|secure_getenv|opendir)\b", subprocess.run(["nm", "-D", p], capture_output=True, text=True, check=True).stdout)]


def self_test():
    """A changed line, file or program is another answer; the same three are the kept one; what writes a file runs each time."""
    with tempfile.TemporaryDirectory() as d:
        bench, sound, runs = (os.path.join(d, n) for n in ("bench", "a sound.wav", "runs"))
        def put(path, text):
            with open(path, "w") as f:
                f.write(text)
            os.chmod(path, 0o755)
        def ran(text):
            before = os.path.getsize(runs) if os.path.exists(runs) else 0
            out = run([bench], text)[0]
            return out, os.path.getsize(runs) - before
        script = "#!/bin/sh\necho >> '%s'\ncat\n" % runs
        put(bench, script)
        put(sound, "one")
        os.environ["KEPT_ANSWERS"] = os.path.join(d, "kept")
        job = "file DUST/a sound.wav\t%s\nlevel\n" % sound
        faults = [what for what, ok in (
            ("the first time measures", ran(job) == (job, 1)), ("the same again is kept", ran(job) == (job, 0)),
            ("another line measures", ran(job + "place\n")[1] == 1), ("another file measures", put(sound, "two") or ran(job)[1] == 1),
            ("another program measures", put(bench, script + "#\n") or ran(job)[1] == 1),
            ("what writes a file runs each time", [ran("write x.KIT\n")[1] for _ in "12"] == [1, 1]),
            ("a path it cannot read is never kept", [ran("folder %s here\n" % d)[1] for _ in "12"] == [1, 1]),
            ("the benches read no environment and no folder", not hidden())) if not ok]
    print("kept answers self-test: " + ("FAILED: " + ", ".join(faults) if faults else "8 of 8 rules hold"))
    return bool(faults)


if __name__ == "__main__":
    if sys.argv[1:] == ["--self-test"]:
        sys.exit(self_test())
    if sys.argv[1:] != ["clean"] or "KEPT_ANSWERS" not in os.environ:
        sys.exit(__doc__)
    clean(os.environ["KEPT_ANSWERS"])
