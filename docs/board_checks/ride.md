# SWITCHYARD, the World lanes ride (#1612)

**Waits for:** #1206 (by hand; holds nothing)

**So far:** on since card 15, which passes, DOORS HELD with it: RUSH HOUR 28.3 of a block on average and 75.3 at most, VENDING MACHINE 40.8 and 67.3, DEPOT CAT 36.9 and 71.3, RUSH HOUR with the depot 93.6 at most, 0 late, pictures 30 ms at most. Card 14 passed before it, and a listener heard nothing wrong with it

**What it is:** a World with no hits of its own (`worlds/Switchyard.cpp`): the lanes that are ABOARD play their own two bars in its order. Every tram is a beat, and two that swap doors swap in the music. ABOARD is a knob on its page, and three bars, as the World is picked, puts every drum lane on. While it plays with its page open, lane keys 1 to 8 are its doors: a door held keeps its tram coming, in pieces of CUT. Key 9 swaps two, the two that are held if two are; key 10 sends everyone home. With nine dots held the ten are lanes again

**Check:** the run `new world gov` against `vending gov` and RUSH HOUR in `songs`; its parts DOORS HELD have CUT at 1/32, two doors held and a third in and out, FILL over the last ten seconds. By hand, when somebody can (#1206), on VENDING MACHINE and RUSH HOUR: WORLD, SWITCHYARD, three bars, PLAY; and on DEPOT CAT, which has everybody aboard from its first bar.
1. Hold a door for a bar and let go, at CUT 1 BEAT and at 1/32. Then a second door while the first is down
2. Tap a door on the beat, a little before it and a little after it, at the song's own pace and at 160 BPM
3. SWAP with nothing held, SWAP with two doors held, HOME
4. A kit with a break (SHED BREAK): SLICES, the loop's page, while its lane is aboard, then the depot's page with a door held at 1/8 and at 1/32
5. Two doors held at 1/32 for a minute with FILL over the last bars, SHUNT and TURNED all the way up. Then ABOARD off, lane by lane

**Pass:** no block comes late and `overruns` stays as it was. The tram that comes out is the beat you hear, and the page moves smoothly. A door answers at once, a key a little late still plays from its line (a whole break is back in time with the next step), and let go the song is where it would have been. No hit is doubled or lost. With nobody aboard the song is as it was
