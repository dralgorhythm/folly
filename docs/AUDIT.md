# How we audit

For whoever briefs a reviewer, writes a review or reads one. An audit finds what is wrong now, and what would have stopped it.

| Kind | When | Output |
|---|---|---|
| **Gate review** | A pull request loosens a budget, moves a golden or changes a gate | One message with every finding |
| **Milestone close** | A milestone's issues are done | The checklist at the end of this page |
| **Release review** | Before a release | One fresh reviewer and one report per area below; every finding that stands becomes an issue |

## The reviewer

1. **Fresh.** They built none of it. The brief gives the commit, the area and this page, and does not link earlier audits.
2. **Cold first.** They use the thing and write down their view before opening earlier audits or plans, then compare: what the last audit missed, what it got wrong, whether its fixes work. The report says what they had already seen.
3. **Report only, on one pinned commit.** No code changes. What belongs to another area is left to that reviewer.

## What counts as a finding

- **Reproduced:** the steps or command, the commit, what was expected and what happened. Judge the outcome (what is heard, drawn or
  saved), not whether a label matches its own table, and use a song someone would really have, not the default one.
- **Tried against:** the reviewer looked for the reason it is fine. Suspicions that failed go under "What I tried and couldn't break".
- **Placed:** file and line, root cause, and the smallest fix. Say how strong the proof is: **board**, **host** or **code** (reading only).
- **Ranked by the promise it breaks,** in this order: it never loses your work; it never glitches or freezes; a stranger can make
  something good; we can keep changing it cheaply.

One cause is one finding, however many symptoms it has. About 15 findings; smaller things go in an appendix.

**Look here first:** a control that stores its value and changes nothing; a part tested against its own table, or only in the default song;
a rule that lives only in a comment; the second time, the hundredth time, and the moment right after a failure.

## The five areas

| Area | The question | Bring |
|---|---|---|
| **Structure** | Can the next planned feature land without editing files it has no business in? | The files that change would touch; copies of one fact or pattern; contracts bent |
| **Performance and reliability** | Does it ever drop audio, freeze or lose data, at the worst moment? | Worst case, not average; board numbers, or say it is an estimate |
| **Design** | Is the whole worth playing, and does each feature reach the player? | The score below; features with no way to reach them |
| **Ergonomics** | Can someone do the job from the panel and screen alone? | Real tasks driven through the real UI, with presses counted; tasks for a human test |
| **Audio system** | Does the signal path make sense, sound good and answer the hand? | The path as built; levels, spectra and renders from the board's voice; what each control does to them |

**Score** (design, and any area that judges a feature), 0 to 3 for each, with a reason. Say which of the three is weakest. What needs an ear is the owner's.

| | Musicality | Play and fun | Song building and repeatability |
|---|---|---|---|
| **0** | Works against the music | Nothing to do | Can't be kept |
| **1** | Usable with care | Works, but is hidden or empty | Kept, but goes nowhere |
| **2** | Helps | Rewards a first touch | Can be saved and played again the same |
| **3** | You'd choose it for the sound or feel | You keep playing with it | Builds into a longer piece |

## Prevention: every report ends with it

For each root cause, name the strongest thing that would have stopped the whole kind. Take the first that works:

1. Remove it, or make it one shared thing.
2. Make the wrong version fail to compile.
3. Widen a test or lint we already run.
4. A new test binary.
5. A line in the agent docs, only when no machine can check it.
6. A new CI job or commit hook.

Give each: what it stops, its measured cost (seconds of CI, tokens a session), and what it replaces. **The section costs zero or less in CI time and in tokens**, unless the finding is under
the first two promises. Only a check that caught nothing in the last two release reviews may be named as replaced. A check with nothing to replace is a proposal. If nothing would have caught a finding, say so.

## The report

Verdict first, then findings in rank order, what couldn't be broken, what couldn't be judged, and Prevention. About 2,500 words. Any
probe lives beside the report, never in the repo, and runs against a clean checkout with one command.

Afterwards, findings are merged by cause and checked again on `main`, and each that stands becomes an issue; the rejected stay in the report, with the reason. A fix lands with the check that would have caught it, usually the reviewer's own reproduction made a test case.
Measure pull request time and runner minutes before and after a new check: if either gets worse, the check comes out.

## Milestone close

- Does the reason for every changed golden and looser budget, in its pull request, hold up?
- Any second home for a fact, bypassed registry or bent contract? Any fork between board and browser?
- How did cost and memory move over all of it, not per pull request? Did it move a feel test?
- Did every fix land with the check that would have caught it?
- Which board checks are open, and what shipped on host or code proof only?
- What was built twice? Which check cost more than it caught? Which rule was learned that the docs don't say?

A gate that can be passed while breaking its goal is fixed first, and merges it was meant to judge wait for it.
