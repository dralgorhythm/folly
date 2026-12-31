# Board testing: what the board proves, and how

Prove everything you can without the board, and keep board time for what only silicon can answer. The chip's facts, the rules and the measurement
playbook: `docs/HARDWARE_AUDIT.md`. A layer that does not work: `docs/BRINGUP.md`.

## Who proves what

| Layer | Needs | Proves | Cannot prove |
|---|---|---|---|
| **Host tests and golden screens** (`tools/check_all.sh --quick`) | Linux or macOS | app logic, sequencer, sound, every screen's pixels, stored data | timing; `firmware/src/board`, `platform/`, `memory/`, `codec/` |
| **Browser build** (`check_all.sh`) | Emscripten | the same engine and UI driven like a user | processor cost, panel, codec |
| **ARM build** (`check_all.sh`, `tools/arm_check.py`) | arm-none-eabi | sizes; every interrupt that is on has a handler (`boot_check.py`); packed code unpacks and no interrupt needs it (`pack_image.py --check`); the deepest page over the deepest audio block fits the stack (`stack_check.py`); the room left for samples (`sample_room.py`) | anything after the SDRAM set-up |
| **Board, SD card only** (Tier 0) | the Drumboy | it starts, sounds, looks and feels right; cables; the card; audio load from `NEMDIAG.TXT` | stepping, scripted input, a profile per function, screenshots |
| **Board and SWD probe** (Tier 1) | the Drumboy and an ST-Link | all of that, with scripts, profiles, registers, and hangs before the screen comes up | |

**Rules.**
1. A behaviour change is proven at the highest layer that can see it. If the host can see it, there is a host test or golden: the board is never the
   only test of logic.
2. Anything only the board can see (timing, peripherals, MPU, cache, interrupts, clock, codec, panel, feel) ships with a board check: a file in
   `docs/board_checks/`, and the pull request's **How it was tested** says what is still open.
3. Results go in the **Board check log** below, so that nobody runs them again.
4. If board and browser behave differently, that is a bug in the shared code or the board layer, never a reason to fork logic.

USB-C is **power only**: it can't flash or debug.

## Tier 0: SD card only

### Install a test build

1. Build: `export ARM_GNU_ROOT=/path/to/arm-gnu-toolchain` (Linux apt: `/usr`), then `cmake -S firmware -B firmware/build && cmake --build
   firmware/build -j4`.
2. Pack: `python3 tools/make_sd_firmware.py firmware/build/dboy_cathode.bin Drumboy_Pro_Fw_TEST.bin`. The name starts with `Drumboy_Pro_Fw`, ends in
   `.bin` and has at most 31 characters: the bootloader skips a longer one and says nothing.
3. Copy it to the card's **root**, eject, insert, power on. The stock bootloader (flash sector 0, which we never touch) checks the file, flashes it in
   about 20 s, checks the flash, **empties `System/Firmware`** and moves the file there. So it installs once, and the package that was there is gone,
   stock included.
4. **Back to stock:** put the stock package in the root and power on. The bootloader runs first, so this works even if our firmware hangs at the
   start. Keep `Drumboy_Pro_Fw_01_10.bin` in a folder `STOCK/` on the card, never only in `System/Firmware`.

### What the board says without a probe

**LEDs.** LED2 blinks: the main loop runs. LED0 on: an audio block was over its time or late since power-on. LED1 on: an I2S error. A hang before the
screen comes up needs the probe.

**`NEMDIAG.TXT`.** Make an empty file of that name in the card's root. The firmware writes it again four seconds after every STOP, unless PLAY comes
first. Delete it and nothing is written.

| Line or field | Says |
|---|---|
| `cpufreq_boost`, `tcm_axi_shared`; `fpdscr`, `isr_fpscr` | the option bytes; the floating-point mode at the start and inside the audio interrupt |
| `load_last`, `load_avg_since_boot`, `load_max` | audio load, 100% is a block's time |
| `late_blocks` | blocks played before they were ready: what a player hears. `overruns` counts slow renders, which may borrow from the next block |
| `block_gap_us_max` | the longest from one block's start to the next's; 726 is a block |
| `degrade` | how far the load control has gone |
| `lcd_present_us_...`, `lcd_tiles_last`; `knob_...` | the time a frame took and its tiles; what each knob's contacts did (`docs/BRINGUP.md`, step 4) |
| `stack_at`, `stack_free_min` | where the stack is (0x2002... DTCM), and the fewest bytes ever free. 0: it reached its bottom |
| `sdram_free_kb`, `late_allocs` | room left on the heap; memory taken after the start |
| `codec_readback` | the codec registers that did not hold their value, a bit each (`codec/Dac.h`); 0 is good |
| `line_in` | since the line input last opened: how many bits late each side's words come (`audio/LineIn.h`), the left's the eight times before that (a digit each, the last one lowest), every bit seen of each side, the codec's registers (`codec/Dac.h`, `lineRegs`), the I2S overruns by the time it opened, and the chip's I2SCFGR, CFG1 and CFG2 |
| `boot_at` | when each step of the start-up was done, in ms since power-on. `sound`: the audio runs |
| `card_check_ms`, `card_checked_at_ms` | the check of the whole card behind the start-up; 0: not done yet |
| `keep_...`, `play_keep_...`, `song_pass_ms_max` | keeping the work and landing a song: the playbook's step 11 |
| `preset_index_ms` | writing the preset index after the library changed, timed apart from the song's keep |
| `play_delay_us_max`, `card_restarts` | the longest wait from PLAY to the transport; how often the card was started again |
| `staged ...`, `soak ...` | options the build was made with; the card test's result |

A session's `part` lines add `hold_us_max` and `hold_from` (the longest the main loop held the sound, and the address: `addr2line` on the build's ELF
names it), and the longest pass of the main loop, which is how long a key can wait: `pass_ms_max`, `pass_in` (its longest piece; `hands` is what the
part itself presses), `pass_page` (the pages it began and ended on) and `pass_after` (the last control: a number of `app::Key`, or 100 and the
encoder). A pass of 30 ms or more has `pass_at` too: 8 to 15 places evenly over it, each the address the main loop was at and its caller's, for
`addr2line -fC` on the ELF. With MORPH's pedal down, `pedal_knobs` is how many knobs it still holds.

**`CRASH.TXT`** (in `/MY FOLLY`). Read a line with the ELF of the image that ran. This names the function and the load, and `address` is what it read:

    arm-none-eabi-objdump -dC --start-address=<pc less 64> --stop-address=<pc and 32> <the ELF>

`build` is only the commit: if the card held two images of it, the right one has a load or a store at `pc`. An address near 0 is an empty pointer: ask
first whether the audio interrupt empties it.

### The card test (`NEMSOAK.TXT`, a spare card only)

Needs a build with `-DDBOY_DEBUG_HOOK=ON`, but no probe. A file `NEMSOAK.TXT` starts the test of `board/CardSoak.h` once at power-on; its text is the
number of rounds (empty: 100). It writes `/MY FOLLY/SOAK`, project slot 8 and a preset SOAK TEST. With `NEMDIAG.TXT` on the card the result goes
there: `error=0` passed, any other is the step that failed (`SoakError`). Leave the instrument alone while it runs.

### The demo by itself, and the two-hour run (`NEMSHOW.TXT`)

With an empty file `NEMSHOW.TXT` in the root, every start plays the demo's song (a little over 3 minutes) round and round, in any build. CABLES (nine
dots + top right F), then three bars twice, does it without the file. Any key or knob ends it and gives the song in memory back. With `NEMDIAG.TXT`
there too, the start and each lap **add** a line. `load_max` and `load_avg` are that lap's own; the rest counts from power-on. `lines_lost`: lines the
card did not take.

**The run:** both files on the card (`NEMDIAG.TXT` empty), headphones on, power on, hands off for two hours (38 laps or more). Then STOP, wait 5 s,
power off, and copy `NEMDIAG.TXT` and `/MY FOLLY/CRASH.TXT` if there is one. The first lap has the start's one-off work in it.

| What | Pass | A fail means |
|---|---|---|
| `show start` lines | exactly one, and no lap missing | it restarted, or the main loop stood still |
| `late_blocks` | 0 | the sound dropped. More `overruns` lap after lap: something grows |
| `i2s` | 0/0 | the audio transfer slipped |
| `load_max` | 85% or less, and the last ten laps' highest at most 3 points over that of laps 2 to 11 | too little room, or something that grows |
| `degrade` | 0 | the load control took something from a song that should fit |
| `lap_ms` | laps 2 on within 100 ms of each other | the song lost time |
| `stack_free_min` | 2048 or more, and no lower after lap 3 | something goes deeper with time |
| `late_allocs`, `card_restarts`, `lines_lost` | 0 | memory taken while playing; the card, or its socket |
| By ear and eye | no click, gap or stuck note in the last five minutes; LED0 and LED1 dark | |

### A night of runs on one card (`NEMRUN.TXT`)

A card's build has `-DDBOY_BOARD_SESSION=ON -DDBOY_SEQ_CYCLES=ON`; a normal build ignores the file. `NEMRUN.TXT` in the root names the card, `K28`
say. The build plays that table of `board/Cards.h` by itself: for each run it builds the scene, plays it and appends a block to `NEMDIAG.TXT`.
`board/SessionParts.h` plays songs, chords and moves (a `part` line each), `board/SessionViews.h` the pages, still and with a knob turning (a `view`
line each). While a run plays, the file names the next one, so after a hang a power cycle logs it and moves on; only a run by hand comes back. The
runs that save songs play in `_HANDS`, and all of the newest card's in `_LIVE`, so the player's songs stay as they are.

**To compare builds,** put up to six of one commit on a card: the first in the root, the others in `_next/` as `Drumboy_Pro_Fw_K28B.bin` (built with
`-DDBOY_CARD_BUILD=B`, to E). Each installs the next at its end; if the screen asks for a power cycle there, the bootloader did not see the file. A
build that isn't on the card is passed over. The first has what is new and plays every run. Each later one answers one question, plays only the runs
that answer it, and is held against the same runs of another build. Last comes a release, `Drumboy_Pro_Fw_PLAY.bin`: the session's log is then
`NEMDIAG_CARD.TXT`.

The card needs the pictures and kits of every staged place in the build (`tools/make_sd_content.py -h`).

**Reading it.** `slots_units_x100` less that of `NO SLOTS` is what a lane's effects cost. `load_max_at` is the block that took `load_max`, counted
from the part's start: `at` in `tools/board_cost.py`'s table. A run's `input` line has the longest pass playing and stopped. `seen` has what was
pressed and turned since power-on, a bit each. Minutes of random hands are named by their seed: `HANDS 23` plays the same on a host
(`session_views_test`).

### A new card's table

`board/Cards.h` holds the newest cards. A new one replaces the oldest, and takes its runs from any part, scene and view there is: a card's build links
only those that a run in the file names (its loads too), so the ones no card plays now cost it nothing, and `session_views_test` still plays them all.

- `by hand` comes first: it waits for PLAY, goes on after a power cut, and ends when STOP is held for 3 s.
- `cables` still waits for a card that has two (`docs/board_checks/cables.md`).
- `slots` ends an effect's line with its ninth knob at the far end: hold it against the same effect a few parts earlier.
- `live pages` opens the pages that draw the sound (HOME, SCOPE, MIX, the mix's FILTER, an empty FX, COLOUR, PRISM's FILTER, STRING's BODY) in LEMON
  SODA, whose FM lane plays PRISM there, each still and then with a knob turning.
- A Starter whose notes changed since can't be held against an older card. KITE SEASON, the dearest, is the one to read.
- Random hands: K21 had the seeds 240 to 329, K23 360 to 379, K27 410 to 419, K28 420 to 429, K30 440 to 449 (430 to 439 were for K29, which was never played).

### K28: 1.2 before its release, played, its answers are in the log below

Nobody is needed. `newest gov`, `live gov`, `saves and loads`, `songs` and `live pages` as on K27, held against its lines, all in `_LIVE`, and
hands 420 to 429. New in `newest gov`: LEMON SODA, LOUD, where every mover of all ten lanes follows how loud the next lane is, more than any
song asks for; and KIT, UNDONE UNDER IT, where UNDO turns back the player's own sound while a slot's kit plays and Far Away adds to all ten
lanes (`hold_us_max`: 125 at most, estimated from the emulator). To read: how long the main loop is held when eight bars are kept (640 ms on
K27) and when a song lands (133), the two takes in `Sample/REC` (none may clip), and that no peak is more than 2 points over K27's. The player's
build follows.

### K30: 1.3 before its release, played, its answers are in the log below

Nobody is needed, for about 45 minutes. It is K29, which was never played, with seven things more. `files gov` plays what a player does
with files (#2546), a `part` line each and a `files` line after it (`board/CardTimes.h`). A part with limits of its own has a third line, `limit`:
each figure beside the most it may be, and `ok` or `OVER` at its end, so `grep OVER` finds what to look at. What nobody measured, as the hands never
got there, is `OVER` too.

What it makes lies in `/_TIMES` and `/Sample/_TIMES`. It removes both, and the next run does so if the power was cut: leave the power on, and look
for the two when the card is back. Every song it saves goes to a slot of `/_LIVE`. In the `files` line `most_us` is the longest that one pass spent
on the card, `held_ms` the longest pass with one of the timed calls in it, and `copy`, `ask`, `drop`, `write`, `open` and `tell` how often each was
called, with the longest one in `_us`.

- SAVE UNDER THE CHECK, SAVE UNDER IT, 300 FOLDERS MORE: the card is checked in pieces, as in a player's build, and a save pressed 250 ms in
  waits for it: `waited_ms` until it could write. Over a song, the second press comes at 750 ms. The second has 300 folders and 3,000 files more.
- SAVED TWICE, THEN LAST SAVE; A SOUND AND A KIT KEPT: `marks` has the song's sounds each time they changed. LAST SAVE has to bring an earlier mark back.
- TAKE 1 OF A NEW SONG, TAKE 2; TEN SONGS SAVED; NAME TURNED: two takes called after one song in `Sample/REC`, both there when the card is
  back; a made-up name for ten new songs; the NAME knob over a song that is saved.
- SONGS' DETAILS: PROJECTS' cursor on each slot for 600 ms, and what it says of the song there, while another plays.
- ROWS' SAMPLES: counting what every song on PROJECTS misses. WHO PLAYS IT: every song read for one sample, as a delete does.
- LARGE FILES MADE: a WAV of 8 MB and two of 1 MB. A LARGE FILE MOVED: the 8 MB one, by FILES' own keys, into the folder beside it: copied and read
  back, every song asked for it, the old one deleted. `kb=8192` if it is whole.
- A SONG PACKED: LEMON SODA with the two small ones on its first lanes, by EXPORT's TO SHARE. `write_us` is the last step, the song itself.
  THE PACK OPENED: by FILES, over KITE SEASON; `own=2` if it plays the samples beside it.
- 1000 NAMES READ: a folder as FILES opens it, over a song. FILES, OVER A SONG: its page, its cursor walked.

After it `newest gov`, `live gov`, `saves and loads`, `songs`, `views`, `live pages` and hands 440 to 449, held against K28's lines (`views` against
K27's). New in `newest gov`:

- SAMPLES TRIED IN THE BEAT: another sample every 800 ms on a lane of KITE SEASON, the dearest song.
- ENVELOPES, TEN LANES: DRUM, METAL, MODAL and STRING in turn, a hit on every step of all ten, and no ENVELOPE at rest.
- ENVELOPES, TAKEN AS THEY RISE: four lanes of FM hold 20 of the 24 voices, so the six struck lanes take each other's, a third of a second into an
  ATTACK of one. By ear: no click.

Not on this card: a sample that is missing because it was taken away by hand, a delete to its end, and the card out while a save waits.

| `limit` line of | Figure | At most | Where it comes from |
|---|---|---|---|
| all below | `late_blocks` | 0 | as everywhere |
| SONGS' DETAILS, PLAYING | `held_us`, the pass that told one | 40 ms | #2618; in whole ms. 42 on K30, taken |
| A LARGE FILE MOVED, PLAYING | `copy_us`, `ask_us`, `drop_us`, one call each | 30 ms | what a piece of a keep may take while playing |
| A SONG PACKED, PLAYING | `copy_us` | 30 ms | the same |
| | `write_us` | 300 ms | 68 on K30, 76 for the whole pass |
| THE PACK OPENED, PLAYING | `open_us`, one piece of the read | 50 ms | what a load may take of a pass |
| REC, 4 BARS TO 3 LANES; SAMPLES TRIED IN THE BEAT; both ENVELOPES | `hold_us`, the audio held | 200 us | 144, 73, 71 and 74 on K30 |

300 ms and 200 us were first guesses, and K30 stayed far under both: the next card can ask for 100 ms and 160 us.

**The limits table.** The next card starts from it, and changes only the rows it has a reason for. A `view` line says its own load, as a `part`
line does; `pictures_cut` counts the pictures that ended with a rest to come, so the panel showed parts of two; `pass_at` (from K23) says where a pass of
30 ms or more was.

| Where | Pass |
|---|---|
| every run | none skipped, no crash; `late_blocks` 0 in the block and on each `part` and `view` line; `late_allocs` 0; `sdram_free_kb` 3 (14 up to K26) |
| every part | `behind_us_max` under 1,451: what it borrowed was paid back, so an `overruns` alone is not heard. `busy_us_max` at most 6,000. `seq_worst`'s `step` at most 125,000 cycles |
| songs, demo full | `load_max` 80% or less, `governor=0`. Over it on K23 and not late: KITE SEASON, LEMON SODA (80.6). Average no higher than on K17 (its row in the log; on K23 SUNDAY RADIO is 0.7 points over) |
| `songs`, `twelve effects gov` and `views` beside K23's | no average more than 0.5 points up, no peak more than 2, no page's picture more than 0.3 ms longer |
| full mix, voices, presets, chords on six lanes, `CARDS` | `load_max` under 100% |
| `new knobs gov` | nothing late in any part. `ALL OF THESE` is more than any song asks for: note what the governor takes there, it is no finding |
| `views`, `engine views`, lists being scrolled, hands | `frame_us_max` under 42,000, with working the picture out (`list_us`) counted in; `pictures_lost=0` (one more had a display list over 49,152 B, `list_max`, and lost what is drawn last). A picture that takes longer goes out over several: `whole_us_max` is how long until all of it is there |
| `live pages` | nothing late; `frame_us_max` under 42,000 and `pictures_lost=0` in every line. `pictures_cut` at most 5% of `frames` on SCOPE and MIX, left alone and turning, less the one of a page opening (K23: none beyond the opening; a whole card was 1.9%); note it on the others |
| the main loop | every pass over 100 ms has a name: `pass_in`, `pass_page`, `pass_after`. A pass with a piece of a keep in it takes at most 30 ms playing, 40 stopped |
| `boot_at` | `unpacked` at most 500 |
| `by hand` | `keys=ffffffff lanes=3ff up=ff down=ff` (a missing bit is a control nobody touched, or a dead one: ask); `card_restarts=1`. With a MIDI cable still in, `midi_in` within 20 of `midi_out` and `midi_errors=0` |
| `cables`; `sync in, empty` | `midi=PASS sync=PASS` on all three lines (`NONE`: no cable, and no fault); `sync=PASS` |
| a build with `DBOY_SDRAM_TEST` | `errors=0`, `refresh_error=0` at `burst=2 pipe=2` and at `burst=1 pipe=2` |

### Staged changes (A/B builds)

A change that only the board can judge lands behind one line `option(DBOY_... OFF)` in `firmware/CMakeLists.txt`, with a file in
[board_checks/](board_checks/README.md) that says what decides it. `main` builds the firmware after every merge that touches it with all of them on
(`tools/staged_build.sh`), and a card's build, which must fit the flash floor.

To test one, build it both ways from the same commit and install each in turn:

```
cmake -S firmware -B build-a && cmake --build build-a -j4                        # A: as shipped
cmake -S firmware -B build-b -DDBOY_THE_CHANGE=ON && cmake --build build-b -j4    # B: the staged change
```

Play the same scene on both and keep both `NEMDIAG.TXT` files. When B passes, the pull request that logs it turns the option ON and moves its check to
the log; the next change to that code takes the option out.

These are tools, not choices: `DBOY_BOARD_SESSION`, `DBOY_DEBUG_HOOK`, `DBOY_FILL_LOAD`, `DBOY_SEQ_CYCLES`, `DBOY_SDRAM_TEST`, `DBOY_LCD_ID`,
`DBOY_RECOVERY_DRILL` and `DBOY_CRASH_DRILL`.

`tools/board_checks.py` holds the open checks to the log. A row gives a staged option's verdict right after its name, `DBOY_X`: pass, fail or owed.
One that passed and is still OFF fails the check, and so does a check that waits for a card already in the log.

### A session by hand

1. Put `NEMDIAG.TXT` on the card with the test build. Power on; LED2 blinks.
2. Run the checks of the changes under test (`docs/board_checks/`).
3. For load: play the scene for at least 30 s, press STOP, wait 5 s, power off.
4. Put the result, with the build's commit, in the log below or in the issue.

## Tier 1: with the SWD probe

**Probe:** an ST-Link V2 clone is enough. It has no SWO and no reliable RST, and nothing here needs them. Leave its firmware alone: an ST update can
brick a clone.

**Wiring:** header **J3** (3 pins, 2.54 mm, on the back edge between the jacks and USB-C, its names printed on the front): pin 1 **SWDIO** (PA13),
pin 2 **GND**, pin 3 **SWCLK** (PA14). Wire by the names printed on the probe: clones differ in their pin order. Power the board from USB-C and leave
the probe's 3.3 V and 5 V pins unconnected, so that two supplies never fight. NRST and SWO reach no connector: they need a wire soldered to R30 and to
the MCU's PB3.

**The first time, and with any build on the board** (`brew install open-ocd` or `apt install openocd`; no toolchain needed):

- `tools/board_probe.py look` attaches without a reset and prints the chip's protection. It stops at a locked chip: unlocking one erases it.
- `tools/board_probe.py backup DIR --bin INSTALLED.bin` copies the whole flash, with the music stopped. Do it before anything writes over the wire:
  no SD card brings the bootloader back. The copy stays out of this repository.
- `tools/board_profile.py OUT.json --watch --seconds 60 --elf INSTALLED.elf` listens to a player's build while you play: the share of samples per
  function. It first checks that the `.bin` beside the ELF is the one on the board.
- Power-cycle afterwards. These three only read.

**With a debug build:**

1. Install OpenOCD, and STM32CubeProgrammer to flash.
2. Build with `-DDBOY_DEBUG_HOOK=ON` and keep that build's ELF. PRISM, FM and COLOUR then run from flash, which a player's build does not do, so their
   cost is not a player's.
3. Flash with STM32CubeProgrammer under a software reset (`mode=UR reset=SWrst`, or `mode=HOTPLUG` if that fails). If the probe can't attach, install
   by SD card: that always recovers the board.
4. `tools/board_script.py tools/board/smoke.txt` checks that it starts, answers PLAY and fits its audio budget, and saves two screenshots.
   `tools/board_script.py -c "key PLAY; wait 3; status; snap play.png"` presses keys, turns knobs, reads the state and saves the screen; `-h` lists
   the commands. A screenshot comes from the display list, not the panel's own pixels, and is torn if the frame changes while it is read.
5. Profiles: `tools/board_bench.py` (load per preset), `tools/board_profile.py OUT.json --play` (samples per function). Memory, interrupt and screen
   timing: the playbook in `docs/HARDWARE_AUDIT.md`.

## Open board checks

One file each in [board_checks/](board_checks/README.md). `tools/board_checks.py --list` prints them with what each waits for.

## Board check log

What a default, a limit or a tool rests on. The full log up to K20 is in git: `git show 13e0b898d:docs/BOARD_TESTING.md`. Loads are average / peak, in
percent of a block.

| Date | Build (commit) | Check | Result |
|---|---|---|---|
| 2026-12-19 | K0, 5117cc7 | 520 MHz against 550; the audio alone on its interrupt level | **520 passes, default:** it costs 5% (stress 84.9 against 80.9), 0 overruns. Alone on its level: no change (85.5, 85.4), so there is no option |
| 2026-12-20 | K1, 107374b | The stack in DTCM; the display in passes | **Both pass, default.** Passes of 4,000 us bring the longest stall from 52 to 81 ms down to 6 to 8 |
| 2026-12-21 | K2, K3, K4, K5 and K6 | Code in ITCM; a song saved and loaded; the card at 24 MHz | DRUM, METAL and PLATE in ITCM: no gain. A song comes back after a power cut with the same CRC. 24 MHz starts in 4.2 s, not 9.6 |
| 2026-12-22 | K7R, 8e7ace8f | The card's soak with the demo playing | **Pass:** 300 rounds, 39 MB, no error: 24 MHz with flow control is the default |
| 2026-12-22 | K7B, K7R with another ITCM list | 29 KB in ITCM against 58 | Level; peaks a point better (full mix 104.1, 105.0) |
| 2026-12-22 | main 4efcd5bb | Knobs sampled by a timer | **Fail: froze at the first knob turn.** The bootloader hands over with the encoders' EXTI interrupts on, and their handlers were gone. `tools/boot_check.py` holds it now |
| 2026-12-22 | K9, 64b9fda98 | The two-hour run; the SDRAM's margin; faults caused on purpose | **Pass:** 38 laps, 0 late, `load_max` 78 to 85, nothing growing. All six read settings of the SDRAM without an error, warm. Stuck buses and stopped audio come back by themselves, and so does the board after five kinds of crash |
| 2026-12-23 | K10, 4eb79cf4 | The main loop's code packed in flash; the song kept while it plays; the panel's controller | **Pass, ON:** packing costs under 0.3 points. The song came back after the power was pulled. The controller answers `da=00 db=80 dc=00`. GRAIN 1.2 units, 1.8 at most. A key waited 74 ms on K9, where 6 is wanted. By ear: `DBOY_CODEC_SETTLE`: owed, `DBOY_LCD_SOFT_EDGES`: owed |
| 2026-12-23 | K11, 65e70928 | Sound made one block ahead | `DBOY_AUDIO_AHEAD`: pass, ON. 0 late in every run, where SONG KNOBS AND PEDAL had 1,867 without it |
| 2026-12-24 | K12, 851f1e45 | The load control on the block ahead; the screen with the sound at 75% | Load control: pass, ON; with twelve effects VENDING MACHINE gives up nothing (6.3 rungs without). `DBOY_FILL_LOAD`: owed by hand; 0 late, and frames a second stay at 30.3 (SONG KNOBS) or fall, 37.0 to 26.7 (PUNCH TAPE), 28.2 to 15.8 (PRESETS SCROLLED) |
| 2026-12-24 | K13, 86bf0de1 | A third of the sound's code run from SDRAM; PLATE's lines fetched ahead by the MDMA | **Both fail.** From SDRAM, songs peak 9 to 18 points higher (limit 6). The fetch saves 0.2 points (limit 0.3) |
| 2026-12-24 | K14, c659e691 | The sound's code compiled for size; SDRAM bursts of one word | **Size fails:** up to 4.5 points more on average (limit 2.5). Bursts of one word gain nothing, here and on K15 |
| 2026-12-25 | K15, acaa9f31 | The sound's code compiled for size, a second form; STEP as a house | Size: over its limits (3.1 points on average, 11.8 at a peak), nothing late, and it stays: there is no room to undo it. STEP: pictures 28.2 ms at most |
| 2026-12-25 | K16, f285f0d3 | PRISM, FM and COLOUR run from RAM_D2 and RAM_D3; LAMP and CREASE on a lane; an hour of random hands | **RAM_D2 and RAM_D3 pass:** the only build. Units over NO SLOTS: LAMP 1.15, CREASE 1.67, PHASER 1.45, RESONATOR 1.20, BAD LINE 0.95, ICE 0.82. The hands found the panel holding the audio for up to 5.7 ms while it walked the sample list: mended |
| 2026-12-25 | K17, 782ebf4c, the release candidate | Every load, part and page; an hour of random hands | **0 late, no crash.** KITE SEASON 47.8 / 89.0, LEMON SODA 47.4 / 87.1, MIRROR BALL 45.5 / 78.2, SUNDAY RADIO 36.7 / 71.5, full mix 35.0 / 76.2, RUSH HOUR 34.6 / 76.9, TWO WEATHERS 33.1 / 80.0. Units: SINGER 1.74, LAMP 1.23 with its match, CREASE 1.66, PHASER 1.46, RESONATOR 1.18. `step` 117,678 cycles at most, the longest hold 277 us. The dearest page is SCOPE, 28.1 ms. Sound 5.2 s after power-on |
| 2026-12-27 | K20, 0a06548f1 | Every load, part and page on new start-up code, drivers and C library; ninety minutes of random hands | **0 late in 257 parts and views. One crash, mended:** the audio interrupt emptied a pointer between two instructions of the main loop's look at it (`HANDS 153`). KITE SEASON 48.9 / 90.1, LEMON SODA 46.4 / 85.7, SUNDAY RADIO 39.9 / 66.1, RUSH HOUR 34.7 / 89.5, FAULT LINE 33.9 / 55.0, TWO WEATHERS 33.4 / 67.5, NIGHT MAP 31.5 / 53.7; with twelve effects KITE SEASON 70.5 / 95.7, MIRROR BALL 69.0 / 96.2. `step` 119,706 cycles at most, the longest hold 287 us, 5,180 B of stack free. Missed and not heard: two passes of the main loop of 99 and 164 ms in 221 keeps while playing (30); in 7 of 83 minutes of hands a picture over 33 ms (39.6) |
| 2026-12-27 | K20, 0a06548f1 | The start; a lane's effects; pages and lists | `unpacked` 408 or 409, a picture 1.06 s after power-on, ten clean starts, 42,740 MIDI events out with no error. Units: LAMP 1.22, SINGER 1.38, CREASE 1.17, PHASER 1.45, RESONATOR 1.20, ROOM 0.98, BAD LINE 0.96, ICE 0.84. First look at PROJECTS 6 ms, a first save 97. No page over 27.4 ms, SOUNDS with 1,352 samples 26.6. Not tried: the card out and in while it plays, and seven keys |
| 2026-12-27 | K20B, 0a06548f1 | Four Worlds a Ground | Pass, the only build: 0 late, 50.2 / 92.2, with TEMP 51.2 / 92.9. The peak is over its limit (KITE SEASON's) and accepted: the part is the two dearest Worlds twice at 240 BPM |
| 2026-12-28 | K21, adb8ddc44 | Every load, part and page with eight knobs on every face; ninety minutes of random hands | **0 late in 331 parts and views, no crash.** About a point dearer than K20 on average, cause not known: KITE SEASON 50.1 / 92.0, LEMON SODA 47.2 / 87.2, SUNDAY RADIO 42.5 / 69.0, RUSH HOUR 35.9 / 80.4, FAULT LINE 34.6 / 56.1, TWO WEATHERS 34.2 / 67.1, NIGHT MAP 31.2 / 54.3; with twelve effects KITE SEASON 71.6 / 96.6, MIRROR BALL 67.2 / 92.5, VENDING MACHINE 60.7 / 84.5. `new knobs gov`: 67.3 / 96.4 with all of them up. 5,228 B of stack free. **Over a limit, not heard:** `step` 136,114 cycles (125,000); UNDO holds the audio for 397 us; opening the recorder stops the panel for 457 ms; landing a song for up to 222 (50), a keep for up to 99 (30) |
| 2026-12-28 | K21, adb8ddc44 | The start; the screen | Ten clean starts, `unpacked` 416 to 433 ms, a picture 1.13 s after power-on. No page over 28.5 ms. In 16 of 90 minutes of hands a picture over 33 ms (77 at most). Played by hand, the wave pages were seen to tear and lag: mended after it (#2267), for K22 to show. `sync in, empty`: pass. No cable was in, and the card stayed in |
| 2026-12-28 | K21B, adb8ddc44 with `DBOY_MORE_SOUND_IN_D1=OFF` | DRUM, eight effects and the movers in flash instead of RAM_D1 | **RAM_D1 passes, ON:** it costs nothing that can be read. Averages are within 0.2 points in songs and Worlds and 0.6 with twelve effects, peaks within 1 point in songs. It saves 18 KB of flash |
| 2026-12-28 | K22, 488f093d7 | Every load, part and page after the sound's code was made cheaper; even motion on the pages that draw the sound; half an hour of random hands | **0 late in 181 parts and views, no crash, four clean starts.** Every part is cheaper than on K21, songs by 3 to 5 points on average: KITE SEASON 45.2 / 85.6, LEMON SODA 42.1 / 82.1, SUNDAY RADIO 38.4 / 64.0, RUSH HOUR 32.8 / 76.1, FAULT LINE 30.4 / 51.2, TWO WEATHERS 29.0 / 62.9, NIGHT MAP 28.2 / 50.6; with twelve effects KITE SEASON 69.5 / 95.2, MIRROR BALL 62.0 / 87.3, VENDING MACHINE 57.5 / 81.8, the governor never in. `step` 118,405 cycles at most, the longest hold 288 us, 5,292 B of stack free, `unpacked` 436 ms |
| 2026-12-28 | K22, 488f093d7 | The screen; waits | SCOPE takes 10.1 ms a picture (18.2 on K21), 17.5 at most (28.5). 1,671 of 120,530 pictures cut, 5.1% in the dearest part. `live pages` played at half its song's load, so it does not say how the waves move under a full song: K23. **Over a limit, not heard:** landing or loading a song holds a pass for up to 154 ms (50), a keep for up to 90 (30) in two of four runs. Opening the recorder was never the longest pass (457 ms on K21) |
| 2026-12-28 | K23, 9ec4b1b42 | The candidate for 1.0: every load and page again, COLOUR's DRIVE and the low pass, twenty minutes of random hands | **0 late in 188 parts and views, no crash, three clean starts.** Songs 0.2 to 1.4 points lighter than on K22 on average: KITE SEASON 43.8 / 84.4, LEMON SODA 41.6 / 80.6, SUNDAY RADIO 37.4 / 63.3, RUSH HOUR 31.7 / 75.3, FAULT LINE 30.2 / 50.7, TWO WEATHERS 28.3 / 60.8, NIGHT MAP 27.7 / 50.1; with twelve effects KITE SEASON 67.7 / 92.9. Units in `songs`: sampler 2.78 to 2.58, DELAY .85 to .78, the lanes together 4.17 to 4.10. DRIVE on every lane 49.2 / 78.4, FILTER 50.8 / 82.3. 5,564 B of stack free, `unpacked` 436 ms, the longest hold 262 us. **Over a limit, not heard:** one `step` of 153,285 cycles in the hands |
| 2026-12-28 | K23, 9ec4b1b42 | The screen under a full song; waits | At 36 to 39% load, a knob turning: SCOPE 19.3 ms a picture (23.3 at most), MIX 19.6 (24.2), COLOUR 23.6 (28.5); none lost, none cut beyond a page's opening. SONG KNOBS AND PEDAL had 681 of 1,463 pictures cut (89 of 1,751 on K22), and the two can't be compared: both builds draw the part the same on the host, and on K22 the pedal most likely lost its knobs, so that the page stood still (#2367). **Over a limit, not heard:** a song landing holds a pass for up to 151 ms, a keep for up to 90; `pass_at` finds most of the long passes in `detectSlices`. By hand: nine dots with the fork opened NOTES, and SCOPE stood still for notes played by hand; no cable was in and the card stayed in |
| 2026-12-29 | 1.0, 7542fe90f | The line input: four takes by cable from LINE OUT, one of them silence | **Fail:** the words came five bits late, so silence read -30 dB and a take was buried in it (#2405). Mended for 1.0.1 (#2416): Folly finds the shift from the words themselves |
| 2026-12-29 | 1.0.1's code at 93b907b59, with a test of the line input | The input opened 13 times, its clocks and the codec's output switched off and on 12 times, over two starts; then the four takes again | **Pass:** hiss -79 dB, LEFT and RIGHT both there and 6 dB under FOLLY, no clicks, no overruns. The late words did not come once (`bits_late=0,0` in every line), so what sets them off is still not known, and the mend is proven on the host and on 1.0's takes only (#2405 stays open) |
| 2026-12-29 | K24 on 1.0.1, 02069193b | Songs, Worlds and the live pages once more, before the release | **0 late in all four runs, no crash, four clean starts.** Within a point of K23: KITE SEASON 44.6 / 84.0, LEMON SODA 41.9 / 81.6, SUNDAY RADIO 38.2 / 63.7, RUSH HOUR 31.9 / 74.5, TWO WEATHERS 28.4 / 60.7; NIGHT MAP 25.1 / 47.8 and FAULT LINE 23.2 / 52.1 have simpler songs since. Four Worlds 45.8 / 85.9. 5,620 B of stack free, `unpacked` 435 ms, the longest hold 73 us. No `refreshSlices` or `detectSlices` in `pass_at` any more (#1661) |
| 2026-12-29 | 1.0.1, 02069193b, as a player installs it | Installed by the bootloader over K25; two starts; a song played | **Pass:** a picture 1.1 s and sound 2.8 s after power-on, 0 late, `unpacked` 425 ms. The knock of a new card was heard at the first start, noted (`KNOCK.TXT` says `HEARD`), and the second start was quiet. In the build before, it was heard but not noted (#2469) |
| 2026-12-29 | main 07786a806 with `DBOY_LIVE` | The card for K25, not played: LIVE's load, and what #2446, #2453 and #2456 moved | **Fail: CARD DOES NOT ANSWER.** ST's cut clock driver (#2453) answered 0 for the card's clock, and the card driver gives up on that (#2477). It started and drew its picture; no run was played, so LIVE, `unpacked` and the samples' room are still to be measured. The emulated start has no card and could not see it |
| 2026-12-29 | The stock bootloader | An install switched off after 10 to 15 s, in a dark screen | The next start stayed dark for minutes and the file was still in the root. With the power fully off, the card pushed in again and a new start it installed. Whether the cut or the card's seat was the cause is not known |
| 2026-12-29 | K25, 097581111 | LIVE's load: two LIVE lanes with a hit on top, SHORTWAVE on one, PAWNSHOP hearing it; no cable, LIVE hears the song's first lane | **0 late in all 29 parts and views, no crash, the governor never in.** With LIVE, and the same song without: KITE SEASON 52.8 / 86.7 (45.0 / 85.8), LEMON SODA 53.3 / 91.0 (42.0 / 81.1), RUSH HOUR 44.9 / 86.4 (32.1 / 74.4), the full mix 42.8 / 87.9 (31.9 / 99.4, its fourth block) |
| 2026-12-29 | K25, 097581111 | The card again (#2477); the start; songs and pages (#2446) | **The card is read at each of three starts,** `card_restarts` 0. `unpacked` 498 ms, two under the limit; `sdram_free_kb` 14; 5,548 B of stack free. Pages within 4% of K23: SCOPE 19.4 ms, MIX 20.6, COLOUR 24.0 at most, on average. Songs within 0.6 points of 1.0.1's K24 on average, so the gain the model promised does not show; the files stay in RAM_D1 for the flash it saves: SUNDAY RADIO 38.2 / 63.7, TWO WEATHERS 28.5 / 61.0, NIGHT MAP 24.9 / 48.9, FAULT LINE 23.8 / 53.6. It ran over 1.0.1's kits, so RUSH HOUR and SUNDAY RADIO had no SHORTWAVE. A landing holds a pass for up to 638 ms (645 on K24) |
| 2026-12-29 | K26, 1.1 at ac7eaaf30 | 1.1 whole before its release: its songs, SHORTWAVE, MOVE, VARY, CHOKE, takes kept while playing, Worlds, ten minutes of random hands | **0 late in all 30 parts, no crash, four clean starts, the governor never in.** LEMON SODA with LIVE 53.3 / 90.2 (53.3 / 91.0 on K25), RUSH HOUR 34.7 / 79.9 and SUNDAY RADIO 42.5 / 68.6 with their SHORTWAVE for the first time, LAYAWAY 27.8 / 50.0, four Worlds 51.3 / 92.3. SHORTWAVE 2.45 units on one lane and 2.34 more for each of two others (`cost()` says 2.1). `unpacked` 500 ms, at the limit; `sdram_free_kb` 14; 6,132 B of stack free. **Slow, not late:** keeping a take while the song plays holds the main loop, with SAVING on the screen: 1.3 s for four bars to 3 LANES, 2.6 s for eight |
| 2026-12-29 | K26, 1.1 at ac7eaaf30 | The line input by cable from a laptop's headphone socket, by hand: a LIVE lane, KEEP LAST of two bars, a take of eight | **Pass:** both takes against the sound that was played: no click, nothing clipped, what is left over at -80 and -70 dB; `bits_late=0,0`, `overruns_at_open=0`, 0 late |
| 2026-12-29 | K26, 1.1 at ac7eaaf30 | The pictures of LIVE and REC over a whole LEMON SODA (#2475) | **Pass:** 29.5 to 30.3 a second, none lost; with a knob turning the longest took 20.0 ms on LIVE and 18.9 on REC. Opening LIVE's page took 34.8 ms, once, and cut one picture |
| 2026-12-30 | K27, 00ccec98e | 1.2 so far: the card's driver from SDRAM (#2499), VOICE TUNE, takes kept in pieces, every lane effect's page; twelve runs | **0 late in every part and view, no crash, twelve clean starts, the governor never in.** KITE SEASON 44.9 / 85.0, LEMON SODA 42.2 / 81.5 (with LIVE 53.5 / 90.1, and VOICE TUNE on both LIVE lanes 55.4 / 92.6), SUNDAY RADIO 43.7 / 69.9, RUSH HOUR 34.7 / 82.3, TWO WEATHERS 28.4 / 61.1, NIGHT MAP 25.2 / 48.7, FAULT LINE 23.9 / 53.8, four Worlds 51.3 / 92.3. VOICE TUNE 1.59 units on one lane at WET 50 (`cost()` says 1.40), its page 35.4 ms at most. 5,484 B of stack free. **Over a limit, not heard:** `step` 128,650 cycles (125,000); leaving a song with new notes holds a pass for 133 ms (50; 151 on K23), a keep while playing for 31 (30). Open: FULL MIX, PLAIN has its dearest block, its fifth, at 107.5% (99.4 on K25), made up for in the next; CHORUS's memory in SDRAM is 0.6 of it by the model |
| 2026-12-30 | K27, 00ccec98e | The card's driver from SDRAM; the start (#2499, #2508, #2512) | **Pass:** the card is found at each start, `card_restarts` 0, `unpacked` 406 ms (500 on K26), `sdram_free_kb` 3, `late_allocs` 0. The full mix with CHORUS up 32.1 on average (31.9 on K25); its peak 107.5 (99.4) is one overrun, paid back. The check of the card 1.52 s (1.46), a keep 111 ms at most (98). Pages as on K23: SCOPE 19.5 ms, MIX 20.1, COLOUR 24.0 with a knob turning |
| 2026-12-30 | K27, 00ccec98e | Takes kept while LEMON SODA plays (#2561) | Eight bars hold the main loop for 640 ms (2,635 on K26): no longer the card, but listening to the take again from the top, in one pass. Four bars of lane 7, loud before its LEVEL, still clip (#2557) |
| 2026-12-30 | K27, 00ccec98e | What files cost (#2546), on a card of 147 folders and 12,475 files | All twelve timings without an error, nothing late over LEMON SODA, `/_TIMES` gone. The check 5.3 s in slices, 2.0 s at once; with 300 folders and 3,000 files more 8.7 and 4.0. A folder of 600 long names: 1.3 ms to its first page, up to 39 to its end. 1 MB copied by 4 KB in 0.37 s, playing or stopped. A sample played straight from the card sounds after 137 ms, 233 at most |
| 2026-12-30 | K28, 1.2 at 1a1ad667c | 1.2 whole before its release: its songs, movers on loudness, UNDO under a slot's kit, takes, saves, pages, ten minutes of random hands; six runs | **0 late in every part and view, no crash, six clean starts, the governor never in,** `unpacked` 407 ms, `sdram_free_kb` 3, 5,492 B of stack free, `step` 121,246 cycles. No peak more than 2.1 points over K27's (CHOKE, TWO GROUPS, at 63.0): KITE SEASON 45.0 / 84.3, LEMON SODA 42.2 / 81.5 (with LIVE 53.7 / 90.4, and VOICE TUNE on both LIVE lanes 55.7 / 92.5), SUNDAY RADIO 43.4 / 69.4, RUSH HOUR 34.6 / 79.9. Movers on loudness on all ten lanes of LEMON SODA 55.7 / 98.3. FULL MIX, PLAIN has the same dear fifth block (107.2). Pages: 30 pictures a second, none lost, 38.9 ms at most as a page opens. The player's build installed itself after it |
| 2026-12-30 | K28, 1.2 at 1a1ad667c | A take of a loud lane (#2568); eight bars kept while playing (#2577) | **Pass:** the four-bar take of LEMON SODA's lane 7 has one sample at full scale (42,385 on K27); the eight-bar take is as loud as K27's to 0.01 dB. Keeping eight bars holds the main loop for 314 ms at most (640 on K27), as long as every part of this song that loads it, so the keep itself is no longer than that. Four bars to three lanes hold the audio for 674 us (638 on K27; `behind_us_max` 775, not late) |
| 2026-12-30 | K28, 1.2 at 1a1ad667c | UNDO under a slot's kit with a card on all ten lanes (#2569); songs left and kept while playing (#1661) | **Pass:** the longest hold of the audio in that part is 124 us, and it is a copy of the song (`copyClean`), not UNDO: UNDO is under it (397 us on K21). Leaving a song with changes 82 ms, with new notes 45 (133 on K27). 35 keeps while playing 30 ms a pass at most, 22 stopped |
| 2026-12-30 | 1.2 at 1a1ad667c, a player's build, by ear | PHONES (#2580); VOICE TUNE with a voice in LINE IN | **Both pass:** no click or other fault heard, the tuning good and in time. PHONES was saved (`LIGHT.TXT`, 3 dB down). The last start's log, four minutes: `codec_readback` 0x0000, nothing late, no overrun, `load_max` 58.6%, `line_in` in step on both sides |
| 2026-12-31 | K30, 1.3 at 2a57086f1 | 1.3 whole before its release: what a player does with files, its songs, takes, saves, pages, ten minutes of random hands; nine runs | **0 late in every part and view, no crash noted, the governor never in,** `unpacked` 442 ms (407 on K28), `sdram_free_kb` 3, 5,492 B of stack free, `step` 110,323 cycles. **Run 5, `saves and loads`, stopped in SONGS LEFT WITH CHANGES in the first play:** no `CRASH.TXT`, every song file whole, `LEFT1` not yet written. Most likely the power; an endless wait in the card's driver would look the same. Played again from run 5 it was whole, and so were the four after it. KITE SEASON 45.0 / 85.3, LEMON SODA 42.3 / 83.1 (with LIVE 53.7 / 91.8, and VOICE TUNE on both LIVE lanes 56.0 / 93.6), SUNDAY RADIO 43.7 / 69.6, RUSH HOUR 34.6 / 82.3. FULL MIX, PLAIN 113.6 in its fifth block (107.2), FULL MIX, LIVE 114.1 in its first (89.0): `behind_us_max` 832 at most. The player's build installed itself after it |
| 2026-12-31 | K30, 1.3 at 2a57086f1 | Files while a song plays (#2546): saves, FILES, a WAV of 8 MB moved, a song packed and opened, 1,000 names read | **Pass, but for one limit missed by 2 ms and taken:** a song's details on PROJECTS hold a pass for 42 ms (40). A piece of the move 10.6 ms, asking a song 13.8, the delete 6.4; the last step of the pack 68; a piece of the opened song 23.4, both of its samples found. A save under the card check waits 4.1 s, with 3,300 files more 7.2 s. Keeping eight bars 314 ms, as on K28 |
| 2026-12-31 | K30, 1.3 at 2a57086f1 | Samples tried in the beat; ENVELOPE on DRUM, METAL, MODAL and STRING; UNDO under a slot's kit; songs left | **Pass by the numbers, not heard:** the audio is held for 73, 71 and 74 us (200 allowed), four bars kept to three lanes 144 us (674 on K28), UNDO under a kit 133 (124). Leaving a song with changes 47 ms, with new notes 61 |
| 2026-12-30 | The stock bootloader | K27's file in the root, the card straight from a computer | The screen stayed dark for two minutes, the file was still in the root and the last one still in `System/Firmware`: it had installed nothing. With the power off, the card pushed in again and a new start it installed. The third time after a card came from a computer; the cause is not known |
