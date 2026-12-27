#!/usr/bin/env python3
"""What a block costs on the board, with the time it waits for memory: every song that ships, by estimate, without a card.

    tools/board_cost.py [FIRMWARE_BUILD] [--blocks N]        a table: every Starter, the demo song, the stress song and the full mix,
                                                             with the kit and samples a player with the card hears
    ... --bare                                               ... or on the factory kits, as without a card: 3 to 30 points less, so never what a song costs a player
    tools/board_cost.py [FIRMWARE_BUILD] --rows 0 1 15       the same for a few of them, under a minute
    tools/board_cost.py [FIRMWARE_BUILD] --slots 3           ... with CRUSH, DELAY and ROOM in the slots of that many lanes, WET at a half
    tools/board_cost.py [FIRMWARE_BUILD] --slots 4 --fx AMP ROOM ROOM --control --blocks 40000    ... or others, and as a player hears it: the load
                                                             control on, how many blocks came late all the same, and how much of the effects was left
    ... --control --ahead                                    ... spending the block made ahead (DBOY_AUDIO_AHEAD), as the firmware does
    ... --slots 4 --control --ahead --knobs                  ... and with what no Starter does: LOW CUT, TILT and WIDTH up on ten lanes, DIFFUSION, LOOP IN and the mix's four gold Movers
    tools/board_cost.py [FIRMWARE_BUILD] --as-card           ... as a card's SONGS part plays them, 30 s each with FILL held from the middle on: only this may be set beside a card's log (load_max, load_avg),
                                                             and with a build that has DBOY_BOARD_SESSION and DBOY_SEQ_CYCLES on, as a card's has: its clocks cost 1 to 2 points. With --why, a block of that table
    ... --cold                                               ... each block starting with no code in the cache, as after a main loop that ran much of its own.
                                                             The board lies between this and the table without it: for where code runs from, look at both
    tools/board_cost.py [FIRMWARE_BUILD] --starters [BASE]   each Starter's dearest block while its tune plays twice, exit 1 over STARTER_MOST: two and a half minutes, or
                                                             only those whose song or kit differs from commit BASE (CI does it: tools/starters.py, Dense). Each on its card kit, as a player with the card hears it
    tools/board_cost.py [FIRMWARE_BUILD] --kits [BASE]       each card kit's dearest block over its own Starter and over KIT_SONGS, exit 1 over KIT_MOST (CI's compiler can say a point more): six minutes,
                                                             or only the kits that differ from commit BASE, their presets included (CI does it)
    tools/board_cost.py [FIRMWARE_BUILD] --watch FILE        the dearest block of WATCHED against FILE's, which it writes anew: a rise of more than RISE is a warning
                                                             with the commits since, a block that would come late exits 1 (main's run in CI does it, #1538)
    tools/board_cost.py [FIRMWARE_BUILD] --why ROW BLOCK     which code ran and waited, and for which data, in one block (rows and blocks as printed)
    tools/board_cost.py [FIRMWARE_BUILD] --why ROW mean      ... in the average block of the song: what decides how much more fits
    tools/board_cost.py [FIRMWARE_BUILD] --itcm              choose the functions that run from ITCM and write firmware/platform/itcm_functions.ld: those
                                                             the songs' dearest blocks wait for, with and without effects. About ten minutes; then
                                                             tools/gen_itcm.py says what the list does to each engine, World and effect alone
    tools/board_cost.py [FIRMWARE_BUILD] --order             lay the rest of the busy functions out in flash and write firmware/platform/code_order.ld: the order that has a song's
                                                             own fight least over the instruction cache. Two minutes, no instruction more. It ages in
                                                             a few merges: made last, for the build a release is cut from (docs/RELEASE.md)

tools/qemu_kernels.py counts instructions, which is right for comparing two versions of a loop. It cannot see that a loop waits for SDRAM: on the
board PLATE spent two thirds of its time there. This plays whole songs (tests/qemu/board.cpp) through a model of the M7's caches
(tests/qemu/boardmem.c), with the instrument, the project, the stack, and the ITCM list where the board has them. FIRMWARE_BUILD's own image says where
the ordered code and the code in RAM_D1 to D3 lie, for the cache's sets are chosen by address.

COSTS below were fitted to 26 timings of cards K7 and K10 (docs/BOARD_TESTING.md): 10% off on average, up to a third on the small parts. Trust a
difference between two builds more than one number, and a card more than either. Room is what could still be added to every block: `alone` before the
dearest block takes 93%, late in a build that makes no block ahead (there the load control acts at 85 to 90%, cost/Governor.h), and `ahead` before a block is late or the sound takes 75% of the
processor. A line of code from RAM_D1 costs what a line of data from there does, one memory over one bus: no card has timed it by itself. RAM_D2's and
RAM_D3's cost what flash's do (card K16). Sound is made one block ahead (DBOY_AUDIO_AHEAD), so a block over its own time borrows from the next.

FIRMWARE_BUILD (default firmware/build) as for qemu_kernels.py. About three minutes on four cores.
"""
import argparse, bisect, collections, json, os, re, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

import qemu_kernels as qk
import starters
from gen_itcm import ALIGN, ITCM_LD, write_list
from mem_ratchet import itcm_budget

COSTS = {"insn": 1.4, "sdram.load": 130, "sdram.store": 130, "sdram.back": 20, "axi.load": 15, "axi.store": 15, "axi.code": 15, "flash": 60}   # cycles
BLOCK = 520e6 * 32 / 44100
LATE, AHEAD = 0.93, 0.75   # of a block: one that has only its own time; the mean over a quarter of a second
QUARTER = 344              # blocks
DEMO_SONG, FIRST_STARTER = 2, 3          # their rows (tests/qemu/board.cpp Row)
CARD_BLOCKS, CARD_FILL = 41344, 20672    # 30 s, and the block FILL goes down in: a part of a card's SONGS (firmware/src/board/SessionParts.cpp)
STARTER_BLOCKS = 19000     # four bars of the slowest Starter, 72 BPM
STARTER_TWICE = 37000      # and its tune twice: the bar where it begins again has the last one's tails under it, and was RUSH HOUR's dearest
STARTER_MOST = 70          # % of a block on the Starter's card kit, no effect added: over about 70 the load control rests most of what a player adds (#1456)
# What a song may take instead, and why. KITE SEASON: cards K12 and K16 played it with twelve effects on top and no block was late. Most of its last point is
# the movers' own code, since one may go by another lane's hits (#2069); with the load control on and twelve effects none of 37,000 blocks is late. All three have LAMP, CREASE or
# SINGER in their kit (#1612) and leave 17 to 32% of every block with the sound made ahead (`room: ahead`), where one dear block borrows from the next.
# RUSH HOUR's is one block in eight bars, where its four-bar tune begins again; its stab leans 2 to stay out of that block (88% on the line). With twelve effects on top (`--slots 4 --control --ahead`) none is late and the load control rests nothing.
STARTER_MORE = {"KITE SEASON": 80, "RUSH HOUR": 77, "LEMON SODA": 73}

KIT_SONGS = ("S01", "S14")   # PORCH LIGHT and VENDING MACHINE: chords in every pad lane, and the most notes a second
WATCHED = ("FULL MIX", "MIRROR BALL", "VENDING MACHINE", ("TAPE CHASE", "S17"))   # everything at once, two full Starters, and a card kit over its Starter
RISE = 2                   # points of a block: a new layout of the code alone moves a song by about one
KIT_MOST = 100 * LATE      # % of a block: a player lays any kit over any song, and what a Starter's own limit leaves for effects a kit has already spent


# --itcm: the songs as they ship, and with effects in the slots of four lanes; what each counts. ALIGN bytes are allowed for each function.
ITCM_PLAYED = ((0.6, 0, ()), (1.0, 4, ("AMP", "ROOM", "ROOM")), (0.7, 4, ("CRUSH", "DELAY", "CHORUS")))
ITCM_DEAREST, ITCM_BLOCKS = 24, 3000      # of a song's blocks, how many count, and how many it plays
ITCM_ROUNDS = (0.60, 0.78, 0.90, 1.0)     # of the budget: what moved changes which lines collide, so the rest is picked again from what still waits
ITCM_KEPT = ("_ZN7engines5prism12_GLOBAL__N_16renderEPKPviPKvRKNS_5ModInEPfSA_i",   # PRISM's voice: card K15 timed its lanes 20% dearer without it, which the model can't see (AMP's outer function gained nothing here on K17, #1176)
             "_ZN5audio10Instrument12updateMoversEi", "_ZN5audio11EngineLanes4swayERNS0_4LaneEPKfS4_PfS5_i")   # every lane, every block: a point of KITE SEASON


# --order: how much of a song is played and looked at, how many orders are tried from how many starts
ORDER_BLOCKS, ORDER_LOOKED, ORDER_TURNS, ORDER_SEEDS = 3000, 40, 300_000, 4
CODE_ORDER = os.path.join(qk.ROOT, "firmware/platform/code_order.ld")
RAM_CODE = ("_sd1code", "_ed1code", "d1_code_choice.ld"), ("_sd2code", "_ed2code", "d2_code_choice.ld"), ("_sd3code", "_ed3code", "d3_code_choice.ld")
CACHE_WAY = 16384   # bytes: two addresses so far apart share a set of the instruction cache


def firmware_symbols(build):
    nm = qk.firmware_command(build)[0].replace("g++", "nm")
    out = subprocess.run([nm, os.path.join(build, "dboy_cathode.elf")], capture_output=True, text=True, check=True).stdout
    return {p[2]: int(p[0], 16) for p in map(str.split, out.splitlines()) if len(p) == 3}


def layout(at):
    """qemu_kernels.LINKER with the board's fast memories: DTCM apart from the rest, the ITCM list in one piece, and the ordered code and RAM_D1 to D3's in the
    sets of the instruction cache where the firmware (its symbols: `at`) has them."""
    out = qk.LINKER
    placed = " ".join(f". = ALIGN({CACHE_WAY}) + {at[first] % CACHE_WAY}; {first}0 = .; INCLUDE {name} {first}1 = .;" for first, name in [(first, name) for first, _, name in RAM_CODE] + [("_sorder", "code_order.ld")])
    for was, now in (("ORIGIN = 0x20000000, LENGTH = 4M", "ORIGIN = 0x20000000, LENGTH = 3M DTCM (rwx) : ORIGIN = 0x20300000, LENGTH = 1M"),
                     (".text : { KEEP(*(.vectors)) ", ".text : { KEEP(*(.vectors)) . = ALIGN(8); boardClock = .; KEEP(*(.boardclock)) . = ALIGN(32); itcm0 = .; "
                                                      "*(.itcm*) INCLUDE itcm_functions.ld . = ALIGN(32); itcm1 = .; " + placed + "\n"),
                     (" *(.dtcm*)", ""),
                     (".sdram (NOLOAD)", ".dtcm (NOLOAD) : { *(.dtcm*) } > DTCM\n  .sdram (NOLOAD)"),
                     ("ORIGIN(RAM) + LENGTH(RAM); __StackTop", "ORIGIN(DTCM) + LENGTH(DTCM); __StackTop")):
        if was not in out:
            sys.exit(f"tools/qemu_kernels.py's LINKER has changed: no `{was}` in it")
        out = out.replace(was, now)
    return out


class Board:
    def __init__(self, build, tmp, harness="board.cpp", itcm=None):
        """`itcm`: the functions to run from ITCM; None is the list in the tree."""
        cxx = qk.firmware_command(build)
        cpu = [a for a in cxx if a.startswith(("-mcpu", "-mthumb", "-mfpu", "-mfloat-abi"))]
        at = lambda name: os.path.join(tmp, name)
        open(at("board.ld"), "w").write(layout(firmware_symbols(build)))
        open(at("start.cpp"), "w").write(qk.START)
        subprocess.run(["gcc", "-O2", "-shared", "-fPIC", os.path.join(qk.HARNESS, "boardmem.c"), "-o", at("boardmem.so")], check=True)
        for src, obj in ((at("start.cpp"), "start.o"), (os.path.join(qk.HARNESS, harness), "board.o")):
            subprocess.run([*cxx, "-w", "-I", qk.HARNESS, "-c", src, "-o", at(obj)], check=True)
        self.elf, lists = at("board.elf"), os.path.dirname(ITCM_LD)
        if itcm is not None:
            lists = tmp
            write_list(at("itcm_functions.ld"), itcm)
        subprocess.run([cxx[0], *cpu, "--specs=rdimon.specs", f"-Wl,--gc-sections,--wrap=_sbrk,-Map={at('board.map')}", "-L", lists, "-L", os.path.abspath(build), "-L", os.path.dirname(ITCM_LD),
                        "-T", at("board.ld"), at("start.o"), at("board.o"), "-Wl,--start-group", *qk.objects(build), "-Wl,--end-group", "-lm",
                        "-o", self.elf], check=True)
        names = subprocess.run([cxx[0].replace("g++", "nm"), "-nSC", self.elf], capture_output=True, text=True, check=True).stdout
        place = {}
        self.symbols = []   # (address, end, name)
        for line in names.splitlines():
            p = line.split(None, 3)
            if len(p) == 3:
                place[p[2]] = int(p[0], 16)
            elif len(p) == 4:
                a = int(p[0], 16) & (~1 if p[2] in "tTwW" else ~0)
                place[p[3]] = a
                self.symbols.append((a, a + int(p[1], 16), p[3]))
        self.plugin = f"{at('boardmem.so')},clock={place['boardClock'] & ~1:x},mark={place['boardMark']:x},rest={place.get('boardRest', 0):x},itcm0={place['itcm0']:x},itcm1={place['itcm1']:x},d10={place['_sd1code0']:x},d11={place['_sd1code1']:x}," + \
            ",".join(f"{k}={v}" for k, v in COSTS.items())

    def run(self, args, plugin=None):
        cmd = ["qemu-system-arm", "-M", "mps2-an500", "-nographic", "-monitor", "none", "-icount", f"shift={qk.SHIFT}", "-semihosting-config",
               ",".join(["enable=on,target=native,arg=board", *(f"arg={a}" for a in args)]), "-kernel", self.elf]
        p = subprocess.run(cmd + (["-plugin", plugin] if plugin else []), capture_output=True, text=True, timeout=1200)
        if p.returncode:
            sys.exit(f"qemu exited {p.returncode}\n{p.stdout[-2000:]}{p.stderr}")
        return p.stdout

    def name(self, a):
        i = bisect.bisect_right(self.symbols, (a, 1 << 40, "")) - 1
        s = self.symbols[i]
        return s[2] if i >= 0 and a < s[1] else "the SDRAM heap" if a >= 0x60000000 else "?"


def kept_up(blocks, more, ahead):
    """Whether no block is late with `more` cycles added to each: alone, or made one block ahead."""
    if not ahead:
        return max(blocks) + more <= LATE * BLOCK
    done = 0.0
    for i, c in enumerate(blocks):
        done = max(done, i) + (c + more) / BLOCK
        if done > i + 1 + LATE:
            return False
    run = most = sum(blocks[:QUARTER])
    for i in range(QUARTER, len(blocks)):
        run += blocks[i] - blocks[i - QUARTER]
        most = max(most, run)
    return most / QUARTER + more <= AHEAD * BLOCK


def late(blocks, ahead):
    """How many blocks were not there when they began to play."""
    if not ahead:
        return sum(c > LATE * BLOCK for c in blocks)
    done = n = 0
    for i, c in enumerate(blocks):
        done = max(done, i) + c / BLOCK
        n += done > i + 1 + LATE
    return n


def room(blocks, ahead):
    lo, hi = -BLOCK, BLOCK
    for _ in range(20):
        mid = (lo + hi) / 2
        lo, hi = (mid, hi) if kept_up(blocks, mid, ahead) else (lo, mid)
    return lo


def lane_effects(names):
    """--fx's names as core/Id.h's numbers, three of them, an empty slot being 0."""
    ids = {n.upper(): i for n, i in re.findall(r"constexpr UnitId Lane(\w+) = (\d+);", open(os.path.join(qk.ROOT, "firmware/src/core/Id.h")).read())}
    if wrong := [n for n in names if n not in ids]:
        sys.exit(f"no lane effect {', '.join(wrong)}: {', '.join(ids)}")
    return ([ids[n] for n in names] + [0, 0, 0])[:3]


WHY_MEAN = 400   # blocks


def on_card(board, tmp):
    """What the harness plays for the demo and each Starter that names a card kit, {row: its arguments}: the song as a player with the card hears it, its samples included."""
    card_kits, presets, src, kits = kit_source(board)
    kits, songs = {k["name"]: k for k in kits}, {}
    for i, c in enumerate(starters.starters(json.load(open(starters.DECK)))):
        if name := c["brief"].get("card_kit"):
            path = os.path.join(tmp, f"starter_{i}.txt")
            open(path, "w").write("\n".join([*card_kits.lines_of(kits[name], src), f"starter {c['id']} {c['name'].upper()}"]) + "\n")
            songs[FIRST_STARTER + i] = ["kits", path]
    files = sorted(set(re.findall(r'"([A-Z ]+/[^"/]+\.wav)"', open(os.path.join(qk.ROOT, "firmware/src/app/DemoSet.cpp")).read())))
    if not files:
        sys.exit("app/DemoSet.cpp names no sample from the card: look at cardDrums")
    songs[DEMO_SONG] = ["kits", os.path.join(tmp, "demo.txt")]
    open(songs[DEMO_SONG][1], "w").write("\n".join(["kit DEMO", *(f"file {f}\t{presets.sample_path(f)}" for f in files), "demo 0 DEMO SONG"]) + "\n")
    return songs


def table(board, blocks, rows, slots, control, cards={}, knobs=0, fill=0):
    rows = rows or range(int(board.run([]).split()[0]))
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        played = list(pool.map(lambda r: board.run([*cards.get(r, [r, r + 1]), blocks, *slots, control, knobs, fill], board.plugin), rows))
    dearest = []   # (song, % of a block, the block)
    print(f"{'row':>3} {'song':<17} {'mean':>5} {'most':>5} {'at':>6} | {'lanes':>5} {'smplr':>5} {'fx':>5} {'reverb':>6} {'seq':>5} | room: {'alone':>5} {'ahead':>5}   % of a block" + (" | late, rungs, own effects left" if control else ""))
    for r, out in zip(rows, played):
        if out.count("\n") < 3:
            sys.exit(f"row {r} did not play to its end")
        song, took, held = out.splitlines()[:3]
        name, *parts = song[5:].split("|")
        took = [int(x, 16) * 16 for x in took.split()[1:]]
        share = lambda c: 100 * c / BLOCK
        lanes, sampler, fx, reverb, seq = (share(float(p.split()[1])) for p in parts)
        most = max(range(len(took)), key=took.__getitem__)
        dearest.append((name, share(took[most]), most + blocks - len(took)))
        print(f"{r:>3} {name:<17} {share(sum(took) / len(took)):5.1f} {share(took[most]):5.1f} {most + blocks - len(took):>6} | {lanes:5.1f} {sampler:5.1f} {fx:5.1f} {reverb:6.1f} "
              f"{seq:5.1f} |       {share(room(took, False)):5.1f} {share(room(took, True)):5.1f}" +
              (f"                | {late(took, True):4}, {int(held.split()[1]) / 10:4.1f}, {int(held.split()[3]) / 1000:4.1f} voices' worth" if control else ""))
    return dearest


def changed_starters(base):
    """The rows of the Starters whose brief or kit is not what commit `base` has: all of them if a phrase changed, as a brief only names it."""
    was = lambda path: json.loads(subprocess.run(["git", "show", f"{base}:{os.path.relpath(path, qk.ROOT)}"], cwd=qk.ROOT, capture_output=True, text=True, check=True).stdout)
    now = lambda path: json.load(open(path))

    def songs(get):
        deck, kits = get(starters.DECK), {k["id"]: k for k in get(starters.KITS)["kits"]}
        card = {k["name"]: k for k in get(os.path.join(qk.ROOT, "content/kits/card.json"))["kits"]}
        return [(c["brief"], kits[c["brief"]["kit"]], card.get(c["brief"].get("card_kit"))) for c in starters.starters(deck)]

    sound = lambda phrases: [{k: v for k, v in p.items() if k != "for"} for p in phrases["phrases"]]   # (which Starter deals a phrase moves no hit)
    before = [] if sound(was(starters.PHRASES)) != sound(now(starters.PHRASES)) else songs(was)
    return [FIRST_STARTER + i for i, song in enumerate(songs(now)) if song not in before]


def check_starters(board, tmp, base):
    rows = changed_starters(base) if base else list(range(FIRST_STARTER, int(board.run([]).split()[0])))
    if not rows:
        return print(f"no Starter's song or kit differs from {base}")
    most = table(board, STARTER_TWICE, rows, (0, 0, 0, 0), 0, on_card(board, tmp))
    if over := [f"{name} ({m:.1f}% at block {at})" for name, m, at in most if m > STARTER_MORE.get(name, STARTER_MOST)]:
        sys.exit(f"over {STARTER_MOST}% of a block, or its own limit in STARTER_MORE: {', '.join(over)}. tools/starters.py's notes (Dense) say what makes a song lighter")


def kit_source(board):
    import card_kits, engine_presets   # (here: the rest of this tool plays without them)
    engine_presets.lab = lambda args, stdin=None: board.run(args)   # the ARM job has no host build to ask for the engines
    return card_kits, engine_presets, card_kits.Source(), json.load(open(card_kits.DATA))["kits"]


def kit_dearest(board, tmp, card_kits, src, kit, key):
    """The dearest block, in % of one, of the Starter `key` with this card kit chosen over it."""
    path = os.path.join(tmp, f"{kit['name']} {key}.txt".replace(" ", "_"))
    open(path, "w").write("\n".join([*card_kits.lines_of(kit, src), f"over {src.starters[key]['id']} {kit['name']}"]) + "\n")
    out = board.run(["kits", path, STARTER_BLOCKS], board.plugin)
    if not out.startswith("song "):
        sys.exit(f"{kit['name']} over {key} did not play: {out[:300]}")
    return max(int(x, 16) * 16 for x in out.splitlines()[1].split()[1:]) * 100 / BLOCK


def check_kits(board, tmp, base):
    card_kits, engine_presets, src, kits = kit_source(board)
    whole = lambda kit, preset: [{**s, "preset": preset[s["preset"]]} if "preset" in s else s for s in kit["sounds"]] + [kit.get("fx"), kit["starter"]]
    if base:
        was = lambda path: json.loads(subprocess.run(["git", "show", f"{base}:{os.path.relpath(path, qk.ROOT)}"], cwd=qk.ROOT, capture_output=True, text=True, check=True).stdout)
        presets = {p["id"]: p for p in was(engine_presets.DATA)["presets"]}
        before = [whole(k, presets) for k in was(card_kits.DATA)["kits"]]
        kits = [k for k in kits if whole(k, src.presets) not in before]
    if not kits:
        return print(f"no card kit differs from {base}")

    jobs = [(k, key) for k in kits for key in dict.fromkeys((card_kits.song_of(k, src)["key"], *KIT_SONGS))]
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        most = list(pool.map(lambda job: kit_dearest(board, tmp, card_kits, src, *job), jobs))
    over = []
    for k in kits:
        songs = [(m, key) for m, (kit, key) in zip(most, jobs) if kit is k]
        print(f"{k['name']:<16} {'  '.join(f'{key} {m:5.1f}' for m, key in songs)}   % of a block, the dearest")
        over += [f"{k['name']} over {key} ({m:.1f}%)" for m, key in songs if m > KIT_MOST]
    if over:
        sys.exit(f"over {KIT_MOST:.0f}% of a block: {', '.join(over)}. tools/card_kits.py's notes (Dense) say what makes a kit lighter")


def risen(was, now, head):
    """What to keep of a song's two values, {"most": %, "at": commit}, and whether it rose. The lowest since the last report stays, so that small steps add up."""
    if was and now - was["most"] > RISE:
        return {"most": now, "at": head}, True
    return (was if was and was["most"] <= now else {"most": now, "at": head}), False


def commits_since(at):
    git = lambda *a: subprocess.run(["git", *a], cwd=qk.ROOT, capture_output=True, text=True)
    if git("merge-base", "--is-ancestor", at, "HEAD").returncode:   # CI's checkout is two commits deep
        git("fetch", "-q", "--deepen=200", "--filter=blob:none", "origin", "HEAD")
    log = git("log", "--format=%h %s", f"{at}..HEAD", "--", "firmware", "content")
    return log.stdout.splitlines() if not log.returncode else [f"(not in this checkout: git log {at}..HEAD -- firmware content)"]


def watch(board, tmp, path):
    card_kits, _, src, kits = kit_source(board)
    rows = {"FULL MIX": 1} | {c["name"].upper(): FIRST_STARTER + i for i, c in enumerate(starters.starters(json.load(open(starters.DECK))))}
    kept = json.load(open(path)) if os.path.exists(path) else {}
    head = subprocess.run(["git", "rev-parse", "HEAD"], cwd=qk.ROOT, capture_output=True, text=True, check=True).stdout.strip()

    cards = on_card(board, tmp)

    def dearest(song):
        if isinstance(song, str):
            return max(int(x, 16) * 16 for x in board.run([*cards.get(rows[song], [rows[song], rows[song] + 1]), STARTER_BLOCKS], board.plugin).splitlines()[1].split()[1:]) * 100 / BLOCK
        return kit_dearest(board, tmp, card_kits, src, next(k for k in kits if k["name"] == song[0]), song[1])

    with ThreadPoolExecutor(os.cpu_count()) as pool:
        most = list(pool.map(dearest, WATCHED))
    late, new = [], {}
    for song, now in zip(WATCHED, most):
        name = song if isinstance(song, str) else " over ".join(song)
        was = kept.get(name)
        new[name], up = risen(was, round(now, 1), head)
        print(f"{name:<20} {now:5.1f}% of a block, the dearest" + (f"; {was['most']:.1f} at {was['at'][:9]}" if was else "; the first value"))
        if up:   # one line: an annotation ends at its first
            print(f"::warning::{name} takes {now:.1f}% of a block at its dearest, {now - was['most']:.1f} points more than at {was['at'][:9]}. "
                  f"Merged since: {'; '.join(commits_since(was['at'])) or 'nothing in firmware/ or content/ (the compiler?)'}")
        if now > 100 * LATE:
            late.append(f"{name} ({now:.1f}%)")
    if late:
        sys.exit(f"over {100 * LATE:.0f}% of a block, so one would come late: {', '.join(late)}. tools/board_cost.py --why says what the block waits for")
    json.dump(new, open(path, "w"), indent=1)


def self_test():
    first, _ = risen(None, 80.0, "a")
    assert first == {"most": 80.0, "at": "a"}
    assert risen(first, 81.9, "b") == (first, False), "a small step leaves the value where it was"
    assert risen(first, 82.1, "c") == ({"most": 82.1, "at": "c"}, True), "two small steps are a rise, reported once"
    assert risen(first, 79.0, "d") == ({"most": 79.0, "at": "d"}, False), "a lighter song is the new value"
    print("board_cost self-test: a rise is reported once, and small steps add up")


def logged(board, args, blocks, stem, cards={}, more=""):
    """What the blocks of that list fetched and ran, as [program counter, address, kind, times]."""
    log, only = stem + ".log", stem + ".only"
    with open(only, "w") as f:
        f.write(" ".join(str(b + 1) for b in blocks))   # (block 0 is mark 1)
    row, *rest = args
    board.run([*cards.get(row, [row, row + 1]), max(max(blocks) + 2, 601), *rest], f"{board.plugin},from=0,to={max(blocks) + 1},only={only},log={log}{more}")   # (one block more, or the end of the run is in it)
    with open(log) as f:
        return [(int(pc, 16), int(a, 16), kind, int(n)) for pc, a, kind, n in map(str.split, f)]


def spread(blocks, count):
    """`count` blocks evenly over a song's `blocks`, its warm-up not among them. Their distance is odd, so they don't all fall on the same place in a step."""
    first = 600
    step = max(1, (blocks - first) // count) | 1
    return list(range(first, blocks, step))


def why(board, tmp, row, block, blocks, slots, control, cards, knobs, fill):
    which = spread(blocks, WHY_MEAN) if block == "mean" else [int(block)]
    code, data, kinds, ran = (collections.Counter() for _ in range(4))
    for pc, a, kind, n in logged(board, (row, *slots, control, knobs, fill), which, os.path.join(tmp, "why"), cards):
        n /= len(which)
        cost = n * COSTS[kind]
        if kind == "insn":
            ran[board.name(pc)] += cost
            continue
        kinds[kind] += n
        code[board.name(pc)] += cost
        if kind not in ("flash", "axi.code"):
            data[board.name(a)] += cost
    print("lines fetched:", ", ".join(f"{k} {n:.0f}" for k, n in kinds.most_common()), f"= {100 * sum(code.values()) / BLOCK:.1f}% of a block")
    for title, count in ((f"code that ran, {100 * sum(ran.values()) / BLOCK:.1f}% of a block", ran), ("code that waited", code), ("data it waited for", data)):
        print(f"\n{title}, cycles")
        for name, c in count.most_common(20):
            print(f"{c:8.0f}  {name[:110]}")


def itcm(build, tmp):
    """The list, picked in rounds: each adds the functions that waited most for flash, a byte, in the dearest blocks of every song."""
    tool, budget = qk.firmware_command(build)[0].replace("g++", "nm"), itcm_budget(os.path.join(qk.ROOT, "tools/gen_itcm.py"))
    nm = lambda elf: [p for p in map(str.split, subprocess.run([tool, "-nS", elf], capture_output=True, text=True, check=True).stdout.splitlines()) if len(p) == 4 and p[2] in "tTwW"]
    size = collections.Counter()   # (a file's own functions can share a name: a line of the list takes them all, as each lane effect's `process`)
    for p in nm(os.path.join(build, "dboy_cathode.elf")):
        if int(p[0], 16) < 0x08100000:
            size[p[3]] += int(p[1], 16) + ALIGN
    board = Board(build, tmp)
    cards = on_card(board, tmp)
    jobs = [(weight, (lanes, *lane_effects(list(fx)), 0), row) for weight, lanes, fx in ITCM_PLAYED for row in range(int(board.run([]).split()[0]))]

    def dearest(job):
        took = board.run([*cards.get(job[2], [job[2], job[2] + 1]), ITCM_BLOCKS, *job[1]], board.plugin).splitlines()[1].split()[1:]
        return [i + ITCM_BLOCKS - len(took) for i in sorted(range(len(took)), key=lambda i: int(took[i], 16))[-ITCM_DEAREST:]]

    def waits(n):
        (weight, slots, row), blocks, lines = jobs[n], most[n], collections.Counter()
        for pc, _, kind, times in logged(board, (row, *slots), blocks, os.path.join(tmp, f"itcm{n}"), cards):
            if kind == "flash":
                a, length, name = code[bisect.bisect_right(code, (pc, 1 << 40, "")) - 1]
                if pc < a + length:
                    lines[name] += weight * times / len(blocks) 
        return lines

    names, used = list(ITCM_KEPT), sum(size[name] for name in ITCM_KEPT)
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        most = list(pool.map(dearest, jobs))
        for share in ITCM_ROUNDS:
            board = Board(build, tmp, itcm=names)
            code = [(int(p[0], 16) & ~1, int(p[1], 16), p[3]) for p in nm(board.elf)]
            lines = sum(pool.map(waits, range(len(jobs))), collections.Counter())
            print(f"{len(names)} functions, about {used} B: {sum(lines.values()) / sum(w for w, *_ in jobs):.0f} lines from flash in a dear block", flush=True)
            for name in sorted(lines, key=lambda f: (-lines[f] / max(size[f], 1), f)):
                if size[name] and name not in names and used + size[name] <= share * budget:
                    names.append(name)
                    used += size[name]
    path = ITCM_LD
    write_list(path, names, f"tools/board_cost.py --itcm: {len(names)} functions, about {used} B, that the songs' dearest blocks waited for")
    print(f"{path}: {len(names)} functions, about {used} B")


def sections(map_file):
    """The code a linker map has: {(object, section): (address, bytes)}."""
    text = open(map_file).read().split("Linker script and memory map", 1)[1]
    return {(m[4], m[1]): (int(m[2], 16), int(m[3], 16)) for m in re.finditer(r"^ (\.text\.\S+)\s+0x([0-9a-f]+)\s+0x([0-9a-f]+) \S*?/(src/\S+)$", text, re.M) if int(m[3], 16)}


def order(build, tmp):
    """The order: which lines of which function each song runs in a block, then tests/qemu/code_order.c."""
    board, at = Board(build, tmp), firmware_symbols(build)
    cards = on_card(board, tmp)
    here, there = sections(os.path.join(tmp, "board.map")), sections(os.path.join(build, "dboy_cathode.map"))
    starts = sorted((a, size, key) for key, (a, size) in here.items())
    jobs = [(weight, (row, lanes, *lane_effects(list(fx)), 0)) for weight, lanes, fx in ITCM_PLAYED for row in range(int(board.run([]).split()[0]))]
    blocks = spread(ORDER_BLOCKS, ORDER_LOOKED)

    def ran(n):
        lines = {}
        for pc, _, kind, times in logged(board, jobs[n][1], blocks, os.path.join(tmp, f"order{n}"), cards, ",used=1"):
            a, size, key = starts[bisect.bisect_right(starts, (pc, 1 << 40)) - 1]
            if kind == "used" and pc < a + size and key in there:
                lines[key, pc - a] = min(1.0, times / len(blocks))
        return lines

    with ThreadPoolExecutor(os.cpu_count()) as pool:
        used = list(pool.map(ran, range(len(jobs))))
    share = lambda *at_once: " ".join(f"{max(u.get(place, 0) for place in at_once):.3g}" for u in used)
    places, fixed, flash = collections.defaultdict(list), collections.defaultdict(list), []   # `fixed`: a line of RAM_D1 to D3, and what ran on it
    for key, offset in sorted(set().union(*used)):
        places[key].append(offset)
    for key, offsets in places.items():
        a = there[key][0]
        if any(at[first] <= a < at[last] for first, last, _ in RAM_CODE):
            for offset in offsets:
                fixed[(a + offset) // 32].append((key, offset))
        elif at["_sorder"] <= a < at["_etext"]:
            flash.append(key)
    task = [f"{len(flash)} {len(jobs)} {at['_sorder']}", " ".join(str(weight) for weight, _ in jobs), str(len(fixed)), *(f"{line % (CACHE_WAY // 32)} {share(*ran_there)}" for line, ran_there in fixed.items())]
    for key in flash:
        task += [f"{(there[key][1] + 3) // 4 * 4} {len(places[key])}", *(f"{offset} {share((key, offset))}" for offset in places[key])]
    tool = os.path.join(tmp, "code_order")
    subprocess.run(["gcc", "-O3", "-march=native", "-ffast-math", os.path.join(qk.HARNESS, "code_order.c"), "-o", tool, "-lm"], check=True)
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        tried = list(pool.map(lambda seed: subprocess.run([tool, str(seed), str(ORDER_TURNS)], input="\n".join(task), capture_output=True, text=True, check=True).stdout.split(), range(ORDER_SEEDS)))
    lost, *best = min(tried, key=lambda t: float(t[0]))
    files = collections.Counter(section for _, section in there)
    name = lambda key: f"*({key[1]})" if files[key[1]] == 1 else f"*/{key[0].rsplit('.', 1)[0]}.*({key[1]})"
    with open(CODE_ORDER, "w") as o:
        o.write(f"/* tools/board_cost.py --order: {len(flash)} functions, {sum(there[key][1] for key in flash)} B */\n" + "".join(name(flash[int(i)]) + "\n" for i in best))
    print(f"{CODE_ORDER}: {len(flash)} functions. A block of a song reads about {float(lost):.0f} lines of code again that another took, if nothing runs between two blocks")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("build", nargs="?", default=os.path.join(qk.ROOT, "firmware/build"))
    ap.add_argument("--blocks", type=int, default=6000)   # 4.4 seconds of each song
    ap.add_argument("--rows", nargs="+", type=int)
    ap.add_argument("--slots", type=int, default=0, metavar="LANES")
    ap.add_argument("--fx", nargs="+", type=str.upper, default=["CRUSH", "DELAY", "ROOM"])
    ap.add_argument("--control", action="store_true")
    ap.add_argument("--ahead", action="store_true")
    ap.add_argument("--knobs", action="store_true")
    ap.add_argument("--as-card", action="store_true")
    ap.add_argument("--cold", action="store_true")
    ap.add_argument("--bare", action="store_true")
    ap.add_argument("--itcm", action="store_true")
    ap.add_argument("--order", action="store_true")
    ap.add_argument("--starters", nargs="?", const="", metavar="BASE")
    ap.add_argument("--kits", nargs="?", const="", metavar="BASE")
    ap.add_argument("--watch", metavar="FILE")
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--why", nargs=2, metavar=("ROW", "BLOCK"))
    a = ap.parse_args()
    if a.self_test:
        return self_test()
    slots, control = (a.slots, *lane_effects(a.fx)), a.control * (1 + a.ahead)
    with tempfile.TemporaryDirectory() as tmp:
        if a.itcm:
            return itcm(os.path.abspath(a.build), tmp)
        if a.order:
            return order(os.path.abspath(a.build), tmp)
        board = Board(os.path.abspath(a.build), tmp)
        board.plugin += ",cold=1" * a.cold
        if a.starters is not None:
            return check_starters(board, tmp, a.starters)
        if a.kits is not None:
            return check_kits(board, tmp, a.kits)
        if a.watch:
            return watch(board, tmp, os.path.abspath(a.watch))
        cards = {} if a.bare else on_card(board, tmp)
        blocks, held = (CARD_BLOCKS, CARD_FILL) if a.as_card else (a.blocks, 0)
        why(board, tmp, int(a.why[0]), a.why[1], blocks, slots, control, cards, int(a.knobs), held) if a.why else table(board, blocks, a.rows, slots, control, cards, int(a.knobs), held)


if __name__ == "__main__":
    main()
