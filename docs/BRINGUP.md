# Bring-up: a layer that does not work, and what only a hand on the board can tell

The board boots, plays, draws, saves and has passed its load runs. This page is for the next board, the next driver change and the checks no
host can do. The board session, `NEMDIAG.TXT` and the open checks per change: `docs/BOARD_TESTING.md`. Key and knob names:
`docs/KEYMAP.md`, `docs/CONTROLS.md`.

## Installing without an ST-Link

The stock bootloader (flash sector 0, never touched by us) installs firmware from the SD card at every power-on:
1. `python3 tools/make_sd_firmware.py firmware/build/dboy_cathode.bin Drumboy_Pro_Fw_Folly.bin` (the packer reproduces the stock
   package byte for byte, so the format is the bootloader's).
2. Copy that file to the card's **root**, power on. The bootloader checks the CRC, flashes (about 20 s), re-reads the flash against the CRC, and
   empties `System/Firmware` and moves the file there (so it installs once, and the file that was there is gone). A name over 31
   characters is skipped with nothing on screen: the bootloader's FatFs has `_MAX_LFN` 32 and then sees only the short name.
3. **Back to stock:** copy the stock package to the root and power on. This works even if our firmware hangs at start-up, because the bootloader
   runs first.

Without a debugger the only signs are the three LEDs (LED2 blinks: the main loop runs; LED0: an audio block over budget or late; LED1: an I2S
error), the screen and `NEMDIAG.TXT`. A hang before the screen comes up needs the ST-Link to find. What a user gets, and how it is made: `docs/RELEASE.md`.

## Driving the board from the computer (no one at the buttons)

With an ST-Link on the SWD header, `tools/board_script.py` presses keys, turns knobs, reads what the firmware is doing and saves a PNG of the
screen, from a script. The firmware side is a mailbox in RAM (`src/board/DebugHook.h`, CMake option `DBOY_DEBUG_HOOK`): the script writes events,
the main loop feeds them to the same calls `Input::poll` makes, and publishes the mode, the load and the degrade level.

    tools/board_script.py tools/board/smoke.txt                  # boots, answers PLAY, fits its audio budget, two screenshots
    tools/board_script.py -c "key PLAY; wait 3; status; snap play.png"

It needs OpenOCD (the copy in STM32CubeIDE is found) and the ELF of the build on the board. Probe, wiring and flashing: `docs/BOARD_TESTING.md`
Tier 1. `board_script.py -h` lists the commands. The screenshot is taken strip by strip from the display list the main loop last drew, so a
frame that changes while it is read is torn, and it does not show the panel's own pixels.

## If a layer does not work, in this order

1. **Boot and audio.** Silent: `Dac::initialize`, then `Instrument::init` (it takes its SDRAM from `memory/SdramHeap`).
2. **Display.** `board/Lcd.cpp` runs the stock start-up sequence (`Nt35510Init.h`) and landscape mode. Upside down or mirrored: the MADCTL value
   (0xA0) in `Lcd::init`. Garbled colours: the pixel format command (0x3A00 = 0x55, 16 bit). `Lcd::lastPresentUs` and `tilesSent` say how long a frame took.
3. **Keys.** `board/Input.cpp`, `kLeftKeys` and `kRightKeys`; the stock enums give the bit order.
4. **Encoders.** `Input::kKnobOfEncoder` (which encoder is which knob), `kDirection` and `Knob::kStepsPerDetent` (4, one whole cycle: 24 a turn).
   TIM7 samples both lines of every encoder (`board/Knob.h`). A knob that misbehaves: turn it ten times one way, STOP, and read its `knob_` line in
   `NEMDIAG.TXT`. `raw_a` far from `raw_b`: one line does not switch. `right` near `left`: the lines overlap or chatter.
5. **Start-up picture.** `splashStep` (`main.cpp`) lights a stone of the arch for each step of the start-up (`gfx/Splash.cpp`), so the last lit stone
   names the step that hung. The scenery comes from the card (`FOLLY/BD/SPLASH.NBD`); without a card there is only the mark.
   `main` gives `Lcd::init` a piece of the start-up for each of the panel's waits, 690 ms in all: a new step that needs no screen goes in that list.
6. **SD card.** `Card::mount` (detect pin PC13 low = card in). The driver copy (`platform/FatFs/Target/sd_diskio.c`) differs from stock: unaligned
   buffers go through its aligned scratch block (the DMA ignores address bits 1:0), the timeout is 1 s, and each transfer cleans or invalidates the D-cache.
   Without that every directory and table write loses its data. Why: `docs/STORAGE.md`.
7. **MIDI.** In on USART1, out on USART6 (`midi/MidiOut.cpp`: an interrupt-driven byte ring). Nothing goes out: USART6's interrupt must be
   enabled (`midi/MidiPort.cpp`, priority 2) and its CR1 have TE (`midi::startOut`). `midi::outStats.dropped` counts messages that did not fit the ring.

## What only a hand on the board can tell

Not one change's check but how it feels, for any session with ten minutes to spare:

- **Knobs.** KNOBS (the ring with a line) and a knob together, with one hand and with two. A fast spin through a folder of samples while the pattern plays: the knob feels free
  and the audio does not glitch.
- **STEPS.** The house at arm's length, in a lit room and a dark one: can each lane's name, the bar's number and the eight step numbers be read, and the ten colours told
  apart? Hold a step and press an arrow, + and −: none is lost, a slow tap still counts, and the note does not move on letting go. At 240 BPM the playhead keeps up.
- **Step locks.** Lock REVERB to full on one step of a dry lane: that step alone rings on. Listen for clicks at the step's edges. STOP in the middle of it: the send
  does not stay up.
- **Card out and in** while SOUNDS is open; a card with its write-protect on; a damaged `.PRS` in the folder (the start says how many were ignored).
- **Sync.** Another box following our MIDI clock over a cable, and we following it; the sync jack's pulse (5 ms, two to a quarter) into a Volca or a Pocket Operator;
  a 3.3 V pulse into SYNC IN, never 5 V (`docs/HARDWARE_AUDIT.md`, Sync); a sustain pedal through MIDI in.
- **Export** of a long song: how long it takes, whether the stems line up in an editor, whether the sound comes back cleanly after STOP halfway.
- **Switching off** (`docs/STORAGE.md`): turn a knob, STOP, wait two seconds, pull the power: the song comes back as it was. Again, right after STOP: the song of
  this stop or of the one before, never a broken one.
- **Deleting a project** while it plays: the two presses, the undo (the right S), and no `PROJn.DBP` or `.BAK` left on a computer.
