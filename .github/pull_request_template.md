<!-- Fill every line; "none" is an answer. Reviewers read this before the diff. -->
**Issue:** #
**Reaches the board how?** <!-- firmware / SD card / MIDI / web-only (never the device). USB-C carries no data: AGENTS.md "I/O" -->

## What and why


## Alignment
- **Contract touched:** <!-- none / C1 Tick+NoteEvent / C2 World.h / C3 Engine.h, ParamDef.h / C4 views/View.h (draft) / C5 FxModels.h: name the architecture review -->
- **Hot files:** <!-- none / Sequencer, Transport.h, Ui, Views, goldens, play scripts, web-state.js: whose turn (right-of-way) -->
- **Cost delta:** <!-- `tools/arm_check.py --seed`: memory per region, Kernels rows moved, units (1 u = 249 cycles/sample) -->
- **What happens the 100th time, and right after one failure?** <!-- the test that shows it, or why it can't matter -->
- **What can a player do now that they couldn't, and from which key?** <!-- nothing / it. Feel tests moved, if any -->
- **Audio shared for ears:** <!-- none / binary + commit -->

## Checked
- [ ] `tools/check_all.sh --quick` passes; goldens moved: <!-- none / which -->
- [ ] only on the board: <!-- the docs/BOARD_TESTING.md row or K-card row it needs, or "nothing" -->
