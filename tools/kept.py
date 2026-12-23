"""What the sound benches (tests/build/card_kit, preset_lab) answered before, so that CI measures a sound again only when its answer can have changed.

    run([PROGRAM, ARGS...], STDIN)      (stdout, stderr, exit code), as subprocess.run gives them

With KEPT_ANSWERS=FOLDER an answer is kept there under a hash of all it comes from: the program's own bytes, its arguments, every line it is given and
every file those lines name. Any difference is another name, so nothing can be out of date. The two programs are linked without the code they cannot
reach (tests/CMakeLists.txt), so a change to the panel or a page leaves their bytes alone. Without the variable nothing is kept: your own machine
measures, and so does CI on main (ci.yml). What PRs read was measured on main too, by .github/workflows/warm-sounds.yml.
An answer nobody asked for in KEEP_DAYS is deleted by `tools/kept.py clean`.
"""
import atexit, functools, hashlib, os, subprocess, sys, tempfile, time

KEEP_DAYS = 2
WRITES = ("write ", "play ", "song ", "bare ")   # these can leave a file behind, and then are never kept; to "-" they leave none
count = {"kept": 0, "measured": 0}


@functools.lru_cache(maxsize=None)
def content(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def name(cmd, text):
    h = hashlib.sha256(content(cmd[0]).encode())
    for part in cmd[1:]:
        h.update(b"\0" + part.encode())
    for line in text.splitlines():
        h.update(b"\n" + line.encode())
        for path in {line.split("\t")[-1], line.partition(" ")[2], line.split(" ", 2)[-1]}:   # file <n>\t<path>, banks <path>, sample <n> <path>
            if os.path.isfile(path):
                h.update(b"\0" + content(path).encode())
    return h.hexdigest()


def run(cmd, text=None):
    folder = os.environ.get("KEPT_ANSWERS")
    if folder and not sum(count.values()):
        atexit.register(lambda: print("kept answers: %(kept)d kept, %(measured)d measured" % count))
    text = text or ""
    writes = len(cmd) > 2 or any(l.startswith(WRITES) and not l.endswith(" -") for l in text.splitlines())
    at = os.path.join(folder, name(cmd, text)) if folder and not writes else None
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


def self_test():
    """A changed line, file or program is another answer; the same three are the kept one; what writes a file runs each time."""
    with tempfile.TemporaryDirectory() as d:
        bench, sound, runs = (os.path.join(d, n) for n in ("bench", "a sound.wav", "runs"))
        def put(path, text):
            with open(path, "w") as f:
                f.write(text)
            os.chmod(path, 0o755)
            content.cache_clear()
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
            ("what writes a file runs each time", [ran("write x.KIT\n")[1] for _ in "12"] == [1, 1])) if not ok]
    print("kept answers self-test: " + ("FAILED: " + ", ".join(faults) if faults else "6 of 6 rules hold"))
    return bool(faults)


if __name__ == "__main__":
    if sys.argv[1:] == ["--self-test"]:
        sys.exit(self_test())
    if sys.argv[1:] != ["clean"] or "KEPT_ANSWERS" not in os.environ:
        sys.exit(__doc__)
    clean(os.environ["KEPT_ANSWERS"])
