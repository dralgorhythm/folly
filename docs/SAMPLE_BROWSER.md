# The sample browser

The list holds 4,096 samples in 128 folders (`kMaxSamples`, `kMaxSampleCats`): our pack, the built-in folders, ALL and REC take 33 of the folders.

`Card::indexSamples` reads `FOLLY/SAMPLES`, then `Sample`, at the start. A folder in a folder is read too, as deep as a path of 255 characters goes, and goes by its own name: two folders of one name are one in the list. A long folder name shows its first eleven letters, or its start and end where another folder has those (`DRUM M~909`).
Past the last place the folders share one, MORE. What is left out is counted and said once, at the start:

- SAMPLES ON THE CARD LEFT OUT: the list or the 160 KB of paths is full, or the path is too long.
- SAMPLE FOLDERS NOT READ: the list was full by then, one would not open, or its path is too long.
- SAMPLE FOLDERS SHARING MORE.

A card put back is read again once nothing plays (`Card::indexNew`): what `Sample` has that the list has not goes to the list's end, so no sample's number moves. What is gone from the card stays in the list until the next start and does not load. A new pack in `FOLLY` needs a start too.

A sample's name over 23 letters shows its first eight, `~` and its last eight (`SampleLib::nameOf`). The song keeps the whole path.

To put your own samples on a card, trimmed, named to fit and tagged by role: `tools/sample_prep.py`.

## The knob

Every knob that picks a sample works the same way, on HOME, on SAMPLE and as a hit's own sample on NOTES: **turn it** for one sample inside the folder, **hold KNOBS and turn it** for one folder. (On SAMPLE the folder is the second knob's.)

Moving the folder changes nothing that plays. The name on the cell turns amber: that sample is on show, not picked, and it is heard once when the knob stops. The first turn without KNOBS picks it. A pick is live from the lane's next hit, and UNDO takes back a whole run of turns.

- A lane's knob starts in the folder of the lane's sample. Moved to another folder it stays there for that lane until a sample is picked or a song is loaded.
- A step with a lock starts in the folder of the lock. Turning left past the first sample of a folder takes the lock off.
- A step with no lock shows LANE. It starts in the folder of the last sample picked for a step of that lane, or the lane's own. The first turn right picks the sample last used in that folder, so one sample goes on several steps with one turn each. If that is the lane's own sample it takes the next one: a lock with it would change nothing.
- A folder you come back to starts at the sample last picked in it.

A preview reads the card, tens of milliseconds, and the panel waits for it. So a slow turn is heard at every click, and a fast one at its first click and then where it stops, 140 ms later. A preview is the first 3 seconds of a long sample.

## SOUNDS

SOUNDS on a sampler lane is the same list on a whole screen, where only OK (three bars) loads. It opens on the lane's sample, or in the folder it was last left in for that lane, apart from the sample knob's folder.

ROLE narrows the list to one role. Where CATEGORY's folder has no sample of the role it goes to ALL by itself, and back at the next role that has one there.

A sample's role comes from its folder's `TAGS.TXT` (one line a file: name, role, root, notes, and in the factory packs a level in dB that every hit of the file takes; `tools/sample_prep.py` and `tools/sample_pack.py` write it), else from the last word of the folder's name (`KICK`, `ATTIC SNARE`, `Hats`).
A BASS, CHORD, LEAD or PAD sample tagged with a root plays tuned to the song's key, the nearer way.

A sample put on a lane gives the lane its role, as a preset does: at once with OK, or once the sample knob rests (one tried under TEMP, or in a take, gives none). One UNDO takes both back. A sample with no role (a break, a voice, your own take) leaves a drum lane's role alone; a lane that followed the key or the chord loses its role, so the sample plays as recorded.
LANE ROLE sets the lane's role by hand, until a sample or a sound with a role of its own is put on.
