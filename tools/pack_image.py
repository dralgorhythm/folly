#!/usr/bin/env python3
"""Packs what the firmware uses from SDRAM (.packed in firmware/platform's linker script: texts, rarely read tables, and the code
only the main loop runs) behind the firmware image, and checks it.

    tools/pack_image.py ELF            the build runs this: adds it, packed, to the end of the .bin beside ELF, and fails if that is more than the flash
    tools/pack_image.py ELF --check    fails when an interrupt can reach packed code or a packed table (it may cut in before the unpacking, and must not
                                       wait for SDRAM), or a static constructor or what main() calls before the unpacking can (these may not read a table of RAM_D1 either, which is packed too, and copied there), or when those call a function that runs from ITCM (it is packed too, and copied there), when
                                       packed code is called through a pointer that CALLED does not explain, and when the firmware's own unpacking, run in an emulated core on the .bin, leaves anything
                                       but what the linker made, or the memory protection unit does not guard exactly that part (needs `pip install unicorn`). Fails too when more than HELD_MOST bytes of packed code can run while the audio
                                       is held once (app::AudioHold), and names it. Warns when its part of the SDRAM is nearly full

The packed form is what tools/squeeze.cpp makes, a checksum first. This builds it with the machine's own C++ compiler. memory/PackedForm.h is what both ends share.
"""
import argparse, importlib.util, os, re, shutil, struct, subprocess, sys, tempfile

import stack_check

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EARLY = r"^_GLOBAL__sub_I_|(IRQHandler|Fault_Handler|NMI_Handler|SysTick_Handler|HAL_\w+Callback|Error_Handler)$"   # the interrupts, and the static constructors, which run before the unpacking
BEFORE = r"^_GLOBAL__sub_I_|^(Reset|\w+Fault|NMI|SVC|DebugMon|PendSV|SysTick)_Handler$|^Error_Handler$"   # what else runs, or can, while ITCM is still empty
UNPACK = "_ZN6memory6unpackEv"
STACK = 0x20020000   # the end of DTCM (_estack)
NEARLY_FULL = 8192   # bytes left of PACKED_BYTES: every new text goes there, and past its end nothing links
RAM_D1 = 0x24000000
SDRAM_END, STEP, MPU_RNR, MPU_RBAR, MPU_RASR = 0xC1000000, 16384, 0xE000ED98, 0xE000ED9C, 0xE000EDA0
ORDINARY = 0x130B       # the upper half of MPU_RASR for the heap's memory (memory/Mpu.cpp, region 4): read and written, never run, cached, written back
STUCK = 3_000_000_000   # bytes of code the emulated unpacking may run before it is taken for endless: 1,000 M instructions, where it needs about 200 M. Not seconds: a busy machine is slow, not stuck
HELD_MOST = 2400     # bytes of packed code one AudioHold may run: at a cold cache 75 lines of 32 B, 130 cycles each from SDRAM and 60 from flash
                     # (tools/board_cost.py), so the audio waits 10 us longer than it did in flash, 1.4% of a block. What holds it for every frame
                     # or pass belongs in RAM_D1 (app/UiMarks.cpp, app/Undo.cpp: d1_code.ld) or stays in flash. Estimated: no card has timed it


CALLED = [   # who calls the packed code that a table, an object's virtual functions or a callback leads to. A new one fails until it has a line here, so
             # that somebody has asked: can an interrupt call it? It cannot be seen in the image, where such a call names no function. A reason names what was looked through
    (r"^(gfx::kModeViews|gfx::.*::kScenes|gfx::page::kFinds[A-Z]\w+|gfx::page::.*::kPlaces|views::k\w+|app::leds::kLedRows)$|^gfx::samplerScene\(", "a page as it is drawn, and the lamps: the main loop"),
    (r"^worlds::\w+::kDesc$", "draw and face: a page. (The audio interrupt calls start and tick, and those CALLS in tools/stack_check.py follows)"),
    (r"^vtable for app::(Ui|\w+Mode|MixPages|SlotPages|TheatreKnobs)$|^app::kBindDescs$", "the main loop: nothing in audio/, app/Sequencer or app/Performers holds a Panel, a ViewSource, a mode or a Bind"),
    (r"^app::kFindRows$", "Finds::tick, which only the panel calls (app/UiFinds.cpp): the main loop"),
    (r"^vtable for app::.*::Collector$", "a NoteSink, as the instrument is, but given only to the sequencer that writeSongMidi makes for itself"),
    (r"^vtable for (app|audio)::.*(Counter|HeadSeen|FileSink)$", "a file being read or written: the main loop"),
    (r"^vtable for board::\(anonymous namespace\)::(CardPack|CardPresets|CardSectors|FileSource|SongSource)$|^_GLOBAL__sub_I__ZN5board4cardE$", "a file or the card's sectors being read: the main loop. (The constructor only notes how CardSectors would be taken down, which nothing does)"),
    (r"^vtable for board::(BoardServices|CardExport)$|^_GLOBAL__sub_I__ZN5board10CardExport", "the panel's services: nothing in audio/, engines/, fx/, worlds/, app/Sequencer or app/Performers names them. (The hold itself stays in flash: check(). The constructor only notes how CardExport would be taken down, which nothing does)"),
    (r"^board::(Card::indexSamples|\(anonymous namespace\)::listPhrases)\(", "how qsort compares two: called back before it returns"),
    (r"^(app::Temp::Edit )?app::(KnobHand|Temp|Ui)::\w+[(<]|^app::(buildFactorySamples|folderFingerprint|presetsOpen)\(", "called back before the function that hands it on returns"),
    (r"^board::\(anonymous namespace\)::k(AtOnce|Cables|Chords|Fills|Hands|Keys|Mirror|Moves|NewEngine|NewFx|NewKnobs|NewPages|NewWorld|Retune|Reverbs|SampleLists|Saves|Opens|SlotList|Songs|Twelve|Unplugged|Vending|Worlds)$|^board::RandomHands::kGestures$", "what a card's run turns on the panel (board/SessionParts.cpp, board/RandomHands.cpp): the main loop"),
    (r"^(I2C_ITError|UART_Start_Receive_IT|UART_RxISR_16BIT_FIFOEN)$", "ST's drivers, for an I2C slave and for words of 9 bits: the board has neither, so nobody. (They work from SDRAM too, only later)"),
]
EMPTY = r"^\w+f$"   # who may hold an empty text: the C library's nanf("")


def symbols(elf):
    return {p[-1]: int(p[0], 16) for p in (l.split() for l in stack_check.nm(elf)) if len(p) == 3}


def content(elf):
    """What is unpacked, as the linker made it: from _siitcm on the code for ITCM and the tables for RAM_D1, then .packed."""
    with tempfile.NamedTemporaryFile() as f:
        subprocess.run([os.environ.get("OBJCOPY", "arm-none-eabi-objcopy"), "-O", "binary", "-j", ".itcm", "-j", ".tables", "-j", ".d1code", "-j", ".d2code", "-j", ".d3code", "-j", ".packed", elf, f.name], check=True)
        return open(f.name, "rb").read()


def squeeze(raw, code, folder):
    """The packed form of `raw`, whose first `code` bytes are code. The tool is built once in each build folder."""
    tool = os.path.join(folder, "squeeze")
    made_of = [os.path.join(ROOT, f) for f in ("tools/squeeze.cpp", "firmware/src/memory/PackedForm.h")]
    if not os.path.exists(tool) or os.path.getmtime(tool) < max(map(os.path.getmtime, made_of)):
        cxx = os.environ.get("HOST_CXX") or next(filter(shutil.which, ("c++", "g++", "clang++")), None)
        if not cxx:
            sys.exit("FAIL no C++ compiler for this machine (c++, g++ or clang++): tools/squeeze.cpp packs the image. HOST_CXX names one")
        subprocess.run([cxx, "-std=c++17", "-O2", "-I", os.path.join(ROOT, "firmware/src"), "-o", tool, made_of[0]], check=True)
    return subprocess.run([tool, str(code)], input=raw, stdout=subprocess.PIPE, check=True).stdout


def pack(elf):
    path = os.path.splitext(elf)[0] + ".bin"
    raw, image, at = content(elf), open(path, "rb").read(), symbols(elf)
    packed = squeeze(raw, at["_packed_code"], os.path.dirname(os.path.abspath(elf)))
    start = at["g_pfnVectors"]
    if start + len(image) != at["_sidata"] + at["_edata"] - at["_sdata"]:
        sys.exit("FAIL something follows .data in the image: memory/Packed.cpp looks for the packed part there")
    size, room = len(image) + len(packed), at["_flash_end"] - start
    open(path, "wb").write(image + packed)
    print(f"packed: {len(raw)} B in {len(packed)}. With it, as the linker counts:")   # tools/mem_ratchet.py reads the last FLASH line
    print(f"           FLASH: {size:11d} B {room // 1024:10d} KB {size / room:10.2%}")
    if size > room:
        sys.exit("FAIL the image with its packed part is larger than the flash")


COPIED = ("_sitcm", "_eitcm"), ("_stables", "_etables"), ("_sd1code", "_ed1code"), ("_sd2code", "_ed2code"), ("_sd3code", "_ed3code")   # what memory::unpack() copies on from SDRAM, in its order


def made_late(elf, at):
    """The constructors that memory::makeLate() runs after the unpacking (board/MadeLate.cpp, and the pages'): its list, between _slate and _elate."""
    start = at["_slate"] - at["_siitcm"]
    return {f & ~1 for f, in struct.iter_unpack("<I", content(elf)[start:at["_elate"] - at["_siitcm"]])}


def objects_of(elf, functions):
    """[(where, how large, name)] of the objects in RAM that these functions name."""
    named_ = {a for f, a in named(elf) if f in functions}
    rows = [l.split(None, 3) for l in subprocess.run(["arm-none-eabi-nm", "-SC", elf], capture_output=True, text=True, check=True).stdout.splitlines()]
    return [(int(r[0], 16), int(r[1], 16), r[3]) for r in rows if len(r) == 4 and r[2] in "BbDd" and int(r[0], 16) in named_]


def itcm_early(elf):
    """[the way to a function in ITCM, which is empty until the unpacking has copied it there, from what can run before that; or to one that
    starts a transfer whose callback runs from ITCM]"""
    image, at = stack_check.Image(elf), symbols(elf)
    image.link()
    itcm = lambda a: any(at[s] <= a < at[e] for s, e in COPIED if e != "_etables")

    def runs_itcm(f):
        seen, todo = {f}, [f]
        while todo:
            new = {t for t in image.calls[todo.pop()] if t in image.name} - seen
            if any(map(itcm, new)):
                return True
            seen |= new
            todo += new
        return False
    late = {m[1] for f, n in image.name.items() if (m := re.match(r"(HAL_[A-Z0-9]+[a-z]*_)\w+Callback$", n)) and runs_itcm(f)}   # HAL_I2SEx_: the sound
    handlers = {f for f, n in image.name.items() if n.endswith("_IRQHandler") and runs_itcm(f)}   # (may be on from System_Initialize)
    if image.ahead():   # DBOY_AUDIO_AHEAD: one that the sound's callback asks for, and nothing else
        late.add("HAL_I2SEx_")
        handlers = {f for f in handlers if not re.search(stack_check.AHEAD, image.name[f])}
    arms = {f for f, n in image.name.items() if n.startswith(tuple(late)) and re.search(r"_(DMA|IT)$", n)}
    if not arms:
        sys.exit("FAIL no transfer whose callback runs from ITCM: tools/pack_image.py (itcm_early) finds what starts the sound by the HAL's names")
    later = made_late(elf, at)
    way = {f: (n,) for f, n in image.name.items() if re.search(BEFORE, n) and f not in later or f in handlers} | {f: ("main, before the unpacking", image.name[f]) for f in before(elf)}
    todo, found = list(way), [w for f, w in way.items() if itcm(f) or f in arms]
    while todo:
        f = todo.pop()
        for t in image.calls[f]:
            if t in image.name and t not in way and image.name[t] != "main":   # (main's own calls are listed above)
                way[t] = way[f] + (image.name[t],)
                todo.append(t)
                if itcm(t) or t in arms:
                    found.append(way[t])
    return found


SOUND = stack_check.AHEAD + r"|^DMA1_Stream2_IRQHandler$|^HAL_I2SEx_TxRx(Half)?CpltCallback$"   # the sound's own interrupts: nothing starts them before the unpacking (itcm_early).
        # (HAL_I2S_IRQHandler, the SPI's own, can end in the same callback through ST's pointer; what arms it is the same HAL_I2SEx_ call)
ST_CALLS = r"^HAL_(DMA_IRQHandler|DMA_Abort_IT|I2C_EV_IRQHandler|I2S_IRQHandler|UART_IRQHandler)$|^I2C_ITError$"   # ST's drivers: their own callbacks, set by the HAL


PRESETS = r"^_ZN7engines\d+\w+8kPresetsE$"   # an engine's presets: its row holds them, and the sound reads the row, but only this reads them (engines/Engine.h):
READS_PRESETS = r"^engines::presetValues\("


def fast_tables(elf, at):
    """(where the tables for RAM_D1 stand there, what the linker put into them)"""
    size = at["_etables"] - at["_stables"]
    return at["_stables"], content(elf)[at["_eitcm"] - at["_sitcm"]:][:size]


def reached(elf):
    """([an interrupt's way into the packed code it may not run], [the way to a call through a pointer that nobody has named], [(function an interrupt runs, the packed table it names, itself or through another table)]).
    A table of RAM_D1 is one the sound's interrupts may read, and nothing that may run before the unpacking."""
    image = stack_check.Image(elf)
    image.link()
    at = symbols(elf)
    packed = lambda a: at["_spacked"] <= a < at["_epacked"]
    way, code = {}, []

    def follow(roots):
        todo = [f for f in roots if f not in way]
        way.update((f, roots[f]) for f in todo)
        while todo:
            f = todo.pop()
            for t in image.calls[f]:
                if t in image.name and t not in way:
                    way[t] = way[f] + (image.name[t],)
                    if packed(t):
                        code.append(way[t])
                    else:
                        todo.append(t)
    late = made_late(elf, at)
    early = {f: (n,) for f, n in image.name.items() if re.search(EARLY, n) and f not in late} | {f: ("main, before the unpacking", image.name[f]) for f in before(elf)}
    follow({f: w for f, w in early.items() if not re.search(SOUND, image.name[f])})   # (first: what these reach may not read a table of RAM_D1)
    first = set(way)
    known = "|".join([ST_CALLS] + [who for who, _ in stack_check.CALLS])
    blind = [w for f, w in way.items() if f in image.pointer and not re.search(known, image.name[f])]
    follow(early)
    table = {a: n for n, a in at.items() if packed(a) and n != "_spacked"}   # (a text has no name of its own: an interrupt may hold a pointer to one)
    names, bytes_ = {a & ~1 for a in at.values()}, content(elf)

    def nameless(f, a):   # a constant the compiler made (what a start-up copy or an initializer list reads): no name either, but not a text
        text = bytes_[a - at["_siitcm"]:].split(b"\0", 1)[0]
        return a & ~1 not in names and not (all(c >= 32 for c in text) and (text or re.search(EMPTY, image.name[f])))
    if not any(re.search(READS_PRESETS, n) for n in image.name.values()):
        sys.exit("FAIL no engines::presetValues in the image: tools/pack_image.py (READS_PRESETS) lets an engine's row hold packed presets as that alone reads them")
    code += [way[f] for f in way if re.search(READS_PRESETS, image.name[f])]
    held = tables(elf)
    fast = {a: n for n, a in at.items() if at["_stables"] <= a < at["_etables"] and n != "_stables"}
    found, seen = set(), set()
    found |= {(image.name[f], "memory::lent(), the unpacking's alone") for f in image.calls if f != at[UNPACK] and any(image.name.get(t) == "memory::lent()" for t in image.calls[f])}
    for start, size, name in objects_of(elf, late):   # (what runs before the unpacking would have its writes wiped by the constructor)
        found |= {(image.name[f], name + ", which is made after the unpacking (board/MadeLate.cpp)") for f, a in named(elf) if f in first and start <= a < start + size and image.name[f] != "memory::lent()"}   # (whose room the unpacking has, and nobody else)
    notes = at["_ssdram_bss"] + 32, at["_esdram_bss"]   # the pages' notes (.sdram_bss): cleared after the unpacking, and an interrupt would wait for the SDRAM
    asked = way.keys() | {f for f, n in image.name.items() if n in ("main", "Reset_Handler", "startAndLoop()")}   # (these three run before the clearing, or part of them does)
    found |= {(image.name[f], f"{a:#x} in .sdram_bss, which is the main loop's alone") for f, a in named(elf) if f in asked and notes[0] <= a < notes[1] and image.name[f] != "memory::sdramHeapEnable()"}
    raw = open(os.path.splitext(elf)[0] + ".bin", "rb").read()[at["_sidata"] - at["g_pfnVectors"]:][:at["_edata"] - at["_sdata"]]
    found |= {("a table in flash or RAM_D1, or .data,", f"{a:#x} in .sdram_bss, which an interrupt could reach through it") for a in set().union(*held.values(), (w for w, in struct.iter_unpack("<I", raw[:len(raw) & ~3]))) if notes[0] <= a < notes[1]}
    todo = [(f, a) for f, a in named(elf) if f in way and (f != at[UNPACK] or a not in (at["_siitcm"], *(at[s] for ends in COPIED for s in ends)))]   # (where it writes to)
    found |= {(image.name[f], f"a constant without a name at {a:#x}") for f, a in todo if packed(a) and nameless(f, a)}
    while todo:
        f, a = todo.pop()
        if a in table or a in fast and f in first:
            found.add((image.name[f], table.get(a) or fast[a]))
        elif (f, a) not in seen:
            seen.add((f, a))
            todo += [(f, b) for b in held.get(a, ()) if not re.search(PRESETS, table.get(b, ""))]
    return code, blind, sorted(found)


def handed(elf):
    """{what holds the address of a packed function (a table, a virtual table, a function that hands it on): every such function}"""
    at, image, packed = symbols(elf), open(os.path.splitext(elf)[0] + ".bin", "rb").read(), content(elf)
    parts = fast_tables(elf, at), (at["g_pfnVectors"], image), (at["_sdata"], image[at["_sidata"] - at["g_pfnVectors"]:][:at["_edata"] - at["_sdata"]]), (at["_siitcm"], packed)
    lines = subprocess.run(["arm-none-eabi-readelf", "-sWC", elf], capture_output=True, text=True, check=True).stdout.splitlines()
    rows = [(int(m[1], 16), int(m[2], 0), m[3], m[4]) for l in lines if (m := re.match(r"\s*\d+: (\w{8})\s+(\w+) (FUNC|OBJECT)\s+\w+\s+\w+\s+\w+ (.+)", l))]
    function = {a: n for a, _, kind, n in rows if kind == "FUNC"}
    holds = [(function[f | 1], v) for f, v in named(elf) if not function.get(f | 1, "_veneer").endswith("_veneer")]   # (the linker's stubs are jumps, and followed as calls)
    for a, size, kind, n in rows:
        for base, held in parts:
            if kind == "OBJECT" and base <= a < base + len(held):
                holds += [(n, struct.unpack_from("<I", held, p - base)[0]) for p in range(a + 3 & ~3, min(a + size, base + len(held)) - 3, 4)]
    found = {}
    for n, v in holds:
        if v in function and at["_spacked"] <= v < at["_epacked"]:
            found.setdefault(n, {})[v] = function[v]
    return found


def held(elf):
    """For each place that holds the audio: (bytes of packed code that can run until it lets go, [(bytes, function)], the function that holds it).
    Whole functions are counted, but for the one that holds. A call through a pointer is not followed."""
    image, at = stack_check.Image(elf), symbols(elf)
    packed = lambda a: at["_spacked"] <= a < at["_epacked"]
    code, f = {}, None   # {function: [(address, operation, the address it names)]}
    for line in subprocess.run(["arm-none-eabi-objdump", "-d", "--no-show-raw-insn", elf], capture_output=True, text=True, check=True).stdout.splitlines():
        if m := re.match(r"([0-9a-f]{8}) <.+>:$", line):
            f = int(m[1], 16)
            code[f] = []
        elif m := re.match(r"\s*([0-9a-f]+):\t(\S+)(?:\t(.*))?", line):
            to = re.match(r"(?:\w+, )?([0-9a-f]+) <", m[3] or "")
            code[f].append((int(m[1], 16), m[2], int(to[1], 16) if to else None))
    size = {f: c[-1][0] + 2 - f if c else 0 for f, c in code.items()}
    ends = [{f for f, n in image.name.items() if n.startswith("app::AudioHold::" + end)} for end in ("AudioHold(", "~AudioHold(")]
    for e in ends:
        e |= {f for f, n in image.name.items() if n.endswith("_veneer") and image.calls[f] & e}
    take, leave = ends
    found = []
    for f, body in code.items():
        index = {a: i for i, (a, _, _) in enumerate(body)}
        for start in (i + 1 for i, (_, op, to) in enumerate(body) if op == "bl" and to in take):
            seen, called, todo = set(), set(), [(start, 1)]   # (an instruction, how many holds deep)
            while todo:
                i, deep = todo.pop()
                if i >= len(body) or (i, deep) in seen:
                    continue
                seen.add((i, deep))
                _, op, to = body[i]
                deep += (to in take) - (to in leave)
                if not deep:
                    continue
                if to in index:
                    todo.append((index[to], deep))
                elif to in code:
                    called.add(to)
                if op.startswith("tb"):   # a switch: any of it
                    todo += [(j, deep) for j in range(len(body))]
                if not re.match(r"b(\.[nw])?$|bx$|tb", op):
                    todo.append((i + 1, deep))
            called -= take | leave
            todo = list(called)
            while todo:
                new = {t for t in image.calls[todo.pop()] if t in code} - called - take - leave
                called |= new
                todo += new
            runs = sorted(((size[t], image.name[t]) for t in called if packed(t)), reverse=True)
            if packed(f):
                own = {i for i, _ in seen}
                runs.insert(0, (sum((body[i + 1][0] if i + 1 < len(body) else body[i][0] + 2) - body[i][0] for i in own), image.name[f]))
            found.append((sum(n for n, _ in runs), runs, image.name[f]))
    return sorted(found, reverse=True)


def before(elf):
    """What main() calls up to and with memory::unpack()."""
    text = subprocess.run(["arm-none-eabi-objdump", "-d", "--no-show-raw-insn", "--disassemble=main", elf], capture_output=True, text=True, check=True).stdout
    calls = re.findall(r"\tblx?\t([0-9a-f]+) <(.+)>", text)
    names = [n for _, n in calls]
    if UNPACK not in names:
        sys.exit("FAIL main() does not call memory::unpack() itself: tools/pack_image.py cannot tell what runs before it")
    return [int(a, 16) for a, _ in calls[:names.index(UNPACK) + 1]]


def tables(elf):
    """{a table in flash or RAM_D1, by where it starts and, when no other starts there, where it ends or the word before it (a loop may name only that): the addresses it holds}"""
    at = symbols(elf)
    parts = (at["g_pfnVectors"], open(os.path.splitext(elf)[0] + ".bin", "rb").read()), fast_tables(elf, at)
    held, ends, ahead = {}, {}, {}
    for line in subprocess.run(["arm-none-eabi-nm", "-S", elf], capture_output=True, text=True, check=True).stdout.splitlines():
        if m := re.match(r"([0-9a-f]{8}) ([0-9a-f]{8}) [RrVu] ", line):
            a, size = int(m[1], 16), int(m[2], 16)
            for base, image in parts:
                if base <= a < base + len(image):
                    held[a] = ends[a + size] = ahead[a - 4] = {struct.unpack_from("<I", image, p - base)[0] for p in range(a + 3 & ~3, a + size - 3, 4)}
    return ahead | ends | held


def named(elf):
    """Every (function, address it holds): the words behind a function's code, which is how this compiler names data."""
    f = None
    for line in subprocess.run(["arm-none-eabi-objdump", "-d", "--no-show-raw-insn", elf], capture_output=True, text=True, check=True).stdout.splitlines():
        if m := re.match(r"([0-9a-f]{8}) <.+>:$", line):
            f = int(m[1], 16)
        elif m := re.search(r"\.word\s+0x([0-9a-f]+)", line):
            yield f, int(m[1], 16)


def unpacked(elf):
    """(what the firmware's own unpacking leaves in SDRAM, nothing if ITCM or RAM_D1 has something else or what makeLate() makes is not zero before; instructions it took; {MPU region it sets: its two registers})"""
    import unicorn as u
    from unicorn import arm_const as r
    at = symbols(elf)
    mu = u.Uc(u.UC_ARCH_ARM, u.UC_MODE_THUMB | u.UC_MODE_MCLASS)
    mu.ctl_set_cpu_model(r.UC_CPU_ARM_CORTEX_M7)
    for base, size in ((0, 0x10000), (0x08000000, 0x200000), (0x20000000, 0x20000), (0x24000000, 0x80000), (0x30000000, 0x8000), (0x38000000, 0x4000), (0xC0000000, 0x1000000), (0xE0000000, 0x100000)):
        mu.mem_map(base, size)
    for base, size in ((0xC0000000, 0x1000000), (0x100, 0xFF00)):   # SDRAM, and ITCM, where the unpacking learns
        mu.mem_write(base, b"\xA5\x3C\x5B" * (size // 3))   # (the memory holds anything at power-on: nothing may be learned from it)
    image = open(os.path.splitext(elf)[0] + ".bin", "rb").read()
    mu.mem_write(at["g_pfnVectors"], image)
    ran = [0]

    def block(uc, _at, size, _):
        ran[0] += size
        if ran[0] > STUCK:
            uc.emu_stop()
    mu.hook_add(u.UC_HOOK_BLOCK, block)
    regions = {}

    def region(uc, _access, _at, _size, value, _):
        number, base = struct.unpack("<II", uc.mem_read(MPU_RNR, 8))
        regions[number] = base, value & 0xFFFFFFFF
    mu.hook_add(u.UC_HOOK_MEM_WRITE, region, begin=MPU_RASR, end=MPU_RASR + 3)
    stop = at["Error_Handler"] & ~1   # what it calls when the checksum is wrong
    mu.hook_add(u.UC_HOOK_CODE, lambda uc, *_: uc.emu_stop(), begin=stop, end=stop)
    back = 0x24050000   # it returns here (behind RAM_D1's 320 KB), and the run ends
    mu.reg_write(r.UC_ARM_REG_SP, STACK)
    mu.reg_write(r.UC_ARM_REG_LR, back | 1)
    mu.emu_start(at[UNPACK] | 1, back)
    if mu.reg_read(r.UC_ARM_REG_PC) != back:
        return b"", ran[0], {}
    got = bytes(mu.mem_read(at["_siitcm"], at["_epacked"] - at["_siitcm"]))
    copied = b"".join(mu.mem_read(at[a], at[b] - at[a]) for a, b in COPIED)
    late = objects_of(elf, made_late(elf, at))   # (their room must be zero for the constructors: the unpacking learned in one of them. memory::sdramHeapEnable() clears .sdram_bss)
    clean = late and not any(any(mu.mem_read(start, size)) for start, size, _ in late if not at["_ssdram_bss"] <= start < at["_esdram_bss"])
    return got if clean and got.startswith(copied) else b"", ran[0], regions


def mapped(regions, start, end, step):
    """What the MPU makes of the steps from start to end: (those that can't be written, those that are neither that nor ordinary memory). ARMv7-M, B3.5: a region's size is a
    power of two, a bit each switches its eighths off, and of two regions over one address the higher number counts"""
    def of(a):
        kind = ORDINARY   # (region 4, which mpuConfigure() sets)
        for _, (rbar, rasr) in sorted(regions.items()):
            size = 2 << (rasr >> 1 & 31)
            into = a - (rbar & -size & 0xFFFFFFFF)
            if rasr & 1 and 0 <= into < size and not rasr >> 8 + into * 8 // size & 1:
                kind = rasr >> 16
        return kind
    kinds = {a: of(a) for a in range(start, end, step)}
    shut = [a for a, k in kinds.items() if k >> 8 & 7 in (5, 6, 7)]
    return shut, [a for a, k in kinds.items() if k != ORDINARY and a not in shut]


def check(elf):
    at = symbols(elf)
    used, room = at["_epacked"] - at["_siitcm"], at["PACKED_BYTES"]
    print(f"packed: {used} B of the {room} B kept for it in SDRAM ({used / room:.0%})")
    if room - used < NEARLY_FULL:
        print(f"::warning::What is unpacked to SDRAM has {room - used} B left in its part: give it another 16 KB (PACKED_BYTES in firmware/CMakeLists.txt, and the samples' room in docs/LEDGER.md, who pay) before it stops linking")
    early = itcm_early(elf)
    for way in early:
        print("FAIL a function in ITCM, or what starts a transfer whose callback runs there, can be called before the code is there (memory::unpack() copies it): " + " -> ".join(n[:60] for n in way))
    if early:
        print("Take it out of firmware/platform/itcm_functions.ld, or call it after memory::unpack().")
        return 1
    code, blind, read = reached(elf)
    for way in code:
        print("FAIL packed code is reached by an interrupt, or before it is unpacked: " + " -> ".join(n[:60] for n in way))
    for f, t in read:
        print(f"FAIL a packed table, or a page's note, is read by an interrupt, or before it is unpacked: {f[:90]} names {t}")
    for way in blind:
        print("FAIL an interrupt that is not the sound's, or what runs before the unpacking, calls through a pointer, and nobody has said whom: " + " -> ".join(n[:60] for n in way))
    if blind:
        print("Say whom it can call in CALLS (tools/stack_check.py), so that the way is followed.")
        return 1
    if code or read:
        print("Take it out of .packed, .tables or .sdram_bss (firmware/platform: STM32H723ZGTX_FLASH.ld, packed_*.ld).")
        return 1
    unasked = [(n, f) for n, fs in sorted(handed(elf).items()) if not any(re.search(who, n) for who, _ in CALLED)
               for v, f in fs.items()]
    for n, f in unasked:
        print(f"FAIL packed code is called through a pointer, by nobody knows whom: {n[:90]} holds {f[:90]}")
    if unasked:
        print("If no interrupt can call it, say who does in CALLED (tools/pack_image.py). If one can, take its file out of firmware/platform/packed_*.ld.")
        return 1
    if own := [n for n, a in at.items() if "holdAudio" in n and at["_spacked"] <= a < at["_epacked"]]:   # (called through a pointer, so held() does not count it)
        print(f"FAIL what holds the audio is packed itself: {own[0]}. Give it a section packed_code.ld does not take (BoardServices.cpp has one)")
        return 1
    holds = held(elf)
    if not holds:
        print("FAIL no app::AudioHold in the image: renamed, or inlined? tools/pack_image.py finds the code that runs while the audio waits by its calls")
        return 1
    print(f"packed: at most {holds[0][0]} B of its code run while the audio is held once ({holds[0][2][:60]}), {HELD_MOST} may; {len(holds)} places hold it")
    if holds[0][0] > HELD_MOST:
        for bytes_, runs, f in holds:
            if bytes_ > HELD_MOST:
                print(f"FAIL {bytes_} B of packed code can run while {f[:90]} holds the audio:")
                print("\n".join(f"  {n:6d}  {name[:110]}" for n, name in runs[:8]))
        print("Hold it for less, or move what runs there to a file that is not in firmware/platform/packed_*.ld.")
        return 1
    if not importlib.util.find_spec("unicorn"):
        ci = "GITHUB_ACTIONS" in os.environ
        print("FAIL unicorn is not installed" if ci else "packed: its unpacking is NOT CHECKED here, unicorn is not installed (CI's ARM job checks it)")
        return int(ci)
    got, ran, regions = unpacked(elf)
    starts = SDRAM_END - at["PACKED_BYTES"]
    runs = at["_spacked"] & -STEP   # (what stands before _spacked was only copied on: the heap has it, in whole steps)
    shut, odd = mapped(regions, SDRAM_END - (2 << 20), SDRAM_END, STEP)
    if got and (at["_siitcm"] != starts or shut != list(range(runs, SDRAM_END, STEP)) or odd):
        print(f"FAIL the packed part is {starts:#x} to {SDRAM_END:#x}, all of it from {runs:#x} on is run and read, and what the memory protection unit keeps from being written is "
              + (f"{len(shut)} steps of 16 KB from {shut[0]:#x} to {shut[-1] + STEP:#x}" if shut else "nothing") + (f"; {len(odd)} steps from {odd[0]:#x} on are not the heap's kind of memory" if odd else "") + " (memory/Mpu.cpp, mpuSealPacked)")
        return 1
    step = 8192 if at["_ed1code"] - RAM_D1 <= 64 << 10 else 16384   # what is copied to its start can't be written, in steps of an eighth of the MPU's region there
    fast, _ = mapped(regions, RAM_D1, RAM_D1 + (320 << 10), 32)
    if got and fast != list(range(at["_stables"], at["_ed1code"] - at["_ed1code"] % step, 32)):
        print(f"FAIL the sound's tables and code lie in RAM_D1 from {at['_stables']:#x} to {at['_ed1code']:#x}, and what the memory protection unit keeps from being written there is "
              + (f"{fast[0]:#x} to {fast[-1] + 32:#x}" if fast else "nothing") + f", not the whole {step >> 10} KB of it (memory/Mpu.cpp, mpuSealPacked)")
        return 1
    if ran > STUCK:
        print(f"FAIL the firmware's unpacking (memory/Packed.cpp) does not end: {ran // 3 / 1e6:.0f} M instructions")
        return 1
    if got != content(elf):
        print("FAIL the firmware's unpacking (memory/Packed.cpp) does not give back what the linker made")
        return 1
    print(f"packed: no interrupt reaches its code or tables; {len(got)} B unpack to what the linker made, in about {ran // 3 / 1e6:.0f} M instructions")
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("elf")
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args()
    if os.environ.get("ARM_GNU_ROOT"):   # where the build found its compiler: the tools read here are beside it, on the PATH or not
        os.environ["PATH"] = os.path.join(os.environ["ARM_GNU_ROOT"], "bin") + os.pathsep + os.environ["PATH"]
    return check(a.elf) if a.check else pack(a.elf)


if __name__ == "__main__":
    sys.exit(main())
