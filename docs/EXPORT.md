# Exporting a song

How to use it: the manual (Taking it with you). This page is what a file holds and why.

A file already on the card is never touched: the new one becomes `Song 1 (2).wav` (the 1 is the Ground's number).

## How a render works

It is offline: the main loop drives the instrument in place of the audio interrupt (`audio/SongExport.h`).

What was sounding dies away first. The song, or the one Ground, plays once, and the file goes on until two seconds have been silent, twelve at most.
Muted lanes stay muted. No MIDI goes out and what comes in is dropped. Samples that do not fit or will not load are missing, and the message at the
end says how many.

A stem is the whole song again with one lane let through. All ten lanes still play, from the same seed, so a step's PROB falls the same way in every
file. Each stem keeps its effects and sends, PUMP under the lane PUSHED BY names, and the mix's DRIVE, BITS and RATE. COMP is left out, because it
works on the whole mix: put a compressor on the sum instead.

With COMP, DRIVE, BITS and RATE off the stems add up to the mix, but for two things. The master limiter works on each stem alone, so a loud mix is a
little quieter than its stems' sum. And a mix that asks for more voices than there are gives some up, which a lane alone does not.

## MIDI

The notes come from the real sequencer, run on its own, so the file has what plays, swing and arpeggios too. A step with a PROB plays or not once, the
same each time the file is made. Locks are not in the file. A song with more than 24,000 notes is refused, and the screen says so.

Each lane's notes are what its MIDI out sends (`docs/MIDI.md`). A lane whose MIDI is off gets a channel of its own.

## TO SHARE

A folder in `Sample` with the song's name, holding the song as a `.DBP` and a copy of each sample of the player's it names (`app/SongPack.h`). The song
in there names the copies by the `.DBP`'s own name, and while it is read they are looked for beside it first (`SampleLib::besideSong`): the folder may lie
anywhere on another card, under any name. One that isn't beside it is looked for in `Sample`. The song in hand keeps its own places.

- FOLLY's own samples and what lies under `FOLLY` are only named: every card has them. A sample the card lacks keeps its name, and the message counts it.
- Files of one name, whatever the case of a letter, get a number, `Kick #2.wav`. A folder's name that is taken, or that `FOLLY/SAMPLES` has, gets one
  too: nothing is ever written into a folder that was there.
- The song is written last. STOP, a full card or a failed copy takes the folder away; after a power cut a folder without a song can stay.
- Refused, with the reason: a song whose `SONG` slots name a kit of the card (IT USES KIT ...), and a sample its folder's TAGS.TXT names, as the copy
  would lose its root and level. The web page has no folders and says NOT IN THE BROWSER.
- Three bars on a `.DBP` on FILES loads it like a tape: on a bar line while playing, and UNDO brings the song before back. It belongs to no slot
  (`kFileRow`): changed and left for another, it takes the first free one. A slot's own file opens the same way, as a copy.

## On the card

A WAV is written as it is made and its header is put right at the end. Closing reads all of it back (CHECKING). A file that does not come back as it
went in is taken away, and writes stop until the card has been started again. STOP or a full card takes the unfinished file away; stems finished
before that stay. After a refused write or a power cut part of a file can stay: a computer can delete it.
