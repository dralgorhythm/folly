"""Which numbers are whose, for the lists a song stores a number of (docs/CHANGING.md, "Numbers", is this for people).

A build that is not main's (a fork, a branch that still waits for its numbers) takes a number from a kept range, so it can never be one
main gives out later and a song from one build never names another build's thing. Main never holds a kept number: for_main() says when a
tree is headed there. The checks that hold this import it: tests/core/check_ids.py (units and pictures), tools/engine_presets.py (presets).
Cards and Starters have no kept numbers yet: the deck is looked up by position (app/Deck.cpp). 10000..10999 are theirs once it is not
(under app/Cards.h kMintBase, from which a number is a card the player made)."""
import json
import os

UNITS_MAIN = (1, 999)          # core/Id.h and core/PictureId.h: given out by whoever keeps the merge order
UNITS_KEPT = (20000, 20999)    # the same two lists, in a build that is not main's
CAST = 1000                    # gfx/Cast.h kCast: a unit's cast sheet is the picture file numbered its id + CAST, so the CAST numbers above each range are never a unit's
PRESETS_KEPT = (32600, 32767)  # the end of the factory's second range (app/PresetFile.h, docs/PRESETS_AND_WAVETABLES.md)


def within(v, r):
    return r[0] <= v <= r[1]


def for_main(env=os.environ):
    """Whether this run decides what goes to main: a CI run in the repository main lives in. GitHub's event says whether a repository is a
    fork; a run on somebody's own machine, a fork's CI, and a run whose event does not say are not for main."""
    if not env.get("GITHUB_ACTIONS"):
        return False
    try:
        with open(env.get("GITHUB_EVENT_PATH", "")) as f:
            return json.load(f).get("repository", {}).get("fork") is False
    except (OSError, ValueError, AttributeError):
        return False
