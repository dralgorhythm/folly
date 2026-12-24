# What the shore shows when every light is lit (#1158) *staged* `DBOY_KNOCK` + `DBOY_FINDS`

**Waits for:** #1102 and #1155, on the first card built with both options (K12 and K13 have them off)

**Check:** A build with both options and a card from `make_sd_content.py --knock --finds`, by hand, 3 min: on a computer write `MY FOLLY/FINDS.TXT` with the 32 ids of `kFindRows` (`app/Finds.cpp`), one a line. INFO, right arrow to FINDS; wait for the knocks and knock back twice. Knock on all ten lane keys at once there, turn PLACE back and forth, PLAY and STOP. Power off and on, open FINDS again

**Pass:** The picture changes on your second knock, in one step, with no half-drawn frame, and the far light stays where it was, as bright as it was. The answers come with their light. `FINDS.TXT` has a line `64`; after the power cycle nobody knocks, and PLACE has the picture as its last stop. `overruns` as before
