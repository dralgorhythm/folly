# More of the songs' code in fast memory (#1193)

**Waits for:** the next timed card (K12)

**Check:** The board session's full mix, VENDING MACHINE and MIRROR BALL runs, with and without the load control

**Pass:** No run slower than the model says for the lists before it: VENDING MACHINE's `load_max` without the load control near 83% (89% with the first list), MIRROR BALL's near 77% (81%) (estimated, `tools/board_cost.py`). In the `slots` run, CRUSH, DELAY and ROOM on three lanes near 16% of a block on average. If every run is well over, the list goes back: `itcm_functions.ld` as it was, nothing else
