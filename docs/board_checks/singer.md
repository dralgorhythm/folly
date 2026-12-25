# SINGER on a lane (#1612) *staged* `DBOY_SINGER`

**Waits for:** the card with the release's build (#1776) or the first after it, when `DBOY_SOUND_IN_SRAM` has shown that it has the room ([sound-in-sram.md](sound-in-sram.md))

**What it is:** a lane effect with four voices that sing the lane's loudness through three formants (`fx/lane/Singer.cpp`), at half the sample rate. Compiled for size, 5% dearer than for speed

**Check:** the `slots` tour of a build with the option on: the SINGER part beside RESONATOR and NO SLOTS. Three builds of one commit tell the room from the effects: as today, with the room alone, with the room and all three effects

**Pass:** the part costs at most 1.4 units over NO SLOTS in its dearest second (1.2 counted), and no block comes late
