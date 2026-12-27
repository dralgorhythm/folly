#!/usr/bin/env python3
"""The slice report: what a change does to the numbers the redesign is held to, as Markdown in the CI log and the run's
summary page (no PR comment):

    tools/slice_report.py memory BASE_LOG PR_LOG [FIRMWARE_BUILD]   T2: memory per region (mem_ratchet.py), memory per
                                                owner folder (mem_owners.py; against BASE_LOG's .map twin when there is one)
                                                and instructions per block per kernel under QEMU (qemu_kernels.py), the hot code placed in ITCM (itcm_cover.py)
                                                the start-up in an emulated core (boot_check.py), what is unpacked to SDRAM (pack_image.py) the stack's depth (stack_check.py)
                                                and the SDRAM left for the samples (sample_room.py)

A no-op PR shows an empty delta. The gates
live in their own tools (mem_ratchet.py, qemu_kernels.py and the rest);
this gathers their output and exits non-zero when one of the gates it ran failed, so the CI step is gate and report at once.
"""
import glob, os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))


def sh(*args, check=False):
    p = subprocess.run(args, capture_output=True, text=True)
    return p.returncode, (p.stdout + p.stderr).strip()


def tool(name, *args):
    return sh(sys.executable, os.path.join(HERE, name), *args)


def block(text):
    return "```\n" + text + "\n```"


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
    if not argv or argv[0] != "memory":
        sys.exit(__doc__)
    text, rc = memory(*argv[1:])
    print(text)
    if os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a") as f:
            f.write(text + "\n\n")
    return 1 if rc else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
