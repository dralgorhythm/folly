# PLATE's long lines fetched a block ahead (#1599) *staged* `DBOY_PLATE_FETCH`

**Waits for:** #1599 (timed 2026-12-24, in the log: no gain that shows, so the option goes out)

**What it is:** more than half of PLATE's time is spent waiting for the SDRAM: about 31 cache lines read a block, by the memory model. With the option on, the MDMA copies the next block's thirteen places into the DTCM (2.4 KB) while the rest of the block is made (`memory/LineFetch.h`). The sound is the same to the bit: a copy that is not there in time is not used

**Check:** Two builds that differ by this option, `NEMDIAG.TXT` on the card. In each: the full mix with REVERB on PLATE, at least 30 s, then STOP; the same with ROOM and CLOUD; then a SIZE turn and a change of MODEL while it plays

**Pass:** the `staged plate_fetch` line says `found` is over 100 times `missed`; the average load with PLATE falls by about 1 point of a block (0.9 estimated) and no block comes late; no crackle, and no scrap of an old tail after a change of MODEL. `missed` that keeps pace with `found`: the copier is too slow or stopped with an error, and the option goes. A fall under 0.3 points is not worth 2.4 KB of DTCM: it goes too
