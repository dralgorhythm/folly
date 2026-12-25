# Folly's people

How a person is drawn, so that whoever we meet belongs to the same shore as Fern, Milo and Tiny. The painter is `tools/art/people.py`, the
animals' is `tools/art/pets.py`; a new person starts from these, never from a scene's own shapes.

## Who there is

Each has an outline nobody else has, that you can tell filled in with one colour, and one habit that shows in every movement.

| | Outline | Marks | Habit | Where |
|---|---|---|---|---|
| **You** | a drop: all coat, short legs, a mop on top | dark mop, mustard coat, teal scarf (Fern's harness is the same teal) | curious, never quite still: up on your toes, heels dug in, a hand on Fern | the knock page, the beach, the boat |
| **The smith** | a boulder with two great arms | a kerchief in the lane's colour, dark curls, blue sleeves, a dark apron, big pale mitts | minds her work: shuts her eyes at each blow, then rests the hammer on her shoulder | AMP |
| **The cellist** | a long bend | a silver cloud of hair, a teal jumper, a plum skirt | lost in it: eyes shut, leaning with the bow | BOW |
| **The keeper** | a post | a long green coat, a white beard like a wave, a lantern held out | patient: the coat hangs still, about once in eight seconds a hit has the lantern go up, be held, and come down; with nothing played it hangs low | DELAY |
| **The postie** | a ball on two boots | a red coat, a blue cap, straw hair, a bag as large as the coat | always on the round: walks the treble's path to the tower and home, and waves at either end. In the village by hand, as tall as a cottage's wall and in its colours (`tools/art/world_pets.py`) | RINGING |

You are seen from behind or turned away: a cheek and a nose at most, never an eye or a mouth. Where Fern goes with a person, that person is you. A
neighbour stays in their own place, and most places need nobody: one person or one animal leads.

## How they are drawn

A person is a few round shapes in space, seen three-quarters on and lit by one lamp; `people.view()` works out what is seen of them, with its shadows. Nobody is drawn
from the side out of flat strips: that is how the first ones looked, each part with a shade and an edge of its own, and an elbow wherever the paper had room.

1. **One soft body in one garment**, a big head on it: three to four heads tall. No seams, no folds, no outline round anything.
2. **One lamp**, where the scene has it, for all of them. An arm throws its shadow on the coat, a brim on the brow.
3. **Four flat tones of each stuff**: deep, shade, plain, lit. Shadows go toward plum, lights toward the lamp's colour. A patch under four pixels goes with what is round it.
4. **Elbows hang** down, out and a little back from the line between shoulder and hand. `elbow()` finds them and refuses a hand that is too far off.
5. **The face is the only part set by hand**: low on the head, wide apart. An eye is one soft upright stroke in dark brown, or an arc when it is shut or glad; never round, never with a
   glint, or they stare. A cheek may be warm, a smith's isn't.
6. **Nothing passes before the face** but a pipe at the lips. The arm that swings is the far one. An arm on the far side of a thing goes behind it, and only the hand is
   drawn again on top: the cellist's left on the neck.

The animals stand in the same light (`pets.py`): shade on the side away from the lamp, under the belly and under the head, one lit side, their marks as they were. SANDPILE's
lizard has a painter of its own, `lizard.py`.

## Small and large

A person is made once and drawn at two sizes: **large** (`u=1`), about 85 art pixels, where they work near by, and **small** (`u=.5`), beside Fern. The small one is the same
person: only the face has fewer pixels, given beside the large ones. A sheet of twelve colours rarely has all four tones of everything: `own()` takes the nearest, and a scene
says which where the nearest is wrong.

**The page decides scale, hour and colours**, not the model sheet. Near by, or by lamplight, use the sculpted figure, lit by that page's lamp. A small village by day
takes one set by hand, as the postie is: a sculpted figure there looked too large, lit for dusk and the wrong red.

## How they move

- **Give them a job the music does, at their own pace.** The postie walks the treble's path. The keeper is old, so he answers a hit now and then (`Moves::slow`), never each one.
- **The whole body carries it.** A blow starts in the back, a pull leans the hips, a knock drops the shoulders. The feet, and a hand that holds something, stay where they are.
- **Quick there, slow back.** A blow is one falling picture and then held for two; the way back starts fast and slows toward the top. No movement is a jump between two poses: a pose
  is worked out from a number, so paint as many between as the sheet has room for, and let the scene ease that number, not count pictures.
- **An interrupted movement goes on from where it is.** A quick next hit finds the hammer half way up, so on fast hits she taps.
- **An arm that follows something live** (a bow, a string, a pipe) is drawn live by the painter's own rule: the shoulder fixed to the trunk, the elbow found
  from the hand, the same lamp and tones (`gfx/scenes/NextDoor.cpp`). Painted poses are for people who hold still, step, or swing through a set way of
  their own, like the smith.
- **Waiting is alive.** They breathe, a pixel and slowly, and after a while do one small thing of their own. By the time sounded, never by the hits.

## Before anyone is shown

- Every pose side by side: count two arms, follow each to its shoulder, find both hands.
- Fill the figure with one colour: is it still clear who it is and what they do?
- Beside Fern and one other person at true size, then in the page at every end of its knobs.
- As a film, a whole movement picture by picture.
