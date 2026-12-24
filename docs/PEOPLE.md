# Folly's people

How a person is drawn, so that whoever we meet belongs to the same shore as Fern, Milo and Tiny. The painter is `tools/art/people.py`, the
animals' is `tools/art/pets.py`; a new person starts from these, never from a scene's own shapes.

## Who there is

Like the animals, each is known by three marks, which stay when the light, the size and the pose change, and by one habit, which shows in every movement.

| | Marks | Habit | Where | Seen |
|---|---|---|---|---|
| **You** | a mop of dark hair with one lock lying back, a mustard jumper, a teal scarf (Fern's harness is the same teal) | curious, never quite still: up on your toes, heels dug in, a hand on Fern | the knock page, the beach, the boat | from behind or turned away: an ear, a cheek, a nose at most, never an eye or a mouth |
| **The smith** | a red beard down the chest, a cap in the lane's colour, a leather apron over a round belly | a gentle giant who minds his work: shuts his eyes at each blow, then rests the hammer on his shoulder | AMP | in profile, with a face |
| **The cellist** | a low grey bun, a teal jumper, a plum skirt | upright and quite lost in it: leans with the bow | BOW | in profile, with a face |

Where Fern goes with a person, that person is you. A neighbour stays in their own place. Most places need nobody: one person or one animal leads, and a new
neighbour needs a place that can't do without one, three marks nobody else has and a habit of their own.

## How they are built

1. **A big head.** Crown to seat is 3 to 3.3 heads, standing is under 4 (crown to chin, without hat, tuft or beard). A grown-up's real proportions, 7 heads, read as a
   stranger beside the animals.
2. **One soft body.** The trunk is one rounded shape in one garment, with one accent. No waist, no folds, no seams.
3. **Two arms, each from its own shoulder.** The far one leaves the far shoulder and is drawn before the body, in shade; the near one is drawn after it.
   Both bones of an arm are the same length and keep it from pose to pose; an arm that points at you may have one shorter length of its own, held for
   the whole movement. `reach()` finds the elbow and refuses a hand that is too far off.
4. **Each hand has one job**, and you can tell which from the outline alone. Where one hand can do it, the other rests or holds.
   A hand is a mitten, a little wider than the wrist.
5. **Nothing passes before the face.** The arm that swings high is the far one.
6. **The head is set pixel by pixel**: one dark eye, a nose that breaks the outline, a warm cheek. No mouth, no outline round the eye.
7. **Three tones and one light.** Shade lies along the side away from the light, a one-pixel edge in the light's own colour along the side to it.
   No black outline. The clothes must stand out from what is behind them, and so must a raised hand.

## Small and large

A person is worked out once, in large pixels from the feet, and drawn at two sizes: **large**, about 80 art pixels standing, where they work near by, and **small**, half
of that, beside Fern. The small one is the same person with less said: the marks and the outline stay; strands, fringe, seams and the fold of an ear go
(`Folk.big`), and the face is set again pixel by pixel rather than shrunk. A mark that can't be told at the small size isn't a mark.

## How they move

- **The whole body carries it.** A blow starts in the back, a pull leans the hips, a knock drops the shoulders. The feet, and a hand that holds something, stay where they are.
- **Quick there, slow back.** A blow is one falling picture and then held for two; the way back starts fast and slows toward the top. No movement is a jump between two poses: a pose
  is worked out from a number, so paint as many between as the sheet has room for, and let the scene ease that number, not count pictures.
- **Follow-through.** What hangs comes late: the beard flies on as he stops, the scarf's tail trails the turn.
- **An interrupted movement goes on from where it is.** A quick next hit finds the hammer half way up, so on fast hits he taps.
- **Waiting is alive.** They breathe, a pixel and slowly, and after a while do one small thing of their own. By the time sounded, never by the hits.

## Before anyone is shown

- Every pose side by side: count two arms, follow each to its shoulder, find both hands.
- Fill the figure with one colour: is it still clear who it is and what they do?
- Beside Fern and one other person at true size, then in the page at every end of its knobs.
- As a film, a whole movement picture by picture.
