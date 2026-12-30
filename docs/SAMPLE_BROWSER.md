# The sample browser

## The list

`Card::indexSamples` reads `FOLLY/SAMPLES`, then `Sample`, at the start. What does not fit is counted and said once:

- SAMPLES ON THE CARD LEFT OUT: the list (`kCardSamples`) or its 152 KB of paths is full, or a path is over 255 characters.
  The last 128 places and 8 KB are for samples a song names that the list lacks, and 16 of them only for takes.
- SAMPLE FOLDERS NOT READ: the same, or one would not open.
- SAMPLE FOLDERS SHARING MORE: there are more than `kMaxSampleCats`, and the last ones share one, MORE.

A long name is shown cut (`SampleLib::nameOf`); the song keeps the whole path.

A card put back is read again once nothing plays (`Card::indexNew`). New files in `Sample` go to the list's end, so no sample's number moves. What is
gone from the card stays in the list, and a new pack in `FOLLY` stays out of it, until the next start.

## The knob

Every knob that picks a sample (on HOME, on SAMPLE, a hit's own on NOTES) works the same way: turned, it goes through the folder; with KNOBS held,
through the folders.

Moving the folder changes nothing that plays. The name turns amber: that sample is on show, not picked, and is heard once when the knob stops. The
first turn without KNOBS picks it. One UNDO takes back a whole run of turns.

A step with no lock shows LANE, and turning left past a folder's first sample goes back to it. It starts in the folder last picked from for a step of
that lane, and the first turn right picks the sample last used there, so one sample goes on several steps with one turn each. It skips the lane's own
sample: a lock with it would change nothing.

A preview is read from the card a few ms at a time and sounds once it is whole. A fast turn is heard at its first click and then where it stops. Only
the first 3 seconds of a long sample are read.

SOUNDS on a sampler lane is the same list, where only OK (three bars) loads. It keeps a folder for each lane, apart from the knob's. Where CATEGORY's
folder has no sample of the chosen ROLE it goes to ALL by itself, and back at the next role that has one there.

While the lane plays, the sample rested on in SOUNDS, FILES or YOURS plays on it, in the beat, until OK keeps it (`Panel::hearSoon`,
`SampleFeed`, `Instrument::trySample`). It takes the synth trial's place in memory, and no song, UNDO or kept work ever holds it.

- STOP, UNDO, leaving the page, another lane and a song that lands bring the lane's own sample back. UNDO then takes back nothing in the song.
- Only the sample is tried: the lane keeps its levels, locks and slices, and gets the new sample's role with OK. YOURS brings the whole sound.
- One that can't be read leaves the lane its own. If the card is pulled, one that is in memory plays on.
- The buffer has two halves, and the next preview is read into the one not on trial. Hits that still read it fade first, for 8 ms, and the
  interrupt gives it up before anything is written. A lane's own sample that lies there is loaded into the cache first.

## FILES

The leftmost stop of SOUNDS' first knob, on any lane: the card's own folders (`app/modes/Dig.h`, `app/roles/CardFiles.h`). Folders come first, then
files, A to Z; hidden files stay out. A row rested on is heard, from the audition buffer, without joining the list (`SampleLib::fileAt`).
Three bars opens a folder, or puts a WAV on the lane: a synth lane becomes a sampler lane, in one UNDO. The file joins the list then, and stays until
the next start.

- A file in `Sample` or `FOLLY/SAMPLES` has the key it always had. One from elsewhere is stored with a `/` and its path from the card's root. An older
  release keeps that name and plays nothing for it.
- Three bars on a song's file (`.DBP`) loads it: `docs/EXPORT.md`, TO SHARE.
- A folder is read a few ms a pass, into the workroom behind the card check's part: about 3,400 names. What doesn't fit is left out: ONLY # FILES FIT.
- The small ring + three bars deletes a WAV. Folly first looks through the songs on the card (both saves, what was left, KEPT, CRASH and another evening's WORK), then the player's
  sounds and kits, one a pass (`Dig::look`, `CardFiles::songUse`), and says who plays it. The same again takes it off the page; the card's file goes when
  FILES is left or another one is deleted, and until then UNDO has it back. A power cut before that keeps the file. A sample the open song plays, under
  a kit or TEMP too, and what lies in `FOLLY`, stay; the song is asked once more just before the card's file goes, as a REDO may have brought it back.
- C + three bars takes a WAV in hand, P + three bars names it in the folder on show, and three bars moves it (`Dig::carry`). It is copied a few ms a pass and read back
  (`Card::copySome`); only then does the old one go, and only when no song, sound or kit on the card names it. The song in hand keeps the old one too: its saves and the kept work
  still name it. Whoever plays it in memory, UNDO included, has the new path from then on (`SampleLib::moved`). Never `f_rename`: a power cut inside it leaves two names on one file.
  Refused: a taken name, anything in or into `FOLLY`, and a file that its folder's `TAGS.TXT` names, which would lose its root and level. An export or a take that needs the
  card meanwhile goes first, and the copy begins anew.
- A file in `Sample` beside one of the same name in `FOLLY/SAMPLES` has its `/` path for a key, or a song would play the other (`SampleLib::keyAt`).
- CARD ROOM is known once the card's check has counted it.

## Roles

A sample's role comes from its folder's `TAGS.TXT`, else from the last word of the folder's name (`KICK`, `ATTIC SNARE`, `Hats`). `TAGS.TXT` has one
line a file: name, role, root, notes, and in the factory packs a level in dB that every hit of the file takes. `tools/sample_prep.py` writes it for
your own samples, and trims and names them to fit. A BASS, CHORD, LEAD or PAD sample tagged with a root plays tuned to the song's key, the nearer way.

A sample put on a lane gives the lane its role: at once with OK, or once the sample knob rests. One tried under TEMP, or in a take, gives none. One
UNDO takes both back. A sample with no role (a break, a voice, your own take) leaves a drum lane's role alone. A lane that followed the key or the
chord loses its role, so the sample plays as recorded. LANE ROLE sets the role by hand, until a sample or a sound with a role of its own is put on.
