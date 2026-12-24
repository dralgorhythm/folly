# The fastest way to write PRISM's filter on this core (#1590)

**Waits for:** K13

**Check:** Nothing by hand. Every run of a card with the board session times seven forms of the two most played filters before the sound starts, and logs them: `bench filter16_cycles` in `NEMDIAG`, cycles for 16 samples of one voice. `svf` and `ladder` are the forms PRISM has

**Pass:** The line is there with seven numbers over 0, much the same in each run. What it decides: a form that is a tenth faster than `svf` or `ladder` goes into PRISM, `two` only if it beats the best single form by a quarter (two voices meet in one loop only in a chord, at most 0.3 points of a block a song, estimated). LLVM's schedule for this core expects 750, 660 and 500 for the three `svf` and 1,660, 1,420, 1,040 and 900 for the four `ladder`
