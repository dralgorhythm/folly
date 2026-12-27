# Bring-up: a layer that does not work, and what only a hand on the board can tell

For the next board, the next driver change, and the checks no host can do. Installing by SD card, the way back to stock, the LEDs, `NEMDIAG.TXT` and
driving the board from a script with a probe: `docs/BOARD_TESTING.md`, Tier 0 and Tier 1. Key and knob names: `docs/KEYMAP.md`, `docs/CONTROLS.md`.

## If a layer does not work, in this order

1. **Boot and audio.** Silent: `Dac::initialize`, then `Instrument::init` (it takes its SDRAM from `memory/SdramHeap`).
2. **Display.** `board/Lcd.cpp` runs the stock start-up sequence (`Nt35510Init.h`) and landscape mode. Upside down or mirrored: the MADCTL value
   (0xA0) in `Lcd::init`. Garbled colours: the pixel format command (0x3A00 = 0x55, 16 bit).
3. **Keys.** `board/Input.cpp`, `kLeftKeys` and `kRightKeys`; the stock enums give the bit order.
4. **Encoders.** `Input::kKnobOfEncoder` (which encoder is which knob), `kDirection` and `Knob::kStepsPerDetent` (4, one whole cycle: 24 a turn). TIM7
   samples both lines of every encoder (`board/Knob.h`). A knob that misbehaves: turn it ten times one way, STOP, and read its `knob_` line in
   `NEMDIAG.TXT`. `raw_a` far from `raw_b`: one line does not switch. `right` near `left`: the lines overlap or chatter.
5. **Start-up picture.** `splashStep` (`main.cpp`) lights a stone of the arch for each step of the start-up (`gfx/Splash.cpp`), so the last lit stone
   names the step that hung. Without a card there is only the mark, no scenery. `main` gives `Lcd::init` a piece of the start-up for each of the
   panel's waits, 690 ms in all: a new step that needs no screen goes in that list.
6. **SD card.** `Card::mount` (detect pin PC13 low = card in). The driver copy (`platform/FatFs/Target/sd_diskio.c`) differs from stock: unaligned
   buffers go through its aligned scratch block (the DMA ignores address bits 1:0), the timeout is 1 s, and each transfer cleans or invalidates the
   D-cache. Without that every directory and table write loses its data.
7. **MIDI.** In on USART1, out on USART6 (`midi/MidiOut.cpp`: an interrupt-driven byte ring). Nothing goes out: USART6's interrupt must be enabled
   (`midi/MidiPort.cpp`; `audio/AudioEngine.cpp` then puts it on level 1) and its CR1 have TE (`midi::startOut`). `midi::outStats.dropped` counts
   messages that did not fit the ring.

## What only a hand on the board can tell

- **Knobs.** KNOBS and a knob together, with one hand and with two. A fast spin through a folder of samples while the pattern plays: the knob feels
  free and the audio does not glitch.
- **STEPS.** At arm's length, in a lit room and a dark one: each lane's name, the bar's number and the eight step numbers can be read, and the ten
  colours told apart. Hold a step and press an arrow, + and −: none is lost, a slow tap still counts, and the note does not move on letting go. At 240
  BPM the playhead keeps up.
- **Step locks.** Lock REVERB to full on one step of a dry lane: that step alone rings on. Listen for clicks at the step's edges. STOP in the middle
  of it: the send does not stay up.
- **Card out and in** while SOUNDS is open; a card with its write-protect on; a damaged `.PRS` in the folder: the start says how many were ignored.
- **Sync.** Another box following our MIDI clock over a cable, and we following it; the sync jack's pulse (5 ms, two to a quarter) into a Volca or a
  Pocket Operator; a 3.3 V pulse into SYNC IN, never 5 V (`docs/HARDWARE_AUDIT.md`, Sync); a sustain pedal through MIDI in.
- **Export** of a long song: how long it takes, whether the stems line up in an editor, whether the sound comes back cleanly after STOP halfway.
- **Switching off:** turn a knob, STOP, wait two seconds, pull the power: the song comes back as it was. Again, right after STOP: the song of this
  stop or of the one before, never a broken one.
- **Deleting a project** while it plays: the two presses, the undo (the right S), and no `PROJn.DBP` or `.BAK` left on a computer.
