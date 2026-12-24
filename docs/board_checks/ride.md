# A lane reads its steps in a world's order *staged* `DBOY_RIDE`

**Waits for:** K14

**Check:** By itself, the run `new world gov` against `vending gov` and RUSH HOUR in `songs`. Nothing can be tried by hand yet: SWITCHYARD (`worlds/Switchyard.cpp`) gives an order and draws its depot, and no page sets RIDE. When one can, on its card: a step lane riding it, PLAY for a minute with every other lane playing, then the same with RIDE off.

**Pass:** The lane plays its own steps in the world's order with no hit doubled or lost, the tram that comes out is the beat you hear, the page moves smoothly, the other lanes as before, `overruns` as before, and `seq.step`'s worst block within its row.

Counted with CI's compiler, option on, 2026-12-24 (rows for the ledger when the switch is on, their ceilings the count plus 3%): `world.switchyard` 154 instructions a tick on average, `world.switchyard.turned` 5,543 at worst (a knob turned on a beat line, every pair swapping), `seq.step.ride` 15,491 (`seq.step`'s scene, all ten lanes riding), `seq.step.ride.fill` 24,509. FLASH: +5.4 KB, contract, rules and page together. The card needs its two pictures (`tools/make_sd_content.py --ride`).

Before it is on, four things in the code are settled, each with its test: a build without RIDE reads the two bits RIDE keeps in a lane's `rates` as part of SPEED (`app/Model.h`); a card that changes a lane's SPEED puts the lane's `rates` back without them (`app/Cards.cpp`); FILL's roll looks for the bar's last hit along the clock's steps, so a riding lane can roll on another hit (it should use the phrase rule, the bar's last step); and the host does not yet act on `kRideBack`, `kRideTwice` or `kRideHeld` (`worlds/World.h`).
