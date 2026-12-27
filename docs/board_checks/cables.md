# The MIDI and SYNC sockets (who leads, what goes out)

**Waits for:** a card (K21) and #1206

**Check:** By a cable from MIDI OUT to MIDI IN and one from SYNC OUT to SYNC IN on the same board, as the card's own run: START, a clock and notes on ten lanes for a minute;
then RATE IN and RATE OUT at 2 and at 24. By hand, with a drum machine: (1) clock in, CLOCK IN on FOLLOW, its START leads; (2) clock out, SENDS on CLOCK+START, it follows and
no lane plays it; (3) a keyboard on any channel plays the lane on screen; (4) CABLES open (nine dots and
INFO) while a clock and pulses come in for a minute: the lights run with them. No modular gear in SYNC IN: nobody has checked that the pin takes 5 V

**Pass:** The screen says `OUT GOES INTO IN` once and no lane plays twice; the pulses counted in are those sent, 2 or 24 to a beat; the drum machine stays with Folly for five
minutes in both directions; `overruns` 0; CABLES' picture takes no longer than HOME's (NEMDIAG.TXT)
