# More of the songs' code in fast memory (#1193)

**Waits for:** K12

**Check:** The board session's full mix, VENDING MACHINE and MIRROR BALL runs, with and without the load control

**Pass:** No run slower than the model says for the lists before it: VENDING MACHINE's `load_max` without the load control near 70% and MIRROR BALL's near 64% (83% and 77% before #1456 made the songs lighter, 89% and 81% with the first list) (estimated, `tools/board_cost.py`). In the `slots` run, CRUSH, DELAY and ROOM on three lanes near 16% of a block on average. If every run is well over, the list goes back: `itcm_functions.ld` as it was, nothing else
