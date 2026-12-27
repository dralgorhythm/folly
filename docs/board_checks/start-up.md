# Start-up time: the unpacking in the panel's first wait, the built-in drums in one pass

**Waits for:** #1559 (a player's start: `boot_at` in the `NEMDIAG.TXT` that the release writes after its first STOP; the rest passed on 2026-12-24)

**Check:** `boot_at` in NEMDIAG.TXT of the second start with the same card (the first one may read every preset), and the panel at power-on, ten times, two of them after a minute without power.

**Pass:** `picture` at most 1,143 (K10's). `presets` less than 100 after `scenes`. The picture comes up each time, with no stripes and no wrong colours: the panel is reset as before, but the waits before it are filled with more work. A player's start (no board session) plays its first sound under 2 s after power-on.
From K18 on the packed form is another one (`memory/PackedForm.h`), about as quick to read (estimated): `unpacked` at most 450 (K17: 401; 385 to 435 expected).
The card after K18 unpacks 25 KB more, but what it learns on the way lies in ITCM: `unpacked` less than K18's (30 ms by estimate, #1176).
The build after K19 foretells each byte twice: `unpacked` about 40 ms more than K19's (estimated: 204 M instructions, 201 before, and 0.5 M more line fills from RAM_D1), 450 at most.
