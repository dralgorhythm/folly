# Adding to Folly

Folly is meant to grow. Worlds, effects, Starters, cards, engines, kits, presets and sample packs are open collections: each new one is a file and a row beside the
others, and nothing already there has to change for it.

1. **See how it fits together** in `docs/ARCHITECTURE.md`, then **find your row in `docs/CHANGING.md`.** It says what to edit for each kind of thing, which test proves it, and how long the first build takes.
   You need a computer, not a Drumboy: the same code runs in the tests, in a browser and on the board.
2. **Bring what shows it off.** An engine comes with its presets, a World with a Starter that plays it. `docs/PRESET_STRATEGY.md` has the list.
3. **Open a pull request.** `docs/WORKFLOW.md` says how. Until then your unit, picture or preset has a number from the range kept for work that is not ours
   (`docs/CHANGING.md`, "Numbers"); ask for its lasting number in the pull request. A maintainer answers there, listens, and merges. Work that only a board can prove says so, and
   someone with a board tries it.

You don't have to write C++. Starters, kits, phrases and cards are data files (`docs/SONGWRITING.md` first). The places behind the sounds are painted by small Python scripts: `docs/PLACES.md`
says what they have in common, `docs/PEOPLE.md` how a person is drawn, `tools/art/README.md` how a picture gets in.

**Found a fault?** Open an issue with the version (it is in the name of the `.bin` you installed), which board it is if you know, what you pressed and what happened. The form asks for each. If the Drumboy restarted by itself, add `MY FOLLY/CRASH.TXT` from its card.

For something large, such as an engine, open an issue first and say what a player could do with it that they can't today.

## What we can take

- **Code** under GPL-3.0-or-later, the licence of the whole project. By opening a pull request you say that it is yours to give under that licence.
- **Samples** under CC0 or CC BY, with a source for every file. Not from commercial packs, records, other instruments' libraries or "free download"
  collections with no licence: we can't pass those on. `tools/sample_pack.py` keeps the credits and refuses what it can.
- **Names** that are nobody else's: no brands, artists or song titles.

## Reading what is here

Much of Folly is written with coding agents, and `AGENTS.md` and `.claude/skills` are written for them. They are good reading for people too. Where a page names a
thread, a deputy or the integrator, that is the maintainers' own way of sharing work. You don't need it to build, test or change anything.
