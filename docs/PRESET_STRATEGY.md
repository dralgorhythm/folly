# Preset strategy: every feature ships with sounds that show it

A player meets a feature through a sound that uses it. A knob no preset moves, or a world no Starter plays, is a feature nobody finds. So a new engine,
effect, world, card or other key feature is done when its set is on the card. Bring the set in the same pull request. When it has to come in the next
one, add the feature's line to `content/data/owed_sets.txt` and say why in the pull request, and let that next one take the line off.

`tools/feature_sets.py` checks that each example exists, wherever it ships: a preset, a kit, a Starter, the demo. `content/data/owed_sets.txt` lists what
today's features still owe. The tool can't see a way of playing (takes, lean, morph, listening), so those are checked in review. Whether an example
is any good is decided by listening.

## What a set holds

| New | Its set | What the set has to make obvious |
|---|---|---|
| **Engine** | As many presets as it has different things to say (24 to 32 is a guide) over at least four roles; every list choice and every knob used by at least one; one kit built on it | What it does that no other engine here does. At least a third of the presets could not be made on another engine |
| **Engine knob or mode** | Two presets that would lose their character without it | Turn the knob back to its default and the sound falls apart |
| **Effect or effect model** | At least three sounds in the card's kits that hold it, in one kit or spread over several, each on a lane its song plays | You hear the effect in the first bar, and it is part of the music |
| **World** | Four world presets; a Starter or the demo that plays the world; one kit voiced for its channels | Four different grooves, not one groove at four speeds |
| **Card** | A place in the hand of a Starter where its change is heard at once | What the line on the card promises |
| **Way of playing or sequencing** (listening, slices, takes, lean, morph) | One Starter or demo Ground that uses it from bar one, and two kits or phrases that set it up | That it can be touched and does something |
| **Sample pack** | One kit that plays it; a role, level and, if it has a note, a root for every file | What the engines cannot do: rooms, hands, breath, objects |

A Starter Pack is wider than a set. It gathers examples that belong together, from a song down to single sounds, so there are few of them. Every Starter has a break, a build and a peak:
each ENERGY level plays more than the one under it (`when` in its brief; `tests/play/test_starters.cpp` counts).
How a Starter, a kit or a phrase should be played, so it does not sound like a machine: `docs/SONGWRITING.md`, before you write one.

## What one preset has to do

1. **Show one thing.** Its `about` says which, in a few words. If you cannot say it, cut the preset.
2. **Do a job in a song.** It has a role, sits at that role's loudness, and plays in its register.
3. **Move well.** A resting state and a full state, and every knob on its first face useful from end to end.
4. **Differ from its neighbours.** Closer than its nearest neighbour is close enough to replace that neighbour, not to join it.
5. **Keep the promise in its name.** No brands, artists or song names.

More is not the aim. When two sounds do one job, listen and keep one. An id is never reused: songs store it.

## What the whole library has to cover

Every role has at least 24 sounds from at least three engines or sources, spread from dark to bright and short to long (`tools/sound_places.py`).
Each is in tune with the others at the same key, near the octave its role plays, and has its weight where its role does (`tools/sound_notes.py`; what is meant otherwise: `content/data/note_waivers.json`).
No engine makes more than 40% of them.

The library leans toward old, organic, awkward beats, smooth haunting melodies and glitchy dance music, and those get the deepest choice. A player
arriving from somewhere else should still find one kit and the main parts for each of these: house and garage, techno, electro, hip-hop and lo-fi,
trap, drum and bass, dub, ambient, synth-pop, and hand percussion.

## Order of work

1. Write the `about` lines first: the thing each preset shows, its role, and how it differs from what is there.
2. Build it, with `tests/build` fresh. `docs/PRESETS_AND_WAVETABLES.md` says where each kind lives and which tool makes it.
3. Hear its note: `sound_notes.py check`. Place it, then level it: `sound_places.py gen` (its place, and how loud it runs into DRIVE, which a driven sound's level needs), then `engine_presets.py trim` and `gen`, `card_levels.py gen`, `card_kits.py trim`; a kit in the firmware: `engine_presets.py kits loud`, then `starters.py gen`.
4. Run `feature_sets.py check`, then `feature_sets.py pay` if it says something is paid. `list` names the world presets no Starter plays: look there first
   when a Starter needs a world.
5. Render a short reel that says what plays when, and give it to someone with ears before calling the set finished.
