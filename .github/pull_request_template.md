## What and why


**Reaches the board how?** <!-- firmware only / SD card / MIDI / web-only (the browser, never the device). USB-C carries no data: AGENTS.md "I/O" -->

## Checked
- [ ] `tools/check_all.sh` passes (host tests, preset files, DSP fork, web in headless Chrome, ARM build)
- [ ] memory delta noted if it moved (`--print-memory-usage`: RAM_D1, ITCM, DTCM, FLASH)
- [ ] docs updated (docs/BRINGUP.md for anything only the board can settle)

## Not checked / only on the board
<!-- steps from docs/BOARD_TESTING.md and the expected result; add them to its Open board checks table -->

