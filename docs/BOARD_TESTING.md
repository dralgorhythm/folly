# Board testing: where the line is, and how to test on the Drumboy

Strategy: **prove everything you can without the board**, so iteration stays fast and runs anywhere (CI, the browser, any
laptop), and keep board time for what only silicon can answer. This page is the line between the two and the step-by-step for
the board. Hardware facts and the measurement playbook live in `docs/HARDWARE_AUDIT.md`; what to look at when a layer fails is
`docs/BRINGUP.md`.

## The line: who proves what

| Layer | Runs where | Proves | Cannot prove |
|---|---|---|---|
| **Host tests + golden screens** (`tools/check_all.sh --quick`, CI on every PR) | any Linux/macOS | app logic, sequencer, DSP output (bit-exact or toleranced), every screen's pixels (`tests/app/golden`), preset data and schema drift | timing, anything in `firmware/src/board`, `platform/`, `memory/`, `codec/` |
| **WASM build + headless Chrome** (`check_all.sh` full) | any machine with Emscripten | the *same* C++ engine and UI driven like a user: key/knob flows, audio graph, the web panel's key table | real CPU cost, real panel, real codec |
| **ARM build** (`check_all.sh` full, or `cmake -S firmware -B firmware/build`) | any machine with arm-none-eabi | it compiles for the M7; memory map and sizes (`--print-memory-usage`: FLASH, ITCM, DTCM, RAM_D1); `tools/fp_profile.py` F64 audit; `tools/boot_check.py`: no interrupt is on without a handler after start-up; `tools/pack_image.py --check`: the texts and tables unpack as the linker made them, and no interrupt needs them; `tools/stack_check.py`: the deepest page over the deepest audio block fits the stack; `tools/sample_room.py`: what SDRAM the start-up leaves the samples | anything after the SDRAM set-up |
| **Board, SD card only** | the Drumboy | boots, sounds, panel looks right, keys/knobs/LEDs feel right, MIDI/sync cables, SD speed by stopwatch, audio load from `NEMDIAG.TXT` | stepping, breakpoints, scripted input, per-function profiles, screenshots |
| **Board + SWD probe** | the Drumboy + ST-Link | all of the above plus scripted runs (`tools/board_script.py`), cycle profiles (`board_profile.py`, `board_bench.py`), register reads, hangs before the screen comes up | nothing in scope |

**Rules.**
1. A behaviour change must be proven at the highest layer that can see it. If the host can see it, there is a host test or golden; the
   board is never the only test of logic.
2. Anything below that line (timing, peripherals, MPU/cache/NVIC/clock, codec, panel bus, perceived feel) ships with an explicit board
   check: the PR's **Not checked / only on the board** section names the steps from this page and the expected result.
3. Board results go in the **Board check log** below (date, build, result), so the next person does not re-run them.
4. Keep the two-target invariant: if the board and the browser disagree on behaviour, that is a bug in the shared code or the board
   layer, never a reason to fork logic.

USB-C on the Drumboy is **power only** (no data lines reach the MCU; schematic, `docs/HARDWARE_AUDIT.md`). It cannot flash or debug.

## Tier 0: SD card only

### Install a test build

1. Build: `export ARM_GNU_ROOT=/path/to/arm-gnu-toolchain` (Linux apt: `/usr`), then
   `cmake -S firmware -B firmware/build && cmake --build firmware/build -j4`. Note the `--print-memory-usage` lines.
2. Pack: `python3 tools/make_sd_firmware.py firmware/build/dboy_cathode.bin Drumboy_Pro_Fw_TEST.bin` (name must start
   `Drumboy_Pro_Fw`, end `.bin`, ≤ 31 characters).
3. Copy it to the card's **root**, eject, insert, power on. The stock bootloader verifies, flashes (~20 s) and moves the file to
   `System/Firmware`, after **emptying that folder** (the previous package, stock included, is deleted).
4. **Back to stock** at any time, even if the test build hangs: the stock package at the root, power on (`docs/BRINGUP.md`). Keep the
   stock `Drumboy_Pro_Fw_01_10.bin` in a `STOCK/` folder on the card, which the bootloader never touches, and never rely on the copy
   in `System/Firmware`.

### What the board tells you without a probe

- **LEDs:** LED2 blinks = main loop alive; LED0 on = an audio block went over budget or started too late; LED1 on = I2S under/overrun.
- **`NEMDIAG.TXT`:** create an empty file named `NEMDIAG.TXT` at the card's root on your computer. Four seconds
  after every STOP (once the work in memory has been kept, and not if PLAY is pressed first), the firmware rewrites it with:
  `cpufreq_boost`, `tcm_axi_shared`, FP mode at boot (`fpdscr`) and inside the audio interrupt (`isr_fpscr`), audio load
  (last, average since boot, worst block), overruns, `late_blocks` (blocks played before they were ready, whatever kept them: `overruns` counts only slow
  renders) and `block_gap_us_max` (the longest from one block's start to the next's; 726 is a block; a card build's `part` lines add `hold_us_max`, the longest the panel held the sound, and `hold_from`, the address that did: `addr2line` on the build's ELF names it;
  and the longest pass of the main loop while the song played, which is how long a key waits: `pass_ms_max`, `pass_in` (the piece of the pass that took most, and its ms; `hands` is what the part itself presses),
  `pass_page` (the pages it began and ended on) and `pass_after` (the last control before its end: a number of `app::Key`, or 100 and the encoder)), I2S errors, degrade level, LCD frame time (last and slowest since boot),
  tiles sent, free SDRAM, where the stack lives (`stack_at`: 0x2002... DTCM, 0x2405... AXI) and the least stack ever left
  free (`stack_free_min`, bytes; 0 = it reached its bottom), which codec registers did not hold their init value
  (`codec_readback`, 0 = all held; see `codec/Dac.h`) and some of the staged options the build was made with (`staged ...`: the card's clock, 520 MHz, the display pass, `audio_ahead`, `ahead_load`, `fill_load`), plus the card test's result (`soak ...`, below),
  the line `boot_at ...`: when each step of the start-up was done, in ms since power-on (`sound`: the audio runs),
  and the line `boot_ms ...`: start-up, the whole-card check behind it (`card_check_ms`, its time in all; `card_checked_at_ms`, when it was done, 0: not yet), how long keeping the work took (last, longest, and the longest main-loop
  pass with one in it) and the longest wait from a PLAY press to the transport starting,
  and how often the card was started again after a fault or a return (`card_restarts`). Delete the file and nothing is written.

### The card test without a probe (`NEMSOAK.TXT`, test card only)

Debug builds (the default) run the card soak (`board/CardSoak.h`) when the card holds a file named `NEMSOAK.TXT` at boot.
The file's text is the number of rounds (empty = 100); the firmware deletes it so the test runs once. **Use a spare card:**
the test writes `/MY FOLLY/SOAK`, project slot 8 and a preset called SOAK TEST. Put `NEMDIAG.TXT` on the card too: when the
test ends, the firmware writes the result to it (`soak ... error=0` = passed; any other `error` is the step that failed,
`board/CardSoak.h` `SoakError`). Leave the instrument alone while it runs (LED2 keeps blinking).

### The demo by itself, and the two-hour run (`NEMSHOW.TXT`)

An empty file `NEMSHOW.TXT` at the card's root makes every start play the demo's own song (`app::makeDemoSong`: 88 bars, a little over 3 minutes)
round and round. CABLES (nine dots and PROJECTS), the three bars twice does the same without the file. Any key, lane key or knob ends it and gives the song in memory back. Any build
does this. With `NEMDIAG.TXT` on the card too, the start and each lap **add** a line to it (and so does the usual block after the STOP), so nothing is
written over until the next power-on:

`show lap=1 uptime_s=... lap_ms=... overruns=0 late_blocks=0 load_max=43.0% load_avg=20.1% degrade=0 i2s=0/0 late_allocs=0 stack_free_min=... card_restarts=0 lines_lost=0`

`load_max` and `load_avg` are that lap's own; every other number counts from power-on. `lines_lost`: lines the card did not take.

**The run:** both files on the card (empty `NEMDIAG.TXT` first), headphones on, power on, hands off for two hours (38 laps or more), then STOP, wait 5 s, power off
and copy `NEMDIAG.TXT` and, if there is one, `/MY FOLLY/CRASH.TXT`. The first lap is apart: it has the start's one-off work in it.
A line of `CRASH.TXT` is read with the ELF of the image that ran: `arm-none-eabi-objdump -dC --start-address=<pc less 64> --stop-address=<pc and 32>` names the function and the load, and `address` is what it read. `build` is the commit alone, so a card with two images of one commit needs both looked at: the one whose instruction at `pc` is a load or a store is it. An address near 0 is a pointer that was empty; ask first whether the audio interrupt empties it (K20, #2145).

| What | Pass | A fail means |
|---|---|---|
| `show start` lines | exactly one, and laps 1, 2, 3 ... with none missing | it restarted, or the main loop stood still |
| `late_blocks` | 0 in every lap | the sound dropped (an `overruns` alone was borrowed from the next block; lap after lap more of them means something grows) |
| `i2s` | 0/0 in every lap | the audio transfer slipped |
| `load_max` | 85% or less in every lap (K9: 78 to 85%, none late), and the last ten laps' highest at most 3 points over that of laps 2 to 11 | too little room, or something that grows |
| `degrade` | 0 in every lap | the governor took something away from a song that should fit |
| `lap_ms` | laps 2 on within 100 ms of each other | the song lost time |
| `stack_free_min` | 2048 or more, and no lower after lap 3 | something goes deeper with time |
| `late_allocs`, `card_restarts`, `lines_lost` | 0 in every lap | memory taken while playing; the card, or its socket |
| By ear and eye | no click, gap or stuck note in the last five minutes; LED0 and LED1 dark | |

The card is written only once a lap here.

### A board session in one card load (`NEMRUN.TXT`)

Build the card with `-DDBOY_BOARD_SESSION=ON`: a normal build leaves the runner out (13 KB of flash) and ignores `NEMRUN.TXT`.

A file `NEMRUN.TXT` at the card's root names a session, `K12` say. The build then plays that table of `board/Session.cpp` by itself: for each run it builds the scene (the demo, a
song, a stress project), plays it with no one at the keys and appends a block to `NEMDIAG.TXT`: the usual diagnostics, each part's cost in units, the worst block's sections, and the screen's
time (draw, hash, send). `board/SessionParts.h` plays songs, chords and moves (a `part` line each), `board/SessionViews.h` the pages, still and with a knob turning (a `view` line each). While
a run plays the file names the next one, so a hang and a power cycle log it and move on. Runs by hand come first; the screen shows `K12 RUN n/N`, then `K12 DONE`.

To compare builds, up to six of one commit go on one card: the first in the root, the others in `_next/` (`-DDBOY_CARD_BUILD=A` and so on). Each installs the next at its end and restarts; if the
screen asks for a power cycle there, the bootloader did not see the file. `packed=` in every block says which packing a build has: 0 none, 1 the pages, 2 the panel too.

Limits for every card since K9:

| `part`, `view` and run | Pass |
|---|---|
| every run's block, every `part` and `view` line | `late_blocks` 0 (since #1491 an `overruns` alone is time borrowed from the next block and not heard: `behind_us_max` under 1,451 says it was paid back), but for `5 LANES, PLAY FIVE TIMES`, `KITS` and `SONGS LOADED AND UNDONE`: read `block_gap_us_max` there (726 is a block) |
| songs, demo full | `load_max` 80% or less, `governor=0` |
| full mix, voices, presets, chords on six lanes, `CARDS` | `load_max` under 100% |
| views | `frame_us_max` under 33,000 (30 pictures a second), working the picture out (`list_us`, a mean) counted in from K12 on. A picture that takes longer goes out over several (another World's backdrop, a knob that recolours a scene); `whole_us_max` is how long until all of it is there: 75,000 to 99,000 in WORLD CHOOSER as one picture on K10, longer while a knob keeps turning. `pictures_lost=0`: one more had a display list over the 49,152 B it may have (`list_max`), and what is drawn last is missing |
| memory | `burst=2 pipe=2` and `burst=1 pipe=2`: `errors=0`, `refresh_error=0` |

**How a card is put together.** The first build has what is new and plays every run. Each later build is there for one question, plays only the runs that answer it, and is held against
another build of the same commit run by run, by its name. Last comes a release, `Drumboy_Pro_Fw_PLAY.bin`, to play on: the session's log is then `NEMDIAG_CARD.TXT`, and `NEMDIAG.TXT` is the
release's own. A build that is left off the card is passed over. The card needs the pictures and kits of every staged place in the build (`tools/make_sd_content.py -h`).
A run's `input` line has `pass_ms_max_playing` and `pass_ms_max_stopped`, the longest pass of the main loop: a key can wait that long. In a part, `slots_units_x100` less that of `NO SLOTS`
is what a lane's effects cost. `busy_us_max` may reach 6,000. The cards K0 to K17 have been played: the log has what they said, `board/Session.cpp` the runs of the newest card and the one before it, and the commit in a card's log its own.

**K16** (#1776; its table went with K18): what a player gets, then `K16B`, the same commit with `DBOY_SOUND_IN_SRAM`, LAMP and CREASE on seven of its runs (the two give its price, peaks first), then the release. In K16: the dearest scenes and the songs, then `hands 0 to 9` up to `hands 50 to 59`: an hour of hands at random
(`board/RandomHands.h`: keys, knobs, TEMP, FILL, throws, STEPS and NOTES, a World's doors, songs loaded and saved while they play, takes, the knock, FINDS, UNDO), a minute a part. They play on a kept song
in a folder of their own, `_HANDS` on the card, so the player's songs stay as they are. A part's name is its seed: `HANDS 23` does the same on a host (`session_views_test`).
Limits: 0 late blocks, no crash, no run skipped.

**K18** (never played; its table went when K19 took over its runs). `projects first` opens PROJECTS before anything is written and `saves and loads` after a keep, each at its own start: the first new file of a start and the first look at PROJECTS
may each read all the card's clusters, which K17's log showed as one pass of 456 ms. Then songs saved and loaded while one plays, a press at a time, left with changes and with new notes (#1864); SOUNDS with the card's whole library (`sound lists`, #1873); the effects, the songs and `moves` again, SINGER and CREASE
in `slots`, and BOW's card basses and TYPE through every engine in `new engine gov` (#1900); every page in `views`, for HARMONY's jetty (#1923); half an hour of hands, seeds 120 to 149. The runs that save songs play in `_HANDS`, as the hands do.
Limits: 0 late blocks, no picture over 33 ms while a list is scrolled, and every pass over 100 ms has a name (`pass_in`, `pass_page`, `pass_after`). `boot_at` says at most 430 for
`unpacked`; `sdram_free_kb` is 31 or 32 and `late_allocs` 0 in every run (#1176).

**K19** (#1896; its table went when K20's came, and its two builds' commits have it): what K18 asks, and what came after it, in two builds from two commits. `keys gov` plays a lane of the dearest Starter from its lane keys: five notes held and changed, eight lit, a take (#1929). `fills gov` holds FILL
over the full mix without a SCALE and with one, and on `K19B` with every lane on FOLLOWS CHORD away from the chord it was written over: the sequencer's dearest block. `worlds` opens every World's page (#1908). `new world gov`, `every engine gov` and `all at once` are K17's. The hands, seeds 150 to 179, play lanes from their keys too.
`K19B` is main with every song's notes stored another way (#1935), and plays the runs that touch notes, songs and pages again with the same hands, over the songs that K19 left in `_HANDS`: it has to open those (`song=loaded` on its first `start` line), and never write over them unasked.
Without `K19B` the card goes on to the release. Limits: K18's, and a song's average no higher than on K17. `unpacked` above 430 and up to 450 passes too; more is for the flash room to look at, and stops nothing.

**K20** (#1176, #1896; its table went when K21's came, and its commit has it): a night's card, in place of K19, which was never played. It is the first start of a main whose start-up, drivers and C library changed (`docs/board_checks/start-and-drivers.md`: how to take each cut out alone), so `by hand` comes first,
a person's five minutes: PLAY, every key and knob, the lights, the card out and in while it plays, and a cable from MIDI OUT to MIDI IN if there is one; STOP held for 3 s ends it. The rest needs nobody, some three hours, by worth: the card written, the songs, every page,
K19's runs, and ninety minutes of hands with the seeds 150 to 239. `K20B` is the same commit with four Worlds a Ground (then an option, now what every build has), and plays `worlds` alone (held against K20's songs). Then the release.
A log's `seen` line has what was pressed and turned since power-on, a bit each: `keys` by `app::Key`, `lanes`, the knobs `up` and `down`.
Limits: K19's, and in `by hand` `keys=ffffffff lanes=3ff up=ff down=ff` (a bit that is missing is a key nobody pressed, or a dead one: ask), `card_restarts=1`, with the cable `midi_in` within 20 of `midi_out` and `midi_errors=0`. The way back is main 113d3e47's release.

**K21** (table `kK21`, #1896): what no card before it carried. `cables` comes first and alone: two stereo cables, MIDI OUT to MIDI IN and SYNC OUT to SYNC IN, in and out only with the power off (`docs/board_checks/cables.md`). `by hand` waits for PLAY, so the power can go once more
and the cables with it; K20's five minutes, less what its log settled. `sync in, empty` then says whether an open socket is taken for a clock. Without cables `cables` says NONE, and nothing waits for them.
`new knobs gov` plays the dearest Starter as it is, then with every lane's LOW CUT, with TILT and WIDTH too, with the mix's own (LOW CUT, TILT, MONO LOW, KEEP LOW, GRIT MIX, COMP's MIX and LOW CUT, PUMP's TAILS), with the mix's four gold movers, with all of these;
then a loop with its LOOP IN on all ten lanes, and the synth lanes on MODAL, STRING and FM with their new knobs far up. `slots` has eight parts more, a lane effect each with its ninth knob at the far end; against the same effect a few parts earlier.
`engine views` ends with twelve pages more: KNOBS held, the sampler's LOOP, the mix's FILTER, EQ, COMP and movers, CABLES, LANES and TAUGHT. The rest is K20's, less what its log settled, and ninety minutes of hands, seeds 240 to 329. `K21B` is the same commit with `-DDBOY_MORE_SOUND_IN_D1=OFF`: `songs`, `new effects gov`, `twelve effects gov` and `worlds` again, so that one night compares the two (`docs/board_checks/more-sound-in-ram.md`).
Limits: K20's; in `new knobs gov` 0 late blocks in every part. `ALL OF THESE` is more than any song asks for, so what the governor takes there is noted and is no finding. `unpacked` is read against K20's (#2103, #2106), at most 500.

### Staged changes (A/B builds)

`main` builds the firmware, once an hour, with all the options that are OFF turned ON together, and a card's build, which must fit under the flash floor (`tools/staged_build.sh`), so declare a staged option as one `option(DBOY_... OFF)` line in `firmware/CMakeLists.txt`.

Changes that only the board can judge land behind a CMake option that defaults to **OFF**, so main builds what was
last verified. To test one, build it both ways from the same commit and install each by SD in turn:

```
cmake -S firmware -B build-a && cmake --build build-a                        # A: as shipped
cmake -S firmware -B build-b -DDBOY_KEY_LEVEL=ON && cmake --build build-b    # B: the staged change
```

Run the same scene on both, keep both `NEMDIAG.TXT` files, and log them. When B passes, the PR that logs it flips the default
to ON and moves its check from `docs/board_checks/` to the log; the next change to that code takes the option out.

Each staged option has a file in [board_checks/](board_checks/README.md) that says what decides it and what that waits for
(`tools/board_checks.py --list`). These are tools, not choices: `DBOY_BOARD_SESSION`, `DBOY_DEBUG_HOOK`, `DBOY_FILL_LOAD`, `DBOY_SEQ_CYCLES`, `DBOY_SDRAM_TEST`, `DBOY_LCD_ID`, `DBOY_RECOVERY_DRILL` and `DBOY_CRASH_DRILL`.
`DBOY_CPU_520` is ON and has an OFF side worth keeping: 550 MHz ran in K0, without the boost bit.

`tools/board_checks.py` (in `check_all.sh` and CI) holds the open checks to the log. The log gives a staged option's verdict right after its name, `DBOY_X`: pass, fail
or owed; one that passed and is still OFF fails the check, so the pull request that logs the pass turns it on. An open check says what it waits for, a card
or an issue; when that card is in the log, the tool fails until its results are read into the file.

### A board session, step by step

1. Put `NEMDIAG.TXT` on the card with the test build. Power on; note LED2 blinking and the boot image.
2. Run the checks the PRs under test list (`docs/board_checks/`), in order.
3. For load numbers: play the scene for at least 30 s, press STOP, wait for the screen to come back, power off.
4. Read `NEMDIAG.TXT` on the computer; paste it, with the build's commit, into the **Board check log** (or the PR/issue).

## Tier 1: with the SWD probe

**Probe:** HiLetgo ST-Link V2 clone (STM32F103C8T6 inside). It does SWD only: no SWO trace, no virtual COM port, and its RST
pin is unreliable on clones. That is enough for everything below. A genuine STLINK-V3MINIE also works and adds SWO and a VCP,
but neither is wired on this board (see wiring), so it buys speed and a reliable NRST, not new visibility.

**Wiring (stock PCB, `Drumboy_Main.kicad_pcb`):** the board's only debug connector is **J3**, a 3-pin 2.54 mm header
(Harwin M20-8890345): pin 1 **SWDIO** (PA13), pin 2 **GND**, pin 3 **SWCLK** (PA14). Connect those three to the probe's
SWDIO, GND and SWCLK. Power the board from USB-C and leave the probe's 3.3 V and 5 V pins unconnected, so two supplies never
fight. J3 has no NRST, no 3.3 V and no SWO: NRST goes only to R30 and its RC, and PB3 (SWO) is not routed to any connector.
SWO or a hardware reset needs a bodge wire (NRST at R30, SWO at the MCU's PB3 pin); a V3's target-voltage sense needs any 3.3 V point.

1. Install STM32CubeProgrammer and OpenOCD (STM32CubeIDE's copy is found automatically). Leave the clone's firmware alone:
   an ST update can reject or brick a clone.
2. Flash with STM32CubeProgrammer under a software reset (`mode=UR reset=SWrst`, or `mode=HOTPLUG` if that fails).
   `reset=HWrst` needs the NRST bodge. A hot-plug erase failed once on the original bring-up; if the probe cannot attach,
   install by SD card (Tier 0), which always recovers the board. `tools/board_script.py` already resets by SYSRESETREQ, so it
   needs no NRST.
3. Build with the debug hook (`-DDBOY_DEBUG_HOOK=ON`; PRISM, FM and COLOUR then run from flash, as a player's build does not) and keep the ELF of the flashed build.
4. `tools/board_script.py tools/board/smoke.txt` (boots, answers PLAY, fits its audio budget, two screenshots), then
   `tools/board_script.py -c "boot; status; cycles 5"`. `board_script.py -h` lists every command.
5. Profiles: `tools/board_bench.py` (load per preset), `tools/board_profile.py OUT.json --play` (PC samples per function).
   These sample over SWD, so they work without SWO.
6. The measurement playbook (memory latency, SDRAM test, ISR entry delay, LCD timing with a logic analyser) is
   `docs/HARDWARE_AUDIT.md` § Performance audit and profiling playbook.

## Open board checks

One file each in [board_checks/](board_checks/README.md): a merged change that only the board can confirm, what to do and what passes.
`tools/board_checks.py --list` prints them with what each waits for.

## Board check log

The raw logs of each card are kept outside the repository, by the card's name.

| Date | Build (commit) | Check | Result |
|---|---|---|---|
| 2026-10-31 | release, `DBOY_DEBUG_HOOK=OFF` | SD install path | ~20 s, flash read back identical |
| 2026-12-18 | dd2c2aa | The install, `NEMDIAG.TXT` (#78/#79), the demo for 4 minutes, the stack | The bootloader **deletes the previous package from `System/Firmware`**. Flush-to-zero on in the interrupt too: pass. 550 MHz with `cpufreq_boost=0`: opens #66. `load_max` 56.5%, 0 overruns. **Stack fail**, `stack_free_min=0`: a 32 KB frame at start-up, moved to the heap |
| 2026-12-19 | K0, 5117cc7 | Clock #66, interrupt levels #69, stack, screen | **#66 pass:** 520 MHz costs 5% (stress 84.9% against 80.9), 0 overruns: default. **#69 no change** with audio alone on its level (85.5 / 85.4%): the option is gone. Stack 9,860 B free. Stress: voices about 1.0 u each, sampler 4.0, effects 10.2. A whole redraw takes 52 to 80 ms |
| 2026-12-20 | K1, 107374b | Stack in DTCM #68, display passes #124, keys #125, effects | **#68 pass**, default. **#124:** passes of 4,000 us bring the longest stall from 52-81 ms to 6-8. **#125:** 766 key events, none dropped, longest wait 10.9 ms (6 wanted). Units: mix 1.3, DELAY 3.3, PLATE 5.5, COMP 2.2, CHORUS 2.1, AMP 4.0. The worst block is the sequencer's: 7 u against 0.1 on average |
| 2026-12-20 | K2, 514a2128 | A song saved, power off, loaded (#183); full mix; PLATE | **#183 pass**, the same CRC. **Full mix fail** with the governor: 105%, 30 overruns, the sequencer's 11.3 u. PLATE is bound by computing, not by its lines (4.5 u) |
| 2026-12-20 | K3, 97af0bd7 and 2e62098b | The sequencer by section; ITCM for two engines | The step runs at about 1.65 cycles per emulator instruction. **First note after PLAY fail:** tables built in the interrupt, fixed (#363). DRUM and METAL in ITCM: not worth the bytes. Full mix with six effects still fails: 37 overruns |
| 2026-12-21 | K4 and K5, 8c6ea822 | The demo with every lane and both worlds; by hand | **Demo pass:** average 26.7%, max 61%, 0 overruns. By hand 392 key events, none dropped. **Full mix fail:** 19 overruns. PLATE's cache misses are 0.6 of its 3.9 u |
| 2026-12-21 | K6, 85f28dc0, 995e428f, be66d965 | Full mix, voices, the card at 24 MHz | **Full mix pass** with the governor, AMP held at LITE (1.2 u against 4.4). **Voices fail:** 91 overruns, 116%. ITCM for PLATE: no gain. 24 MHz: ready in 4.2 s instead of 9.6 |
| 2026-12-22 | K7R, 8e7ace8f and #701 | The card's soak (#70), the demo, PRISM voices, a song with the retired engine | **#70 pass:** 300 rounds, 39 MB, no error with the demo playing: 24 MHz with flow control is the default. Demo max 45.3%. Voices: 3 overruns, all in the first second. A song made with the retired engine loads, 6 sounds reset |
| 2026-12-22 | K7B, K7R with another ITCM list | 29 KB in ITCM against 58 | **Level**, peaks a point better (full mix 104.1 / 105.0%) |
| 2026-12-22 | K9 64b9fda98 with everything staged on and both drills, 15 runs, all completed | Release candidate: faults, loads, frame times, memory, the demo for two hours | **Two hours pass:** 38 laps, 0 overruns, 0 late blocks, no recovery, nothing growing; but `load_max` 78 to 85% a lap (limit 60%, set for a smaller demo; the worst block has 6.8 u of lane H). **Songs pass:** five songs, max 78.3%, 0 late, governor 0. **Memory pass:** all six burst and pipe settings, 0 errors, no refresh error. **Recovery drill pass:** every bus freed, `pass_ms_max` 14. **Crash drill:** five crashes, five restarts, but the wait before each was cut short at an even tick, and so was the calm minute that ends a row of crashes: fixed (`board::Since`). The last was the second in a row, and the song was spared as meant. **By hand:** 14 min, 0 overruns, 454 key events, `dropped=0`, `play_keeps_failed=0` in 23, `play_keep_pass_ms_max` 23; no power pull is in the log, so that check is still owed. **Fails:** full mix 1 overrun and voices 2, all in the first second (103%, 113%), voices 20 late blocks after it; six dearest presets on the full mix 30 overruns in the first second (121%), 154 late after (98%); chords 1 late on five lanes; `CARDS` 6 late, `PLATE SIZE` 1; `PRESETS SCROLLED` 1 overrun, 3 late (114% on the demo, whose average is 32%); worlds on the full mix 11 late (95%). A block is late from about 93% up, as the interrupt can start 50 us late. **Frames:** a page's first picture 80 to 127 ms; with a knob turning 7 to 35 ms, but `WORLD CHOOSER` 96, `COLOUR` 56, `PRISM OSC` 42, Sandpile 38. The screen saver came on after 5 minutes: `SEND B` (knob) to `DECK TABLE` have no frames, nor the two `SIX KNOBS` parts (fixed: a session's runs keep the screen on) |
| 2026-12-22 | main 4efcd5bb + #703 + #705 | Knobs sampled (#703), by hand | **Fail: froze at the first knob turn.** The bootloader hands over with the encoders' EXTI interrupts enabled and #703 had removed their handlers. No crash record; found from the source and by running the image in an emulator. Fixed by #707 |
| 2026-12-22 | main e3e92a3e + #705 + #707 | Knobs sampled, the demo played by hand | **Pass:** no freeze. `knob_` lines: `raw_a` + `raw_b` equals `right` + `left` (no bounce) on every knob but bottom 1, where one blip was filtered out (208 against 206), `unsure=0`, both lines of bottom 2 and 4 switch alike. The turns were shorter than the row's ten (about 6 in all on bottom 4); top 1 and 4 were not turned. `load_max` 43.0%, 0 overruns, `boot_ms=4320` |
| 2026-12-22 | K9 64b9fda98 (every staged option on), run 2 with `DBOY_RECOVERY_DRILL`, the other 14 without | #74, #73: a stuck I2C bus, a stopped I2S transfer | **Pass, both ON.** Drill: keys bus 3 of 3 freed, LED bus 3 of 3, audio 5 of 5 restarted, none stuck, `audio_failed=0`, `pass_ms_max=14`; its 54 late blocks are the stops themselves. The other 14 runs, two hours of the demo among them: every `recovery` count 0. Nobody was there to say what a restart sounds like |
| 2026-12-22 | K9 64b9fda98, run 3 with `DBOY_CRASH_DRILL`, the other 14 without | Crash restart (`DBOY_CRASH_GUARD`) | **Pass, ON.** Five crashes (fault, error handler, main loop stuck, watchdog, stack), five restarts, five lines in `CRASH.TXT`; the kept song came back after the first four with the same CRC, and was set aside after the second crash in a row, as meant. No other line from the runs without the drill, two hours included. The count of crashes in a row was cleared at some starts (fixed in #950, host test only: K10 shows it); not known to have been tried with the guard on: an export, a start with no card |
| 2026-12-23 | K10 4eb79cf4, packed and plain, 14 runs each by themselves and one by hand, all completed | Flash space (`DBOY_PACKED_CODE`); K9's late blocks; GRAIN's cost (#155); play kept while playing | **Packed code passes, ON.** Packed / plain: average load within 0.3 points, but for everything at once (63.1 / 61.9%); full mix peak 84.6 / 84.9%; `frame_us_max` with a knob turning, median of 52 views, 14.9 / 15.5 ms; `picture` 1,143 / 1,051 ms. The session installed the plain build by itself. **0 overruns, 0 late, both:** demo (three laps, max 88%), full mix, voices, six dearest presets, pages and worlds on the full mix; chords 0 / 1 late. **Still failing, both:** presets scrolled on the demo 1 overrun, 2 late; songs loaded and undone while playing 2 overruns, 13 / 12 late; every song knob and the pedal 20 / 5 overruns, 1,819 / 1,656 late. WORLD CHOOSER with a knob turning 75 ms, 99 on the full mix. **GRAIN:** 1.2 units on average, 1.8 in the worst block, the same an octave up. **`DBOY_KEEP_PLAYING`:** both power pulls brought the song back, at 120 and 150 BPM. By hand the pages answered smoothly; **Owed:** everything by ear (`DBOY_CODEC_SETTLE`: owed, `DBOY_LCD_SOFT_EDGES`: owed, PUNCH), the line input and MIDI IN |
| 2026-12-23 | K9 64b9fda98 and K10 4eb79cf4, run 1 of each, by hand | The song kept while it plays (`DBOY_KEEP_PLAYING`) | **Pass, ON.** K9, 14 min of playing: 23 written, `play_keeps_failed=0`, `play_keep_pass_ms_max` 23 (limit 30), 0 overruns, 0 late blocks. K10: TEMPO turned to 150 while playing, hands off for 30 s, power pulled: the next `start` line says `power_on=1`, the song loaded, `bpm=150`. A pull loses that run's own log, so K10 says nothing about the pass time; the next card's log does |
| 2026-12-23 | K0 to K10, read again (#1207) | Open checks that a card had answered and nobody had moved | #78/#79 floating point and clock registers, #80 boot, save and browse, #66 the clock: **pass**, in their rows above. **Stack** (#92/#100): **pass**, 9,080 B free on K10 after playing by hand. **The SDRAM's margin** (#71): **pass**, all six settings with 0 errors and no refresh error on K9, warm and once; a cold start was not tried. **The screen's controller** (#75): the read works, `da=00 db=80 dc=00`, the same in all of K9's runs; `format` reads 05 where the row expected 55. **Late blocks** counted on every card since K9: a whole song's load and UNDO while playing drops 12 or 13 (#1104). **Display passes** (#124): 4 to 6 ms on K10's pages, 10.3 ms with every song knob and the pedal; 4000 stays. **Keys** (#125): none dropped in 454, but **fail** on the wait, 74 ms on K9 against 6: now in the row of #74. **Costs** (#130, #212, the effects split): per part and per effect in the K1, K2 and K3 rows |
| 2026-12-23 | no build (#1207) | Open checks taken out without a run of their own | #82 stray pixels: cards since have been played by hand and none was reported. #87 paste, undo, save and load on the densest project: what it was to find is counted now, and open as #1104. #133 the resolver's cycles: the sessions time the sequencer's sections instead (`seq_worst`). #175 the DEMO V0 script: the sessions play the demo itself, and no player for scripts was built for the board |
| 2026-12-23 | K11 65e70928, three builds (K11 the panel packed, K11A plain, K11C a block ahead), 12 runs each by themselves; the hand run skipped | Sound made one block ahead (#1164); the panel's code packed (#1176); K10's late blocks; the WORLD chooser (#1165) | `DBOY_AUDIO_AHEAD`: pass, ON (#1491). 0 late blocks in all 12 runs, SONG KNOBS AND PEDAL too (1,867 and 1,925 without it), PRESETS SCROLLED and SONGS LOADED AND UNDONE too (K10: 2 and 13); `busy_us_max` 2,627, `behind_us_max` 880, frames level. The checks by hand are owed before the public release (#1206). The load control's use of the spare block came after this card and has its own switch, `DBOY_AHEAD_LOAD`: owed, K12B times it. `DBOY_PACKED_PANEL`: owed. In the ten runs both builds played it costs the sound nothing: average load within 0.3 points (everything at once 61.9 / 63.4%), late blocks 2 / 2 on the songs and 1,867 / 1,925 on the pedal, `block_gap_us_max` 1,058 / 1,042. `picture` came 162 ms later, a miss against the limit of 150: a fixed cost, 71 ms of it unpacking. Missing: songs loaded and presets scrolled. **WORLD chooser: pass**, `frame_us_max` 27,514 with the knob turning (K10: 75,025). **Loads** as on K10: full mix 84.4%, voices 81.7%, chords 92.6% at the peak, 0 late; the demo's three laps 0 over, 0 late |
| 2026-12-23 | K11 65e70928, the packed and the plain build, run `moves` | Faults | **Fail: a crash in each,** 2.5 s into PRESETS SCROLLED (`fault address=bffffff0`). A song that landed on the bar turned the lane from a sampler into a synth while SOUNDS was drawing its samples, and the picture read the sample before the first. Each build restarted and played on from the next run. Fixed by #1554; K12 plays the part in six builds |
| 2026-12-24 | K12 851f1e45, three builds (K12, K12B the load control on the block ahead, K12C a load of 75%), 25 runs, all completed, the first by hand (7:45 min, 282 keys, 1,427 turns) | Every load and part; the packed code; the player's folder | **0 late blocks and no crash in all 25 runs**, `moves` too, where both builds of K11 crashed. Average / peak load, K12 beside K11A: demo 24.2 / 42.9 (31.8 / 55.9), full mix 36.1 / 74.8 (48.0 / 84.1), voices 39.9 / 81.3 (46.4 / 81.4), songs 29.9 / 97.3 (38.9 / 111.1), everything at once 49.3 / 93.6 (63.4 / 107.6). By hand: 0 keys dropped, a key waits 23.9 ms at most, peak 79.8%. `DBOY_PACKED_MORE`: pass, ON, as is the packed ITCM code: `picture` 982 ms and `sound` about 4,540 (K11A 1,143 and 7,160), 0 late in `moves`, gap 949 us (limit 966), a sample's KB no slower. Three misses, none heard: a song kept while playing held one pass of the main loop 39 ms (K9 23, limit 30); the card check takes 2,230 ms (K11A 1,890; this card also holds more files); a picture in PRESETS SCROLLED took 106 ms (K11C 69). **The player's folder: pass.** `/CATHODE` became `/MY FOLLY`, and every song but the one being played is the same file, byte for byte. The length of the first and the second start was not compared |
| 2026-12-24 | K12 851f1e45, `vending`, `mirror`, `slots`, songs, against `tools/board_cost.py` on the same code | The code in fast memory chosen from the songs (#1193, #1523); what a lane's effects cost (#1239) | **The list stays:** the full mix peaks at 74.8% (limit 86.4) and effects are cheaper than estimated: CRUSH, DELAY and ROOM on three lanes 11.8 points on the full mix and 8.5 on the demo (estimate 16). One lane: CRUSH 1.4, DELAY 1.3 to 1.9, STUTTER 1.3, CHORUS 1.9, ROOM 2.3, RESONATOR 2.9, PHASER 3.2; DELAY on ten lanes 11.2. **Miss: the songs cost more than the model says.** Peaks without the load control: VENDING MACHINE 85.0% (70 expected), MIRROR BALL 75.1% (64). Average load, card / model: VENDING 43.1 / 26.1, MIRROR 45.5 / 27.1, TWO WEATHERS 36.3 / 28.6, NIGHT MAP 32.4 / 22.2, RUSH HOUR 31.3 / 17.9, FAULT LINE 31.2 / 19.7; the full mix agrees, 36.1 / 34.8. So don't plan a song's room from the model until it is fitted to these (#1523) |
| 2026-12-24 | K12 851f1e45, K12B and K12C | The load control on the block ahead (#1164); how slow pages get at 75% | `DBOY_AHEAD_LOAD`: pass by its numbers, ON since #1680; by hand on K15. 0 late, `behind_us_max` 1,172 (limit 1,451), pictures under 33 ms in the parts it is judged by, and far more of the effects kept: with twelve of them VENDING MACHINE gives up 0 rungs on average (6.3 without), MIRROR BALL 0.6 (5.4), KITE SEASON 3.7 (5.6). `busy_us_max` reached 4,268 in KITE SEASON (the limit was 4,000, a guess; it is 6,000 now). `DBOY_FILL_LOAD`: owed by hand; 0 late, and the frames a second, K12 to K12C: SONG KNOBS 30.3 to 30.3, with the pedal 34.8 to 30.2, PLATE SIZE 32.2 to 32.2, PUNCH TAPE 37.0 to 26.7, PRESETS SCROLLED 28.2 to 15.8, SONGS LOADED 27.1 to 20.9, SIX KNOBS RECORDED 30.4 to 24.3. The slowest picture of a sound page took 51 ms (PRISM's FILTER, DRUM's EXCITE), 26 on K12 |
| 2026-12-24 | K12 851f1e45, every run | The fastest way to write PRISM's filter (#1590) | `bench filter16_cycles`, 16 samples of one voice, the same in every run: `svf` 701, `svf_apart` 524, `svf_two` 498; `ladder` 1,633, `ladder_scaled` 1,344, `ladder_apart` 1,363, `ladder_two` 982. **Decided:** `svf_apart` (25% faster) and `ladder_scaled` (18%) go into PRISM. `ladder_two` beats the best single form by 27%, just over the quarter asked for; `svf_two` by 5%, so not |
| 2026-12-24 | K13 86bf0de1, four builds (K13 the sound's code from SDRAM, K13B main, K13C, K13D), 34 runs, all completed, the first by hand (1 min, 64 keys, 130 turns, five starts from power off) | Every load and part; faults; start-up (#1559) | **0 late blocks and no crash in all 34 runs.** Main, average / peak load: demo 24.8 / 43.0, full mix 36.3 / 74.8, voices 39.6 / 81.0, songs 32.2 / 97.8, SUNDAY RADIO 44.1 / 86.6, VENDING MACHINE 43.3 / 83.5, MIRROR BALL 45.8 / 78.9, everything at once 49.4 / 90.2, every knob at once 35.7 / 86.3 (#1603), two knobs or TEMP on four Starters at most 108.6 with 1 block over its own time. **Start-up: pass** for `picture` (1,001 ms, limit 1,143) and `presets` (81 after `scenes`, limit 100), and five starts of five; a player's first sound (limit 2 s) is still to be read, as a session's start does more. Keeping a song: 29 ms playing, 88 stopped (#1661; #1666 came after this card). By hand 0 keys dropped, a key waits 9.1 ms at most. Nobody has said how many quick taps did nothing (#1626) |
| 2026-12-24 | K13 86bf0de1, K13 against K13B | A third of the sound's code run from SDRAM (#1176) | `DBOY_PACKED_SOUND`: fail. Nothing was late, but peaks in songs are 9 to 18 points higher (limit 6): TWO WEATHERS 114.2 / 97.8, NIGHT MAP 104.3 / 87.8, FAULT LINE 102.6 / 84.3, SUNDAY RADIO 103.0 / 86.6, VENDING MACHINE 97.7 / 83.5. The load control gave up effects where main gave none (SUNDAY RADIO 3.0 rungs on average, VENDING MACHINE 2.2). Average load 2.2 to 3.6 points higher in `slots`, where nothing is given up. So code from SDRAM is dear, and compiling it smaller is the way to the room (K14) |
| 2026-12-24 | K13 86bf0de1, K13C and K13D against K13B | PLATE's lines fetched ahead (#1599); the rest of the panel's code packed (#1176) | `DBOY_PLATE_FETCH`: fail. The copier works (`found` 178,387, `missed` 18), but average load falls 0.2 points over the three PLATE parts (36.1 / 36.5, 23.5 / 23.9, 38.1 / 37.8; limit 0.3), less than ROOM and CLOUD moved by themselves. `DBOY_PACKED_PANEL`: owed by hand. By numbers it passes: average load within 0.6 points, 0 late in `moves` with songs loaded and presets scrolled, gap 753 us (758), `picture` 59 ms later (limit 150). One picture in PRESETS SCROLLED took 99 ms against 87; K12 had 106 there without the option |
| 2026-12-24 | K13 86bf0de1, K13D against K13B, read again | The rest of the panel's code packed (#1176) | `DBOY_PACKED_PANEL`: pass, ON, by the numbers above. K14 plays it by hand (fast keys and knobs, save, load, UNDO, a MIDI export); until then the option stays, as the way back |
| 2026-12-24 | K14 c659e691, four builds (K14 everything new, K14B the smaller sound code, K14C main, K14D the memory's burst), 49 runs, all completed, the first by hand (4 min, 190 keys, 213 turns) | Every load and part; faults; keeps (#1661) | **0 late blocks and no crash in all 49 runs.** Main (K14C), average / peak load, K13's main in brackets: demo 23.8 / 41.2 (24.8 / 43.0), full mix 33.9 / 72.6 (36.3 / 74.8), voices 39.7 / 81.5 (39.6 / 81.0), songs 28.8 / 95.3 (32.2 / 97.8), SUNDAY RADIO 35.3 / 83.5 (44.1 / 86.6), VENDING MACHINE 36.5 / 83.1 (43.3 / 83.5), MIRROR BALL 41.9 / 75.9 (45.8 / 78.9), two knobs or TEMP on four Starters 98.3 at most (108.6), with no block over its own time. Over 47 parts both cards played main is 2.4 points cheaper on average (#1665, #1671 and what else came in). Keeping a song: 26 ms playing (29; limit 30), 84 stopped (88; limit 50, still open: #1662). By hand 0 keys dropped; a key waits 16.4 ms at most. RUSH HOUR, DOORS HELD was not reached: its run was cut at 120 s (#1750) |
| 2026-12-24 | K14 c659e691, K14B against K14C | The sound's code compiled for size (#1176) | `DBOY_SMALL_SOUND`: fail. Nothing was late, but average load is up to 4.5 points higher (limit 2.5): SUNDAY RADIO 38.9 / 35.3 and with TEMP 45.9 / 41.4, VENDING MACHINE 39.9 / 36.5, PUNCH TAPE 44.3 / 40.8. Peaks: SUNDAY RADIO 89.2 / 83.5, with TEMP 80.8 / 71.4, PLATE SIZE 80.3 / 73.3 (limit 5). The load control gave up more (NIGHT MAP 1.0 rungs on average against 0, MIRROR BALL under hands 2.5 against 0). Over 50 parts 1.3 points on average, 2.6 at the peak. Of VENDING MACHINE's extra 1.6 units GRAIN is 0.8 and the sampler 0.7; the full mix's dearest step costs 1.6% of a block more |
| 2026-12-24 | K14 c659e691, K14 against K14B | What was new: two effects and a comb, BOW, SWITCHYARD, FINDS and the knock (#1612, #1102, #1155) | By numbers all but BOW pass, and what players hear and feel is owed for each. Over 50 parts where nobody uses them they cost 0.2 points on average. In units of a card's log over NO SLOTS: `DBOY_BAD_LINE`: pass, 0.99; `DBOY_ICE`: pass, 0.83; `DBOY_COMB`: pass, 0.79; all three were heard on the card and nothing sounded wrong, so they are on for everybody and their options are gone (RESONATOR 1.19). `DBOY_RIDE`: owed by hand, VENDING MACHINE 41.4 / 85.4 with the depot against 39.9 / 85.2. `DBOY_FINDS`: owed by hand, `DBOY_KNOCK`: owed by hand; their pages over a song take 27 ms a picture at most; the steps by hand were not played. `DBOY_BOW`: owed, average load of the full mix's synth lanes on CELLO 34.5, REED 33.4, FLUTE 31.7 against PIPE's 30.9 (limit: no more than PIPE), peaks 70.9, 68.6 and 62.6 against 73.7; to be measured again on K15. It was heard and nothing sounded wrong, so it is on for everybody since 2026-12-25 (#1612) |
| 2026-12-24 | K14 c659e691, K14D against K14C | SDRAM bursts of one word (#71) | `DBOY_SDRAM_BL1`: owed by ear. By numbers it passes and gains nothing: full mix 33.9 / 72.4 against 33.9 / 72.6, everything at once 48.4 / 90.3 against 48.0 / 89.8, 0 late, no hang |
| 2026-12-25 | K15 acaa9f31, three builds (K15 everything new, K15B main, K15C the commit before #1709), 39 runs by itself, all completed; the run by hand skipped | Every load and part; faults | **0 late blocks and no crash in all 39 runs.** Main (K15B), average / peak load, K14's main in brackets: full mix 36.2 / 78.0 (33.9 / 72.6), songs 29.9 / 99.5 (28.8 / 95.3), SUNDAY RADIO 36.8 / 94.2 (35.3 / 83.5), VENDING MACHINE 37.0 / 84.7 (36.5 / 83.1), MIRROR BALL 44.3 / 77.5 (41.9 / 75.9). Over 33 parts main is 2.4 points dearer on average, 1.1 of it #1709's. The load control uses the block made ahead: `voices gov` keeps its 31 voices and all its effects (it gave up 8 rungs and more on K14), at 57.8 / 127.2 with 0 late. `busy_us_max` 3,608 (limit 6,000), `behind_us_max` 1,170 (limit 1,451), both on KITE SEASON with twelve effects. Keeps were not timed: they come in the run by hand |
| 2026-12-25 | K15 acaa9f31, K15B against K15C | The sound's code compiled for size, second form (#1709) | Fails its limits and stays in: nothing was late, and there is no room to undo it. Average up to 3.1 points higher (limit 2.5): PUNCH TAPE 43.8 / 40.7, HALL SIZE 42.2 / 39.2, SONG KNOBS AND PEDAL 56.0 / 53.2. Peaks: SUNDAY RADIO 94.2 / 86.1 (limit 5), PUNCH TAPE 92.0 / 80.2, PRESETS SCROLLED 117.4 / 106.1 (limit 10). Over 33 parts 1.1 points on average, 3.7 at the peak. What lifts SUNDAY RADIO's peak is to be found, and only that put back at speed (#1176) |
| 2026-12-25 | K15 acaa9f31, K15 against K15B | SDRAM bursts of one word (#71) | No gain, option taken out: with it (and all that is new) 33 parts cost what they cost without, 0.0 points on average |
| 2026-12-25 | K15 acaa9f31, K15, `new pages gov` | STEP as a house (#1690) | `DBOY_HOUSE`: pass, on in its own change: 0 late, pictures 28.2 ms at most (limit 33). STEP LANE BY LANE on RUSH HOUR 28.4 / 100.2, one block over its own time and none late; STEP TURNED 28.0 / 60.9. By hand and eye: owed (#1206) |
| 2026-12-25 | K16 f285f0d3, two builds (K16 what a player gets, K16B the same with the sound's code in SRAM, LAMP and CREASE), 26 runs by itself, all completed | Every load and part; an hour of random hands; faults | **No crash. 0 late blocks in all 20 runs of songs, tours and loads.** The hour of hands had 13,697 late in 34 of its 60 parts, gaps of 1.8 to 5.7 ms: with a card on the table the panel walked the whole sample list while it held the audio (#1850, mended). Average / peak load, K16: full mix 36.2 / 78.1, songs 30.1 / 79.4, SUNDAY RADIO 36.6 / 69.9, VENDING MACHINE 39.8 / 66.5, MIRROR BALL 45.5 / 78.4, with twelve effects KITE SEASON 51.3 / 122.4 (2 blocks over their own time). Every synth lane on BOW against PIPE: CELLO 33.4 / 30.4, REED 32.1, FLUTE 30.9, all peaks under PIPE's 74.7; CELLO FROM SILENCE 24.0 / 61.6. That settles BOW but for hands and ears (#1206) |
| 2026-12-25 | K16 f285f0d3, K16B against K16 | PRISM, FM and COLOUR run from RAM_D2 and RAM_D3 (#1176) | `DBOY_SOUND_IN_SRAM`: pass, now the only build. On the runs it is judged by, averages move by -0.3 to +0.1 points (limit 0.5) and peaks by -1.3 to +1.2 (limit 2), 0 late, and it starts. Elsewhere the most is SONG KNOBS AND PEDAL, 56.3 / 55.3 on average, and +3.6 at one peak of the `slots` tour, where others fall by as much. The picture comes 11 ms later (1,043 ms) |
| 2026-12-25 | K16 f285f0d3, every run | A song that lands trades only what its bar reads (#1773, #1790) | Pass. `step` at most 101,753 cycles (limit 125,000; K15 up to 189,000), 0 late in the Starter runs. Peaks with twelve effects: VENDING MACHINE 94.3, MIRROR BALL 115.2, KITE SEASON 122.4 (K14: 108.7, 131.5, 124.9). By hand: owed (#1206) |
| 2026-12-25 | K16 f285f0d3, K16B, `slots` | LAMP and CREASE on a lane (#1612) | `DBOY_LAMP`: pass on nothing late, limit missed and accepted: 1.15 units over NO SLOTS (limit 1.05; 0.86 counted). `DBOY_CREASE`: pass on nothing late, limit missed and accepted: 1.67 (limit 1.35; 1.11 counted). Beside them PHASER 1.45, RESONATOR 1.20, BAD LINE 0.95, ICE 0.82. On average they add 2.8 and 4.1 points of a block to a lane. The load control now counts them at 1.19 (0.04 for the match added since) and 1.67. Both are on for every player; K17 times them in songs (#1825) |
| 2026-12-25 | K17 782ebf4c, the release candidate, one build, 23 runs by itself, all completed | Every load, part and page; another hour of random hands; faults (#1825) | **No crash. 0 late blocks in all 154 parts and 76 views.** The hour of hands (seeds 60 to 119) had none, where K16 had 13,697: that settles #1850. The longest hold of the audio is 277 us (a song that lands, `SongLoads::tick`), then 190 (PASTE). Average / peak load in the songs: KITE SEASON 47.8 / 89.0, LEMON SODA 47.4 / 87.1, TWO WEATHERS 33.1 / 80.0, RUSH HOUR 34.6 / 76.9, SUNDAY RADIO 36.7 / 71.5; full mix 35.0 / 76.2, MIRROR BALL 45.5 / 78.2; twelve effects on KITE SEASON 54.3 / 122.6. `step` at most 117,678 cycles (limit 125,000). Sound 5.2 s after power-on, picture 1.1 s. Limits missed, none of them heard: songs are 0.5 to 6 points dearer on average than K14's (they have effects and new notes since; the peaks are lower); a keep while playing holds the panel up to 49 ms (limit 30, #1661); in 32 of the 60 minutes of hands a picture took over 33 ms (385 at most), and one pass of the main loop took 456 ms while playing; `PRESETS SCROLLED` had one of 82 ms (K14: 60), the samples' half of it mended since (#1873) |
| 2026-12-25 | K17 782ebf4c, `slots`, `new effects gov` | SINGER on a lane; LAMP and CREASE again (#1612) | SINGER: pass on nothing late, limit missed and accepted: 1.74 units over NO SLOTS (limit 1.65; 1.45 counted). LAMP 1.23 with its match, CREASE 1.66, the three on one lane 4.53. Beside them PHASER 1.46, RESONATOR 1.18, BAD LINE 0.97, ICE 0.86. The load control now counts SINGER at 1.74 and LAMP at 1.23. Every effect's place, its knobs turned over VENDING MACHINE: no picture over 29 ms |
| 2026-12-25 | K17 782ebf4c, `views`, `engine views` | Every page after its polish; SCOPE beside MIX | Pass: no picture over 33 ms. The dearest is SCOPE, 28.1 ms still and 26.7 with a knob turning; MIX 26.8 and 22.1. SCOPE by eye: owed (#1206) |
| 2026-12-27 | K20 and K20B 0a06548f1, one commit, 28 runs and one, all completed but run 14 | Every load, part and page on a main whose start, drivers and C library changed; 90 minutes of random hands, seeds 150 to 239 (#1176, #1896) | **One crash, mended (#2145):** 242 s into run 14 (`HANDS 153`) `Resolver::moved()` read address 0: the audio interrupt had let a sound on trial go between two instructions of the main loop's look at it. Run 14's last seven minutes of hands weren't played. **0 late blocks in all 257 parts and views.** Average / peak: KITE SEASON 48.9 / 90.1 (counted 49.5 / 78.4), LEMON SODA 46.4 / 85.7, SUNDAY RADIO 39.9 / 66.1, RUSH HOUR 34.7 / 89.5, FAULT LINE 33.9 / 55.0, TWO WEATHERS 33.4 / 67.5, NIGHT MAP 31.5 / 53.7. Twelve effects, all of them there this time: KITE SEASON 70.5 / 95.7, MIRROR BALL 69.0 / 96.2, the governor a little at work in both. `step` at most 119,706 cycles (125,000), the longest hold 287 us, 5,180 B of stack free. Limit missed, not heard: a keep while playing held the panel 99 and 164 ms once each in 221 keeps (30, #1661); stopped 25 (40). In 7 of 83 minutes of hands a picture took over 33 ms (39.6 at most; K17: 32 of 60, 385) |
| 2026-12-27 | K20 0a06548f1, ten starts, `by hand` | Five cuts to the start, the drivers and the C library (#2062, #2066, #2068, #2071, #2073) | Pass on what was tried: `unpacked` 408 or 409 (450), a picture 1.06 s after power-on, 10 clean starts, all knobs both ways, all lane keys, 9,018 MIDI events in and 42,740 out with no error, no key lost, `audio_failed` 0. Not tried: the card out and in while it plays, and seven keys nobody pressed in the six minutes (large ring, `+`, dot, `−`, small ring, and on the right the ones for SOUNDS and DECK) |
| 2026-12-27 | K20 0a06548f1, `slots`, `new effects gov` | A lane's effects again (#1612) | Pass. Units over NO SLOTS: SINGER 1.38 (K17: 1.74), CREASE 1.17 (1.66), LAMP 1.22, the three on one lane 3.67 (4.53), PHASER 1.45, RESONATOR 1.20, ROOM 0.98, BAD LINE 0.96, ICE 0.84 |
| 2026-12-27 | K20 0a06548f1, `projects first`, `saves and loads`, `sound lists` | The first look at PROJECTS (#1893); SOUNDS with 1,352 samples on the card (#1873), with the presets (#1884) | Pass: PROJECTS 6 ms and a first save 97 (limit 100; K17: 456 once); SOUNDS 26.6 ms a picture at most (33; `PRESETS SCROLLED` 26.6, K17: 82) |
| 2026-12-27 | K20 0a06548f1, `views`, `worlds`, `new engine gov` | HOME and WORLD say who plays a lane (#1908); MODAL, STRING, METAL and GRAIN from RAM_D1 (#1176) | Pass: HOME 18.1 ms, every World's page 27.4 at most, no other over 27.3; TYPE through every engine 49.3 / 83.5 with no late block |
| 2026-12-27 | K20B 0a06548f1, `worlds` | Four Worlds a Ground | `DBOY_FOUR_WORLDS`: pass on nothing late, peak limit missed and accepted; the option is gone since (#2148): 0 late blocks, no effect given up, governor 0. FOUR WORLDS 50.2 / 92.2, with TEMP 51.2 / 92.9: the peak is 2.8 points over KITE SEASON's, where the limit was no higher; accepted, as the part is the two dearest Worlds twice at 240 BPM. The Worlds each in turn cost the same with the option as without |
