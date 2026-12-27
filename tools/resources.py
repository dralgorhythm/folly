#!/usr/bin/env python3
"""What the board has left, written into docs/PERFORMANCE.md: memory, stack, samples' room and every song's share of the processor, for the tree as it is.

    tools/arm_check.py && tools/resources.py          two or three minutes more the first time, most of it the card build; it writes the page's table and prints what moved
    tools/resources.py --print                        the same, and leaves the page alone

It measures nothing of its own. The gates (docs/LEDGER.md) hold each number on every pull request; this puts today's in one place, with the commit they are of, for
whoever plans a feature or an audit. Run it for an audit, a card or a release; a feature's pull request leaves the table alone. No check wants the table fresh: read its date, and run this when it matters. The words around the table are written by hand.
"""
import os, re, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

import arm_check
from mem_ratchet import ledger, usage

ROOT = arm_check.ROOT
PAGE, BUILD = os.path.join(ROOT, "docs/PERFORMANCE.md"), os.path.join(arm_check.OUT, "head")
BEGIN, END = "<!-- tools/resources.py writes from here -->\n", "<!-- to here -->"
# what goes on a card beside the build that ships: what it adds to FLASH
CARDS = {"the same with a board session (`DBOY_BOARD_SESSION`)": ["-DDBOY_BOARD_SESSION=ON"]}
REGIONS = {"FLASH": "", "ITCMRAM": " (its limit is `gen_itcm.py --budget`)", "DTCMRAM": "", "RAM_D1": " (with the code of `d1_code.ld` and `d1_more.ld`)", "RAM_D2": " (PRISM's and FM's code)", "RAM_D3": "",
           "NOTES": ": the start of the SDRAM, what the pages remember", "PACKED": ": the end of the SDRAM, what flash holds packed"}
SONGS = 5   # the dearest ones listed
kb = lambda n: f"{n / 1024:,.1f} KB"


def tool(*args):
    p = subprocess.run([sys.executable, *args], cwd=ROOT, capture_output=True, text=True)
    if p.returncode:
        sys.exit(p.stdout + p.stderr)
    return p.stdout


def flash(options):
    """FLASH a build with `options` would use. It need not fit: the packer says what it comes to before it refuses."""
    out = os.path.join(arm_check.OUT, "card" + "".join(options).replace("-DDBOY", "").replace("=", "_"))   # (kept: the next run builds what changed)
    elf = os.path.join(out, "dboy_cathode.elf")
    if os.path.exists(elf):
        os.remove(elf)   # (it links again, and says its sizes)
    subprocess.run(["cmake", "-S", ROOT + "/firmware", "-B", out, *([f"-DCMAKE_{x}_COMPILER_LAUNCHER=ccache" for x in ("C", "CXX")] if shutil.which("ccache") else []), *options], check=True, capture_output=True)
    log = subprocess.run(["cmake", "--build", out, f"-j{max(1, os.cpu_count() // 2)}"], capture_output=True, text=True).stdout
    found = re.findall(r"^ *FLASH: +(\d+) B", log, re.M)
    if len(found) < 2:   # (the link's own table comes first, without what is packed)
        sys.exit(f"the build with {' '.join(options)} did not come to its end:\n{log[-2000:]}")
    return int(found[-1])


def measure():
    log = os.path.join(arm_check.OUT, "head.log")
    if not os.path.exists(log):
        sys.exit("no build here: run tools/arm_check.py first")
    if arm_check.git("status", "--porcelain", "--", "firmware", "content", "tests/qemu"):
        print("resources: firmware, content or tests/qemu has changes that are not committed: the commit named is not what was measured", file=sys.stderr)
    elf = os.path.join(BUILD, "dboy_cathode.elf")
    used, floors = usage(log), ledger(arm_check.LEDGER)
    jobs = ThreadPoolExecutor(3)
    cards = {name: jobs.submit(flash, options) for name, options in CARDS.items()}
    played = jobs.submit(tool, "tools/board_cost.py", BUILD)
    rows = ["| Where | Used | Free | Floor | Over the floor |", "|---|---:|---:|---:|---:|"]
    for region, note in REGIONS.items():
        n, size = used[region]
        floor = floors.get(region, (None,))[0]
        rows.append(f"| {region}{note} | {kb(n)} of {kb(size)} | {kb(size - n)} | {kb(floor) if floor else ''} | {kb(size - n - floor) if floor else ''} |")
    size = used["FLASH"][1]
    for name, card in cards.items():
        n = card.result()
        rows.append(f"| FLASH, {name} | {kb(n)} | {kb(size - n) if n <= size else f'**{kb(n - size)} too big**'} | | |")
    stack = re.search(r"stack: (\d+) of (\d+) B .* (\d+) free, (\d+) wanted", tool("tools/stack_check.py", elf))
    room = re.search(r"samples' room: (\d+) KB of the (\d+) KB .* (\d+) wanted", tool("tools/sample_room.py", elf))
    n, size, free, floor = map(int, stack.groups())
    rows.append(f"| Stack, the deepest path the code has | {kb(n)} of {kb(size)} | {kb(free)} | {kb(floor)} | {kb(free - floor)} |")
    free, size, floor = (1024 * int(x) for x in room.groups())
    rows.append(f"| SDRAM: what a full card leaves the samples | {kb(size - free)} of {kb(size)} | {kb(free)} | {kb(floor)} | {kb(free - floor)} |")
    songs = []
    for line in played.result().splitlines():
        m = re.match(r" *(\d+) (.{17}) +([\d.]+) +([\d.]+) +\d+ \|([^|]*)\|.* ([-\d.]+)$", line)   # (the last column: `ahead`)
        if m:
            lanes, sampler, fx, _, seq = map(float, m[5].split())
            songs.append((float(m[3]), float(m[4]), float(m[6]), int(m[1]), m[2].strip(), (lanes, sampler, fx, seq)))
    first = max(s[3] for s in songs if s[4] in ("STRESS", "FULL MIX", "DEMO SONG")) + 1
    starters = sorted((s for s in songs if s[3] >= first), reverse=True)
    middle = [sorted(s[i] for s in starters)[len(starters) // 2] for i in range(3)]
    show = lambda name, mean, most, more, parts: f"| {name} | {mean:.0f}% | {most:.0f}% | {more:.0f}% | {' | '.join(parts)} |"
    split = lambda s: [f"{p:.1f}" for p in (*s[5], s[0] - sum(s[5]))]
    rows += ["", "| Song | Mean of a block | Dearest block | Could be added to every block | Lanes | Sampler | Effects | Sequencer | The rest |", "|---|---:|---:|---:|---:|---:|---:|---:|---:|"]
    rows += [show(s[4], *s[:3], split(s)) for s in starters[:SONGS] + [s for s in songs if s[3] < first]]
    rows.append(show(f"The middle of the {len(starters)} Starters, column by column", *middle, [""] * 5))
    sha, day = arm_check.git("log", "-1", "--format=%h %cs").split()
    return f"Of `{sha}`, {day}. Memory: counted. Songs: modelled on a full card, load control off, every lane sounding.\n\n" + "\n".join(rows) + "\n"


def main(argv):
    if set(argv) - {"--print"}:
        sys.exit(__doc__)
    os.environ["ARM_GNU_ROOT"] = arm_check.toolchain()
    os.environ["PATH"] = os.environ["ARM_GNU_ROOT"] + "/bin:" + os.environ["PATH"]
    os.environ["PYTHONPATH"] = arm_check.emulator() + ":" + os.environ.get("PYTHONPATH", "")
    new = measure()
    if "--print" in argv:
        print(new)
        return 0
    page = open(PAGE).read()
    if page.count(BEGIN) != 1 or page.count(END) != 1:
        sys.exit(f"docs/PERFORMANCE.md has no `{BEGIN.strip()}` and `{END}`")
    before, rest = page.split(BEGIN)
    old, after = rest.split(END)
    for line in new.splitlines():
        if line not in old.splitlines():
            print(line)
    open(PAGE, "w").write(before + BEGIN + new + END + after)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
