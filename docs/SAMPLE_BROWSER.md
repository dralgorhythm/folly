# The sample browser

A card holds about 2,900 samples in about 40 folders (it takes 4,096 samples, and about 18 folders of your own beside ours and the stock ones). A sample is reached in two moves: a folder, then a sample in it.

To put your own samples on a card (any WAV, trimmed, 48 kHz mono, named to fit, tagged by role, a drum machine kept as one folder): `tools/sample_prep.py` (its docstring is the how-to).

Every knob that picks a sample works the same way. **Turn it** and it moves one sample inside the folder. **Hold the ring with a line and turn it** and it moves one folder. That key is the panel's big step on any knob; on a sample knob the big step is a folder.

The same knob is on HOME, on SAMPLE, and as a step's own sample on STEP's SAMPLES and TRACKER faces.

The knob's cell shows the folder, the place in the folder and the sample:

```
SNARE        12/88
Snare_010
```

While that key is down the cell shows FOLDER, the folder's place among the folders and its name. Each turn also shows the place and all of the name in a toast, as a cell has no room for a long name. At the end of a folder the knob stops and says so.

## What the folder knob changes

Nothing that plays. The lane keeps its sample, and a step keeps its lock. The knob only says where the sample knob is.

The name on the cell turns amber: that sample is on show, not picked, and it is heard once when the knob stops. The first turn of the sample knob, either way, picks the sample on show. After that each turn moves one sample. To leave without picking, turn the folder knob back to the folder of the sample in use, or leave it: the lane plays on.

A pick is live, as the sample knob always was: the lane plays the new sample at its next hit. UNDO takes back a whole run of turns in one go, for a lane or for a step. Moving the folder knob is nothing to undo. To listen without changing anything, use SOUNDS: it plays the list and only OK loads.

## Where it starts

- A lane's knob starts in the folder of the lane's sample.
- If the folder knob has moved, it stays where it was put, for that lane, across screens and lanes, until a sample is picked or a project is loaded.
- A step with a lock starts in the folder of the lock.
- A step with no lock shows LANE, the knob's left stop. It starts in the folder of the last sample picked for a step of that lane, or the lane's own. The first turn right picks the sample last used in that folder, so one sample can go on several steps with one turn each. If that is the lane's own sample it takes the next one: a lock with the lane's sample would change nothing.
- Turning left past the first sample of a folder takes the lock off the step, and it plays the lane's sample again.
- A folder you come back to starts at the sample last picked in it, or at its first.

A folder with no samples is passed over. Takes are in the folder REC, like any other, at the end of it.

## SOUNDS

SOUNDS on a sampler lane is the same list, on a whole screen. It opens in the folder the lane's knob is in, on the lane's sample. Its CATEGORY knob and LEFT and RIGHT move the same folder memory, so a folder chosen there is the one the sample knob is in afterwards, and the other way round. CATEGORY also has ALL, the whole list. OK loads to the lane; a step's lock is picked with its knob.

ROLE narrows the list to one role across every folder, or inside the one CATEGORY is on. Where that folder has no sample of the role CATEGORY goes to ALL by itself, and back to the folder at the next role that has one there; the lane plays on, and CATEGORY passes over the folders without the role. A sample's role comes from its folder's `TAGS.TXT` (one line a file: name, role, root, notes, and in the factory packs a level in dB that every hit of the file takes, so a folder's files play equally loud; `tools/sample_prep.py` and `tools/sample_pack.py` write it), else from the folder's name (`KICK`, `Hats`, `ATTIC SNARE`: the last word, plurals and sample_prep's words such as HIHAT or CLAP too). SOUNDS opens on ALL. A BASS, CHORD, LEAD or PAD sample tagged with a root plays tuned to the project's key (its root on the key, the nearer way); drums play as they are.

## Previews

A preview reads the card, tens of milliseconds, and the panel waits for it. A slow turn is heard at every detent. A fast turn is heard at its first detent and then where it stops, 140 ms later.

A sample over about 12 seconds does not fit the preview buffer. The screen says TOO LONG TO PREVIEW, and the sample can still be picked and played on a lane. A file that cannot be read says so too.

