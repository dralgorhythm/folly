# Drumboy Pro hardware: facts, rules, measuring

What the board is, from the stock V1.10 sources and schematic, the chips' datasheets and errata, and what our own cards measured. The rules that bind a
change to `firmware/` are the **Hard Hardware Contract**; how to measure is the **playbook**. The audit of 2026-12-17 this grew from, with its comparison
against an outside report and its list of proposals, is in git at `33d15ff8`.

Sources: `[DS]` [datasheet](https://st.com/resource/en/datasheet/stm32h725ig.pdf), `[AN]` [AN4891](https://www.st.com/resource/en/application_note/dm00306681-stm32h72x-stm32h73x-and-singlecore-stm32h74x75x-system-architecture-and-performance-stmicroelectronics.pdf), `[ES]` [errata ES0491](https://www.st.com.cn/resource/en/errata_sheet/es0491-stm32h72xx73xx-device-errata-stmicroelectronics.pdf), `[stock]`
[Randomwaves' sources](https://raw.githubusercontent.com/Randomwaves/Drumboy-Pro/main/README.md), `[PCB]` its KiCad nets. **UNVERIFIED** means that nobody has
measured it here: settle it on the board before it decides anything. RM0468 and the electrical tables of DS13313 could not be fetched.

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
| MIDI | TRS type A. In (J6): tip and ring through 220 Ω to an opto-isolator (H11L1) with a diode against a reversed plug (type B: no notes, no harm). Out (J7): tip PC6 through 47 Ω, ring 3.3 V through 47 Ω, sleeve ground. A mono plug in OUT puts 3.3 V over one 47 Ω 0603 part: 70 mA, 0.23 W, over what that size usually takes; the pins are not in it, and no firmware can stop it | PCB nets |

## Core, clock and memory

- **520 MHz, not 550.** Over 520 the option bit CPUFREQ_BOOST must be set, and it turns the TCMs' ECC off `[AN §2.5.2]`. Our board reads `cpufreq_boost=0`, and the
  stock firmware runs it at 550 all the same. 520 costs 5.5% of the cycles; on the board `load_max` rose by 5% (K0). To go back, program the option byte once,
  with the SWD probe at hand: an interrupted write is recovered over SWD, not by the card.
- **Memory split** 64 KB ITCM / 320 KB AXI, the default of TCM_AXI_SHARED. Another split on some unit would move `.bss` into ITCM: NEMDIAG and the mailbox report the option bytes.
- **Who reaches what** `[AN §2.3-2.4]`: only the CPU and MDMA reach the TCMs. DMA1/2 and SDMMC2 reach AXI, FMC and D3; BDMA reaches SRAM4 only. TCMs run at core clock, AXI and SRAM1-4 at the bus clock.
- **Caches:** 32 KB instructions, 2-way; 32 KB data, 4-way; 32-byte lines. Both on. Flash is 3 WS.
- **MPU** (`memory/Mpu.h`): a no-access background from 0x60000000 to 0xDFFFFFFF, the external memories' range, because the core may speculate into addresses that fault `[ES §2.1.1]`; the I2S block and SRAM4 not cached;
  the SDRAM Normal, non-shareable, write-back with write-allocate (shareable would mean uncached). FMC unaligned reads are unsupported `[ES §2.7.3]`; with the cache on there are none.
- **FPU:** a dependent chain of VFMA takes about 3 cycles each, independent ones 1 ([measured by others](https://community.arm.com/support-forums/f/architectures-and-processors-forum/9930/cortex-m7-vfma-usage)):
  run voices beside each other, not one long sum. An interrupt handler takes its FP mode from FPDSCR, so flush-to-zero is set there as well as in FPSCR (#79).

## SDRAM

- 16 MB on 16 bits at 120 MHz. Every timing field meets the -7 grade ([ISSI](https://www.riyao-tw.com/datasheets/is42s16800j.pdf)). But ST characterises SDCLK to 95 MHz
  ([an ST answer](https://community.st.com/t5/stm32-mcus-products/stm32h723-sdram-clock/td-p/681455)): 120 is the stock firmware's choice. On our board all 16 MB
  read without an error under six read settings (`DBOY_SDRAM_TEST`, K9); not tried from cold (#71). 80 MHz is the way back, for a third of the bandwidth.
- **A line of 32 bytes costs 92 core cycles when it follows the last one and 130 when its row is another** (K9, dependent reads at 520 MHz, two pipe stages; 88 and 126 with one or none). `tools/board_cost.py` counts 130 for each, which
  is within about 7% of the songs' mix. Bandwidth is plentiful (240 MB/s at most; 16 stereo voices two octaves up take 23);
  waiting for lines inside the audio interrupt is the cost.
- A row is 1 KB, and each bank a 4 MB quarter (derived, **UNVERIFIED**).

## Display

- **The controller is not known.** An NT35510's memory ends at 480×864 and this panel is 540×960, so it is probably a sibling (NT35516 or 17). It answers `da=00 db=80 dc=00` (`DBOY_LCD_ID`, K9), which names none we know (#75).
  Until then use no hardware scroll, partial mode or frame rate registers. It has no fill or blit, and no TE line reaches the MCU, so nothing can be synchronised with it.
- **A pixel is three GPIO stores, about 65 ns** (36 cycles at 550 MHz; from [a store rate measured on a Nucleo](https://metebalci.com/blog/stm32h7-gpio-toggling/)), two when it repeats the one before (#82):

| | Pixels | At 3 stores |
|---|---|---|
| Whole screen | 518,400 | 34 ms |
| A page turn, 458 tiles | 293,120 | 19 ms |
| A busy frame, 60 tiles | 38,400 | 2.5 ms |
| One tile of 32×20 | 640 | 42 us |

  On the board a frame of 35 tiles took 4.0 ms to draw and 1.9 ms to send (K7R). That is bus time: divide by the share of the CPU the audio leaves.
- **Nothing takes it off the CPU's hands.** PD4 (WR) has no timer output, so DMA would need three streams, be slower, and move the strip out of DTCM. The data lines are not the FMC's. Unrolling the loop
  gives nothing: the store path is the limit. A framebuffer neither fits nor helps.

## Audio

- SPI3 is an I2S master, 32-bit frames, MCLK on PC7. PLL3 gives **44,099.81 Hz** (-4.4 ppm). TX is DMA1 stream 3, RX stream 2; the RX stream's half and full interrupts render.
- **32 frames a block (0.73 ms).** What a block costs by itself is about 0.1% (estimate), so bigger blocks buy nothing and cost latency.
- **One block is made ahead** (`DBOY_AUDIO_AHEAD`), so a heavy one borrows from the light one after it. The price is 0.73 ms more from a key to its sound. On K11 it took the
  worst part from 1,925 late blocks to 0. MIDI and sync leave when their block plays, not when it is made (`audio/BlockAhead.h`).
- An error on the transfer stops it; the firmware starts it again (`board/Recovery.h`) from the main loop.
- **SGTL5000** ([datasheet](https://pjrc.com/teensy/SGTL5000.pdf)): asks for MCLK before any I2C, and about 400 ms for the reference to rise before the outputs open. We write its registers before MCLK
  runs, as the stock firmware does: on every card the registers read back as written (`codec_readback=0`). `DBOY_CODEC_SETTLE` waits for the reference (#73). LINEOUT
  has no zero-cross detector: ramp it. Its own DSP stays off, since the browser has none.
- **Interrupts** (PRIORITYGROUP_2, from stock): the audio shares level 0 with SDMMC2 alone, and neither can interrupt the other. Audio alone on its level measured no difference
  (K0, card being read: `load_max` 85.5% against 85.4%), so it stays so. That interrupt only hands over a finished block (`DBOY_AUDIO_AHEAD`, on since K11); the render has a line of its own at
  level 2, with MIDI, keys and knobs between them at 1 (`audio/AudioEngine.cpp`).

## I2C, knobs, card

- **I2C** runs at about 355 to 390 kHz on both buses. I2C3 can't go faster: the codec ends at 400 kHz, and the keypads' chips need 4.5 V for more. Keep its kernel clock on PCLK: HSI would put the
  ratio inside the range that stalls `[ES §2.18.4]`. A keypad read takes about 127 us and the lamps 300 us, both by polling in the main loop. The recovery (`board/Recovery.h`) ends every transfer in time and frees a bus a chip holds low.
- **Knobs:** no detents, 24 pulses a turn ([PEC12R](https://web.engr.oregonstate.edu/~traylor/ece473/pdfs/PEC12R_datasheet.pdf)). TIM7 samples both lines of all eight at 4 kHz, below the audio (`board/Knob.h`); EXTI can't: seven of the eight B pins share a line that is already used.
- **Card:** SDMMC2 at 24 MHz (`DBOY_SD_CLKDIV=5`, with flow control, since K7; stock 3.75). High Speed would need a command (CMD6), and more than 40 MHz another clock source, because PLL2R also clocks the FMC.
  Its DMA reaches AXI, SRAM1/2, SRAM4 and FMC, not the TCMs; `sd_diskio.c` lets it into AXI only and copies the rest. How long we wait for a card: `docs/STORAGE.md`.

## Hard Hardware Contract: rules for coding agents

These rules bind every change to `firmware/`.

1. **Clock.** Core is 520 MHz by default (`DBOY_CPU_520`; 550 needs the CPUFREQ_BOOST option bit, clear on our board), VOS0/LDO; at 550 HCLK 275, PCLK 137.5, FMC and SDMMC share PLL2R 240 MHz (`firmware/src/board.cpp`). Never change PLL2R without re-deriving SDCLK, the refresh count and SDMMC_CK together. Never move I2C kernel clocks to a source that puts APB:kernel in 1.5-3 (ES0491 §2.18.4). Boot reads FLASH_OPTSR for CPUFREQ_BOOST and TCM_AXI_SHARED and reports them via the DebugHook mailbox (#78).
2. **Audio budget.** 11,791 cycles/frame at 520 MHz and 44.1 kHz; a block is 377,324. Sound is made one block ahead, so what must hold is `late_blocks` 0 and the loads in the limits table of `docs/BOARD_TESTING.md`; a new feature is judged by the mean it adds (`docs/PERFORMANCE.md`). Measure with `audioEngine.stats` / mailbox `loadMaxPct10` (1000 = a full block). A perf change with no number does not merge.
3. **Nothing blocks, allocates or waits in the render path.** No `HAL_Delay`, no `HAL_*` blocking I/O, no `new`/`malloc` (SDRAM heap is a bump allocator; `delete` is a no-op), no FatFs, I2C, LCD or SD from any ISR.
4. **Placement uses the existing mechanisms only.** Code that misses the I-cache goes to ITCM via `tools/board_cost.py --itcm`, never by hand-tagging beyond `section(".itcm")` for non-DSP hot code; hot small data via `__attribute__((section(".dtcm_bss")))`; bulk streamed data in SDRAM; DMA buffers in AXI (MPU-NC region or 32-byte-aligned with cache maintenance), `.RAM_D2` (clocks enabled first) or `.RAM_D3`. ITCM budget: `gen_itcm.py --budget`.
5. **DMA reach is law.** DMA1/2 and SDMMC2 IDMA cannot read or write DTCM/ITCM; BDMA reaches only `.RAM_D3` (SRAM4, 16 KB); only MDMA reaches TCM (AN4891 §2.3-2.4). Never point a DMA at a stack local (the stack is in DTCM).
6. **Cache coherency.** D-cache is ON (`memory/Mpu.cpp`). Any buffer a DMA touches in cacheable memory must be 32-byte aligned with a length multiple of 32; use `memory::cleanBeforeDma` before DMA reads, clean+invalidate before arming DMA writes, invalidate after. Never whole-cache maintenance in an ISR. `memory::invalidateAfterDma` requires a 32-byte-aligned pointer and length and stops in `Error_Handler` otherwise (#80).
7. **MPU.** SDRAM stays Normal, **non-shareable, WBWA** (shareable ⇒ uncached). Keep region 3 guard. The end of the SDRAM is read-only: texts and tables unpacked at start-up, and the code only the main loop runs, the only SDRAM that runs. The code for ITCM, the tables of `.tables` and the code of `d1_code.ld`, `d1_more.ld`, `d2_code.ld` and `d3_code.ld` are unpacked there too, and copied to ITCM and the internal RAMs, so nothing may call or read them before `memory::unpack()`. Where they were unpacked is the heap's afterwards, in whole steps of 16 KB (`memory::packedGiven()`). No interrupt may reach its code or tables (`memory/Packed.h`; checked by `tools/pack_image.py`). Region 0 is a no-access background per ES0491 §2.1.1, and ITCM starts at 0x100 so a null call traps (#80). Cache-off builds are debug-only: no unaligned/packed SDRAM access may be relied on (ES0491 §2.7.3).
8. **SDRAM access pattern.** Read sample data sequentially; never let the render ISR random-walk SDRAM per sample when a block-start staging copy can do it. Put new long-lived engine state in DTCM if it is touched per sample. Nor may it run its code from there (card K13: 9 to 18 points more at a song's peak).
9. **Float discipline.** The firmware DSP is `NEMESIS_DSP_FLOAT`; `Real` is float, `Wide` is intentionally double for phase accumulators and pitch. Do not introduce new per-sample `double` outside `Wide`; do not "fix" `Wide` to float (−3.1 cents at 55 Hz). Do not enable global `-ffast-math`; FP-bit changes need regenerated or toleranced goldens. FZ/DN must hold in handler mode: FPSCR *and* FPDSCR (both set since #79).
10. **Memory ceilings.** Release `-O2`, with `-Os` on most files (`firmware/CMakeLists.txt`); CI's ARM job prints what each region uses and `docs/LEDGER.md` holds the floors. Global `-O3` overflows both the ITCM list and flash (it wants 134 KB more). Optimisation-level changes are per function or per file, and the PR states the delta.
11. **NVIC.** Audio render is the DMA1_Stream2 HT/TC callback; that one only hands over a finished block, and SWPMI1's interrupt renders at level 2. Nothing may be added at or above audio's preempt level except integer-only, <50-cycle timestamp handlers. New IRQs go below audio. What the main loop does with the audio held (`app::AudioHold`, PRIMASK) is short, and `tools/pack_image.py` limits how much of it runs from SDRAM.
12. **Shared data.** ISR↔main and ISR↔ISR exchange only through SPSC rings with one writer per index, 32-bit aligned indices, DMB between payload and publish (as `midi::SpscQueue`). Multi-word main→audio state uses a double buffer, a seqlock or a short `AudioHold`, never a lock.
13. **LCD.** Only the main loop drives the LCD. No ISR may write GPIOB (all 16 pins are LCD data) or PD2-PD5. Send dirty tiles only; budget ~65 ns/px best (≈36 cycles) and read `Lcd::lastPresentUs` / mailbox `presentUs` and `tilesSent` for every UI change. No TE exists: do not design for vsync. Do not move the strip out of DTCM unless introducing a DMA pusher.
14. **I2C.** I2C3 carries the codec: ≤ 400 kHz, never FM+. Never call I2C from an ISR. No new `HAL_MAX_DELAY`; every transfer has a bounded timeout and a recovery path that can free a chip holding SDA (9 SCL + STOP).
15. **SGTL5000.** Keep the stock order at start-up until `DBOY_CODEC_SETTLE` has passed on a card; ramp LINE_OUT_VOL and ADC gain (no ZCD); keep the DAP off (breaks two-target parity).
16. **SD.** FatFs is main-loop only; recording/export never touch the card from the ISR (already true). Direct IDMA only to 32-byte-aligned AXI buffers until an SDRAM-direct soak passes. Any SD clock change ships with a `DbgSoak` result and flow control decision.
17. **Verification.** Before "done": `tools/check_all.sh` (or `--quick`) green, golden gate green, ARM build `--print-memory-usage` flash delta noted, and for perf changes a before/after DWT number from the board (`tools/board_bench.py` / mailbox).

## Performance audit and profiling playbook

Steps marked **(board)** need the SWD probe; the mailbox (`board/DebugHook.h`) and `tools/board_script.py` carry them. What a card alone can show: `docs/BOARD_TESTING.md`.

1. **The build.** `tools/arm_check.py` prints what each region and kernel uses and what is left of the stack.
2. **Doubles.** `tools/fp_profile.py firmware/build/dboy_cathode.elf` ranks what the audio interrupt reaches by F64 instructions and maths calls. The sampler's place in its sample needs them; per-sample `Real` maths in F64 is a bug.
3. **The state at start (board).** `boot` in `tools/board_script.py`: CPUFREQ_BOOST, the TCM split, and FZ|DN inside the audio interrupt.
4. **Memory latency (board).** From ITCM with interrupts masked, time chains of 1,000 dependent reads in each memory with CYCCNT, and VDIV, VSQRT, VFMA in F32 and F64. SDRAM is read (above, K9). AXI memory, flash and the arithmetic are not: the model's figures for those are fitted.
5. **SDRAM.** `DBOY_SDRAM_TEST` tests all 16 MB under six read settings at start-up, no probe needed: K9 passed it warm; cold and at about 60 °C are owed. Pass: no error, with a setting to spare.
6. **Into the interrupt (board).** CYCCNT at `DMA1_Stream2_IRQHandler`, and at `onBlock`'s start and end. Pass: within about 1 us; a long tail names an interrupt on the same level.
7. **Load (board).** `tools/board_bench.py` over the presets with the governor off, and the demo with `--play`: `late_blocks` 0 and the loads in `docs/BOARD_TESTING.md`'s limits table.
8. **Where the cycles go (board).** `tools/board_profile.py OUT.json --play`: the share of samples per function. Without the probe: `tools/board_cost.py --why`.
9. **Samples from SDRAM (board).** CYCCNT round the sampler's voice loop, with a count of lines crossed, before and after a change there.
10. **The screen (board).** Logic analyser on PD4 (WR), PD2 (CS) and PB0 during the start-up picture and a page turn, beside `Lcd::lastPresentUs`, `presentUs` and `tilesSent`. Pass: about 65 ns a pixel, or the difference explained.
11. **The main loop.** `keep_pass_ms_max` and `play_keep_pass_ms_max` in NEMDIAG.TXT: the longest pass with a piece of a keep in it, stopped and playing. Pass: at most 40 and 30 ms outside an export. A pass in which a song was read or landed while another played is `song_pass_ms_max`'s, not theirs (until K20 it counted as the keep's: 164 ms, issue 1661). `play_keep_piece_ms_max` is the longest single piece of a keep while playing and its step (`Card::keepStep`): near the pass's own figure with step 5, 6 or 7, the card itself paused (`keep_ms_max`, from the stop's keep to the song on the card, may take longer). `preset_index_ms` is the preset index, written in one go once after the library on the card changed, and not in those two; a session's `pass_ms_max_stopped` has it.
12. **The card and the buses.** `NEMSOAK.TXT` while a song plays; `DBOY_RECOVERY_DRILL` builds cause the bus and audio faults. Pass: no CRC error, no overrun, and the panel comes back.

## Audit backlog

Open, each with its issue: the SDRAM from cold (#71; burst length 1 was no faster, cards 14 and 15); the codec's start and its line input (`DBOY_CODEC_SETTLE`, #73); a pad read while its line is low
(`DBOY_KEY_LEVEL`, #74); softer edges on the panel's lines (`DBOY_LCD_SOFT_EDGES`, #75).

Looked at and not built, so that nobody does it again:

- **`-O3`** on every audio file: 2.8 to 3.4% off the worst blocks (emulator) for 134 KB of flash. No single file reaches 2%.
- **Samples staged in DTCM.** Copying with the CPU meets the same cache misses, only earlier; it would need MDMA a block ahead. Four sampler lanes fetch about 5 lines a voice a block, an estimated 1%.
  Worth another look only for many stereo voices two octaves up.
- **PLATE's long lines copied to DTCM by the MDMA, a block ahead** (#1599, built and taken out again; git at `4bd92bc8`). On card K13 the copier did all of it (178,387 blocks found their lines there, 18 did not) and the average load
  fell by 0.2 points (0.4, 0.4 and -0.3 in three parts), less than ROOM and CLOUD moved by the new layout alone (0.9 and 0.2). The memory model had said 0.9. Not worth 2.4 KB of DTCM.
- **Samples in their own SDRAM bank:** 2 MB of their memory for at most 2% of a block.
- **Audio alone on its interrupt level:** no difference on the board (K0).
- **An I2C queue run by interrupts:** nothing left for it to fix.
- **Merged windows on the screen:** a window costs 17 bus writes, about 3% of the send time.
- **Timestamps for MIDI and sync:** at most one block, 0.73 ms, where a note-on takes 0.96 ms on the wire.
- **Fast seek on the card:** samples are read front to back.
