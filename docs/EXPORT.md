# Exporting a song

EXPORT is the last row of PROJECTS: the whole mix as a WAV, a WAV for each lane (STEMS), or a MIDI file of the notes. How to use it: the manual. This page is what a file holds and why.

The files go to the card in `Export/<project>/`, as `Song.wav`, `Song lane 08 Kick 808.wav` and `Song.mid`; a single Ground has its number, `Song 1.wav`. A file already there is never touched: the new one becomes `Song 1 (2).wav`.

## How a render works

It is offline. The instrument leaves the audio interrupt, so nothing can be heard, and the main loop drives it in slices, so the screen stays alive and STOP works. The governor is off and a block takes as long as it takes, so a render never gives up a voice, and it can hold what live playing could not.

What was sounding dies away first, so it is not in the file. The song, or the Ground EXPORTS is on, then plays once, stops before its first step would come round again, and goes on until two seconds have been silent, twelve at most, so the effects ring out. Muted lanes stay muted. No MIDI goes out of the socket and what comes in is dropped. Afterwards the Ground and song on screen are as they were.

A stem is the whole song again with one lane let through. The sequencer still plays all ten lanes from the same seed, so a step's PROB falls the same way in every stem and in the mix. Each stem keeps its effects, the lane's sends reach the shared delay and reverb, and PUMP pushes it down under the lane PUSHED BY names as in the mix, so with COMP and the mix's DRIVE, BITS and RATE off the stems add up to the mix. COMP is left out of stems; DRIVE, BITS and RATE stay on. COMP works on the whole mix, and one lane at a time it would do something else. Put a compressor on the sum instead. Two things can still differ. The master limiter works on each stem alone, so a loud mix is a little quieter than its stems' sum. And a mix that asks for more voices than there are gives some up, which a lane alone does not. A song with nothing to play makes no files.

## MIDI

The notes come from the real sequencer, run on its own and quicker than time, so Euclid rhythms, tapped steps, chords, strums, arpeggios, swing and the scale are in the file as they play. A step with a PROB plays or not once, the same each time the file is made. A synth lane's notes are the notes. Otherwise each lane's notes are what its MIDI out sends: a synth lane plays its notes, a drum lane alone on a channel plays its MIDI note moved by the step's pitch, and a drum lane on a shared channel is always its trigger note. A tune on lanes 8 to 10, which start on the drums' channel, is its notes all the same, on a channel no other lane is on. Each track is on the lane's channel, or a channel of its own if the lane's MIDI is off, and runs to the song's end, rests included. A repeated note ends before it starts again, as at the socket. Locks are not in the file. A file holds 24,000 notes at most, on a 480 PPQ grid, and a song with more says so. What plays plays on while the file is made, which takes a moment.

## On the card

The first write after a start reads the whole card through first (`docs/STORAGE.md`). A file is written as it is made and its header is put right at the end. Closing reads all of it back, which is the CHECKING on the screen, and a file that does not come back as it went in is taken away and writes stop until the card has been started again. STOP or a full card takes the unfinished file away. Stems finished before that stay. After a refused write part of the file can stay, and a power cut can leave part of one too: a computer can delete it, and it costs nothing else.

The samples a project uses are loaded first. Any that do not fit or will not load are missing from the render, and the message at the end says how many.

## On the computer

The web version makes the same files, as downloads: stems arrive as one zip.
