# Songwriting: how a Starter, a kit or a phrase should play

`tools/starters.py`'s header has the spelling of every field named here; `docs/PRESET_STRATEGY.md` says what a set holds.

## Write it in this order

1. **A person playing.** Start from a drummer: a pack's break on a lane, heard from the first bar, with programmed drums on the hits where the two land together. Its timing does more
   than all the settings below together. Without a recording, a phrase's `micro` gives each hit its own timing (`tools/phrases.py`).
2. **A long way round.** Four bars of chords, not two. The bass and the lead are written out over the whole length (`len` 64), with a change in the last bar.
   Two lanes of different length keep a short beat from lining up the same way twice.
3. **Hits that come and go.** Ghost notes (`o`) before the snare, turnarounds (`y`, `z`), a little `prob` on what decorates. On a four-bar lane `y` comes back every eight bars.
4. **Room.** The lead answers and then waits: whole only from LIFT up, a few notes at GROUND. Not every lane plays in every part: write a lift and a break (`parts`), and take things away in the break.
5. **One thing with dirt on it.** A room, a tape, a hand, a voice, a driven bass. At least one lane is a recording, and one sound could belong to no other song.
6. **Then the touch**, on every lane that is played:

| | A touch: every song and kit | Strong: only where the looseness is what the preset shows |
|---|---|---|
| `DRIFT`, no two hits the same | 100 to 150 on the kick, 200 to 300 on the rest | 400 to 600 |
| `lean`, a lane that sits late | snare, bass, chords and lead 1 or 2; the kick 0 | 3 or 4 |
| `accent`, hats that breathe | up to 20 either way | 30 to 50 |

A song for dancing keeps its kick on the line with little or no DRIFT; the lanes around it move. Hats that a World plays count as part of that line: turn up its QUANTIZE, with GRID at 1/8 or 1/16, if they wander. A stiff machine is a choice too: say so in the pull request.

## The tune, the bass, the stage and the clock

- **One tune a stranger could hum.** Four or five notes, mostly steps, heard early from one player. Keep its rhythm when it moves to another chord. The big moment is that same tune with more people on it, not a new one.
- **Pull, then let go.** Let the chords lead to one that wants to resolve, usually the V borrowed from major (`V*` in a minor key), and take the band away there. Land on the home chord with everybody back. Stopping on the home chord leaves nothing to
  wait for, and a loop of two chords seldom builds up any pull.
- **Open the tune somewhere else.** The fifth and the root are where the hand falls. Try the second, third, sixth or seventh, or start after the one. A tune steps mostly, leaps once, and turns back after the leap. Its second half answers the first: the same start, another end.
- **A bass is a part.** Two to four bars, with one passing note, one octave or one held note that this song needs, and a gap where the snare is.
- **Voices make a tune singable.** A KEY lane with a three-note `chord` sings in parts, each note's own chord in the key. Write its `notes` four degrees under the tune, so that the tune is the top voice. Check the parts against a borrowed chord: over `V*` the key's own
  seventh rubs against the raised one.
- **Place the lanes** with `pan` in the brief (-100 to 100): a card kit has none of its own. Kick, snare, bass and the lead stay within 10 of the middle. Pairs go out by 25 to
  50 on opposite sides (hat and shaker, chord and arp), and one odd thing may go further. It must hold up in mono too, and a bass needs something over 200 Hz to be heard on a phone.
- **Use the clock.** 3/4 and 6/8 are three-bar Grounds (`bars` 3: four turns of twelve steps). A lane of 5, 7, 11 or 12 against sixteens needs one plain lane beside it to be heard turning. At BREAK a Phrase keeps its beats, so listen to an odd one there.
- **Pick the scale for a reason**, not MINOR because it is there: DORIAN for warmth with an edge, MIXOLYD for a porch, LYDIAN for wonder, PHRYGIAN and HARM MIN for threat, the pentatonics when a player should not be able to miss.
- **Take a way of playing few songs use**, and a preset outside PRISM first.

## A simple Starter, and a World's example

Every pack has at least one Starter that is a skeleton to build on. The steps above are for the full ones.

- **Three to six lanes play**, 10 to 30 hits a bar at rest, one idea and at most one World. The other lanes are open (`"hits": ""`): sound, root and level are there, and they wait for the player.
- The kick is on the one, the swing is light at most, and a lane or two leans 1 or 2; a machine beat may stay straight. Name in `plain` what the song shows, and the lane if it isn't plain to hear.
- It still grows with ENERGY and has a lift and a break: a hand card must change it like any other.
- **In a World's example the World's lane is the lead.** Give it a sound of its own range and let the rest nest under it. At its hits it is no more than about 5 dB under everything
  else together (A-weighted), and stands 6 dB clear in its own third of an octave on nine hits of ten. Night Owls is the model.

## A Phrase

People play it over anything, so it has to sound good alone.

- Two or four bars unless the point is a short loop. The last bar turns: a pickup, a `y` every second time, a `z` every fourth.
- The same offset at the same sixteenth in every bar (`micro`), then a tick or so of life. Leave a dance phrase on the line.
- Leads leave at least a third of their steps empty. Chord Phrases are rhythm alone: the lane's own chord moves.
- If its twin already exists, make it different or drop it.

## Chopped and played recordings

- **Keep the feel, turn down the slop.** Keep whole the offset a player repeats at the same step in every bar. Turn the rest of their timing down to about a fifth.
- **One clock.** Bass and guitar take the drummer's own offset at that step, never a random one of their own.
- **One drummer.** Layer a programmed drum only on steps where the played one is within about 5 ms of it. Never lay two loose breaks on each other, nor a melodic loop with drums in it over a break.
- **Cut on the hit**, about 3 ms before its attack, not on the grid line, and let the chop before it go at that moment. Cut a chord loop where its chords change.
- **Trim the silence** at the front of every recording first: some libraries open on 20 to 30 ms, which plays as lateness. A pack's sound can speak late too: ATTIC's Tambourine Flick
  is about 70 ms behind its step, its Tambourine Tap is not.
- **Leave gaps for each other.** Bass with the kick; chopped guitars answer where the riff rests.

## Check that it doesn't just repeat

- `python3 tools/card_kits.py alike S09` says how much each two bars are the same sound as the others, 0 to 1. Over 0.9 the check warns and passes. Songs that play well measure 0.3 to 0.8. It reads the first Ground's first eight bars,
  so `parts` and a `y` that comes back every eight bars are outside it. Put the number in the pull request.
- **It hears repeats, not feel.** The touch moves it by 0.07 at most, so don't tune a song to the number. A high one says steps 1 to 3 are missing.
- Listen to eight bars, then to the same bars with the break muted. If you could stop after two bars and have heard it all, go back to step 2.
- Play it beside one that works: Couples Only (S23) for space and a late bass, Blown Fuse (S24) for drive, Low Tide (S16) for a loop that never quite comes round.
