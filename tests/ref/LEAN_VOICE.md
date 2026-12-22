# The lean voice

The voice CATHODE's sounds last played on, before PRISM replaced it (#368). Its code is the translator's reference (`tests/ref/src/lean/`);
what the firmware still uses is `firmware/src/lean/LeanDsp.h` (primitives) and `firmware/src/cost/LeanCostTable.h` (its measured cost, the
cost model's unit). The board tables and the seven-part limits are in git at `33d15ff8`, `tests/ref/LEAN_VOICE.md`.

## Design

- Float only, no oversampling, no libm in the voice's loops: the per-block exp2, log2, sin and tan are short polynomials (errors 1e-7 to
  4e-6, `tests/lean/fastmath_check.cpp`). Anti-aliasing where a stage needs it: ADAA soft clip (Parker et al., DAFx 2016), polyBLEP at the
  sync reset, a 2x phase-distortion oscillator with a 19-tap half-band decimator, two-mip crossfaded table reads.
- One voice at a time in `kCtl = 16` sample control blocks: modulation once a block, filter coefficients ramped across it, so a voice's state
  stays in the cache while it renders.
- Filters: Simper's TPT state-variable for LP/BP/HP/NOTCH (and SOVIET); Zavalishin's closed-form ladder for LADDER, ACID (3 poles, saturation
  in the feedback) and CLASSIC (4 stages, soft clip in each).
- After the oscillators, twice for a stereo voice: HPF, converter (bits, mu-law, rate, drift), noise, filter 1 (filter 2), amp envelope x
  velocity, output clip, level, pan.
- Approximations: no converter "loop error"; SOVIET's asymmetric clip and CLASSIC at large signals; noise and drift differ by seed.

## Grading against the old voice

A waveform match is the wrong test across different algorithms, so the grade ignores phase: level (dB), the error of a 256-sample envelope, and
third-octave band powers smoothed over 6 frames, per preset at notes 40 and 64. A: level <= 1 dB, envelope worst <= 2.5 dB, spectrum mean <= 1.5 dB,
p95 <= 4 dB. B: 2.5 / 5 / 3 / 8. Otherwise C. `tools/prism_translate.cpp` grades PRISM against this voice the same way.

## What its board profile taught

A plain voice is 249 cycles a sample. Moving its loops to ITCM saved about 1%: the I-cache already held them. The gains were in data: voice state
from SDRAM to DTCM, 6-7% at four voices; the reverb's eight lines spaced off one cache set (they were a power of two apart), 22% to 15% of a block with the
output bit-identical; a sine as a rotation, 201 cycles to 32. Voices sounding together cost 1.20 times their sum.

## Licence and provenance

Written for this project from the old voice's own behaviour and public techniques. No code was taken from other synthesisers. (The author had read the
source of a GPL-3.0 synth, OberVave, earlier in the project; this is therefore not a clean-room implementation, and its ideas, a leaner
voice-major design, are credited as inspiration only.)
