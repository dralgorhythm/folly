# Exporting a song

EXPORT is the last row of PROJECTS: the whole mix as a WAV, a WAV for each lane (STEMS), or a MIDI file. How to use it: the manual. This page is what a file holds and why.

The files go to the card in `Export/<project>/`, as `Song.wav`, `Song lane 08 Kick 808.wav` and `Song.mid`; a single Ground has its number, `Song 1.wav`. A file already there is never touched: the new one becomes `Song 1 (2).wav`. The web version makes the same files as downloads.

## How a render works

It is offline. The instrument leaves the audio interrupt and the main loop drives it in slices, so the screen stays alive and STOP works. The governor is off and a block takes as long as it takes.

What was sounding dies away first. The song, or the Ground EXPORTS is on, then plays once, stops before its first step would come round again, and goes on until two seconds have been silent, twelve at most. Muted lanes stay muted. No MIDI goes out and what comes in is dropped. Samples that do not fit or will not load are missing, and the message at the end says how many.

A stem is the whole song again with one lane let through. All ten lanes are still played from the same seed, so a step's PROB falls the same way in every stem and in the mix. Each stem keeps its effects and sends, and PUMP under the lane PUSHED BY names. The mix's DRIVE, BITS and RATE stay on. COMP is left out, because it works on the whole mix: put a compressor on the sum instead.

With COMP, DRIVE, BITS and RATE off the stems add up to the mix, but for two things. The master limiter works on each stem alone, so a loud mix is a little quieter than its stems' sum. And a mix that asks for more voices than there are gives some up, which a lane alone does not.

## MIDI

The notes come from the real sequencer, run on its own, so Euclid rhythms, chords, strums, arpeggios, swing and the scale are in the file as they play. A step with a PROB plays or not once, the same each time the file is made. Locks are not in the file.

Each lane's notes are what its MIDI out sends: a synth lane its notes, a drum lane alone on a channel its MIDI note moved by the step's pitch, a drum lane on a shared channel always its trigger note. A tune on lanes 8 to 10, which start on the drums' channel, is its notes all the same, on a channel no other lane is on. A lane whose MIDI is off gets a channel of its own.
A file holds 24,000 notes at most, on a 480 PPQ grid, and a song with more says so.

## On the card

A WAV is written as it is made and its header is put right at the end. Closing reads all of it back (CHECKING), and a file that does not come back as it went in is taken away and writes stop until the card has been started again. STOP or a full card takes the unfinished file away; stems finished before that stay. After a refused write or a power cut part of a file can stay: a computer can delete it.
