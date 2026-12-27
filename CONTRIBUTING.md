# Adding to Folly

Folly is meant to grow. Worlds, effects, Starters, cards, engines, kits, presets and sample packs are open collections: each new one is a file and a row beside the
others, and nothing already there has to change for it.

1. **See how it fits together** in `docs/ARCHITECTURE.md`, then **find your row in `docs/CHANGING.md`**: what to edit for each kind of thing, which test proves it, and how to build.
   You need a computer, not a Drumboy.
2. **Bring what shows it off.** An engine comes with its presets, a World with a Starter that plays it. `docs/PRESET_STRATEGY.md` has the list.
3. **Open a pull request** as `docs/WORKFLOW.md` says. Until then your unit, picture or preset has a number from the range kept for builds that are not main's
   (`docs/CHANGING.md`, "Numbers"); ask for its lasting number in the pull request. Say what only a board can prove, and someone with a board tries it.

You don't have to write C++. Starters, kits, phrases and cards are data files (`docs/SONGWRITING.md` first). The places behind the sounds are painted by small Python scripts:
`docs/PLACES.md`, `docs/PEOPLE.md` and `tools/art/README.md`.

**Found a fault?** Open an issue: the form asks for the version, what you pressed and what happened.

For something large, such as an engine, open an issue first and say what a player could do with it that they can't today.

## What we can take

- **Code** under GPL-3.0-or-later, the licence of the whole project. By opening a pull request you say that it is yours to give under that licence.
- **Samples** under CC0 or CC BY, with a source for every file. Not from commercial packs, records, other instruments' libraries or "free download"
  collections with no licence: we can't pass those on.
- **Names** that are nobody else's: no brands, artists or song titles.

`AGENTS.md` and `.claude/skills` are written for coding agents, and hold the rules people follow too.
