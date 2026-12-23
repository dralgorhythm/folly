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
| **ARM build** (`check_all.sh` full, or `cmake -S firmware -B firmware/build`) | any machine with arm-none-eabi | it compiles for the M7; memory map and sizes (`--print-memory-usage`: FLASH, ITCM, DTCM, RAM_D1); `tools/fp_profile.py` F64 audit; `tools/boot_check.py`: no interrupt is on without a handler after start-up; `tools/pack_image.py --check`: the texts and tables unpack as the linker made them, and no interrupt needs them; `tools/stack_check.py`: the deepest page over the deepest audio block fits the stack | anything after the SDRAM set-up |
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
   `cmake -S firmware -B firmware/build && cmake --build firmware/build -j`. Note the `--print-memory-usage` lines.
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
  renders) and `block_gap_us_max` (the longest from one block's start to the next's; 726 is a block), I2S errors, degrade level, LCD frame time (last and slowest since boot),
  tiles sent, free SDRAM, where the stack lives (`stack_at`: 0x2002... DTCM, 0x2405... AXI) and the least stack ever left
  free (`stack_free_min`, bytes; 0 = it reached its bottom), which codec registers did not hold their init value
  (`codec_readback`, 0 = all held; see `codec/Dac.h`) and the staged options the build was made with (`staged ...`), plus the card test's result (`soak ...`, below),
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
round and round. INFO, SETUP, the three bars twice does the same without the file. Any key, lane key or knob ends it and gives the song in memory back. Any build
does this. With `NEMDIAG.TXT` on the card too, the start and each lap **add** a line to it (and so does the usual block after the STOP), so nothing is
written over until the next power-on:

`show lap=1 uptime_s=... lap_ms=... overruns=0 late_blocks=0 load_max=43.0% load_avg=20.1% degrade=0 i2s=0/0 late_allocs=0 stack_free_min=... card_restarts=0 lines_lost=0`

`load_max` and `load_avg` are that lap's own; every other number counts from power-on. `lines_lost`: lines the card did not take.

**The run:** both files on the card (empty `NEMDIAG.TXT` first), headphones on, power on, hands off for two hours (38 laps or more), then STOP, wait 5 s, power off
and copy `NEMDIAG.TXT` and, if there is one, `/MY FOLLY/CRASH.TXT`. The first lap is apart: it has the start's one-off work in it.

| What | Pass | A fail means |
|---|---|---|
| `show start` lines | exactly one, and laps 1, 2, 3 ... with none missing | it restarted, or the main loop stood still |
| `overruns`, `late_blocks` | the same in the last lap as in lap 1, and `overruns` 0 | the sound dropped |
| `i2s` | 0/0 in every lap | the audio transfer slipped |
| `load_max` | 85% or less in every lap (K9: 78 to 85%, none late; a block is late from about 93%), and the last ten laps' highest at most 3 points over that of laps 2 to 11 | too little room, or something that grows |
| `degrade` | 0 in every lap | the governor took something away from a song that should fit |
| `lap_ms` | laps 2 on within 100 ms of each other | the song lost time |
| `stack_free_min` | 2048 or more, and no lower after lap 3 | something goes deeper with time |
| `late_allocs`, `card_restarts`, `lines_lost` | 0 in every lap | memory taken while playing; the card, or its socket |
| By ear and eye | no click, gap or stuck note in the last five minutes; LED0 and LED1 dark | |

60% is the demo's highest measured load with every lane on (45.3%, K7R) with room for what has landed since; lower it once a run is in the log. The
card is only written once a lap here: the run that works it hard is K8's `long` one.

### A board session in one card load (`NEMRUN.TXT`)

Build the card with `-DDBOY_BOARD_SESSION=ON`: a normal build leaves the runner out (13 KB of flash) and ignores `NEMRUN.TXT`.

A file `NEMRUN.TXT` at the card's root holding `K0` makes the build step through the run table in `board/Session.cpp` by itself:
each run sets the clock (520/550) through a restart (RTC backup registers), builds its
scene (DEMO, or the §8.1 stress project `app::makeStressProject`), plays it with no one at the keys, and appends a block to
`NEMDIAG.TXT`: the usual diagnostics plus each part's cost in units, the display split (raster/hash/send µs per frame, per screen in
the tour) and a 16-sample kernel bench (direct, indirect, ITCM). `NEMRUN.TXT` names the next run while one plays, so a hang plus a
power cycle logs it and moves on. The screen shows `K0 RUN n/N`, then `K0 DONE`. Run sheet: `/mnt/project-files/board/k0-run-sheet.md`.
Without the file nothing of this runs.

**K1** (`NEMRUN.TXT` = `K1`, run sheet `/mnt/project-files/board/k1-run-sheet.md`) uses the same runner with its own table. It
starts with two runs where the screen asks a person for key taps (`TAPS A/B`; display pass 0, then 4000 µs), then the stress scene
with each effect (comp, chorus sends, an amp), then the screen tour at both display budgets. Each block adds `fx_units_x100` (mix, amp, delay, reverb, chorus, comp), `worst_block` (the sections, note
starts and effects of the costliest block), `input` (S07: keys, turns, dropped, max wait in µs) and `pass_us_max`.

**K8** (run sheet `/mnt/project-files/board/k8-run-sheet.md`) is one build with everything staged for faults on: `DBOY_CRASH_GUARD`,
`DBOY_I2C_RECOVERY`, `DBOY_I2S_RECOVERY`, `DBOY_KEEP_PLAYING`, and both drills, which only these runs start: once the session is over the
card plays like any other. Two runs by hand (play; power pulls), then by itself: the recovery drill, the crash drill (its five restarts are the
run), the demo, the voice stress, the six dearest presets, the views that move most and WORLD on every world (`board/SessionViews.h`: a
`view` line each, still and with a knob turning), and last two hours with a `long` line every 10 minutes. Runs that play the person's own
song write a `start` line at each start: power-on or not, the crash, and the song that came back (tempo, CRC, levels).

**K9** (run sheet `/mnt/project-files/board/k9-run-sheet.md`), the release candidate's card: one run by hand, then by itself every load, late block and frame
time, and last the demo for two hours (`show` lines, limits above). Build it with `DBOY_BOARD_SESSION`, `DBOY_SEQ_CYCLES`, `DBOY_CODEC_SETTLE`, `DBOY_KEY_LEVEL`,
`DBOY_LCD_SOFT_EDGES`, `DBOY_LCD_ID`, `DBOY_DIM` and `DBOY_SDRAM_TEST` (a session tests the memory once, on the way into its `memory` run). With the two drills
as well it does K8's fault runs too. `board/SessionParts.h` plays the songs, the chords and the moves (a card on the full mix, kits, presets, a Round, knobs
recorded): a `part` line each, written as the part ends, with its own load, late blocks, longest gap, voices, governor and frame times.

| `part`, `view` and run | Pass |
|---|---|
| every run's block, every `part` and `view` line | `late_blocks` 0 and `overruns` 0, but for `5 LANES, PLAY FIVE TIMES`, `KITS` and `SONGS LOADED AND UNDONE`: read `block_gap_us_max` there (726 is a block) |
| songs, demo full | `load_max` 80% or less, `governor=0` |
| full mix, voices, presets, chords on six lanes, `CARDS` | `load_max` under 100% |
| views | `frame_us_max` under 33,000 (30 pictures a second). Another World's backdrop goes out over several pictures; `whole_us_max` is how long until all of it is there (WORLD CHOOSER: 75,000 to 99,000 as one picture on K10) |
| memory | `burst=2 pipe=2` and `burst=1 pipe=2`: `errors=0`, `refresh_error=0` |

**K10** (played 2026-12-23, results in the log; run sheet `/mnt/project-files/board/k10-run-sheet.md`): the packed code against the plain one, two builds of one commit on one card, both with
`DBOY_BOARD_SESSION` and `DBOY_SEQ_CYCLES`. The packed one (`DBOY_PACKED_CODE`) is in the root: a run by hand, then the demo, the full mix, K9's four late-block runs (voices, the dearest presets, chords, moves: now 0 late, first second included), GRAIN at its densest at
its own pitch and an octave up, everything at once (`SONG KNOBS`: 16 gliding on ten busy lanes; then the pedal sweeping 32 more, the dearest a player can ask for: 109% in the emulator), the views, the engine and effect scenes, the pages on the full mix, the worlds and three laps of the demo. At its end the session moves `_next/Drumboy_Pro_Fw_K10A.bin`
to the root and restarts: the bootloader installs the plain one, and `K10A` does the same runs without the hands. If the screen asks for a power cycle there, the
bootloader did not see the file after a reset. Every block says `packed=1` or `packed=0`. Limits: the packed build at most 1 point of load and 1,000 us of `frame_us_max` above the plain one, `picture` at most 150 ms later; GRAIN's cost is lane 1 in
`units_x100` (six grains, on average) and in `worst_block` (eight).

**K11** (run sheet `/mnt/project-files/board/k11-run-sheet.md`): one build, or up to four of one commit when options wait for an A/B. The first plays by hand, then K9's loads and parts again, the five songs, the views
with the pages under the first ones and SOURCE on a lane a world plays, the worlds and three laps of the demo. If the card holds `_next/Drumboy_Pro_Fw_K11A.bin`, made with
`-DDBOY_CARD_BUILD=A`, the first installs it at its end and `K11A` does the same runs without the hands; then `K11B` and `K11C` the same way. Limits as K9's, and 0 late blocks everywhere.

**K12** (table `kK12` in `firmware/src/board/Session.cpp`): up to four builds of one commit, handed over as on K11, but each later build plays only what its question needs, about 70 minutes
in all. K12 plays by hand, then the dearest mixes, the songs, the changes and the pages; `K12A` is `DBOY_FILL_LOAD` (frames a second in each part), `K12B` is `DBOY_SDRAM_BL1`, `K12C` is
`DBOY_SONG_STAGE` (SONGS LOADED AND UNDONE). A later build is compared with K12, run by run by its name. Limits as K9's, and 0 late blocks everywhere but in `K12A`.

### Staged changes (A/B builds)

Every pull request builds the firmware once with all the options that are OFF turned ON together (`tools/staged_build.sh`), so declare a staged option as one `option(DBOY_... OFF)` line in `firmware/CMakeLists.txt`.

Changes that only the board can judge land behind a CMake option that defaults to **OFF**, so main always builds what was
last verified. To test one, build it both ways from the same commit and install each by SD in turn:

```
cmake -S firmware -B build-a && cmake --build build-a                        # A: as shipped
cmake -S firmware -B build-b -DDBOY_KEY_LEVEL=ON && cmake --build build-b    # B: the staged change
```

Run the same scene on both, keep both `NEMDIAG.TXT` files, and log them. When B passes, the PR that logs it flips the default
to ON and moves its row from **Open board checks** to the log; the next change to that code takes the option out.

| Staged option | Decided by | Waits for |
|---|---|---|
| `DBOY_AUDIO_AHEAD` | Its row below: the timed session with it (K11C) and without (K11A) | K11, #1164 |
| `DBOY_SONG_STAGE` | Its row below: the timed session with it and without | the next timed card, #1104 |
| `DBOY_PACKED_PANEL` | Its row below: the timed session with it (K11) and without (K11A) | K11, #1176 |
| `DBOY_SDRAM_BL1` | Its row below, an A/B. The memory test passed with it on K9 | K12, #71 |
| `DBOY_CODEC_SETTLE` | Its row below, with headphones | #1206, #73 |
| `DBOY_LCD_SOFT_EDGES` | Its row below, with headphones | #1206, #75 |
| `DBOY_KEY_LEVEL` | Its row below, by hand | #1206, #74 |
| `DBOY_DIM` | Its row below, by eye and with headphones | #1206 |
| `DBOY_KNOCK` | Its row below, by hand, once the page is whole | #1155 |
| `DBOY_FINDS` | Its row below, by hand, once its places are built | #1102 |

The rest are tools, not choices: `DBOY_BOARD_SESSION`, `DBOY_FILL_LOAD`, `DBOY_SEQ_CYCLES`, `DBOY_SDRAM_TEST`, `DBOY_LCD_ID`, `DBOY_RECOVERY_DRILL` and `DBOY_CRASH_DRILL`.
`DBOY_CPU_520` is ON and has an OFF side worth keeping: 550 MHz ran in K0, without the boost bit.

`tools/board_checks.py` (in `check_all.sh` and CI) holds these tables to the log. The log gives a staged option's verdict right after its name, `DBOY_X`: pass, fail
or owed; one that passed and is still OFF fails the check, so the pull request that logs the pass turns it on. The last cell of a row says what it waits for, a card
or an issue; when that card is in the log, the check fails until its results are read into the row.

### A board session, step by step

1. Put `NEMDIAG.TXT` on the card with the test build. Power on; note LED2 blinking and the boot image.
2. Run the checks the PRs under test list (see **Open board checks**), in order.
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
3. Build with the debug hook (on by default, `DBOY_DEBUG_HOOK`) and keep the ELF of the flashed build.
4. `tools/board_script.py tools/board/smoke.txt` (boots, answers PLAY, fits its audio budget, two screenshots), then
   `tools/board_script.py -c "boot; status; cycles 5"`. `board_script.py -h` lists every command.
5. Profiles: `tools/board_bench.py` (load per preset), `tools/board_profile.py OUT.json --play` (PC samples per function).
   These sample over SWD, so they work without SWO.
6. The measurement playbook (memory latency, SDRAM test, ISR entry delay, LCD timing with a logic analyser) is
   `docs/HARDWARE_AUDIT.md` § Performance audit and profiling playbook.

## Open board checks

Each row is a merged change that only the board can confirm. Move it to the log when done.

| PR | What to check (SD-only unless marked) | Pass | Waits for |
|---|---|---|---|
| MIDI IN: the chord keyboard (M15). **Nothing has ever been played into MIDI IN on a board**, so this is the socket's first check too | A 5-pin MIDI keyboard on MIDI IN, sent to channel 1: play lane 1. Then channel 16 with the demo playing: hold a chord for three bars, let go, tap one finger, play a fast two-handed run while a song loads. Then channel 1 again with INFO (HARMONY) held | Lane 1 sounds with no late or stuck notes. On 16 no lane sounds by itself, the chord changes on the bar line, stays while held, and the demo's own chords return after. No chord stays on with no key down. `overruns` 0 | #1206 |
| Chords from a MIDI file (M15) | A `.MID` of four chords in `PHRASES`, power on, SOURCE on a KEYS lane, pick it, three bars while the demo plays | SOURCE lists the four chords, the harmony changes to them, UNDO brings the old ones back, `overruns` 0 | #1206 |
| A song led from outside (W88) | A DAW or drum machine on MIDI IN that sends clock and song position; CLOCK on MIDI, DECK's SONG page open: start it at bar 1, stop, go on, then start it from the middle of a later slot | The song is on the leader's bar each time, with that slot's mutes and cards; it ends with the song; `overruns` 0 | #1206 |
| A set's big moments as light (W105) | Play a busy Starter on HOME, then in the Loom: hold FILL to the bar and let go on it, turn ENERGY to PEAK and to BREAK, freeze the REVERB, load another song while it plays | The light is full on the bar line and sweeps up with the first hit; nothing stutters while it moves (at most 35 ms a picture by estimate); names still read easily in BREAK; `overruns` 0 | #1206 |
| CC learn (M16) | A controller with knobs on MIDI IN: hold HARMONY, turn FILTER, move a controller knob; sweep it fast for 30 s in the full mix; STOP, power off and on, sweep again | The toast names the CC, the sweep is smooth and nothing drops, `overruns` 0, and it still works after the restart (`MY FOLLY/MIDI.TXT` has one line) | #1206 |
| MORPH (M16) | An expression pedal on CC 89 (or taught: HARMONY + TEMP, then move it). Demo playing: hold TEMP, turn FILTER on three lanes and a world knob, let go; sweep the pedal slowly, then fast for 30 s, then to rest | The knobs travel together with no steps or clicks, the groove is where it was at rest, `overruns` 0. Left half way, mute two lanes and press UNDO: no click, and only the last mute comes back | #1206 |
| Old songs (O2) | PROJECTS: open a song saved by K6 or before, then one saved by K7 | K6: the message counts the old sounds converted, and the synth lanes play their own sounds, not one plain tone; K7: no such message. Both about as loud as before | #1206 |
| #75 the screen's lines: *staged* `DBOY_LCD_SOFT_EDGES` | **First without a build:** headphones on, volume up, nothing playing, on a page that stands still, then on WORLD with a scene moving. Then the build with the option: the same again, and look at small text, thin lines and flat colours for a minute | If the hiss never changed with the picture in the first half, drop SOFT_EDGES: there is nothing to win. If it did and the option quiets it, with no wrong pixel anywhere, it becomes the default | #1206, #75 |
| #71 *staged* `DBOY_SDRAM_BL1` | `burst=1 pipe=2` had `errors=0` on K9. A/B: full mix 2 min, save, load, STOP | B: sounds the same, no hang; `load_avg` and `load_max` no worse. Then the default changes: ST's own set-up for this memory family uses burst length 1 | K12, #71 |
| #74 *staged* `DBOY_KEY_LEVEL` | `NEMDIAG.TXT` on the card. Demo playing: two minutes of fast, messy playing on the lane keys and both pads, whole hands, rolls and holds; then STOP. Then hold nine dots and tap other keys | Every press sounds, no key sticks down or is missed. In a board session's block, `dropped=0` and `max_wait_us` no worse than before. The point is a missed edge: today such a key waits up to 50 ms, with this it is read at the next pass. K9 with it on: 454 key events, `dropped=0`, but `max_wait_us` 74,288 (the limit was 6,000); a song kept after a STOP held one pass for 69 ms in the same run, which may be all of it. Still to say: whether a press went missing or a key stuck | #1206, #74 |
| #73 *staged* `DBOY_CODEC_SETTLE` | Headphones in, volume low: power on five times, once with line-out into a speaker. Then a source in the line input: play the demo, open the REC page, turn a knob at once; leave and open it again; REC as soon as the page shows; play the take | No thump at power-up, or a quieter one than before (say which); sound on both outputs every time, within half a second of the picture. Opening REC no longer freezes the knobs and the picture for half a second. The take starts clean: no swell or click in its first moments. Silence on an output after a start: stop, say so | #1206, #73 |
| #161 U06 LED rules | Play the default project; hold FILL, then SHIFT + FILL; open STEP, hold a step past the long press, open a sound page | Right bar fills across each bar (three segments a beat), the whole bar blinks on the Ground's first beat, the fill gets more solid with FILL and thinner with SHIFT + FILL; left bar follows the louder side; on the sound page with the lock open keys 1-8 show the steps and the locked one blinks fast; no flicker on any bar | #1206 |
| W11 lights | Demo playing: M (left) + a lane; FX (ring with a dot, middle) + a lane key tapped twice; DECK (double ring) held, tap another Ground; INFO held, tap a chord; FILL held; REC tapped; then MOD, and STEP on the bass lane | Right bar: the top light blinks fast until the bar line, the whole bar flashes once as the change lands, FILL changes it from the press, REC turns it inside out. Lane keys: a latched throw blinks slowly on HOME; DECK shows the Grounds; the bass lane's STEP keys follow its notes. Say which of these reads at arm's length and which is only noise | #1206 |
| Lane lights for mutes and solo | Demo playing: hold the left M and tap three lanes, let go after the bar line; then MIX, hold SHIFT and tap two lanes | While M is held the lanes that sound are lit, and the three blink slowly until the bar line, then go dark; SHIFT on MIX lights only the solo lanes; let go, the selected lane is lit again | #1206 |
| PRISM card banks (part 2, #368) | A PRISM WAVETABLE lane on a BANK of 0 or more while the demo plays: turn BANK through them, then browse the PRISM bank presets | BANK shows each bank's name and the bank sounds within a moment, with no click and no `overruns` | #1206 |
| Card comes back (release review A4) | `NEMDIAG.TXT` on the card. Play a song; while it plays take the card out, wait 5 s, put it back, wait 2 s, save to an empty slot, STOP. Then the same with the song stopped. Then tap the case by the slot while a save runs | Sound never stops; both saves say SAVED (the first one waits for the card check, 2 to 8 s) and load after a power cycle; no CARD ERROR from the tapping; NEMDIAG `card_restarts` counts the two returns | #1206 |
| Long samples in pieces (release review A8) | `NEMDIAG.TXT` on the card, a stereo WAV of 10 s or more in `/Sample/KICK`. Play a song with a sampler lane; turn that lane's SAMPLE knob to the long file and press PLAY/STOP and other keys while it loads; preview it as well | Every press works at once; the lane plays its old sample until the new one starts; `max_wait_us` in NEMDIAG under 20,000 (it was 449,000 in K6). Note how long the new sample takes to arrive | #1206 |
| A song that comes in while another plays (#1104, #1163) *staged* `DBOY_SONG_STAGE` | The board session's PRESETS SCROLLED and SONGS LOADED AND UNDONE runs, or by hand: `NEMDIAG.TXT` on the card, load the full mix, PLAY, load the demo and let it land, UNDO, and again ten times | `overruns=0` and `late_blocks=0` in both runs (K10 without it: 1 and 2 in the first, 2 and 13 in the second, `load_max` 110% and 115%). In the worst block of the second, the step's cycles well under K10's 187,115: about 110,000 if memory is the whole cost (estimated). Every song starts on its first beat, and UNDO brings the old one back as it was | the next timed card, #1104 |
| Sound made one block ahead (#1164) *staged* `DBOY_AUDIO_AHEAD` | The timed session on both builds (A without it). Then by hand on B: play the pads and keys for a minute; run MIDI clock and notes from OUT to IN of the same board while the demo plays; record 10 s from LINE and play it with the song; pull the card and put it back while a song plays | B: `late_blocks=0` in every part, SONG KNOBS AND PEDAL too (K10: 1,819); `busy_us_max` < 4000; `behind_us_max` < 1451; frames in each part no fewer than A's by more than 3%. Pads feel the same (B is 0.73 ms later). No clock or note lost, tempo as steady as on A; the recording sits where it was played; no gap at the card's return | K11, #1164 |
| Brightness (release list M25) *staged* `DBOY_DIM` | In a dim room, headphones on, stopped. INFO, SETUP: turn the third knob of the top row (SCREEN) down one step at a time, 5 s a step, then up. Turn the fourth (KEY LIGHTS) to DIM and play a song. Wait 2 s after STOP, cut the power, start again. Then record audio in with SCREEN at 50% | Every SCREEN step is visibly darker and the last is still readable; no flicker; no hum or whine at any step, in the headphones or the recording. DIM is clearly lower than FULL, still legible, and dark lights are fully dark. Both come back after the power cut. A whine: say at which steps. DIM too dark to see: say so, SCREEN can ship alone | #1206 |
| The knock (#1155) *staged* `DBOY_KNOCK` | A build with the option and a card from `make_sd_content.py --knock`, by hand, 3 min: INFO, FACE twice. Listen for three knocks, then knock back on the lane keys: a slow rhythm, a fast one, all ten keys at once. Knock again while it answers. PLAY in the middle of an answer; STOP. Leave the page in the middle of an answer | It answers about a second after your last hit, in the sounds you played, softer, and stops at once when you play or leave; nothing under PLAY. The light in the far window comes with its sound; each hit of yours lights one more of the 32 lights on the shore; the smoke and the fireflies never halt; after every eight lights the evening gets darker, in a silence. The song is as it was. Estimated: 3 ms a picture, 10 at most, 45 for the one in which it gets darker | #1155 |
| A knock left on the card (#1159) *staged* `DBOY_KNOCK` | The same build and card, by hand, 2 min: on the evening shore knock three times or more, press LANE, wait two seconds, power off and on. Press PLAY. Power off and on again. Then delete `MY FOLLY/KNOCK.TXT` on a computer, copy a kept one to `FOLLY/KNOCK.TXT`, start | `YOUR KNOCK STAYS HERE` on leaving. The next start opens on the shore, its far window blinks your rhythm, no sound; PLAY plays the song on HOME at once. The start after that is as ever. With the release's file only: the knock is heard, once. `boot_ms` in `NEMDIAG.TXT` as before | #1159 |
| Cards as strangers bring them (O16) | Any of these you have, no build option: start with no card; put in a 64 GB card as sold; the same card formatted FAT32 as the manual says; a card of 4 GB or less; a card with its slider at LOCK. On each: read the message, play the demo, save to a slot, read the message. Then take your own card out while a song plays, and put it back | The message is the one in the table of `docs/STORAGE.md`, the sound never stops, and a save works on every FAT32 card. Say what the LOCK card did, whether it saved or not. With `NEMDIAG.TXT` on the big card: its `boot_card_check_ms` | #1206 |
| The demo by itself (N10) | "The demo by itself", above, on a card with a song of your own in memory: play a few notes into it, INFO, SETUP, the three bars twice, let it play 30 s, turn a knob fast | The song, its page and UNDO are as they were, and the knob changed nothing (its two hours passed on K9) | #1206 |
| Things a player finds *staged* `DBOY_FINDS` | By hand, 3 min: load the demo, PLAY, throw a lane into the echo (FX held + its lane key), hold TEMP and turn two knobs for a beat, let go. STOP. Turn the power off and on, play the demo again, do the same | `SAILBOAT FOUND`, then `KITE FOUND`, only after STOP; `MY FOLLY/FINDS.TXT` has two lines; the second time nothing is said. No click or drop at STOP, `overruns` as before. Then its page: the card from `make_sd_content.py --finds`, INFO, right arrow twice: the evening shore, two lamps lit on its road, FIND rings each of the 32; lane key 1: the kite and the boat are on the beach and move, the other six are dim shapes; turn PLACE: each other place, all dim, and the shore again; PLAY, press lane keys 1 to 8, turn FIND and PLACE: the picture stays smooth and `overruns` stays as before | #1102 |
| What the shore shows when every light is lit (#1158) *staged* `DBOY_KNOCK` + `DBOY_FINDS` | A build with both options and a card from `make_sd_content.py --knock --finds`, by hand, 3 min: on a computer write `MY FOLLY/FINDS.TXT` with the 32 ids of `kFindRows` (`app/Finds.cpp`), one a line. INFO, right arrow to FINDS; wait for the knocks and knock back twice. Knock on all ten lane keys at once there, turn PLACE back and forth, PLAY and STOP. Power off and on, open FINDS again | The picture changes on your second knock, in one step, with no half-drawn frame, and the far light stays where it was, as bright as it was. The answers come with their light. `FINDS.TXT` has a line `64`; after the power cycle nobody knocks, and PLACE has the picture as its last stop. `overruns` as before | #1158 |
| Flash space *staged* `DBOY_PACKED_PANEL`: the panel, a song's file and its loading, MIDI files, Starters, the presets' pictures packed in flash, run from SDRAM as the pages are | A/B of one commit, the option the only difference (or one build with it on, against K10's log), both with `DBOY_BOARD_SESSION=ON`: demo, full mix, the views with a knob turning, songs loaded and presets scrolled while playing. By hand: 5 min of fast keys and knobs, save, load, UNDO, a MIDI export | It starts, `packed=2` in every block. `overruns`, `late_blocks` and `block_gap_us_max` (it grows by the longest time the panel holds the audio off) no worse in any scene, songs loaded while playing above all; `load_avg` and `load_max` within 1 point; `frame_us_max` at most 1,000 above. `picture` in `boot_at` at most 150 ms later than with `packed=1` (32 M instructions more in the emulator). Keys as quick as before. Then the default changes, and the FLASH floor goes back to 64 KB | K11, #1176 |
| The player's folder takes its new name (#315) | Copy the whole card to a computer first. A card with `/CATHODE` and songs in it: switch on, look at PROJECTS, load one song, switch off and look at the card | Every song is there and loads; the card has `MY FOLLY` and no `CATHODE`; the first start is longer by one card check, the second is not | K12 |
| How slow the pages get when sound takes 75% *test build* `DBOY_FILL_LOAD` | The timed session on a build with the option and on one without. Then by hand on the first: every knob page while the densest song plays, taps and holds on the pads and keys, MIDI clock and notes from OUT to IN of the same board for a minute | The log says `fill_load=75`; `load_*` is the sound alone, as on the other build. For each part, `frames` and `ms` give the frames a second: this is the number the plan for more voices needs, no pass mark (K10 without it: 13 on SONG KNOBS AND PEDAL, 30 on SONG KNOBS, 27 on PLATE SIZE). No key missed, no clock or note lost | K12 |

## Board check log

| Date | Build (commit) | Check | Result |
|---|---|---|---|
| 2026-10-31 | release, `DBOY_DEBUG_HOOK=OFF` | SD install path | ~20 s, flash read back identical (`docs/BRINGUP.md`) |
| 2026-12-18 | Release `dd2c2aa`, no staged options | SD install path | Installed; the bootloader **deletes the previous package from `System/Firmware`** when it moves ours there: keep the stock `Drumboy_Pro_Fw_01_10.bin` off the card too |
| 2026-12-18 | Release `dd2c2aa` | #78/#79 `NEMDIAG.TXT` | `fpdscr` and `isr_fpscr` fz=1 dn=1: pass. `core_hz=550000000` with `cpufreq_boost=0` (`optsr2=0`): 550 MHz without the boost bit, opens #66. `tcm_axi_shared=0` |
| 2026-12-18 | Release `dd2c2aa` | Default project ~4 min, save, browse, STOP | `load_avg_since_boot=12.6% load_max=56.5% overruns=0`, no I2S errors, `degrade=0`, `codec_readback=0x0000`, `lcd_present_us_max=56269`, `sdram_free_kb=1264` |
| 2026-12-18 | Release `dd2c2aa` | Stack (#92/#100 pass line) | **Fail: `stack_free_min=0`.** Cause: `SharedTables::build()` (boot) had a 32 KB frame on the 16 KB stack (`-fstack-usage`); it wrote ~16 KB below the stack into the free newlib heap. Moved to the heap; largest firmware frame now 2.4 KB. Re-check on the next build |
| 2026-12-19 | Release `5117cc7`, K0 session (`NEMRUN.TXT`, 7 runs, all completed) | Clock #66, NVIC #69, stack, audio, display, bench (raw: `/mnt/project-files/board/k0-card/NEMDIAG_K0_5117cc7.txt`) | **#66 pass:** DEMO V0 `load_max` 37.1% @550 vs 39.0% @520, stress 80.9% vs 84.9% (+5%, as 550/520), 0 overruns, no I2S errors, `codec_readback=0` in every run: default flipped to 520. **#69 no change:** with SD browsing, `load_max` 85.5% vs 85.4% with audio alone, 0 overruns both ways; the option is gone since 2026-12-22. **Stack pass:** `stack_free_min` 9,860 B of 16 KB at worst (tour), so #106 fixed it. **Stress (6 synth + 4 sample lanes, every step, sends on, governor off) @520:** avg 47.2%, worst 84.9%, units per part about 1.0, sampler 3.97, **fx 10.2**, seq 0.11. **Display (S06 in):** DEMO raster 3.4 ms + hash 0.6 ms + send 3.0 ms a frame, max 15.4 ms. A full redraw (mode switch) takes 52-80 ms. A tile sends in 21k cycles idle and 32k under the stress load. **Bench (16-sample kernel):** direct 253, indirect 254, ITCM 269, flash 253 cycles a call. `isr_fpscr` 0x2300001d (IOC and OFC, was 0x18): **K0's own bench** overflowed and the sticky flags carried into the ISR read. The render raises neither (host check, 5 projects). Fixed, and the ISR now clears the flags per block. fz/dn ok |
| 2026-12-20 | K1 build `107374b` (main + #220, `DBOY_STACK_DTCM=ON`; no #219/#222), 8 runs, all completed | Stack #68, display passes #124, keys #125, effects split (raw: `/mnt/project-files/board/k1-card/NEMDIAG_K1_107374b.txt`) | 0 overruns, no I2S errors, `codec_readback=0`, fz/dn ok in every run. **#68 pass:** `stack_at=0x20020000`, `stack_free_min` 9,676 B at worst (tour), stress `load_max` 83.9% vs K0's 84.9%; DTCM 21.8 KB free on main's link: default ON. **#124:** at 4000 the longest main-loop stall drops from 52-81 ms to 5.8-8.3 ms (tour), same tiles per view at both budgets: default 4000. Passes overshoot 4 ms because the raster runs whole before the first pass (STEP raster 4.9 ms). **#125:** 246 and 520 key events, `dropped=0`, `max_wait_us` 20.8 ms at 0 and 10.9 ms at 4000 (target < 6 ms, missed until the raster splits). **Effects split (stress, half rate, governor off), units:** mix 1.32, delay 3.26, reverb 5.50 (sum 10.2, as K0); comp +2.22, chorus send +2.10, amp CLEAN on one part +4.00. `load_max` with each: 88.9%, 88.8%, 92.7%: any one effect on top of stress crosses 85% with the governor off. **Worst block** (stress) 32.3 u: sequencer 7.05 u in that block against 0.11 u average, sampler 6.7, fx 10.5, synth parts about 1.3 each; the onset is the sequencer's. `starts`/`note_on`/`patch` read 0 (not wired). A tile sends in 21k cycles idle, 31k-44k under stress plus effects. The tour blocks were cut at 2,048 B (fixed: 4 KB) |
| 2026-12-20 | K2 build 514a2128 (v10 after the flip + K2 session), 6 runs, all completed | NMPJ save/power-cycle/load (#183), full mix with the governor, P09 reverb probe, note-start split (raw: `/mnt/project-files/board/k2-card/NEMDIAG_K2_514a2128.txt`) | **NMPJ pass:** 57,843 B to slot 30, CRC e4eecaa9 equal after a real power-off (`power_on=1`), no missing samples, no fallback. **Full mix + governor FAIL:** comp + chorus + amp on stress, governor on: `load_max` 103-105%, 30 and 22 overruns, `degrade=1`. The worst block is the sequencer (11.3 u, K1 7.05 u), which the governor's shedding does not reach; architecture traced 3/4 of it to Sequencer code (timeOf divides, event heap copies). v10 stress, governor off: avg 42.5%, worst 88.8%, 0 overruns. **Effects after P09:** delay 1.63 u, reverb 4.5 u, mix 1.27, comp 0.84, chorus 2.22, amp 4.0 per insert. **Reverb is compute-bound:** cache-resident lines save 0.17 of 4.48 u. Patch builds ~5k cycles each. Display passes 5.8-8.3 ms; stack 9.5 KB free |
| 2026-12-20 | K3 build 97af0bd7 (main e90fdbd + `DBOY_SEQ_CYCLES=ON`), 9 runs, and K3B 2e62098b (Drum and Metal render in ITCM), 2 runs, all completed | Sequencer split (#295/P11 #299), full mix with the governor, FILL, demo set and DEMO V0, screen flips, Drum/Metal ITCM (raw: `/mnt/project-files/board/k3-card/NEMDIAG_K3_97af0bd7.txt`, `NEMDIAG_K3B_2e62098b.txt`) | **Demo pass:** demo set avg 14.6%, DEMO V0 18.1%; the only overrun in each is the cold spike below. **Sequencer:** worst 11.3 u to 7.8 u. Split in cycles: step 26.1k, place 8.0k for 20, queue 10.5k for 30, synth note-on 7.4k for 6, sampler note-on 18.9k for 4. The board step runs at about 1.65 cycles per QEMU instruction. Patch builds max ~900 cycles (was ~5k). P11 is late only on screen-flip edits (234 of 234), never in a worst block. FILL adds nothing measurable. **Full mix, all six effects, FAIL:** 37 overruns with the governor (fx avg 10.6 u, amp shed), 100 without (fx 13.7 u: amp 4.02, PLATE 3.91, chorus 2.03, delay 1.45, mix 1.31, comp 0.85). **Cold first-note spike FAIL:** one ~36.5 u block in the first CATHODE lane after PLAY, every boot. Cause: the PD tables were built lazily in the IRQ; fixed by #363. **K3B:** with ITCM, Drum avg 0.95 to 0.93 u and worst 1.50 to 1.42 u; Metal unchanged. Not worth the ITCM bytes. Page-flip redraw 61-82 ms, but passes stay at 8.5 ms or under. Stack 9.2 KB free |
| 2026-12-21 | K4+K5 build 8c6ea822 (main f2a055b + `DBOY_SEQ_CYCLES=ON`), 9 automatic runs then 2 played by hand, all completed | Demo set with every lane and both worlds, first-second split, full mix, PLATE miss probe (#361), DEMO V0 by hand (raw: `/mnt/project-files/board/k4-card/NEMDIAG_K4_K5_8c6ea822.txt`) | **Demo pass:** the demo set peaks at 37.5%. With all 10 lanes in and both worlds driving, avg 26.7% and max 61%, 0 overruns with the governor on or off and with FILL held. The cold CATHODE block is gone (#363): the first second is no worse than the steady state. **By hand (K5):** 0 overruns, max 54% and 63%, 392 key events, none dropped. Worst key wait 3.7 ms in the play-along, 12.5 ms in free play (a page-flip redraw). Stack 6.4 KB free at worst. **Stress:** max 92.2%, 0 overruns. Sequencer step 31k cycles (K3 26k). **Full mix, all six effects, governor on: FAIL**, 19 overruns (K3 37); amp spikes to 4.07 u before it is shed. **PLATE:** 3.88 u as built, 3.26 u with the ring in cache, so misses are 0.62 u. Prefetch A/B next |
| 2026-12-21 | K6 85f28dc0 + K6B 995e428f + K6C be66d965 (PR 599 on main 31f2ac5 + `DBOY_SEQ_CYCLES=ON`), 10 + 5 + 2 runs, all completed (the by-hand checks run was skipped) | Full mix with the governor 0 overruns (K4 19), ladder held AMP at LITE; AMP LITE 1.19 u vs full 4.43 u; voice-count stress FAILS (91 overruns, 116%, governor bottom rung); PLATE 3.47 u, fuse (W9a) and ITCM (W9b) no gain; W1 step -5%, W5 warm no gain; DELAY int16 1.57 u (K4 1.45); SD clkdiv 5 + flow: boot to ready 9.6 -> 4.2 s, card check 6.5 -> 1.8 s, WAV reads 2.5x, 0 overruns, #70's soak still owed before the default flips (raw: `/mnt/project-files/board/k6-card/logs/NEMDIAG_K6_K6B_K6C.txt`; numbers: board-budgets.md "K6 settled") |
| 2026-12-22 | K7R: main 8e7ace8f + #701, `DBOY_SEQ_CYCLES=ON`, `DBOY_SD_CLKDIV=5`, `DBOY_SD_FLOW=ON`; runs 3-10, all completed (runs 1-2, by hand, ran on 8e7ace8f without #701, which lost their log) | PRISM voice stress, full mix, demo load, a CATHODE project, card soak (raw: `/mnt/project-files/board/k7-card/NEMDIAG_K7R.TXT`) | **#70 pass, on one card:** soak 300 of 300 rounds, 39 MB, 5 card checks, `error=0`, with the demo set playing and 0 overruns; card check 2.0 s, boot 4.3 s. Default flipped to 24 MHz + flow control. **Demo:** set avg 18.3%, max 37.1%; every lane avg 26.7%, max 45.3%; 0 overruns. **Voice stress on PRISM, governor on:** 3 overruns, all in the first second (117%); after it max 93.6% with the governor on a deep rung (19) throughout. **Full mix:** governor on 0 overruns, max 85.9%; off 75 overruns, 105%. **Stress split:** max 93.2%, 0 overruns, sequencer step worst 28.0k cycles. **CATHODE project from K2:** loads, 6 sounds reset, 0 overruns. `late_allocs=0`, stack 8.8 KB free at worst |
| 2026-12-22 | K7B: K7R's commit and options with audit W12's ITCM list (29,032 B against 58,560 B), 3 runs, all completed | ITCM list A/B, one run each (raw: `/mnt/project-files/board/k7-card/NEMDIAG_K7R_K7B.TXT`) | **Level, peaks slightly better.** Max, default list / W12: stress split 93.2 / 92.0%, full mix without the governor 105.0 / 104.1% (75 / 53 overruns), demo with every lane 45.3 / 45.1%. Averages within 0.1 point |
| 2026-12-22 | K9 64b9fda98 with everything staged on and both drills, 15 runs, all completed (raw: `/mnt/project-files/board/k9-card/NEMDIAG_K9.TXT`, `CRASH_K9.TXT`) | Release candidate: faults, loads, frame times, memory, the demo for two hours | **Two hours pass:** 38 laps, 0 overruns, 0 late blocks, no recovery, nothing growing; but `load_max` 78 to 85% a lap (limit 60%, set for a smaller demo; the worst block has 6.8 u of lane H). **Songs pass:** five songs, max 78.3%, 0 late, governor 0. **Memory pass:** all six burst and pipe settings, 0 errors, no refresh error. **Recovery drill pass:** every bus freed, `pass_ms_max` 14. **Crash drill:** five crashes, five restarts, but the wait before each was cut short at an even tick, and so was the calm minute that ends a row of crashes: fixed (`board::Since`). The last was the second in a row, and the song was spared as meant. **By hand:** 14 min, 0 overruns, 454 key events, `dropped=0`, `play_keeps_failed=0` in 23, `play_keep_pass_ms_max` 23; no power pull is in the log, so that check is still owed. **Fails:** full mix 1 overrun and voices 2, all in the first second (103%, 113%), voices 20 late blocks after it; six dearest presets on the full mix 30 overruns in the first second (121%), 154 late after (98%); chords 1 late on five lanes; `CARDS` 6 late, `PLATE SIZE` 1; `PRESETS SCROLLED` 1 overrun, 3 late (114% on the demo, whose average is 32%); worlds on the full mix 11 late (95%). A block is late from about 93% up, as the interrupt can start 50 us late. **Frames:** a page's first picture 80 to 127 ms; with a knob turning 7 to 35 ms, but `WORLD CHOOSER` 96, `COLOUR` 56, `PRISM OSC` 42, Sandpile 38. The screen saver came on after 5 minutes: `SEND B` (knob) to `DECK TABLE` have no frames, nor the two `SIX KNOBS` parts (fixed: a session's runs keep the screen on) |
| 2026-12-22 | main 4efcd5bb + #703 + #705 | Knobs sampled (#703), by hand | **Fail: froze at the first knob turn.** The bootloader hands over with the encoders' EXTI interrupts enabled and #703 had removed their handlers. No crash record; found from the source and by running the image in an emulator. Fixed by #707 |
| 2026-12-22 | main e3e92a3e + #705 + #707 | Knobs sampled, the demo played by hand (raw: `/mnt/project-files/board/k7-card/NEMDIAG_KNOB2.TXT`) | **Pass:** no freeze. `knob_` lines: `raw_a` + `raw_b` equals `right` + `left` (no bounce) on every knob but bottom 1, where one blip was filtered out (208 against 206), `unsure=0`, both lines of bottom 2 and 4 switch alike. The turns were shorter than the row's ten (about 6 in all on bottom 4); top 1 and 4 were not turned. `load_max` 43.0%, 0 overruns, `boot_ms=4320` |
| 2026-12-22 | K9 64b9fda98 (every staged option on), run 2 with `DBOY_RECOVERY_DRILL`, the other 14 without | #74, #73: a stuck I2C bus, a stopped I2S transfer (raw: `/mnt/project-files/board/k9-card/NEMDIAG_K9.TXT`) | **Pass, both ON.** Drill: keys bus 3 of 3 freed, LED bus 3 of 3, audio 5 of 5 restarted, none stuck, `audio_failed=0`, `pass_ms_max=14`; its 54 late blocks are the stops themselves. The other 14 runs, two hours of the demo among them: every `recovery` count 0. Nobody was there to say what a restart sounds like |
| 2026-12-22 | K9 64b9fda98, run 3 with `DBOY_CRASH_DRILL`, the other 14 without (raw: `CRASH_K9.TXT` there) | Crash restart (`DBOY_CRASH_GUARD`) | **Pass, ON.** Five crashes (fault, error handler, main loop stuck, watchdog, stack), five restarts, five lines in `CRASH.TXT`; the kept song came back after the first four with the same CRC, and was set aside after the second crash in a row, as meant. No other line from the runs without the drill, two hours included. The count of crashes in a row was cleared at some starts (fixed in #950, host test only: K10 shows it); not known to have been tried with the guard on: an export, a start with no card |
| 2026-12-23 | K10 4eb79cf4, packed and plain, 14 runs each by themselves and one by hand, all completed (raw: `/mnt/project-files/board/k10-card/NEMDIAG_K10.TXT`) | Flash space (`DBOY_PACKED_CODE`); K9's late blocks; GRAIN's cost (#155); play kept while playing | **Packed code passes, ON.** Packed / plain: average load within 0.3 points, but for everything at once (63.1 / 61.9%); full mix peak 84.6 / 84.9%; `frame_us_max` with a knob turning, median of 52 views, 14.9 / 15.5 ms; `picture` 1,143 / 1,051 ms. The session installed the plain build by itself. **0 overruns, 0 late, both:** demo (three laps, max 88%), full mix, voices, six dearest presets, pages and worlds on the full mix; chords 0 / 1 late. **Still failing, both:** presets scrolled on the demo 1 overrun, 2 late; songs loaded and undone while playing 2 overruns, 13 / 12 late; every song knob and the pedal 20 / 5 overruns, 1,819 / 1,656 late. WORLD CHOOSER with a knob turning 75 ms, 99 on the full mix. **GRAIN:** 1.2 units on average, 1.8 in the worst block, the same an octave up. **`DBOY_KEEP_PLAYING`:** both power pulls brought the song back, at 120 and 150 BPM. By hand the pages answered smoothly; **Owed:** everything by ear (`DBOY_CODEC_SETTLE`: owed, `DBOY_LCD_SOFT_EDGES`: owed, PUNCH), the line input and MIDI IN |
| 2026-12-23 | K9 64b9fda98 and K10 4eb79cf4, run 1 of each, by hand | The song kept while it plays (`DBOY_KEEP_PLAYING`) | **Pass, ON.** K9, 14 min of playing: 23 written, `play_keeps_failed=0`, `play_keep_pass_ms_max` 23 (limit 30), 0 overruns, 0 late blocks. K10: TEMPO turned to 150 while playing, hands off for 30 s, power pulled: the next `start` line says `power_on=1`, the song loaded, `bpm=150`. A pull loses that run's own log, so K10 says nothing about the pass time; the next card's log does |
| 2026-12-23 | K0 to K10, read again (#1207) | Open checks that a card had answered and nobody had moved | #78/#79 floating point and clock registers, #80 boot, save and browse, #66 the clock: **pass**, in their rows above. **Stack** (#92/#100): **pass**, 9,080 B free on K10 after playing by hand. **The SDRAM's margin** (#71): **pass**, all six settings with 0 errors and no refresh error on K9, warm and once; a cold start was not tried. **The screen's controller** (#75): the read works, `da=00 db=80 dc=00`, the same in all of K9's runs; `format` reads 05 where the row expected 55. **Late blocks** counted on every card since K9: a whole song's load and UNDO while playing drops 12 or 13 (#1104). **Display passes** (#124): 4 to 6 ms on K10's pages, 10.3 ms with every song knob and the pedal; 4000 stays. **Keys** (#125): none dropped in 454, but **fail** on the wait, 74 ms on K9 against 6: now in the row of #74. **Costs** (#130, #212, the effects split): per part and per effect in the K1, K2 and K3 rows |
| 2026-12-23 | no build (#1207) | Open checks taken out without a run of their own | #82 stray pixels: cards since have been played by hand and none was reported. #87 paste, undo, save and load on the densest project: what it was to find is counted now, and open as #1104. #133 the resolver's cycles: the sessions time the sequencer's sections instead (`seq_worst`). #175 the DEMO V0 script: the sessions play the demo itself, and no player for scripts was built for the board |
