# *staged* `DBOY_PHONES`: a level of their own for the headphones

**Waits for:** a card, then #1206 (by ear; holds nothing)

**So far:** the knob, its ends and its line in `LIGHT.TXT` are tested on the host. That the headphone amplifier turns alone, in 0.5 dB steps and at a zero crossing, is from the codec's datasheet

**What it is:** PHONES, behind KNOBS on CABLES: 40 dB down to 6 dB up from the level the headphones have always had. LINE OUT doesn't move. Kept with the instrument, in no song

**Check:** headphones on the ears only once the level is known to be low. LINE OUT into a speaker or a mixer. A song plays: PHONES from 0 dB down to the end and back, slowly and fast. Then MAIN down by 6 dB and PHONES at +6 on a loud song. Power off and on. Load another song

**Pass:** the headphones follow without a click, LINE OUT stays as loud as it was, +6 with MAIN down doesn't break up, the level is there after the power cut and after the load. `dropped=0`, `codec_readback=0x0000`
