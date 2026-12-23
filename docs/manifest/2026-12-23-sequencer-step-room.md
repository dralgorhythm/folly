# The sequencer's step costs about a tenth less (#1486)

`seq.step` goes from 15,856 to 14,126 instructions and `seq.step.fill` from 22,353 to 20,206, with the same notes at the same samples.

Two rows of the whole instrument go up: `stress.mix` 153,251 to 158,881 and `stress.retune` 184,191 to 194,646. Both scenes tell the load control
what the block before cost, so a cheaper step makes it give up less. Compared block by block with main:

- `stress.mix`, block 1181: the sequencer is 1,000 cheaper, and the AMP runs again (its power stage, cabinet and preamp are 7,400) where the load
  control had it off. One PRISM voice falls in another block. A block is late from about 180,000.
- `stress.retune`, block 296: 11,400 more, block 295 1,800 less, and the dearest block (0, before the row's window) 1,800 less.
