#!/usr/bin/env python3
"""Packs the code that runs from SDRAM (the option DBOY_PACKED_CODE, firmware/platform/packed_code.ld) behind the firmware image, and checks it.

    tools/pack_code.py ELF            the build runs this: adds the packed code to the end of the .bin beside ELF, and fails if that is more than the flash
    tools/pack_code.py ELF --check    fails when an interrupt can reach any of it (it may cut in before the unpacking, and must not wait for SDRAM), and when
                                      the firmware's own unpacking, run in an emulated core on the .bin, leaves anything but the code the linker made
                                      (needs `pip install unicorn`)

The packed form: the code's CRC-32, then LZMA (Python's own, no header). memory/PackedCode.cpp is the other end: change both or neither.
"""
import argparse, importlib.util, lzma, os, re, struct, subprocess, sys, tempfile, zlib

import stack_check

LC, LP, PB = 3, 1, 1
INTERRUPTS = r"(IRQHandler|Fault_Handler|NMI_Handler|SysTick_Handler|HAL_\w+Callback|Error_Handler)$"
STACK = 0x20020000   # the end of DTCM (_estack)
STUCK = 60_000_000   # microseconds the emulated unpacking may take (3 s on a slow machine)


def symbols(elf):
    return {p[-1]: int(p[0], 16) for p in (l.split() for l in stack_check.nm(elf)) if len(p) == 3}


def code(elf):
    with tempfile.NamedTemporaryFile() as f:
        subprocess.run([os.environ.get("OBJCOPY", "arm-none-eabi-objcopy"), "-O", "binary", "-j", ".packed", elf, f.name], check=True)
        return open(f.name, "rb").read()


def pack(elf):
    path = os.path.splitext(elf)[0] + ".bin"
    raw, image, at = code(elf), open(path, "rb").read(), symbols(elf)
    packed = struct.pack("<I", zlib.crc32(raw)) + lzma.compress(raw, lzma.FORMAT_RAW, filters=[
        {"id": lzma.FILTER_ARMTHUMB}, {"id": lzma.FILTER_LZMA1, "preset": 9 | lzma.PRESET_EXTREME, "lc": LC, "lp": LP, "pb": PB}])
    start = at["g_pfnVectors"]
    if start + len(image) != at["_sidata"] + at["_edata"] - at["_sdata"]:
        sys.exit("FAIL something follows .data in the image: memory/PackedCode.cpp looks for the packed code there")
    size, room = len(image) + len(packed), at["_flash_end"] - start
    open(path, "wb").write(image + packed)
    print(f"packed code: {len(raw)} B in {len(packed)}. With it, as the linker counts:")   # tools/mem_ratchet.py reads the last FLASH line
    print(f"           FLASH: {size:11d} B {room // 1024:10d} KB {size / room:10.2%}")
    if size > room:
        sys.exit("FAIL the image with its packed code is larger than the flash")


def reached(elf):
    """[(an interrupt's way into the packed code)], by name."""
    image = stack_check.Image(elf)
    image.link()
    at = symbols(elf)
    way = {f: (n,) for f, n in image.name.items() if re.search(INTERRUPTS, n)}
    todo, bad = list(way), []
    while todo:
        f = todo.pop()
        for t in image.calls[f]:
            if t in image.name and t not in way:
                way[t] = way[f] + (image.name[t],)
                if at["_spacked"] <= t < at["_epacked"]:
                    bad.append(way[t])
                else:
                    todo.append(t)
    return bad


def unpacked(elf):
    """(what the firmware's own unpacking leaves in SDRAM, instructions it took)"""
    import unicorn as u
    from unicorn import arm_const as r
    at = symbols(elf)
    mu = u.Uc(u.UC_ARCH_ARM, u.UC_MODE_THUMB | u.UC_MODE_MCLASS)
    mu.ctl_set_cpu_model(r.UC_CPU_ARM_CORTEX_M7)
    for base, size in ((0, 0x10000), (0x08000000, 0x100000), (0x20000000, 0x20000), (0x24000000, 0x80000), (0xC0000000, 0x1000000), (0xE0000000, 0x100000)):
        mu.mem_map(base, size)
    image = open(os.path.splitext(elf)[0] + ".bin", "rb").read()
    mu.mem_write(at["g_pfnVectors"], image)
    mu.mem_write(at["_sitcm"], image[at["_siitcm"] - at["g_pfnVectors"]:][:at["_eitcm"] - at["_sitcm"]])
    ran = [0]
    mu.hook_add(u.UC_HOOK_BLOCK, lambda _uc, _at, size, _: ran.__setitem__(0, ran[0] + size))
    stop = at["Error_Handler"] & ~1   # what it calls when the checksum is wrong
    mu.hook_add(u.UC_HOOK_CODE, lambda uc, *_: uc.emu_stop(), begin=stop, end=stop)
    back = 0x24000000   # it returns here, and the run ends
    mu.reg_write(r.UC_ARM_REG_SP, STACK)
    mu.reg_write(r.UC_ARM_REG_LR, back | 1)
    mu.emu_start(at["_ZN6memory10unpackCodeEv"] | 1, back, timeout=STUCK)
    if mu.reg_read(r.UC_ARM_REG_PC) != back:
        return b"", ran[0]
    return bytes(mu.mem_read(at["_spacked"], at["_epacked"] - at["_spacked"])), ran[0]


def check(elf):
    bad = reached(elf)
    for way in bad:
        print("FAIL an interrupt reaches packed code: " + " -> ".join(n[:60] for n in way))
    if bad:
        print("Move what it calls out of the files that firmware/platform/packed_code.ld names.")
        return 1
    if not importlib.util.find_spec("unicorn"):
        ci = "GITHUB_ACTIONS" in os.environ
        print("FAIL unicorn is not installed" if ci else "packed code: its unpacking is NOT CHECKED here, unicorn is not installed (CI's ARM job checks it)")
        return int(ci)
    got, ran = unpacked(elf)
    if got != code(elf):
        print("FAIL the firmware's unpacking (memory/PackedCode.cpp) does not give back the code the linker made")
        return 1
    print(f"packed code: no interrupt reaches it; {len(got)} B unpack to what the linker made, in about {ran // 3 / 1e6:.0f} M instructions")
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("elf")
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args()
    return check(a.elf) if a.check else pack(a.elf)


if __name__ == "__main__":
    sys.exit(main())
