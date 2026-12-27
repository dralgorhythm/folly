# Five cuts to the start, the drivers and the C library (#1176), and how to take each out alone

**Waits for:** the card out and in while it plays, and seven keys: #1206. The rest passed on 2026-12-27

**Check:** Power on five times. Then a busy Starter for ten minutes: every knob, pads, the lights, brightness down and up; MIDI in by cable (notes, clock, a long SysEx) and MIDI out; the card out and in again while it plays. Last, STOP and the start again.

**Pass:** A picture each time, `unpacked` in `NEMDIAG.TXT` at most 500, `overruns`, `late_allocs` and `audio_failed` 0. Nothing in the table is seen.

If it fails, one build takes one change out: in a branch from the card's own commit, `git revert` the pull requests of its row in that order. Each row was built and started in the emulator (2026-12-26). All five out: 2071, 2073, 2066, 2068, 2062.

| Change | What a player would notice | Revert, in this order |
|---|---|---|
| #2062: the instrument is made after the unpacking; UNDO runs from RAM_D1; what starts a card is unpacked too | No picture, or a picture and no sound. A restart on UNDO. A card put back is not found | 2062 |
| #2066: stock's timers, DMA channels and interrupts that nothing uses are no longer set up | Stops at the first knob turn, key or sound. Knobs dead (TIM7) or the backlight dark or flickering (TIM23) | 2071, 2073, 2066 (2066 alone does not revert, and with 2073 still in it does not start: what it sets up again needs ST's whole DMA driver) |
| #2068: small text and number routines, no heap before the SDRAM | Stops before the first picture. A wrong file or song name; a filter that sounds wrong at the top of its range | 2068 |
| #2071: the MIDI ports without ST's serial driver | Notes or clock in don't arrive, hang or come twice; nothing goes out. The rest plays | 2071 |
| #2073: ST's DMA driver for the sound's two streams alone | Silence, a buzz or one side only, with the panel alive | 2073 |

No picture at all: 2062, 2068 or 2066. Put the last release back on, then try the build with all five out: if that starts, take them out one at a time in that order.
