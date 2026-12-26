# Which board it is, from PA3

**Waits for:** K19, #1206

**Check:** `NEMDIAG.TXT` of any card run, its `board=` line. When somebody with a V2.00 turns up: the same line there, then a build with `DBOY_SDRAM_TEST`, once cold and once after an hour's playing

**Pass:** Ours says `board=V1.00? pa3_pull_up=1 pa3_pull_down=0`, and the question mark can go. A V2.00 says `V2.00_or_later?`, and its memory test has no error
