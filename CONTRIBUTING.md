# Adding to Folly

Worlds, engines, effects, Starters, cards, kits, presets and sample packs are open collections: each new one is a file and a row beside the others. You need a computer, not a Drumboy.

1. **Read how it works.** [ARCHITECTURE](docs/ARCHITECTURE.md) shows how it fits together. [CHANGING](docs/CHANGING.md) says how to build, what to edit for each kind of thing, and which test proves it.
2. **Add something that uses it.** An engine comes with its presets, a World with a Starter that plays it: [PRESET_STRATEGY](docs/PRESET_STRATEGY.md).
3. **Open a pull request** from a fork, as [WORKFLOW](docs/WORKFLOW.md) says. Say what only a board can prove, and someone with a board tries it.
   A new engine, World, preset or card carries a temporary number until then ([Numbers](docs/CHANGING.md#numbers)): ask for its lasting one in the pull request.

**You don't have to write C++.** Starters, kits, phrases and cards are data files: start with [SONGWRITING](docs/SONGWRITING.md). The places behind the sounds are painted by small Python scripts:
[PLACES](docs/PLACES.md), [PEOPLE](docs/PEOPLE.md) and [the painting tools](tools/art/README.md).

**For something large**, such as an engine, [open an issue](../../issues/new/choose) first, and say what a player could do with it.

**If you find a fault**, [open an issue](../../issues/new/choose): the form asks for the version, what you pressed and what happened.

## What we can take

- **Code** under GPL-3.0-or-later, the licence of the whole project. By opening a pull request you say that it is yours to give under that licence.
- **Samples** under CC0 or CC BY, with a source for every file. Not from commercial packs, records, other instruments' libraries or "free download"
  collections with no licence: we can't pass those on.
- **Names** that are nobody else's: no brands, artists or song titles.

`AGENTS.md` and `.claude/skills` are written for coding agents, and hold the rules people follow too.
