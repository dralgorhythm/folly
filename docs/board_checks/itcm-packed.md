# Flash space: the code that runs from ITCM is packed in flash too, unpacked to SDRAM at start-up and copied from there

**Waits for:** K12, #1176

**Check:** nothing by itself: every build has it. K12 starts straight after the card update, starts from power off, and plays

**Pass:** It starts each time. (Until the copy every place in ITCM faults, so a call that comes too early is a start that never reaches the picture, or a crash noted in `CRASH.TXT`, not a strange sound.) `picture` in `boot_at` at most 60 ms later than K11A's for this part (13 M instructions more in the emulator), on top of what `packed-more.md` allows. The sound's load does not change: the code runs from ITCM as before
