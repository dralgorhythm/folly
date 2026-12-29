"""What the start-up only does with a card behind it: tools/boot_check.py runs this on the image it has started.

A driver of ST's gives up on a wrong clock before it touches a wire, and an emulator with plain memory for registers never sees that. So:
    clocks()  asks HAL_RCCEx_GetPeriphCLKFreq for every clock a driver we build asks for, and wants the frequency the board has
    card()    starts an SD card, saves a file on it and reads it back, with the image's own code; Card is the card's side of the wires
What no run here reaches is named: that needs the board.
"""
import glob, os, re, struct

import pack_image

PLATFORM = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "firmware", "platform")
HAL = os.path.join(PLATFORM, "Drivers", "STM32H7xx_HAL_Driver")
HZ = {"SDMMC": 240_000_000, "SPI123": 101_605_957}  # 8 MHz x 30 (board.cpp); 8 MHz x (25 + 3289 / 8192) / 2 (platform/Src/i2s.c)
NEVER = {"SPI6": "ST's I2S driver, for a codec on SPI6: ours is on SPI3"}
SD = 0x48022400  # SDMMC2
SAVED = bytes(i * 7 + (i >> 8) & 0xFF for i in range(9001))  # longer than a cluster, and not a whole number of blocks
NAME = b"0:/A song, with a long name.nmpj\0"
CLKCR, ARG, CMD, RESPCMD, RESP, DLEN, DCTRL, STA, ICR, MASK, FIFO, IDMABASE = (SD + o for o in (4, 8, 0xC, 0x10, 0x14, 0x28, 0x2C, 0x34, 0x38, 0x3C, 0x80, 0x58))
CMDREND, CMDSENT, DATAEND, RXFIFOHF, RXFIFOE = 1 << 6, 1 << 7, 1 << 8, 1 << 15, 1 << 19
HEAP = 0xC0800000  # SDRAM that nothing here uses
STACK, BACK = 0x20020000, 0x2407FFF0  # the end of DTCM; where a call here returns to, which holds nothing


class Core:
    """A second core on what the start-up left in memory. The first is a Cortex-M7, which runs nothing from SDRAM without a protection unit."""

    def __init__(self, elf, names, memory):
        import unicorn as u
        from unicorn import arm_const as r
        self.names, self.r, self.ran = names, r, set()
        self.due = lambda: False  # an interrupt waits
        self.uc = uc = u.Uc(u.UC_ARCH_ARM, u.UC_MODE_THUMB)
        uc.ctl_set_cpu_model(r.UC_CPU_ARM_MAX)
        uc.reg_write(r.UC_ARM_REG_C1_C0_2, uc.reg_read(r.UC_ARM_REG_C1_C0_2) | 0xF << 20)  # its float unit on
        uc.reg_write(r.UC_ARM_REG_FPEXC, 1 << 30)
        for at, held in memory:
            uc.mem_map(at, len(held))
            uc.mem_write(at, bytes(held))
        uc.mem_map(0xC0000000, 0x1000000)
        # the card's start is packed: here as the linker made it (tools/pack_image.py proves that the unpacking gives the same)
        uc.mem_write(names["_siitcm"], pack_image.content(elf))
        uc.hook_add(u.UC_HOOK_BLOCK, lambda _uc, at, *_: self.ran.add(at))
        tick = names["HAL_GetTick"] & ~1
        uc.hook_add(u.UC_HOOK_CODE, self.waits, begin=tick, end=tick + 1)

    def waits(self, *_):
        """Every wait of the drivers asks for the time: it passes, or the interrupt comes first."""
        if self.due():
            self.uc.emu_stop()
        else:
            self.write(self.names["uwTick"], self.read(self.names["uwTick"]) + 1)

    def read(self, at):
        return struct.unpack("<I", self.uc.mem_read(at, 4))[0]

    def write(self, at, v):
        self.uc.mem_write(at, struct.pack("<I", v & 0xFFFFFFFF))

    def call(self, name, *args):
        """The function's answer, None when it never comes back."""
        self.uc.reg_write(self.r.UC_ARM_REG_SP, STACK)
        return self.go(name, *args)

    def go(self, name, *args):
        r = self.r
        self.uc.reg_write(r.UC_ARM_REG_LR, BACK | 1)
        for i, v in enumerate(args):
            self.uc.reg_write(r.UC_ARM_REG_R0 + i, v)
        try:
            self.uc.emu_start(self.names[name] | 1, BACK, count=50_000_000)
            while self.uc.reg_read(r.UC_ARM_REG_PC) != BACK and self.due():
                was = self.uc.context_save()
                self.uc.reg_write(r.UC_ARM_REG_SP, self.uc.reg_read(r.UC_ARM_REG_SP) - 256 & ~7)
                if self.go("SDMMC2_IRQHandler") is None or self.due():
                    return None  # it stays asked for: the board would hang in it
                self.uc.context_restore(was)
                self.uc.emu_start(self.uc.reg_read(r.UC_ARM_REG_PC) | 1, BACK, count=50_000_000)
        except Exception as e:
            print(f"{name}: {e} at {self.uc.reg_read(r.UC_ARM_REG_PC):#x}")
        return self.uc.reg_read(r.UC_ARM_REG_R0) if self.uc.reg_read(r.UC_ARM_REG_PC) == BACK else None


def asked():
    """The clocks the drivers we build ask for: {name: file}."""
    found = {}
    for path in glob.glob(HAL + "/Src/*.c") + glob.glob(PLATFORM + "/Src/*.c"):
        if "hal_rcc" not in os.path.basename(path):
            for name in re.findall(r"HAL_RCCEx_GetPeriphCLKFreq\((\w+)\)", open(path, encoding="utf-8", errors="replace").read()):
                found[name.replace("RCC_PERIPHCLK_", "")] = os.path.basename(path)
    return found


def clocks(core):
    """What is wrong with the clocks, a line each."""
    header = open(HAL + "/Inc/stm32h7xx_hal_rcc_ex.h", encoding="utf-8", errors="replace").read()
    wrong = []
    for name, path in sorted(asked().items()):
        if name in NEVER:
            continue
        if name not in HZ:
            wrong.append(f"{path} asks for the clock of {name}: say in tools/boot_hardware.py what it is (HZ), or why it is never asked (NEVER)")
            continue
        which = int(re.search(rf"define RCC_PERIPHCLK_{name}\s+\(\(uint64_t\)\((0x\w+?)U\)\)", header).group(1), 16)
        got = core.call("HAL_RCCEx_GetPeriphCLKFreq", which, which >> 32)
        if got is None or abs(got - HZ[name]) > HZ[name] / 100_000:
            wrong.append(f"{path} asks for the clock of {name} and gets {'no answer' if got is None else f'{got:,} Hz'}, not {HZ[name]:,}: that hardware would not start")
    return wrong


class Card:
    """An SDHC card on SDMMC2, 512 MB with an empty FAT32 volume: answers each command, sends its registers through the FIFO and moves blocks by the
    driver's own DMA."""
    RCA = 0x1234

    def __init__(self, core):
        import unicorn as u
        uc = self.uc = core.uc
        self.read, self.write = core.read, core.write
        self.flags, self.fifo, self.app, self.slowest, self.wide, self.seen = 0, b"", False, 0, False, []
        core.due = lambda: self.flags & self.read(MASK) & DATAEND
        # 512 B a sector, 8 a cluster, two tables of 1,024 sectors behind the first 32, the root's folder in cluster 2
        first = b"\xEB\x58\x90MSDOS5.0" + struct.pack("<HBHBHHBHHHIIIHHIHH", 512, 8, 32, 2, 0, 0, 0xF8, 0, 63, 255, 0, 1 << 20, 1024, 0, 0, 2, 1, 6)
        first += bytes(12) + b"\x80\0\x29\0\0\0\0NO NAME    FAT32   "
        table = struct.pack("<III", 0x0FFFFFF8, 0x0FFFFFFF, 0x0FFFFFFF).ljust(512, b"\0")
        self.blocks = {0: first.ljust(510, b"\0") + b"\x55\xAA", 32: table, 32 + 1024: table}
        uc.hook_add(u.UC_HOOK_MEM_WRITE, self.told, begin=SD, end=SD + 0x3FF)
        uc.hook_add(u.UC_HOOK_MEM_READ, self.looked, begin=SD, end=SD + 0x3FF)

    def told(self, _uc, _access, at, _size, value, _):
        if at == ICR:
            self.flags &= ~value
        elif at == CMD and value >> 12 & 1:
            self.command(value & 0x3F, value >> 8 & 3, self.read(ARG))

    def looked(self, _uc, _access, at, _size, _value, _):
        if at == STA:
            sending = RXFIFOHF if len(self.fifo) >= 32 else 0
            self.write(STA, self.flags | sending | (0 if self.fifo else RXFIFOE))
        elif at == CMD:
            self.write(CMD, self.read(CMD) & ~(1 << 12))  # the start bit goes out when the command has
        elif FIFO <= at < FIFO + 0x40 and self.fifo:
            self.write(at, struct.unpack("<I", self.fifo[:4])[0])
            self.fifo = self.fifo[4:]
            self.flags |= 0 if self.fifo else DATAEND

    def command(self, n, answer, arg):
        app, self.app = self.app, n == 55
        self.seen.append(("ACMD" if app else "CMD") + str(n))
        if n == 0:
            self.slowest = self.read(CLKCR) & 0x3FF  # the clock's divider while the card says who it is
        words = {8: (arg,), 41: (0xC0FF8000,), 2: (0x03534453, 0x43313647, 0x80000000, 0), 3: (self.RCA << 16 | 0x500,),
                 9: (0x400E0032, 0x5B590000, 0x3B377F80, 0x0A404000)}.get(n, (0x920 if app or n == 55 else 0x900,))
        for i, word in enumerate(words):
            self.write(RESP + 4 * i, word)
        self.write(RESPCMD, n)
        self.flags |= CMDREND if answer else CMDSENT
        if app and n == 13:
            self.fifo = bytes(64)
        elif app and n == 51:
            self.fifo = bytes((2, 0x35, 0x80, 0, 0, 0, 0, 0))  # version 3, one wire and four
        elif app and n == 6:
            self.wide = arg == 2
        elif n in (17, 18, 24, 25):
            at, many = self.read(IDMABASE), self.read(DLEN) // 512
            for i in range(many):
                if n < 24:
                    self.uc.mem_write(at + 512 * i, self.blocks.get(arg + i, bytes(512)))
                else:
                    self.blocks[arg + i] = bytes(self.uc.mem_read(at + 512 * i, 512))
            self.flags |= DATAEND


def card(core):
    """What is wrong with the card's start, a file saved on it and the same file read back, a line each."""
    sd, names, call = Card(core), core.names, core.call
    # as board/Card.cpp's start() sets it: four wires, flow control, 24 MHz
    for i, word in enumerate((SD, 0, 0, 1 << 14, 1 << 17, 5)):
        core.write(names["hsd2"] + 4 * i, word)
    call("MX_FATFS_Init")
    path = names["SDPath"]
    volume = call("f_mount", names["SDFatFS"], path, 1)
    error = f"the driver's error {call('BSP_SD_GetError') or 0:#x}"
    if not sd.wide:
        return [f"the card does not start: the driver stops after {len(sd.seen)} commands ({' '.join(sd.seen[-3:]) or 'it never spoke to the card'}), {error}"]
    wrong = []
    slow, fast = (HZ["SDMMC"] // (2 * (d or 0.5)) for d in (sd.slowest, core.read(CLKCR) & 0x3FF))
    if slow > 400_000 or fast != 24_000_000:
        wrong.append(f"the card's clock is {slow:,.0f} Hz at its start (400,000 at most) and {fast:,.0f} after it (24,000,000)")
    if core.read(CLKCR) >> 14 & 3 != 1:
        wrong.append("the card's four wires are not used")
    if volume != 0:
        return wrong + [f"the card's volume is not read: f_mount says {volume}, {error}"]
    # a file, its bytes and the count of them, in SDRAM as Card.cpp's are, and once in RAM_D1, where the card's DMA goes straight to
    for room, how in ((HEAP, "through the scratch block"), (names["dmaBuffers"], "straight")):
        file, name, count = HEAP + 0x8000, HEAP + 0x9000, HEAP + 0x9100
        core.uc.mem_write(name, NAME)
        core.uc.mem_write(room, SAVED)
        steps = [("f_open", file, name, 0x0A), ("f_write", file, room, len(SAVED), count), ("f_close", file),  # FA_CREATE_ALWAYS | FA_WRITE
                 ("f_open", file, name, 0x01), ("f_read", file, room, len(SAVED), count), ("f_close", file)]
        for i, (step, *args) in enumerate(steps):
            if i == 3:
                core.uc.mem_write(room, bytes(len(SAVED)))
            said = call(step, *args)
            if said != 0:
                wrong.append(f"a file saved {how}: {step} says {said}, the driver's error {call('BSP_SD_GetError') or 0:#x}")
                break
        else:
            if bytes(core.uc.mem_read(room, len(SAVED))) != SAVED or SAVED[:512] not in sd.blocks.values():
                wrong.append(f"a file saved {how} does not come back as it was")
    return wrong


def check(elf, names, memory, ran):
    """([what is wrong], [the drivers' functions in the image that neither the start-up, which ran `ran`, nor this ran])"""
    core = Core(elf, names, memory)
    wrong = clocks(core) + card(core)
    ran = ran | core.ran
    return wrong, sorted(n for n, at in names.items() if re.match(r"(HAL|LL|BSP|SDMMC|DelayBlock)_\w+$", n) and at & ~1 not in ran)
