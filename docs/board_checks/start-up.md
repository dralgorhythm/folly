# Start-up time: the unpacking in the panel's first wait, the built-in drums in one pass

**Waits for:** #1559 (a player's start: `boot_at` in the `NEMDIAG.TXT` that the release writes after its first STOP; the rest passed on 2026-12-24)

**Check:** `boot_at` in NEMDIAG.TXT of the second start with the same card (the first one may read every preset), and the panel at power-on, ten times, two of them after a minute without power.

**Pass:** `picture` at most 1,143 (K10's). `presets` less than 100 after `scenes`. The picture comes up each time, with no stripes and no wrong colours: the panel is reset as before, but the waits before it are filled with more work. A player's start (no board session) plays its first sound under 2 s after power-on.
The packed form of `memory/PackedForm.h` took 408 to 409 ms to unpack on K20 (2026-12-27); a build that packs more, `unpacked` at most 500.
Three starts before the loop was written by hand (425 ms at 215.9 M emulated instructions, 435 at 221.1, 498 at 254.5) lie on 17 ms + 1.89 ms a million. **The new loop has to show that it keeps to that line:** a card build of 218 M should read about 430. Much more means that the instructions it saved cost the board nothing.
