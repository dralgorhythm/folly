# Folly's people

How a person is drawn, so that all of them belong to one shore. The painter is `tools/art/people.py`, the animals' is `tools/art/pets.py`; a new person starts from these, never from a scene's own shapes.

## Who there is

Each has an outline nobody else has, that you can tell filled in with one colour, and one habit that shows in every movement.

| | Outline | Marks | Habit | Where |
|---|---|---|---|---|
| **You** | a drop: all coat, short legs, a mop on top | dark mop, mustard coat, teal scarf (Fern's harness is the same teal) | curious, never quite still: up on your toes, heels dug in, a hand on Fern | the knock page, the beach, the boat, the wireless |
| **The smith** | a boulder with two great arms | a kerchief in the lane's colour, dark curls, blue sleeves, a dark apron, big pale mitts | minds her work: shuts her eyes at each blow, then rests the hammer on her shoulder | AMP |
| **The cellist** | a long bend | a silver cloud of hair, a teal jumper, a plum skirt | lost in it: eyes shut, leaning with the bow | BOW |
| **The keeper** | a post | a long green coat, a white beard like a wave, a lantern held out | patient: about once in eight seconds a hit has the lantern go up, be held, and come down; with nothing played it hangs low | DELAY |
| **The postie** | a ball on two boots | a red coat, a blue cap, straw hair, a bag as large as the coat | always on the round: walks the treble's path to the tower and home, and waves at either end (`tools/art/world_pets.py`) | RINGING |
| **The shopkeeper** | a round head between two wide sleeves, elbows out on a counter | silver hair and moustache, a green eyeshade, white sleeves, a red waistcoat | all ears: a hand goes up to one when you play; straightens to buy, leans out as the term runs out | PAWNSHOP (`tools/art/pawnshop.py`) |
| **The baker** | a mushroom: a wide soft cap over a small face | cream cap and apron, a dull rose shirt | eyes on the bag of icing; pushes it off again at the bar line, shuts their eyes when it comes in too loud | LIVE, REC (`tools/art/bakery.py`) |

You are seen from behind or turned away: a cheek and a nose at most, never an eye or a mouth. Where Fern, the dog, goes with a person, that person is you. A neighbour stays in their own place, and most places need nobody: one person or one animal leads.

## How they are drawn

A person is a few round shapes in space, seen three-quarters on and lit by one lamp; `people.view()` works out what is seen of them, with its shadows. Nobody is drawn from the side out of flat strips.

1. **One soft body in one garment**, three to four heads tall. No seams, folds or outlines.
2. **One lamp**, where the scene has it, for all of them.
3. **Four flat tones of each stuff**: deep, shade, plain, lit. Shadows go toward plum, lights toward the lamp's colour. A patch under four pixels goes with what is round it.
4. **Elbows hang** down, out and a little back from the line between shoulder and hand. `elbow()` finds them and refuses a hand that is too far off.
5. **The face is the only part set by hand**: low on the head, wide apart. An eye is one soft upright stroke in dark brown, or an arc when it is shut or glad; never round, never with a glint, or they stare.
6. **Nothing passes before the face** but a pipe at the lips. The arm that swings is the far one. An arm on the far side of a thing goes behind it, and only the hand is drawn again on top.

The animals stand in the same light (`pets.py`). Charlie, SANDPILE's leopard gecko, and Snake, the ball python over AMP's fire, have painters of their own, `gecko.py` and `ball_python.py`; each lives in that one place.
The birds that sit still are real ones of northern Minnesota, small and at the side, a few kinds in a flock: `birds.py` has who is where, how big and in whose light. A bird in the air flies (`gfx/Flights.h`), and those at RESONATOR's feeder come and go.
The other wild animals are Minnesota's too, one kind to a place, still or in the page's cast: `animals.py`.

## Small and large

A person is made once and drawn at two sizes: **large** (`u=1`), about 85 art pixels, where they work near by, and **small** (`u=.5`), beside Fern.
A sheet of twelve colours rarely has all four tones of everything: `own()` takes the nearest, and a scene says which where the nearest is wrong.

**The page decides scale, hour and colours**, not the model sheet. Near by, or by lamplight, use the sculpted figure, lit by that page's lamp. A small village by day takes one set by hand, as the postie is: a sculpted figure there is too large and lit for dusk.

## How they move

- **Give them a job the music does, at their own pace.** The keeper answers a hit now and then (`Moves::slow`), never each one.
- **The whole body carries it.** The feet, and a hand that holds something, stay where they are.
- **Quick there, slow back.** A blow is one falling picture and then held for two; the way back starts fast and slows toward the top. A pose is worked out from a number: paint as many between as the sheet has room for, and let the scene ease that number, not count pictures.
- **An interrupted movement goes on from where it is.** A quick next hit finds the hammer half way up, so on fast hits she taps.
- **An arm that follows something live** (a bow, a string, a pipe) is drawn live by the painter's own rule: the shoulder fixed to the trunk, the elbow found from the hand, the same lamp and tones (`gfx/scenes/NextDoor.cpp`).
- **Waiting is alive.** They breathe, a pixel and slowly, by the time sounded, never by the hits.

## Before anyone is shown

- Every pose side by side: count two arms, follow each to its shoulder, find both hands.
- Filled with one colour: is it still clear who it is and what they do?
- Beside Fern and one other person at true size, then in the page at every end of its knobs.
- As a film, a whole movement picture by picture.
