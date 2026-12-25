# SWITCHYARD, the World lanes ride (#1612) *staged* `DBOY_RIDE`

**Waits for:** #1612: its numbers pass, the option goes on in its own change

**So far:** card 15 passes too, DOORS HELD with it: RUSH HOUR 28.3 / 75.3, VENDING MACHINE 40.8 / 67.3, DEPOT CAT 36.9 / 71.3, RUSH HOUR with the depot 93.6 at most, 0 late, pictures 30 ms at most. Before it, the numbers of card 14 pass (0 late; VENDING MACHINE 41 to 44 of a block on average with the depot, 40 without; peaks 85 at most, RUSH HOUR 94). RUSH HOUR, DOORS HELD was not reached (#1750 mends the run), and a listener heard nothing wrong with it

**What it is:** a World with no hits of its own (`worlds/Switchyard.cpp`): the lanes that are ABOARD play their own two bars in its order. Every tram is a beat, and two that swap doors swap in the music. ABOARD is a knob on its page, and three bars, as the World is picked, puts every drum lane on. While it plays with its page open, lane keys 1 to 8 are its doors: a door held keeps its tram coming, in pieces of CUT. Key 9 swaps two, the two that are held if two are; key 10 sends everyone home. With nine dots held the ten are lanes again

**Its set:** two Starters on kits of their own wait in `content/staged/ride` (`tools/staged_content.py`): WRONG STOP on SLEEPER CAR, a slow one in BELFRY whose drums never come home (NIGHT LINE), and DEPOT CAT on TROLLEY BELL. A build with the option on has DEPOT CAT as PROJECTS' last of RINK: every drum lane, a whole break in SYNC and a plucked line are aboard from the first bar, the bass, the organ and the chimes stay at home. The card needs `tools/make_sd_content.py DIR --ride` for the kits. When the option goes on for good they move to the content files, and `content/data/owed_sets.txt` loses its line

**Check:** the run `new world gov` against `vending gov` and RUSH HOUR in `songs`; its parts DOORS HELD have CUT at 1/32, two doors held and a third in and out, FILL over the last ten seconds. Then a build with the option on, and its card made with `make_sd_content.py --ride` for its two pictures. By hand, when somebody can (#1206), on VENDING MACHINE and RUSH HOUR: WORLD, SWITCHYARD, three bars, PLAY.
1. Hold a door for a bar and let go, at CUT 1 BEAT and at 1/32. Then a second door while the first is down
2. Tap a door on the beat, a little before it and a little after it, at the song's own pace and at 160 BPM
3. SWAP with nothing held, SWAP with two doors held, HOME
4. A kit with a break (SHED BREAK): SLICES, the loop's page, while its lane is aboard, then the depot's page with a door held at 1/8 and at 1/32
5. Two doors held at 1/32 for a minute with FILL over the last bars, SHUNT and TURNED all the way up. Then ABOARD off, lane by lane

**Pass:** no block comes late and `overruns` stays as it was. The tram that comes out is the beat you hear, and the page moves smoothly. A door answers at once, a key a little late still plays from its line (a whole break is back in time with the next step), and let go the song is where it would have been. No hit is doubled or lost. With nobody aboard the song is as it was

Counted with CI's compiler, option on (rows for the ledger when the switch is on, their ceilings the count plus 3%): `world.switchyard` 170 instructions a tick on average, `world.switchyard.turned` 5,760 at worst (a knob turned on a beat line, every pair swapping), `seq.step.ride` 16,617 (`seq.step`'s scene, all ten lanes riding), `seq.step.ride.fill` 23,136, and `seq.ride.again` 26,703 (a line played again for a key that came a little late: in a block with no step and no World's tick). FLASH: 11,196 B, whole breaks in it.

Before it is on for good: a build without RIDE loads a song saved with it and plays its lanes straight (it finds their `rates` out of range, `app/Model.cpp`); saved there, the song has forgotten who rode.
