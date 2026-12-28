"""Which numbers are whose, for the lists a song stores a number of (docs/CHANGING.md, "Numbers").

A build that is not main's (a fork, a branch that waits for its numbers) takes a number from a kept range, which main
never gives out, so a song from one build never names another build's thing. for_main() says when a tree is headed for
main. Imported by the checks that hold this: tests/core/check_ids.py, tools/engine_presets.py, tools/deck.py.
"""
import json
import os

UNITS_MAIN = (1, 999)  # core/Id.h and core/PictureId.h
UNITS_KEPT = (20000, 20999)    # the same two lists, in a build that is not main's
# gfx/Cast.h kCast: a cast sheet's file number is its unit's id + CAST, so the CAST numbers above each range are never a
# unit's
CAST = 1000
PRESETS_KEPT = (32600, 32767)  # the end of the factory's second range (app/PresetFile.h)
# content/deck/cards.json, after main's 1..N; app/Cards.h kMintBase (16384) and up are cards the player made
CARDS_KEPT = (10000, 10999)


def within(v, r):
    return r[0] <= v <= r[1]


def for_main(env=os.environ):
    """Whether this run decides what goes to main: a CI run whose event says the repository is not a fork."""
    if not env.get("GITHUB_ACTIONS"):
        return False
    try:
        with open(env.get("GITHUB_EVENT_PATH", "")) as f:
            return json.load(f).get("repository", {}).get("fork") is False
    except (OSError, ValueError, AttributeError):
        return False
