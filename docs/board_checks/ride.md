# A lane reads its steps in a world's order *staged* `DBOY_RIDE`

**Waits for:** #1612

**Check:** Nothing can be tried yet: no world gives an order and no page sets RIDE. When SWITCHYARD lands, on its card: a step lane riding it, PLAY for a minute with every other lane playing, then the same with RIDE off.

**Pass:** The lane plays its own steps in the world's order with no hit doubled or lost, the other lanes as before, `overruns` as before, and `seq.step`'s worst block within its row.

Before it is on, four things in the code are settled, each with its test: a build without RIDE reads the two bits RIDE keeps in a lane's `rates` as part of SPEED (`app/Model.h`); a card that changes a lane's SPEED puts the lane's `rates` back without them (`app/Cards.cpp`); FILL's roll looks for the bar's last hit along the clock's steps, so a riding lane can roll on another hit (it should use the phrase rule, the bar's last step); and the host does not yet act on `kRideBack`, `kRideTwice` or `kRideHeld` (`worlds/World.h`).
