# The sample browser

The list holds 4,096 samples in 128 folders (`kMaxSamples`, `kMaxSampleCats`): our pack, the built-in folders, ALL and REC take 33 of the folders. A sample is
reached in two moves: a folder, then a sample in it.

`Card::indexSamples` reads `FOLLY/SAMPLES`, then `Sample`, at the start. A folder in a folder is read too, as deep as a path of 255 characters goes, and goes by its
own name: two folders of one name are one in the list. WAVs in no folder are in NO FOLDER. The card's folders are listed by name. A long name shows its first eleven letters, or its start and end where
another folder has those (`DRUM M~909`). Past the last place the folders share one, MORE. What is left out is counted and said once, at the start:
SAMPLES ON THE CARD LEFT OUT (the list or the 160 KB of paths is full, or the path is too long), SAMPLE FOLDERS NOT READ (the list was full by then, one would not open, or its
path is too long), SAMPLE FOLDERS SHARING MORE.

A card put back is read again once nothing plays (`Card::indexNew`): what `Sample` has that the list has not goes to the list's end, so no sample's number moves.
What is gone from the card stays in the list until the next start and does not load. A new pack in `FOLLY` needs a start too.

A name over 23 letters shows its first eight, `~` and its last eight (`SampleLib::nameOf`): takes 1 and 2 of one recording read apart. The song keeps the whole path.

To put your own samples on a card (any WAV, trimmed, 48 kHz mono, named to fit, tagged by role, a drum machine kept as one folder): `tools/sample_prep.py`
(its docstring is the how-to).

Every knob that picks a sample works the same way: on HOME, on SAMPLE, and as a hit's own sample on NOTES. **Turn it** and it moves
one sample inside the folder. **Hold KNOBS (the ring with a line) and turn it** and it moves one folder. (On SAMPLE the folder is
the second knob's: with KNOBS held the first is TYPE, the lane's engine, as on all of EXCITE.)

The knob's cell shows the folder, the place in it and the sample; with KNOBS held, the folder's place among the folders and its name. Each turn also shows the
whole name in a toast. At the end of a folder the knob stops and says so.

```
SNARE        12/88
Snare_010
```

## What moving the folder changes

Nothing that plays. The lane keeps its sample, and a step keeps its lock. The name on the cell turns amber: that sample is on show, not picked, and it is heard
once when the knob stops. The first turn without KNOBS, either way, picks the sample on show; after that each turn moves one sample. To leave without
picking, turn back to the folder of the sample in use, or leave the page.

A pick is live: the lane plays the new sample at its next hit. UNDO takes back a whole run of turns in one go. Moving the folder is nothing to undo. To listen
without changing anything, use SOUNDS: it plays the list, and only OK (three bars) loads.

## Where it starts

- A lane's knob starts in the folder of the lane's sample. Once moved to another folder it stays there for that lane, across pages and lanes, until a sample is
  picked or a song is loaded.
- A step with a lock starts in the folder of the lock.
- A step with no lock shows LANE, the knob's left stop. It starts in the folder of the last sample picked for a step of that lane, or the lane's own. The first
  turn right picks the sample last used in that folder, so one sample can go on several steps with one turn each. If that is the lane's own sample it takes the
  next one: a lock with the lane's sample would change nothing.
- Turning left past the first sample of a folder takes the lock off the step.
- A folder you come back to starts at the sample last picked in it, or at its first.

A folder with no samples is passed over. Takes are in the folder REC.

## SOUNDS

SOUNDS on a sampler lane is the same list on a whole screen. It opens in the folder of the lane's sample, on that sample, or in the folder it was last left in for that lane, with ROLE on ALL. CATEGORY and the
side arrows move a memory of SOUNDS' own: a look that loads nothing leaves the sound page naming what the lane plays, and the sample knob's folder is not where SOUNDS opens. CATEGORY has ALL too, the whole list. A step's lock is picked with its knob, not here.

ROLE narrows the list to one role, across every folder or inside the one CATEGORY is on, and CATEGORY passes over the folders without it. Where that folder has no sample of the role, CATEGORY goes to ALL by
itself, and back at the next role that has one there; the lane plays on.

A sample's role comes from its folder's `TAGS.TXT` (one line a file: name, role, root, notes, and in the factory packs a level in dB that every hit of the file
takes, so a folder's files play equally loud; `tools/sample_prep.py` and `tools/sample_pack.py` write it), else from the last word of the folder's name (`KICK`,
`ATTIC SNARE`; plurals and other words for a role count too, `Hats`, `HIHAT`, `CLAP`). A BASS, CHORD, LEAD or PAD sample tagged with a root plays tuned to the song's key, the nearer way; drums play as they are.

A sample put on a lane gives the lane its role, as a preset does: at once with OK, or once the sample knob rests (a sample tried under TEMP, or in a take, gives
none). One UNDO takes both back. A sample with no role (a break, a voice, your own take) leaves a drum lane's role alone; on a lane that followed the key or the
chord for the sample before it the lane has no role from then on, so it plays as recorded. LANE ROLE on SOUNDS sets the lane's role by hand (ROLE, on the same page, only narrows the
list): it lasts until a sample or a sound with a role of its own is put on.

## Previews

A preview reads the card, tens of milliseconds, and the panel waits for it. A slow turn is heard at every click. A fast turn is heard at its first click and then
where it stops, 140 ms later.

A preview is the first 3 seconds of a long sample; on a lane it plays whole. A file that cannot be read says so.
