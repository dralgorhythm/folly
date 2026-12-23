# What a player feels and hears of sound made one block ahead (#1164, #1206)

**Waits for:** #1206, a person at the board, before the public release

**Check:** Play the pads and keys for a minute. Run MIDI clock and notes from OUT to IN of the same board while the demo plays. Record 10 s from LINE and play it with the song. Pull the card and put it back while a song plays. The way back is `-DDBOY_AUDIO_AHEAD=OFF`.

**Pass:** The pads feel as they did (sound comes 0.73 ms later). No clock or note lost, and the tempo as steady as before. The recording sits where it was played. No gap at the card's return
