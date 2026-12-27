# Drumboy Pro hardware: facts, rules, measuring

What the board is and what our own cards measured. The rules that bind a change to `firmware/` are the **Hard Hardware Contract**; how to measure is the **playbook**.

Sources: `[DS]` [datasheet](https://st.com/resource/en/datasheet/stm32h725ig.pdf), `[AN]` [AN4891](https://www.st.com/resource/en/application_note/dm00306681-stm32h72x-stm32h73x-and-singlecore-stm32h74x75x-system-architecture-and-performance-stmicroelectronics.pdf), `[ES]` [errata ES0491](https://www.st.com.cn/resource/en/errata_sheet/es0491-stm32h72xx73xx-device-errata-stmicroelectronics.pdf), `[stock]`
[Randomwaves' sources](https://raw.githubusercontent.com/Randomwaves/Drumboy-Pro/main/README.md), `[PCB]` its KiCad nets. **UNVERIFIED** means that nobody has
measured it here: settle it on the board before it decides anything.

## The board

| Block | Verified fact | Source |
|---|---|---|
| MCU | STM32H723ZGT6 LQFP-144, LDO supply (`PWR_LDO_SUPPLY`, VOS0), 2× 2.2 µF VCAP, 8 MHz ABM7 HSE, CSS on | [stock main.cpp](https://raw.githubusercontent.com/Randomwaves/Drumboy-Pro/main/02%20Software/Drumboy-Pro-App-H723/Core/Src/main.cpp), PCB nets |
| Clocks | PLL1 550 MHz (N=68, FRACN 6144), 520 in our builds; at 550 AHB 275 and APB1-4 137.5; PLL2 240 MHz → FMC (`RCC_FMCCLKSOURCE_PLL2`) and SDMMC; PLL3P 101.606 MHz → SPI123 | `firmware/src/board.cpp`; but for the 520 as in stock |
| SDRAM | IC1 value **IS42S16800J-7TL** (footprint/symbol *named* IS42S16400J); 4 banks × 4096 rows × 512 cols × 16 bit = 16 MB | schematic; [ISSI DS p.1-8](https://www.riyao-tw.com/datasheets/is42s16800j.pdf) |
| LCD | 51-pin Hirose FH26W FPC; D0-15 = PB0-15, CS PD2, RD PD3, WR PD4, RS PD5, RESET PG13; IM straps = 16-bit 8080; **no TE/FMARK net reaches the MCU** (only PA2, PA3, PC8 are unconnected MCU pins); backlight = MP3302 boost enabled by GPIO PG14 | PCB nets, [wiki](https://www.randomwaves.io/drumboy-pro/drumboy-pro-wiki.html) |
| Codec | SGTL5000 (32-QFN); **SYS_MCLK = PC7 I2S3_MCK via 100 Ω** (no codec crystal); VDDIO = VDDA = 3.3 V, VDDD = external 1.8 V LDO; CPFILT and MIC_BIAS unconnected; address 0x0A | PCB nets |
| I2C3 | SCL PA8 / SDA PC9, 10 kΩ external pull-ups; U1 0x25 (INT→PD11), U2 0x20 (→PA0), U3 0x21 (→PA1), SGTL5000 | PCB nets |
| I2C4 | SCL PD12 / SDA PD13, 10 kΩ pull-ups; U4-U6 at 0x22-0x24 (LEDs); **their INT pins reach no MCU pin** | PCB nets |
| Encoders | PEC12R-4017F-N0024 ×8; A = PE2, PE3, PE4, PE5, PG6, PG7, PF8, PF9; B = PE6, PA5, PA6, PA7, PG2, PG3, PC14, PC15; 10 kΩ pull-up + 10 kΩ series + 10 nF ⇒ τ ≈ 100 µs (verified on encoder 0 only) | PCB nets, `.ioc` |
| SD | SDMMC2 CK PD6, CMD PD7, D0-3 PG9-12, 47 kΩ data pull-ups, detect PC13 | PCB nets |
| Misc | USB-C is **power only** (its data pins PA11, PA12 serve sync out); MIDI in PA9 (USART1 half-duplex), out PC6 (USART6); status LEDs LED0-2 on PC1, PC2_C, PC3_C | PCB nets |
| Sync | Jacks straight to the MCU, no part between. Out (J5): tip PA10 pulse, ring PA12, sleeve PA11, both held low: a mono plug joins them (`tests/lint/sync_gate.sh`; stock raises PA12 as a gate in its MODE-B). In (J4): tip PA15, ring PF6, sleeve PF7 held low. Out is 3.3 V (VDD). In takes 4 V: PA15 is FT and PF6 FT_ha, 5 V only with the internal pulls off AND the power on (off, VDD + 4.0 V is 4 V). The pull-downs stay: an open jack would float, and mains hum at 50 Hz is 24 pulses a beat at 125 BPM | PCB nets, DS13313 rev 2, Table 9 and pin table (the PDF is in the maker's repository) |
| MIDI | TRS type A. In (J6): tip and ring through 220 Ω to an opto-isolator (H11L1) with a diode against a reversed plug (type B: no notes, no harm). Out (J7): tip PC6 through 47 Ω, ring 3.3 V through 47 Ω, sleeve ground. A mono plug in OUT puts 3.3 V over one 47 Ω 0603 part: 70 mA, 0.23 W, over what that size usually takes, and no firmware can stop it | PCB nets |

## Core, clock and memory

- **520 MHz, not 550.** Over 520 the option bit CPUFREQ_BOOST must be set, and it turns the TCMs' ECC off `[AN §2.5.2]`. Our board reads `cpufreq_boost=0`, and the
  stock firmware runs it at 550 all the same. 520 costs about 5% of the load. To go back, program the option byte once,
  with the SWD probe at hand: an interrupted write is recovered over SWD, not by the card.
- **Memory split** 64 KB ITCM / 320 KB AXI, the default of TCM_AXI_SHARED. Another split on some unit would move `.bss` into ITCM: NEMDIAG and the mailbox report the option bytes.
- **Clocks inside:** TCMs run at core clock, AXI and SRAM1-4 at the bus clock. Who reaches what: rule 5.
- **Caches:** 32 KB instructions, 2-way; 32 KB data, 4-way; 32-byte lines. Flash is 3 WS.
- **FPU:** a dependent chain of VFMA takes about 3 cycles each, independent ones 1 ([measured by others](https://community.arm.com/support-forums/f/architectures-and-processors-forum/9930/cortex-m7-vfma-usage)):
  run voices beside each other, not one long sum. An interrupt handler takes its FP mode from FPDSCR, so flush-to-zero is set there as well as in FPSCR.

## SDRAM

- 16 MB on 16 bits at 120 MHz. Every timing field meets the -7 grade ([ISSI](https://www.riyao-tw.com/datasheets/is42s16800j.pdf)). But ST characterises SDCLK to 95 MHz
  ([an ST answer](https://community.st.com/t5/stm32-mcus-products/stm32h723-sdram-clock/td-p/681455)): 120 is the stock firmware's choice. On our board all 16 MB
  read without an error, warm, under six read settings (`DBOY_SDRAM_TEST`); not tried from cold or at 60 °C. 80 MHz is the way back, for a third of the bandwidth.
- **A line of 32 bytes costs 92 core cycles when it follows the last one and 130 when its row is another** (measured, dependent reads at 520 MHz). Bandwidth is plentiful (240 MB/s at most; 16 stereo voices two octaves up take 23);
  waiting for lines inside the audio interrupt is the cost.
- A row is 1 KB, and each bank a 4 MB quarter (derived, **UNVERIFIED**).

## Display

- **The controller is not known.** An NT35510's memory ends at 480×864 and this panel is 540×960, so it is probably a sibling (NT35516 or 17). It answers `da=00 db=80 dc=00`, which names none we know.
  Use no hardware scroll, partial mode or frame rate registers. It has no fill or blit, and no TE line reaches the MCU: do not design for vsync.
- **A pixel is three GPIO stores, about 65 ns** (36 cycles at 550 MHz; from [a store rate measured on a Nucleo](https://metebalci.com/blog/stm32h7-gpio-toggling/)), two when it repeats the one before:

| | Pixels | At 3 stores |
|---|---|---|
| Whole screen | 518,400 | 34 ms |
| A page turn, 458 tiles | 293,120 | 19 ms |
| A busy frame, 60 tiles | 38,400 | 2.5 ms |
| One tile of 32×20 | 640 | 42 us |

  That is bus time: divide by the share of the CPU the audio leaves. On the board a frame of 35 tiles took 4.0 ms to draw and 1.9 ms to send.
- **Nothing takes it off the CPU's hands.** PD4 (WR) has no timer output, so DMA would need three streams, be slower, and move the strip out of DTCM. The data lines are not the FMC's. Unrolling the loop
  gives nothing: the store path is the limit. A framebuffer neither fits nor helps.

## Audio

- SPI3 is an I2S master, 32-bit frames, MCLK on PC7. PLL3 gives **44,099.81 Hz** (-4.4 ppm). TX is DMA1 stream 3, RX stream 2.
- **32 frames a block (0.73 ms).** A block's own overhead is about 0.1% (estimate), so bigger blocks buy nothing and cost latency.
- **One block is made ahead** (`DBOY_AUDIO_AHEAD`), so a heavy one borrows from the light one after it. The price is 0.73 ms more from a key to its sound. MIDI and sync leave when their block plays, not when it is made (`audio/BlockAhead.h`).
- An error on the transfer stops it; the firmware starts it again (`board/Recovery.h`) from the main loop.
- **SGTL5000** ([datasheet](https://pjrc.com/teensy/SGTL5000.pdf)): asks for MCLK before any I2C, and about 400 ms for the reference to rise before the outputs open. We write its registers before MCLK
  runs, as the stock firmware does, and they read back as written (`codec_readback=0`). `DBOY_CODEC_SETTLE` waits for the reference. LINEOUT
  has no zero-cross detector: ramp it.

## I2C, knobs, card

- **I2C** runs at about 355 to 390 kHz on both buses. I2C3 can't go faster: the codec ends at 400 kHz, and the keypads' chips need 4.5 V for more. Keep its kernel clock on PCLK: HSI would put the
  ratio inside the range that stalls `[ES §2.18.4]`. A keypad read takes about 127 us and the lamps 300 us, both by polling in the main loop. The recovery (`board/Recovery.h`) ends every transfer in time and frees a bus a chip holds low.
- **Knobs:** no detents, 24 pulses a turn ([PEC12R](https://web.engr.oregonstate.edu/~traylor/ece473/pdfs/PEC12R_datasheet.pdf)). TIM7 samples both lines of all eight at 4 kHz, below the audio (`board/Knob.h`); EXTI can't: seven of the eight B pins share a line that is already used.
- **Card:** SDMMC2 at 24 MHz (`DBOY_SD_CLKDIV=5`, with flow control; stock 3.75). High Speed would need a command (CMD6), and more than 40 MHz another clock source, because PLL2R also clocks the FMC.
  Its DMA reaches AXI, SRAM1/2, SRAM4 and FMC, not the TCMs; `sd_diskio.c` lets it into AXI only and copies the rest. How long we wait for a card: `docs/STORAGE.md`.

## Hard Hardware Contract

These rules bind every change to `firmware/`. Comments cite them by number.

1. **Clock.** Core is 520 MHz (`DBOY_CPU_520`). Never change PLL2R (240 MHz, `firmware/src/board.cpp`) without re-deriving SDCLK, the refresh count and SDMMC_CK together. Never move I2C kernel clocks to a source that puts APB:kernel in 1.5-3 (ES0491 §2.18.4).
2. **Audio budget.** 11,791 cycles a frame at 520 MHz and 44.1 kHz; a block is 377,324. What must hold is `late_blocks` 0 and the loads in the limits table of `docs/BOARD_TESTING.md`; a new feature is judged by the mean it adds (`docs/PERFORMANCE.md`). Measure with `audioEngine.stats` or the mailbox's `loadMaxPct10` (1000 = a full block).
3. **Nothing blocks, allocates or waits in the render path.** No `HAL_Delay`, no `HAL_*` blocking I/O, no `new`/`malloc` (SDRAM heap is a bump allocator; `delete` is a no-op), no FatFs, I2C, LCD or SD from any ISR.
4. **Placement uses the existing mechanisms only.** Code that misses the I-cache goes to ITCM via `tools/board_cost.py --itcm`; `section(".itcm")` by hand is for hot code that is no DSP. Hot small data: `__attribute__((section(".dtcm_bss")))`. Bulk streamed data: SDRAM. DMA buffers: AXI (the MPU's non-cacheable region, or 32-byte-aligned with cache maintenance), `.RAM_D2` (clocks enabled first) or `.RAM_D3`.
5. **DMA reach is law** (AN4891 §2.3-2.4). DMA1/2 and SDMMC2's IDMA reach AXI, SRAM1/2, SRAM4 and FMC, never DTCM or ITCM; BDMA reaches only `.RAM_D3` (SRAM4, 16 KB); only the CPU and MDMA reach the TCMs. Never point a DMA at a stack local (the stack is in DTCM).
6. **Cache coherency.** The D-cache is on. A buffer a DMA touches in cacheable memory is 32-byte aligned with a length multiple of 32: `memory::cleanBeforeDma` before the DMA reads, clean and invalidate before arming a DMA write, `memory::invalidateAfterDma` after it (it stops in `Error_Handler` when unaligned). Never whole-cache maintenance in an ISR.
7. **MPU** (the map: `memory/Mpu.h`). The SDRAM stays Normal, **non-shareable, write-back write-allocate** (shareable means uncached). Keep regions 0 and 3: the core may speculate into addresses that fault (ES0491 §2.1.1). ITCM starts at 0x100 so that a null call traps. Builds with the cache off are for debugging only: they may not rely on unaligned or packed access to the SDRAM (ES0491 §2.7.3).
   The end of the SDRAM is read-only and holds what was unpacked at start-up (`memory/Packed.h`): texts, tables, and code that only the main loop runs. No interrupt may reach it (`tools/pack_image.py` checks). The code for ITCM and the internal RAMs (`d1_code.ld`, `d1_more.ld`, `d2_code.ld`, `d3_code.ld`) and `.tables` come through there too: nothing may call or read them before `memory::unpack()`.
8. **SDRAM access pattern.** Read sample data sequentially. The render never reads SDRAM at random per sample when a copy at the block's start can do it, and never runs code from there (measured: 9 to 18 points more at a song's peak). Long-lived engine state touched per sample goes in DTCM.
9. **Float discipline.** `Real` is float (`NEMESIS_DSP_FLOAT`). No new per-sample `double`, no global `-ffast-math`; changed bits need goldens made again or with a tolerance. Flush-to-zero must hold inside interrupts: FPSCR *and* FPDSCR.
10. **Optimisation.** Release is `-O2`, with `-Os` on most files (`firmware/CMakeLists.txt`). Global `-O3` overflows both the ITCM list and flash. Change the level per function or per file, and state the delta. The floors: `docs/LEDGER.md`.
11. **NVIC** (PRIORITYGROUP_2). Level 0: the audio transfer (DMA1_Stream2 HT/TC), which only hands over a finished block, and SDMMC2. Level 1: MIDI, keys and knobs. Level 2: the render, on SWPMI1's line (`audio/AudioEngine.cpp`). A new interrupt goes below the render, at level 3. Nothing more is added at levels 0 to 2 except integer-only timestamp handlers under 50 cycles. What the main loop does with the audio held (`app::AudioHold`, PRIMASK) is short, and `tools/pack_image.py` limits how much of it runs from SDRAM.
12. **Shared data.** ISR↔main and ISR↔ISR exchange only through SPSC rings with one writer per index, 32-bit aligned indices, DMB between payload and publish (as `midi::SpscQueue`). Multi-word main→audio state uses a double buffer, a seqlock or a short `AudioHold`, never a lock.
13. **LCD.** Only the main loop drives it. No ISR may write GPIOB (all 16 pins are LCD data) or PD2-PD5. Send dirty tiles only, and read `Lcd::lastPresentUs` and `tilesSent` for every UI change. The strip stays in DTCM.
14. **I2C.** I2C3 carries the codec: at most 400 kHz, never FM+. Never from an ISR. No new `HAL_MAX_DELAY`: every transfer has a bounded timeout and a recovery that can free a chip holding SDA (9 SCL + STOP).
15. **SGTL5000.** Keep the stock order at start-up until `DBOY_CODEC_SETTLE` has passed on a card. Ramp LINE_OUT_VOL and ADC gain. Keep the DAP off: the browser has none.
16. **SD.** FatFs is main-loop only. Direct IDMA only to 32-byte-aligned AXI buffers. A change of the SD clock ships with a `DbgSoak` result and a decision on flow control.
17. **Verification.** `docs/WORKFLOW.md`, and for a performance change a DWT number from the board before and after (`tools/board_bench.py` / mailbox). Say what the change costs in flash.

## Performance audit and profiling playbook

Steps marked **(board)** need the SWD probe; the mailbox (`board/DebugHook.h`) and `tools/board_script.py` carry them. What a card alone can show: `docs/BOARD_TESTING.md`.

1. **The build.** `tools/arm_check.py` prints what each region and kernel uses and what is left of the stack.
2. **Doubles.** `tools/fp_profile.py firmware/build/dboy_cathode.elf` ranks what the audio interrupt reaches by F64 instructions and maths calls. The sampler's place in its sample needs them; per-sample `Real` maths in F64 is a bug.
3. **The state at start (board).** `boot` in `tools/board_script.py`: CPUFREQ_BOOST, the TCM split, and FZ|DN inside the audio interrupt.
4. **Memory latency (board).** From ITCM with interrupts masked, time chains of 1,000 dependent reads in each memory with CYCCNT, and VDIV, VSQRT, VFMA in F32 and F64. SDRAM is measured (above). AXI memory, flash and the arithmetic are not: the model's figures for those are fitted.
5. **SDRAM.** `DBOY_SDRAM_TEST` tests all 16 MB under six read settings at start-up, no probe needed. Owed: cold, and at about 60 °C. Pass: no error, with a setting to spare.
6. **Into the interrupt (board).** CYCCNT at `DMA1_Stream2_IRQHandler`, and at `onBlock`'s start and end. Pass: within about 1 us; a long tail names an interrupt on the same level.
7. **Load (board).** `tools/board_bench.py` over the presets with the governor off, and the demo with `--play`: `late_blocks` 0 and the loads in `docs/BOARD_TESTING.md`'s limits table.
8. **Where the cycles go (board).** `tools/board_profile.py OUT.json --play`: the share of samples per function. Without the probe: `tools/board_cost.py --why`.
9. **Samples from SDRAM (board).** CYCCNT round the sampler's voice loop, with a count of lines crossed, before and after a change there.
10. **The screen (board).** Logic analyser on PD4 (WR), PD2 (CS) and PB0 during the start-up picture and a page turn, beside `Lcd::lastPresentUs`, `presentUs` and `tilesSent`. Pass: about 65 ns a pixel, or the difference explained.
11. **The main loop.** `keep_pass_ms_max` and `play_keep_pass_ms_max` in NEMDIAG.TXT: the longest pass with a piece of a keep in it, stopped and playing. Pass: at most 40 and 30 ms outside an export. A pass in which a song was read or landed while another played is `song_pass_ms_max`'s. `play_keep_piece_ms_max` is the longest single piece of a keep while playing and its step (`Card::keepStep`): near the pass's own figure with step 5, 6 or 7, the card itself paused. `preset_index_ms` is the preset index, written once after the library on the card changed, and not in those two.
12. **The card and the buses.** `NEMSOAK.TXT` while a song plays; `DBOY_RECOVERY_DRILL` builds cause the bus and audio faults. Pass: no CRC error, no overrun, and the panel comes back.

## Audit backlog

Open: the staged options in `docs/board_checks/`, and the SDRAM from cold.

Looked at and not built, so that nobody does it again:

- **`-O3`** on every audio file: 2.8 to 3.4% off the worst blocks (emulator) for 134 KB of flash. No single file reaches 2%.
- **Samples staged in DTCM.** Copying with the CPU meets the same cache misses, only earlier; by MDMA a block ahead it would save an estimated 1%.
- **PLATE's long lines copied to DTCM by the MDMA, a block ahead.** Built and measured: 0.2 points of the average load, less than a new layout alone moves, for 2.4 KB of DTCM.
- **Samples in their own SDRAM bank:** 2 MB of their memory for at most 2% of a block.
- **Audio alone on its interrupt level:** no difference on the board (`load_max` 85.5% against 85.4% while the card was read).
- **Merged windows on the screen:** a window costs 17 bus writes, about 3% of the send time.
- **Timestamps for MIDI and sync:** at most one block, 0.73 ms, where a note-on takes 0.96 ms on the wire.
- **An I2C queue run by interrupts:** nothing left for it to fix.
- **`-Werror=double-promotion`:** some `double` is meant; read the per-sample F64 with `tools/fp_profile.py`.
- **Fast seek on the card:** samples are read front to back.
