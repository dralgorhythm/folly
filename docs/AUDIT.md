# How we audit

One page, for whoever briefs a reviewer, writes a review or reads one. An audit does two jobs: it finds what is wrong
now, and it makes the next build better, faster and cheaper. A report that only does the first is half finished.

## Which audit

| Kind | When | Who | Output |
|---|---|---|---|
| **Gate review** | A PR loosens a budget, moves a golden or changes a gate | Audit | One message with every finding |
| **Milestone close** | A milestone's issues are done | Audit | The checklist at the end of this page |
| **Release review** | Before a release push | One fresh reviewer per area below | A report each; every finding that stands becomes an issue |

Nobody audits their own work. Architecture reviews audit's changes to gates and agent docs, this page included.

## The reviewer

1. **Fresh.** They built none of it. The brief gives the commit, the area and this page, and does not link earlier audits.
2. **Cold first.** They use the thing and write down their view before opening earlier audits, plans or project memory. The report
   says what they had already seen. Afterwards they compare: what the last audit missed, what it got wrong, whether its fixes work.
3. **Report only, on one pinned commit.** No code changes. Leave what belongs to another area to that reviewer.

## What counts as a finding

- **Reproduced:** the steps or command, the commit, what was expected and what happened. Judge the outcome (what is heard, drawn or
  saved), not whether a label matches its own table, and use a song someone would really have, not the default one.
- **Tried against:** the reviewer looked for the reason it is fine. Suspicions that failed go under "What I tried and couldn't break".
- **Placed:** file and line, root cause, and the smallest fix. Say how strong the proof is: **board**, **host** or **code** (reading only).
- **Ranked by the promise it breaks,** in this order: it never loses your work; it never glitches or freezes; a stranger can make
  something good; we can keep changing it cheaply. Which milestone fixes it is the integrator's call.

**Look here first.** These four hid most of what the 2026-12-21 reviews found: a control that stores its value and changes nothing; a
part tested against its own table, or only in the default song; a rule that lives in a comment ("taken once at boot"); the second time,
the hundredth time, and the moment right after a failure.

One cause is one finding, however many symptoms it has. About 15 findings; smaller things go in an appendix.

## The five areas

| Area | The question | Bring |
|---|---|---|
| **Structure** | Can the next planned feature land without editing files it has no business in? | The files that change would touch; copies of one fact or one pattern; contracts bent |
| **Performance and reliability** | Does it ever drop audio, freeze or lose data, at the worst moment? | Worst case, not average; board numbers, or say it is an estimate |
| **Design** | Is the whole worth playing, and does each feature reach the player? | The score below; features built with no way to reach them |
| **Ergonomics** | Can someone do the job from the panel and screen alone? | Real tasks driven through the real UI, with presses counted; tasks for a human test |
| **Audio system** | Does the signal path make sense, sound good and answer the hand? | The path as built; levels, spectra and renders from the board's voice; what each control does to them |

**Score** (design, and any area that judges a feature), 0 to 3 for each, with a reason:

| | Musicality | Play and fun | Song building and repeatability |
|---|---|---|---|
| **0** | Works against the music | Nothing to do | Can't be kept |
| **1** | Usable with care | Works, but is hidden or empty | Kept, but goes nowhere |
| **2** | Helps | Rewards a first touch | Can be saved and played again the same |
| **3** | You'd choose it for the sound or feel | You keep playing with it | Builds into a longer piece |

Then answer in one line: are the three in balance, and which is weakest? Scores are judgement; what needs an ear is the owner's.

## Prevention: every report ends with it

For each root cause, name the strongest thing that would have stopped the whole kind. Take the first that works:

1. Remove it, or make it one shared thing. 2. Make the wrong version fail to compile. 3. Widen a test or lint we already run,
which includes a new case in an existing test binary. 4. A new test binary. 5. A line in the agent docs or PR template, only when no
machine can check it: it enforces nothing and costs tokens in every session. 6. A new CI job or commit hook is the last resort.

Give each: **what it stops, what else it improves, its cost (measured: seconds of CI, tokens per session, effort), and what it replaces.**
**The section costs zero or less in each of CI time and tokens.** Only a check that caught nothing in the last two release reviews may be
named as replaced, so nobody pays with another area's live gate. A finding under the first two promises may add cost if it says so.
An item with nothing to replace is a proposal. If nothing would have caught a finding, say that too.

## The report

Verdict first, then findings in rank order, what couldn't be broken, what couldn't be judged, and Prevention. About 2,500 words. Any
probe lives beside the report, never in the repo, and runs against a clean checkout with one command. No paths from one container.

## Afterwards

- The integrator merges reports by cause, re-checks each finding on today's `main`, and opens an issue for each that stands (`docs/WORKFLOW.md`).
  Rejected findings stay in the report, with the reason.
- Each fix lands with the check that would have caught it, usually the reviewer's own reproduction, turned into a case in a test we run.
- Reviewers working apart ask for the same check in different words (five asks were one test in the first round). Audit merges the
  Prevention sections by cause, ranks them by kinds of problem stopped for their cost, and builds them in small PRs.
  It reports PR time, runner-minutes per merged PR and pushes per PR before and after. If one gets worse, the change comes out.

## Milestone close

On everything it merged: does every changed golden's and looser budget's reason, in its pull request, hold up? Any second home for a fact, bypassed registry or bent
contract? Any fork between board and browser? How did cost and memory move over all of it, not per PR? Did it move a feel
test? Did every fix land with the check that would have caught it? Which board rows are open, and what shipped on host or code proof
only? What was built twice, or redone after a hot-file collision? What did CI and tokens cost, and which check cost more than it
caught? Which rule did a stream learn that the docs don't say?

A gate that can be passed while breaking its goal goes to the integrator, who rules on it first. Its fix is next in line, and
only merges the broken gate was meant to judge wait for it.
