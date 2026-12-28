# How we audit

For whoever briefs a reviewer or writes a review. An audit finds what is wrong now, and what would have stopped it.

- **Gate review:** a pull request loosens a budget, moves a golden or changes a gate. One message with every finding.
- **Milestone close:** the checklist at the end of this page.
- **Release review:** one fresh reviewer and one report for each area below.

## The reviewer

1. **Fresh.** They built none of it. The brief gives the commit, the area and this page, and links no earlier audit.
2. **Cold first.** They use the thing and write down their view, and only then open earlier audits: what was missed, what was wrong, whether the fixes
   work. The report says what they had already seen.
3. **Report only, on one pinned commit.** No code changes.

## What counts as a finding

- **Reproduced:** the steps, the commit, what was expected and what happened. Judge what is heard, drawn or saved, not whether a label matches its own
  table, and use a song someone would really have.
- **Tried against:** the reviewer looked for the reason it is fine.
- **Placed:** file and line, root cause, the smallest fix, and how strong the proof is: **board**, **host** or **code** (reading only).
- **Ranked by the promise it breaks,** in this order: it never loses your work; it never glitches or freezes; a stranger can make something good; we
  can keep changing it cheaply.

One cause is one finding, however many symptoms it has. About 15 findings; smaller things go in an appendix.

**Look here first:** a control that stores its value and changes nothing; a part tested only against its own table or in the default song; a rule that
lives only in a comment; the second time, the hundredth time, and the moment right after a failure.

## The five areas

- **Structure:** can the next feature land without editing files it has no business in?
- **Performance and reliability:** does it ever drop audio, freeze or lose data, at the worst moment? Board numbers, or say it is an estimate.
- **Design:** is the whole worth playing, and does each feature reach the player?
- **Ergonomics:** can someone do the job from the panel and screen alone? Real tasks through the real UI, with presses counted.
- **Audio system:** does the signal path make sense, sound good and answer the hand? Levels, spectra and renders in the board's voice.

A feature is scored 0 to 3 for musicality, for play and fun, and for building and repeating a song, each with a reason: 0 works against it, 1 is usable
with care, 2 helps, 3 is why you'd choose it. What needs an ear is the
owner's.

## The report

The verdict, the findings in rank order, what couldn't be broken, what couldn't be judged, and Prevention. A probe lives beside the report, never in
the repo, and runs on a clean checkout with one command.

**Prevention:** for each root cause, the first of these that would have stopped the whole kind: remove it, or make it one shared thing; make the wrong
version fail to compile; widen a test or lint we already run; a new test; a line in the agent docs, only when no machine can check it; a new CI job.
Say what it costs and what it replaces: it adds nothing to CI time or tokens unless the finding is under the first two promises.
A check with nothing to replace is a proposal. Measure pull request time and runner minutes before and after a new check: if either gets worse, it comes out.

Each finding that still stands on `main` becomes an issue, and its fix lands with the check that would have caught it. The rejected stay in the report,
with the reason.

## Choices that are the owner's

Made by ear or eye. A change to one is a question, not a refactor: PRINT replaces a lane's steps and doesn't merge; COLOUR has the same eight knobs on every lane; the right light
bar is the bar's clock, not a second meter; the arrows go round the pages of one key and never leave it; CHORUS is a choice for a send, not a third send; changing an effect's model
drops the old tail; a card has a playful line over a dry line that says what it does; how-to lives in the key map, and messages on the screen only say what happened; the left hand's KNOBS key is for knobs
and the right hand's nine dots for keys, meaning everybody on every page; PUNCH is one knob over the whole mix; the names players see (Starters, Dares, Moves, the Worlds, EXCITE, BODY, COLOUR).

## Milestone close

- Does the reason for every changed golden and looser budget hold up?
- Any second home for a fact, bypassed registry or bent contract? Any fork between board and browser?
- How did cost and memory move over all of it, not per pull request? Did it move a feel test?
- Which board checks are open, and what shipped on host or code proof only?
- What was built twice? Which rule was learned that the docs don't say?

A gate that can be passed while breaking its goal is fixed first, and merges it was meant to judge wait for it.
