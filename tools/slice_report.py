#!/usr/bin/env python3
"""The slice report: what a change does to the numbers the redesign is held to, as Markdown in the CI log and the run's
summary page (no PR comment). Each CI tier prints its own section, so the report costs no extra job:

    tools/slice_report.py t0 BASE [HEAD]        T0: tiers run, count lint and waivers, goldens and manifest lines, CI minutes
    tools/slice_report.py host [BUILD]          T1: screen budgets per view, demo score (BUILD defaults to tests/build)
    tools/slice_report.py memory BASE_LOG PR_LOG [FIRMWARE_BUILD]   T2: memory per region (mem_ratchet.py), memory per
                                                owner folder (mem_owners.py; against BASE_LOG's .map twin when there is one)
                                                and instructions per block per kernel under QEMU (qemu_kernels.py), the hot code placed in ITCM (itcm_cover.py)
                                                the start-up in an emulated core (boot_check.py), what is unpacked to SDRAM (pack_image.py) the stack's depth (stack_check.py)
                                                and the SDRAM left for the samples (sample_room.py)

A no-op PR shows an empty delta: no lint finding, no golden or manifest line, every budget equal to its row. The gates
live in their own tools and tests (count_lint.py, check_manifest.py, mem_ratchet.py, qemu_kernels.py, screen_budget_test);
this gathers their output and exits non-zero when one of the gates it ran failed, so the CI step is gate and report at once.
"""
import glob, os, re, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
DEMO_TESTS = ["demo_v0_test", "play/print_test", "play/temp_test", "play/demo_feel_test", "demo_listen_test"]   # tests/build binaries that print "feel <n> pass|fail" (print_test: feel test 5, #169; demo_feel_test and demo_listen_test: the set, D04)
FEEL_TESTS = 11   # the demo's feel tests (demo-plan.md §3): the score is the green ones out of these


def sh(*args, check=False):
    p = subprocess.run(args, capture_output=True, text=True)
    return p.returncode, (p.stdout + p.stderr).strip()


def tool(name, *args):
    return sh(sys.executable, os.path.join(HERE, name), *args)


def block(text):
    return "```\n" + text + "\n```"


def t0(base, head="HEAD"):
    out = ["## Slice report: T0"]
    _, tiers = tool("ci_changes.py", base, head)
    run = [l.split("=")[0] for l in tiers.splitlines() if l.endswith("=true") and "_" not in l.split("=")[0]]
    out.append(f"Tiers this change needs: {', '.join(run) or 'none (docs only)'}")
    rc, lint = tool("count_lint.py", base, head)
    failed = rc
    out.append(f"Count lint: {lint.splitlines()[-1] if lint else 'not run'}" + ("" if rc == 0 else "\n" + block(lint)))
    _, w = tool("count_lint.py", "--waivers", head)
    out.append(f"Waivers: {w}" if "\n" not in w else "Waivers:\n" + block(w))
    _, caps = tool("count_lint.py", "--local-caps", base, head)
    out.append(f"Local capacities: {caps}" if "\n" not in caps else "Local capacities (for the wave audit):\n" + block(caps))
    _, golden = sh("git", "diff", "--stat", base, head, "--", ":(glob)**/golden/**")
    out.append("Goldens changed:\n" + block(golden) if golden else "Goldens: no change")
    _, man = sh("git", "diff", "-U0", base, head, "--", "docs/CHANGE_MANIFEST.md", "docs/manifest")
    lines = [l[1:] for l in man.splitlines() if l.startswith("+|")]
    out.append("Manifest lines added:\n" + "\n".join(lines) if lines else "Manifest: no line added")
    if os.environ.get("GH_TOKEN"):
        rc, mins = tool("ci_minutes.py", "--last", "5")
        out.append(f"CI cost: {mins.splitlines()[-1] if rc == 0 and mins else 'unavailable'}")
    # architecture-contracts §8, soft: each listed row passes only with a reason in docs/CHANGE_MANIFEST.md. Live once S11 freezes C3.
    out.append("Page groups over cap::kFacesPerKey faces: not checked yet (C3 not frozen, S11)")
    out.append("`live` parameters not on their group's first face: not checked yet (C3 not frozen, S11)")
    return "\n\n".join(out), failed


def host(build="tests/build"):
    out = ["## Slice report: T1"]
    rc, screens = sh(os.path.join(build, "screen_budget_test"))
    out.append(("Screen budgets (tiles per frame while playing, docs/LEDGER.md Screens):\n" if rc == 0 else
                "Screen budgets: OVER BUDGET\n") + block(screens))
    # SDRAM is not a link-time region: what the world backdrops take when the shelf is full (V01, tests/board/test_backdrop.cpp)
    bdt = os.path.join(build, "backdrop_test")
    bd = sh(bdt)[1] if os.path.exists(bdt) else ""
    line = next((l for l in bd.splitlines() if l.startswith("sdram backdrops:")), "sdram backdrops: not measured (backdrop_test missing)")
    out.append("SDRAM: " + line[len("sdram "):])
    # The demo play-through (D00 #175, later the demo project): each test that checks a feel test prints "feel <n> pass|fail".
    feel = {}
    for t in DEMO_TESTS:
        path = os.path.join(build, t)
        if os.path.exists(path):
            _, f = sh(path)
            for n, r in re.findall(r"^feel (\d+) (pass|fail)$", f, re.M):
                feel[int(n)] = feel.get(int(n), True) and r == "pass"
            last = f.splitlines()[-1] if f else ""
            out.append(f"{t}: {last}")
    green = sorted(n for n, ok in feel.items() if ok)
    out.append(f"Demo score: {len(green)}/{FEEL_TESTS} feel tests green" + (f" ({', '.join(map(str, green))})" if green else
               " (no test reports feel lines yet)"))
    return "\n\n".join(out), rc


def memory(base_log, pr_log, build="firmware/build"):
    rc, m = tool("mem_ratchet.py", base_log, pr_log)
    out = ["## Slice report: T2", ("Memory per region: LEDGER BROKEN\n" if rc else "Memory per region:\n") + block(m)]
    maps = glob.glob(os.path.join(build, "*.map"))
    if maps:   # reported, not gated (audit A1-F5): which folder spends each region, and what this change moved
        base_map = os.path.splitext(base_log)[0] + ".map"
        _, o = tool("mem_owners.py", maps[0], *([base_map] if os.path.exists(base_map) else []))
        out.append("Memory per owner (run address, from the .map):\n" + block(o))
    rk, k = tool("qemu_kernels.py", build, "--check")
    out.append(("Instructions per block (QEMU M7): OVER\n" if rk else "Instructions per block (QEMU M7, docs/LEDGER.md Kernels):\n") + block(k))
    ri, i = tool("itcm_cover.py", glob.glob(os.path.join(build, "*.elf"))[0], "--check")
    out.append(("ITCM hot code: LEFT ITCM\n" if ri else "ITCM hot code (docs/LEDGER.md rule 4):\n") + block(i))
    rb, b = tool("boot_check.py", glob.glob(os.path.join(build, "*.elf"))[0])
    out.append(("Start-up: THE BOARD WOULD HANG\n" if rb else "Start-up (tools/boot_check.py):\n") + block(b))
    rp, p = tool("pack_image.py", glob.glob(os.path.join(build, "*.elf"))[0], "--check")
    out.append(("Packed texts and tables: BROKEN\n" if rp else "Packed texts and tables (tools/pack_image.py):\n") + block(p))
    rs, s = tool("stack_check.py", glob.glob(os.path.join(build, "*.elf"))[0])
    out.append(("The stack: TOO DEEP\n" if rs else "The stack (tools/stack_check.py):\n") + block(s))
    rr, m = tool("sample_room.py", glob.glob(os.path.join(build, "*.elf"))[0])
    out.append(("The samples' room: TOO SMALL\n" if rr else "The samples' room (tools/sample_room.py):\n") + block(m))
    return "\n\n".join(out), rc or rk or ri or rb or rp or rs or rr


def main(argv):
    cmds = {"t0": t0, "host": host, "memory": memory}
    if not argv or argv[0] not in cmds:
        sys.exit(__doc__)
    text, rc = cmds[argv[0]](*argv[1:])
    print(text)
    if os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a") as f:
            f.write(text + "\n\n")
    return 1 if rc else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
