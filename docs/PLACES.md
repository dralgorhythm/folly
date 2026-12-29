# Folly's places

Nearly every picture on the instrument is somewhere on one shore. This page says where, what neighbours have in common, and what a scene must do before it goes in.
People and animals: `docs/PEOPLE.md`. What a page may cost: the `viewport-redesign` skill.

## The story, as far as a scene needs it

It is evening. Somebody across the water is knocking. Knock back.

- A **World** is a neighbour with one habit. A **Ground** is where you invite two of them.
- An **engine** is a thing a hand holds, strikes or lets go. An **effect** is what air, distance or an old thing does to a sound. A **lane** is a room in your own house. The **mix** is a small theatre.

The mood is cosy, never spooky: some last light stays, even at night. A picture has to be true of its control: a pretty one that says something false about the knob is wrong.

## One shore, many hours

The shore itself is at dusk or later. Every other place keeps the hour and season it has; daytime is late in the day: light low from one side, the sky in bands, long shadows.

| Neighbourhood | Places | What they share |
|---|---|---|
| The point | DELAY's water, the sampler's beach (SAMPLE, FILTER, LOOP, SLICE, MIX's FILTER), FINDS' beach, LAMP, CREASE a bay further on, CHORUS and COMB under that water; SCOPE's open water off it | the lighthouse, the sails, a low sun over the sea |
| Our side | the knock's jetty, HARMONY's boats moored along it after dark, HOME, SONG and the menu pages by night, the house of STEPS and NOTES, and the same house from the road at dusk with its wires (CABLES) | the jetty, the pines, the hills across |
| The quay and the town | BAD LINE's wharf, SWITCHYARD's depot, PAWNSHOP's window and, across the street, the bakery of LIVE and REC, STRING's rooftops, AMP's smithy, BOW's window, SHORTWAVE's attic room | wires and poles, steep roofs, the evening behind them |
| The village on the rise | RINGING, TRAFFIC, FINDS' village, LOOM, AFTERSHOCK's schoolroom, TOMBOLA's table, SINGER's chapel, and VOICE TUNE's hill seen from the water | the tower, cottages, the road |
| Its hall | MIX, EQ, COMP, PUMP | one pair of curtains |
| The farms behind | GRAIN, OWLS, PHASER, STUTTER, RESONATOR, CONSTELLATION, and CRUSH inside its cabin | hedges and field walls, the barn, low hills |
| The woods | FIREFLIES, DRUM, MODAL, FINDS' woods, the start picture; the lake of an empty place, out in the open | pines, still water, the old ruin |
| High up and far north | METAL, MOD, FINDS' high lake, PRISM and COLOUR, ICE | snow lit from one side, the same peaks |
| Down the fjord | ROOM, REVERB | one water in mist |
| Elsewhere | SANDPILE's desert, FM's tank | nothing: they are not made to belong |

## What is seen from more than one place

One painter is the model; the others draw the same thing at their own distance and hour. Change them together, in one pull request.

| Thing | How it looks | Model | Also in |
|---|---|---|---|
| The lighthouse | slim, white with two dark red bands, a gallery, a lit glass, a cap | `delay_lake.py` | `evening.py`, `beach.py`, `finds_beach.py`, `reverb_fjord.py`, `hill_town.py`; LAMP is its top room |
| A sailing boat | red hull, two sails; DELAY's sails take the lane's colour | `chorus_sea.py` | DELAY, LAMP, FINDS' beach, SCOPE (its flag has the lane's colour) |
| The village tower | tall and square, a dark pointed cap | `evening.py` | FINDS' village, `hill_town.py`; RINGING stands at its foot, by day |
| The cabin and its wind pump | logs, one lit window, the pump out in the field | CONSTELLATION's picture | CRUSH, from inside |
| The barn | red boards, a hatch under the roof | TRAFFIC's picture | OWLS, from inside |
| A field wall | low, dry stone, two sizes of block | `finds_village.py` | RESONATOR |
| The high peaks | snow on the side to the light, blue shade | `evening.py` | FINDS' high lake, MOD, PRISM, `hill_town.py` |

## Tying two places together

- **Make what is there agree; add nothing.** A tie is two places that draw the same tower, sail or hill the same way.
- **One tie a scene, at the back, and still.** It has to look right to somebody who never notices: no word, sign or hint explains it.
- **It is a place you could walk to, sail to or see from a window.** A boat drifts or sails by; it never sets out for the far shore or lands there, and nobody waves across water.
- **From afar the same thing is smaller and duller**, by the hour of the place it is seen from, and it still stands out from the sky behind it.

## Light

1. **One source and one hour**, named in the painter. It touches the figure, the frame and the ground, and all of that moves with the knob that sets it. A path of light has its lamp or its sun over it, and all shadows fall one way.
2. **Warm against cool.** Dusk or night has navy and plum, ink and lamps are warm. Things have three or four flat tones.
3. **Calm sky**, in level bands, with dither only where two meet. Light falls in flat steps with clean edges and a pale core; soft dots read as smoke.
4. **A lit window means somebody is home**, and it is still unless the sound lights it. A small house alone and lit across the water is the knock's and FINDS': give no other place a new one. No light blinks a rhythm that nothing is playing.
   Whole rows of windows that are the sound (ROOM, REVERB, BAD LINE, VOICE TUNE) light and go out with it.
5. **The panel has 5-6-5 bits.** Look at a dark colour after rounding: green is its strongest part only where the picture is painted green or teal. A coloured fill over a painted ground goes to mud.
6. **No new** suns going down over water, or lamps on a string (STUTTER has them).
7. **The lane's colour** marks what sounds, and has to show on all ten lanes. Try the lane nearest to the place's own colour first.

## Motion

1. **Everything moves by the sound or the hand.** Between hits something slow goes on, so that a lane with gaps never halts. With neither, only breath, wind, water, and one small act of one animal at a time.
2. **It comes to rest.** After STOP the place settles into its quiet picture in one or two seconds, neither frozen half way nor still lit. An effect that sleeps while its lane is quiet tells the page old values (its sweep, its levels):
   carry the motion on at the knob's pace, and when it wakes ease into the true place over about 200 ms.
3. **It goes by the clocks in `gfx/Moves.h`**, never by the last hit's age alone, or every hit starts it afresh. A light that a hit makes lasts about 250 ms.
4. **Whole things move whole**: a painted figure, not boxes that change shape. Two art pixels a picture at most for what moves by itself, on whole screen pixels; more is a leap, with a crouch and a landing, and a big rise takes 130 ms or more.
   Under a hand on a knob it may go faster, but it glides.
5. **No flashing.** Under a fifth of the scene may swing in brightness within five pictures when hits come as sixteenths. Aim to change under a tenth of the scene from one picture to the next.
6. **Feet stand on something**, and whoever goes somewhere faces that way.

## Knobs

Each knob moves one thing that you can name, seen at both ends of its travel, with the other knobs high, and with nothing playing. It shows in what a body or a thing does, never as a graph laid over the page.
A reading smaller than about 8 art pixels isn't seen.

## The page round it

Art rows 0 to 30 in the middle belong to the top knobs and the chain's label, and from row 148 to the bottom ones: sketch with them on.
On a work page (HOME, SONG, STEPS) empty, set, sounding and muted steps stay four different things against the lightest ground behind them.

## Before a scene goes in

1. **Film it** at the board's pace (`tests/build/film`): each knob alone from end to end, a busy bar of sixteenths, a slow lane, then ten seconds past STOP.
2. **Hold a still at true size** beside two neighbours from its row above.
3. **Try the lane colours** and the page in BREAK, which darkens it: judge brightness out of it.
4. **Count it**: its row in `docs/LEDGER.md` does not rise, no picture takes over 33 ms by estimate, and flash comes from CI. Paint costs no flash, so richness belongs in the backdrop.
