#!/usr/bin/env python3
"""Runs ctest over a build directory and kills any test process over LIMIT_MB, so that the test fails by name instead of
taking the machine.

    tools/run_tests.py BUILD_DIR [ctest arguments]

Watching reads /proc (Linux; elsewhere the tests just run). It first says what the build spent its time on, if Ninja
built it. It ends with what to do about a picture, a hit list or a generated page that no longer matches its committed
copy, and with the tests' processor time and the slowest five (not gated).
"""
import os, re, resource, signal, subprocess, sys, threading

LIMIT_MB = 2048  # the largest honest test holds about 300 MB
EVERY = 0.25      # seconds between looks
# how the tests say a committed copy is out of date
GOLDEN = re.compile(r"differs? from (its reference|golden|\S*golden/)|DBOY_UPDATE_GOLDEN=1")
HINT = """
golden: something the tests compare with a committed copy has changed (the FAIL lines above say what).
golden: not meant? The change reached further than you thought: fix the code, not the copy.
golden: meant? Write the copies again, read the diff, and give the reason in the pull request:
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
    """One line: the time of a Ninja build's steps by kind, and the longest five, over every build since the folder was
    made. None for another build."""
    try:
        # not its first line, nor one cut short
        steps = [s for l in open(os.path.join(build, ".ninja_log")) if len(s := l.split("\t")) == 5]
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
