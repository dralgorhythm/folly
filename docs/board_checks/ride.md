# SWITCHYARD, the World lanes ride (#1612) *staged* `DBOY_RIDE`

**Waits for:** K14, #1674

**What it is:** a World with no hits of its own (`worlds/Switchyard.cpp`): the lanes that are ABOARD play their own two bars in its order. Every tram is a beat, and two that swap doors swap in the music. ABOARD is a knob on its page, and three bars, as the World is picked, puts every drum lane on

**Check:** the run `new world gov` against `vending gov` and RUSH HOUR in `songs`. Then a build with the option on, and its card made with `make_sd_content.py --ride` for its two pictures. On VENDING MACHINE and RUSH HOUR: WORLD, SWITCHYARD on slot A, three bars. PLAY for a minute with the page on show, SHUNT and TURNED all the way up, CUT at 1/32. Then a FILL held over two bar lines. Then ABOARD off, lane by lane

**Pass:** no block comes late and `overruns` stays as it was. The tram that comes out is the beat you hear, and the page moves smoothly. No hit is doubled or lost. With nobody aboard the song is as it was

Counted with CI's compiler, option on (rows for the ledger when the switch is on, their ceilings the count plus 3%): `world.switchyard` 154 instructions a tick on average, `world.switchyard.turned` 5,543 at worst (a knob turned on a beat line, every pair swapping), `seq.step.ride` 15,789 (`seq.step`'s scene, all ten lanes riding), `seq.step.ride.fill` 24,955. FLASH: +7.5 KB so far.

Before it is on for good: `sliceMode` SYNC lanes do not ride yet. A build without RIDE loads a song saved with it and plays its lanes straight (it finds their `rates` out of range, `app/Model.cpp`); saved there, the song has forgotten who rode.
