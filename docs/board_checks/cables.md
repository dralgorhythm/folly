# The MIDI and SYNC sockets (who leads, what goes out)

**Waits for:** a card (K21) and #1206

**Check:** By a stereo (TRS) cable from MIDI OUT to MIDI IN and another from SYNC OUT to SYNC IN on the same board, plugged in with the power off, as the card's own run (`SessionParts::Cables`): START, a clock and notes on ten lanes for a
minute with RATE OUT at 2, then at 24, then with CABLES open. Its `cables` lines say PASS, FAIL or NONE (no cable) for each socket. Cables out after it: a few notes come back
at the start of every run, until Folly knows its own. By hand, with a drum machine: (1) clock in, CLOCK IN on FOLLOW, its START leads; (2) clock out, SENDS on CLOCK+START, it follows and
no lane plays it; (3) a keyboard on any channel plays the lane on screen; (4) CABLES open (nine dots and
INFO) while a clock and pulses come in for a minute: the lights run with them. Nothing over 3.3 V in SYNC IN: its pins stand
5 V only with their pull-downs off, and ours are on (`docs/HARDWARE_AUDIT.md`, Sync). No mono plug in SYNC OUT: it joins the gate, high while Folly plays, to the pin held low as ground

**Pass:** `midi=PASS sync=PASS` on all three lines: `loop_found` 0 or 1 on the first (the demo that plays before it may have found the loop already) and 0 after, `notes_back` at most 16 and then 0, `pulses_in` the `pulses_due`; the drum machine stays with Folly for five
minutes in both directions; `overruns` 0; CABLES' picture takes no longer than HOME's (NEMDIAG.TXT)
