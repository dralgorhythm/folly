# Sound made one block ahead (#1164) *staged* `DBOY_AUDIO_AHEAD`

**Waits for:** K12, #1164

**Check:** The timed session on both builds (A without it). Then by hand on B: play the pads and keys for a minute; run MIDI clock and notes from OUT to IN of the same board while the demo plays; record 10 s from LINE and play it with the song; pull the card and put it back while a song plays. With it is K12B, without it K12 (K11C, before the load control used the spare block: 0 late blocks in all 12 runs, against 1,925 on K11A; its timed limits are met).

**Pass:** B: `late_blocks=0` in every part, SONG KNOBS AND PEDAL too (K10: 1,819); `busy_us_max` < 4000; `behind_us_max` < 1451; frames in each part no fewer than A's by more than 3%. Pads feel the same (B is 0.73 ms later). No clock or note lost, tempo as steady as on A; the recording sits where it was played; no gap at the card's return. With the load control on, B gives up no more rungs than A in every part, and still has no late block: it judges the spare block too (`audio/AheadLoad.h`, in builds after K11)
