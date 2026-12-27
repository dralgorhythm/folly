#!/usr/bin/env python3
"""How much of everything Folly comes with, counted from what the card and the firmware are made of.

    tools/card_counts.py            print the counts
    tools/card_counts.py write      put them where the docs say them (SAID)
    tools/card_counts.py check      exit 1 where a doc says another number

Run `write` before a release (docs/RELEASE.md). It is no pull request's check: two that each add a sound would be right alone and wrong together.
"""
import glob
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# (file, the words round the numbers, what each number is).
SAID = (
    ("README.md", "{presets} presets, {samples} samples."),
    ("README.md", "| {cards} of them. Each"),
    ("README.md", "| {starters} Starters: unfinished"),
)


def load(path):
    with open(os.path.join(ROOT, path), encoding="utf-8") as fh:
        return json.load(fh)


def files(folder, end):
    return [f for _, _, names in os.walk(os.path.join(ROOT, folder)) for f in names if f.lower().endswith(end) and not f.startswith(".")]


def counts():
    deck = load("content/deck/cards.json")["cards"]
    starters = [c for c in deck if c["suit"] == "starter"]
    packs = [p for p in sorted(os.listdir(os.path.join(ROOT, "content/packs"))) if os.path.isdir(os.path.join(ROOT, "content/packs", p, "Sample"))]
    built_in, card = len(load("content/kits/factory.json")["kits"]), len(load("content/kits/card.json")["kits"])
    return {"presets": len(glob.glob(ROOT + "/content/*/*.PRS")), "samples": len(files("content/packs", ".wav")), "sample_packs": len(packs),
            "kits": built_in + card, "kits_built_in": built_in, "kits_card": card, "starters": len(starters), "starter_packs": len({c["pack"] for c in starters}),
            "cards": len(deck) - len(starters), "phrases": len(load("content/phrases/factory.json")["phrases"])}


def main(argv):
    what = argv[0] if argv else ""
    if what not in ("", "write", "check"):
        sys.exit(__doc__)
    have = counts()
    if not what:
        print("\n".join(f"{n:6d}  {k.replace('_', ' ')}" for k, n in have.items()))
        return 0
    wrong = 0
    for path, words in SAID:
        with open(os.path.join(ROOT, path), encoding="utf-8") as fh:
            text = fh.read()
        now = words.format(**have)
        said = re.search(re.sub(r"\\\{\w+?\\\}", r"\\w+", re.escape(words)), text)
        if said and said[0] == now:
            continue
        if said and what == "write":
            with open(os.path.join(ROOT, path), "w", encoding="utf-8") as fh:
                fh.write(text.replace(said[0], now))
            print(f"{path}: {now}")
            continue
        wrong += 1
        print(f"FAIL {path}: " + (f"says {said[0]!r}, and it is {now!r}: tools/card_counts.py write" if said else f"has no line like {now!r}: change SAID in tools/card_counts.py"))
    if not wrong:
        print(f"card_counts: the {len(SAID)} numbers in the docs are what there is")
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
