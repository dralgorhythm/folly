#!/usr/bin/env python3
"""ctest over a build directory, watched: a test that eats the machine is stopped by name before it takes the runner with it.

    tools/run_tests.py BUILD_DIR [ctest arguments]

A leaking test killed CI's host job twice in three days (audio_test 10 GB on 2026-12-20, undo_sweep 9.7 GB on 12-22; the runners have 8 GB).
A dead runner leaves no test name and reads as bad luck, and on main it stops every merge. Any test process over LIMIT_MB is killed here, so its
test fails with the reason. Watching reads /proc (Linux; elsewhere the tests just run).
When a picture, a hit list or a generated page no longer matches its committed copy, it ends by saying what to do about that.
Says first what the build before it spent its time on, if Ninja built it (it keeps each step's time). Ends with the tests' processor time and the slowest five, the host tier's running cost. Reported, not gated: runners vary by 10 to 30%.
"""
import os, re, resource, signal, subprocess, sys, threading

LIMIT_MB = 2048   # the largest honest test holds about 300 MB
EVERY = 0.25      # seconds between looks
GOLDEN = re.compile(r"differs? from (its reference|golden|\S*golden/)|DBOY_UPDATE_GOLDEN=1")   # how the tests say a committed copy is out of date
HINT = """
golden: something the tests compare with a committed copy has changed (the FAIL lines above say what).
golden: not meant? The change reached further than you thought: fix the code, not the copy.
golden: meant? Write the copies again, read the diff, and give the reason in one new file (docs/manifest/README.md):
golden:   DBOY_UPDATE_GOLDEN=1 ctest --test-dir {build} --rerun-failed; git diff --stat
"""


def processes():
    """{pid: (parent, resident MB, name)}"""
    out, page = {}, os.sysconf("SC_PAGE_SIZE")
    for pid in filter(str.isdigit, os.listdir("/proc")):
        try:
            name, rest = open(f"/proc/{pid}/stat").read().split("(", 1)[1].rsplit(")", 1)
            out[int(pid)] = (int(rest.split()[1]), int(open(f"/proc/{pid}/statm").read().split()[1]) * page >> 20, name)
        except (OSError, IndexError):   # it ended meanwhile
            pass
    return out


def watch(root, done, killed):
    while not done.wait(EVERY):
        ps = processes()
        for pid, (_, mb, name) in ps.items():
            up = pid
            while up in ps and up != root:
                up = ps[up][0]
            if up == root and pid != root and mb > LIMIT_MB:
                killed.append(f"{name} held {mb} MB, over the {LIMIT_MB} MB a test may use: it was stopped (a leak? CI's machines have 8 GB)")
                os.kill(pid, signal.SIGKILL)


def build_cost(build):
    """One line: how long the steps of a Ninja build took, by kind, and the longest five: every build since the folder was made, in CI one. None for another build."""
    try:
        steps = [s for l in open(os.path.join(build, ".ninja_log")) if len(s := l.split("\t")) == 5]   # (not its first line, nor one cut short)
    except OSError:
        return None
    took = sorted(((int(end) - int(start)) / 1000, os.path.basename(out)) for start, end, _, out, _ in steps)[::-1]
    objects = [t for t, out in took if out.endswith(".o")]
    return f"host build cost: {len(objects)} objects {sum(objects):.0f} s, {len(took) - len(objects)} other steps {sum(t for t, _ in took) - sum(objects):.0f} s; slowest: " + ", ".join(f"{n} {t:.0f} s" for t, n in took[:5])


def main(argv):
    if not argv:
        sys.exit(__doc__)
    cost = build_cost(argv[0])
    if cost:
        print(cost, flush=True)
    p = subprocess.Popen(["ctest", "--test-dir", argv[0], "--output-on-failure", *argv[1:]], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    done, killed = threading.Event(), []
    if os.path.isdir("/proc/self"):
        threading.Thread(target=watch, args=(p.pid, done, killed), daemon=True).start()
    times, stale = [], False
    for line in p.stdout:
        sys.stdout.write(line)
        stale = stale or bool(GOLDEN.search(line))
        m = re.search(r"Test +#\d+: (\S+) .*?([\d.]+) sec", line)
        if m:
            times.append((float(m[2]), m[1]))
    rc = p.wait()
    done.set()
    for k in dict.fromkeys(killed):
        print("FAILED: " + k)
    if stale and rc:
        print(HINT.format(build=argv[0]))
    u = resource.getrusage(resource.RUSAGE_CHILDREN)
    print(f"host tests cost: {u.ru_utime + u.ru_stime:.0f} s of processor time; slowest: " + ", ".join(f"{n} {t:.0f} s" for t, n in sorted(times, reverse=True)[:5]))
    return rc or bool(killed)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
