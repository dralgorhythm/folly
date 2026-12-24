# Songwriting: how a Starter, a kit or a phrase should play

Read this before you write one. A good sound played like a machine still sounds like a machine. Early Starters got better kits and were
still stiff, one of them the same two bars sample for sample. Changing how they were played is what helped.
`tools/starters.py`'s header has the spelling of every field named here; `docs/PRESET_STRATEGY.md` says what a set holds.

## Write it in this order

1. **A person playing.** Start from a drummer: a pack's break on a lane, heard from the first bar, with programmed drums on the hits where the two land together. Its timing does more
   than all the settings below together. A melody or a bass from a recorded take does the same for its part. Without a recording, a phrase's `micro` gives each hit its own timing (`tools/phrases.py`).
2. **A long way round.** Four bars of chords, not two. The bass and the lead are written out over the whole length (`len` 64), with a change in the last bar.
   Two lanes of different length keep a short beat from lining up the same way twice.
3. **Hits that are not all there every time.** Ghost notes (`o`) before the snare, turnarounds (`y`, `z`), a little `prob` on what decorates. On a four-bar
   lane `y` comes back every eight bars.
4. **Room.** The lead answers and then waits: whole only from LIFT up, a few notes at GROUND, so there is space for a voice or a player.
   Not every lane plays in every part: write a lift and a break (`parts`), and take things away in the break.
5. **One thing with dirt on it.** A room, a tape, a hand, a voice, a driven bass. At least one lane is a recording, and one sound could belong to no other song.
6. **Then the touch**, on every lane that is played:

| | A touch: every song and kit | Strong: only where the looseness is what the preset shows |
|---|---|---|
| `DRIFT`, no two hits the same | 100 to 150 on the kick, 200 to 300 on the rest | 400 to 600 |
| `lean`, a lane that sits late | snare, bass, chords and lead 1 or 2; the kick 0 | 3 or 4 |
| `accent`, hats that breathe | up to 20 either way | 30 to 50 |

A song for dancing keeps its kick on the line with little or no DRIFT; the lanes around it move. A stiff machine is a choice too: say so in the pull request.

## The tune, the bass, the stage and the clock

An audit on 24 December found the songs alike in ways no single one shows: half the melodies opened on the fifth, 13 basses came round every bar, one song was in
three, and the card kits had everything in the middle. So, before you write:

- **Open the tune somewhere else.** The fifth and the root are where the hand falls. Try the second, third, sixth or seventh, or start after the one. A tune
  steps mostly, leaps once, and turns back after the leap. Its second half answers the first: the same start, another end.
- **A bass is a part.** Two to four bars, with one passing note, one octave or one held note that this song needs, and a gap where the snare is. One note a bar
  is right when something else moves. Say so in the brief's note.
- **Place the lanes** with `pan` in the brief (-100 to 100): a card kit has none of its own. Kick, snare, bass and the lead stay within 10 of the middle. Pairs go out by 25 to
  50 on opposite sides (hat and shaker, chord and arp), and one odd thing may go further. It must hold up in mono too, and a bass needs something over 200 Hz to be heard on a phone.
- **Use the clock.** 3/4 and 6/8 are three-bar Grounds (`bars` 3: four turns of twelve steps). A lane of 5, 7, 11 or 12 against sixteens needs one plain lane beside it to be heard
  turning. At BREAK a Phrase keeps its beats, so listen to an odd one there.
- **Pick the scale for a reason**, not MINOR because it is there: DORIAN for warmth with an edge, MIXOLYD for a porch, LYDIAN for wonder, PHRYGIAN and HARM MIN for threat, the
  pentatonics when a player should not be able to miss.
- **Look at what is already there.** `docs/PRESET_STRATEGY.md` asks a song to show something. Take a way of playing few songs use, and a preset outside PRISM first.

## A Phrase

It is a part somebody picks with one turn and plays over anything, so it has to say something alone.

- Two or four bars unless the point is a short loop. The last bar turns: a pickup, a `y` every second time, a `z` every fourth.
- The same offset at the same sixteenth in every bar (`micro`), then a tick or so of life. Leave a dance phrase on the line.
- Leads leave at least a third of their steps empty. Chord Phrases are rhythm alone: the lane's own chord moves.
- Its twin may already exist: change what it says or drop it. A Phrase no Starter plays is card data and costs no flash.

## Chopped and played recordings

For a song built from takes, as punk and sample-collage ones are. These were worked out on one song and hold as a set; nobody has judged them one by one.

- **Keep the feel, turn down the slop.** Keep whole the offset a player repeats at the same step in every bar. Turn the rest of their timing down to about a fifth.
- **One clock.** Bass and guitar take the drummer's own offset at that step, never a random one of their own.
- **One drummer.** Layer a programmed drum only on steps where the played one is within about 5 ms of it. Never lay two loose breaks on each other, nor a melodic
  loop with drums in it over a break.
- **Cut on the hit**, about 3 ms before its attack, not on the grid line, and let the chop before it go at that moment. Cut a chord loop where its chords change.
- **Trim the silence** at the front of every recording first: some libraries open on 20 to 30 ms, which plays as lateness.
- **Leave gaps for each other.** Bass with the kick; chopped guitars answer where the riff rests.

## Is it alive?

- `python3 tools/card_kits.py alike S09` says how much each two bars are the same sound as the others, 0 to 1. Over 0.9 the check warns and passes. The
  songs that play well measure 0.3 to 0.8. It reads the first Ground's first eight bars, so `parts` and a `y` that comes back every eight bars are
  outside it. Put the number in the pull request.
- **It hears repeats, not feel.** The touch moves it by 0.07 at most and people hear far more than that, so don't tune a song to the number. A high one says
  steps 1 to 3 are missing.
- Listen to eight bars, then to the same bars with the break muted. If you could stop after two bars and have heard it all, go back to step 2.
- Play it beside one that works: Couples Only (S23) for space and a late bass, Blown Fuse (S24) for drive, Low Tide (S16) for a loop that never quite comes round.
