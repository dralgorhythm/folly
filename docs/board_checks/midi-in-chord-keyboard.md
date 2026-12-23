# MIDI IN: the chord keyboard (M15). **Nothing has ever been played into MIDI IN on a board**, so this is the socket's first check too

**Waits for:** #1206

**Check:** A 5-pin MIDI keyboard on MIDI IN, sent to channel 1: play lane 1. Then channel 16 with the demo playing: hold a chord for three bars, let go, tap one finger, play a fast two-handed run while a song loads. Then channel 1 again with INFO (HARMONY) held

**Pass:** Lane 1 sounds with no late or stuck notes. On 16 no lane sounds by itself, the chord changes on the bar line, stays while held, and the demo's own chords return after. No chord stays on with no key down. `overruns` 0
