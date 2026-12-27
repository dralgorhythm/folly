# What Folly changed, before and after

Kept so the numbers can be found again, with how each was won. State of 24 December 2026, with card K13 the last one read; `docs/PERFORMANCE.md` and the log in `docs/BOARD_TESTING.md` hold today's.

## How to read the numbers

- **Stock** is Randomwaves' version 1.10, published 4 December 2026. **Nemesis** is Ulf Sandfrost's beta 2, brought in on 15 December. **Early Folly** is our own work from the days before a fix. Many of the best before-and-afters fix our own mistakes, and the tables say so.
- **Board** means measured on the real Drumboy. **Emulator** counts the same instructions on a computer. **Computer** means the same code rendered or played by a script. **Code** means read in the source.
- PR numbers lead to the change and how it was done.

## The instrument

| What | Before | Folly | How, and where it's proven |
| --- | --- | --- | --- |
| What plays a lane | Stock: beats, up to 128 a bank, with probability, fills, arpeggios and ten LFOs. Nemesis: Euclid rhythms and steps, with probability, chords and settings locked to a step | All of Nemesis's, plus phrases, another lane, or one of ten Worlds: small simulations whose events become hits, or, in one, that change the order a lane's own steps are played in | Each World is one file behind one small contract, in whole-number maths so it plays the same on the board and in a browser (code) |
| Harmony | Nemesis: one scale for the project, and a chord on a step | Up to eight chords in a progression that any pitched lane can follow. STRAY lets a lane wander off on purpose | Lanes store steps of the scale, and the note is worked out as it plays (code, PR 409) |
| Push it too far | Not found in stock or Nemesis | TEMP: hold it, turn anything, let go, and it lands home on the beat | It remembers up to 32 home values. A test plays the demo with the wreck and without it, and every later hit must match (computer, PR 377) |
| Keep an accident | Not found in stock or Nemesis | PRINT writes what just played into steps | The instrument always remembers the last time round (computer) |
| Change the song live | Nemesis: queue the next pattern, and hold FILL to double the Euclid hits | 43 cards that land on the bar line and lift off again, eight more you make yourself, and a FILL that climbs to the bar line | Changes wait in one queue for their line (code) |
| Finish a song | Stock: a timeline of up to 12 bars, 80 beats at most, with five banks a layer. Nemesis: eight songs of 64 rows | 32 slots, and a performance recorded into them: mutes, fills, cards, knob turns | In one song, 2,800 notes came out the same in the take and three later plays, one after loading (computer, fixed in PR 974) |
| Get from a loop to a song | Not found in stock or Nemesis | KEEP THAT makes what just played the song's next part. NEXT PART makes a chorus, a breakdown, a drop or a bridge out of the part you have | Both write ordinary steps, so you can change them (computer) |
| Move to the next song | Early Folly: the music stopped | The next song starts on the bar line, and UNDO brings the old one back playing | A second song waits in memory, and the two change places in two halves (computer, PRs 992, 1002) |
| Undo | Stock: none found in its code. Nemesis: the last action only | Up to 256 gestures, with redo, even across loading another song | It keeps the bytes that changed, not whole copies (code, PR 685) |

Stock still has things Folly doesn't: a six-band master EQ, and ten LFOs where Folly has four movers a lane.

## The sound

| What | Before | Folly | How, and where it's proven |
| --- | --- | --- | --- |
| Engines | Stock: ten layers, each a sample or one of ten synth engines. Nemesis: seven parts, each its CATHODE synth or a sampler | Ten lanes, each with its own sound: drum, metal, FM, struck objects, plucked and bowed strings, the PRISM synth, grains, or samples | Each engine is a file and a row in a list. PRISM grew until it could replace CATHODE (code) |
| Effects | Stock: two slots from nine types, two filters and a reverb. Nemesis: delay, reverb, chorus, compressor, amp | Three effects of its own on each lane, from thirteen: delay, room, chorus, crush, amp, phaser, stutter, resonator, bad line, ice. For the whole mix six delays and five reverbs to choose from, ducking, a limiter and one PUNCH knob | An effect is a file and a row in a list. One shared delay and reverb run at a time, so choice there costs almost no time (board) |
| Swapping a sound | Early Folly: up to 26 dB louder or quieter. Snares ran 13 to 14 dB apart in a song | Snares within 2 to 3 dB, kicks within 2, toms about 1 | Each preset plays a two-bar phrase through the whole instrument, and is levelled to its role (computer, PRs 672, 834) |
| Swapping a kit | Early Folly: 2.0 dB under to 1.5 dB over the middle kit | Within 0.4 dB, averaged over all 24 Starters | Ten levels move together, so a kit keeps its own balance (computer, PR 1169) |
| Turning up DRIVE | Early Folly: up to 10 dB quieter on some sounds, 6 dB louder on others | 99% of settings stay within 1.5 dB. It was 60% | Each sound carries how hot it runs into the drive (computer, PR 984) |
| A harsh, unbalanced mix | Early Folly: hats sat 27 to 39 dB under the mix, so one bright bell was the top end | Hats 19 to 30 under. In the demo, the bell's share above 5 kHz fell from 70 to 84% to 7 to 12% | One table of targets was wrong. Every lane was measured alone and against the mix (computer, PRs 917, 920, 929) |
| Samples played high | Early Folly: an octave up, 35 of 91 hats, cymbals, percussion and foley sounds made false tones | None | Read twice as often and filter. Further up, some still do: 38 of 91 at two octaves. Stock already had its own cure for this (computer, by a hearing model, PR 914) |
| Reverb tails | Early Folly: four of the five reverbs, HALL from Nemesis among them, rang at their own pitch. The tail repeated itself 0.46 to 0.58, where noise scores 0.02 | 0.24 to 0.35, for the same work each block | In three, one long delay inside the loop held its own note. In HALL, one note stood out where its eight lines were added up (computer, PRs 1051, 1094) |
| Knobs that do something all the way | Early Folly: the three thirds of FM's DECAY changed the sound by 33, 3 and 1 dB | 23, 26 and 11 dB | Time moves by ratio, the way ears hear it. Saved sounds didn't change (computer, PR 719) |

Nobody has judged most of these by ear on the Drumboy yet. They are measurements of the same code on a computer.

## The screen

| What | Before | Folly | How, and where it's proven |
| --- | --- | --- | --- |
| What it shows | Stock: a layer list, menu tabs and graphs. Nemesis: the lanes, and a curve for each page | A scene for every World, engine and effect, moved by the sound and by your hand | A test turns knobs and fails if the picture doesn't change (computer, PRs 826, 949) |
| Worlds that glide | Early Folly: redrawn 7 to 9 times a second, once a step | About 30 times a second, by estimate | Draw between the steps. Whatever sounds lights in its lane's colour (computer, PR 744) |
| Scenes that keep moving | Early Folly: 38% of the drum scene's frames stood still, and 26% of the grain scene's | A test films every scene, and fails if one halts, jumps or never comes to rest | Each hit had sent the animation back to its start. Now hits add up (computer, PR 949) |
| Opening a page | Early Folly: 80 to 127 ms | 50 to 89 ms with the full mix playing | Draw runs of colour, not single pixels. The two cards didn't run identical scenes (board, PR 962) |
| Everything else while it draws | Early Folly, drawing Nemesis's way: 52 to 81 ms with nothing else running | 5.8 to 8.3 ms | Draw for 4 ms, let the rest run, draw again. Same tour of the pages both times (board, PR 234) |

FM is one wave shaking another, so its scene is a tank of jellyfish, because that is how a jellyfish's hem moves. The reverb began as a town and became a fjord in fog, because an echo is time and distance.

## The hands

All of these were played by a script on the real panel code. It finds dead ends and wrong words. It can't find boredom.

| What | Before | Folly | How, and where it's proven |
| --- | --- | --- | --- |
| Make a whole song: ten sounds, four parts, 40 bars | Early Folly: 1,069 presses and 3,522 knob clicks | 538 presses and 770 clicks | Notes could last longer than a beat, and a held key's note grew with the arrow (computer, PR 875) |
| Choose ten sounds that fit | About 420 clicks, one at a time | 161, with six of the ten from a kit | Two different songs, counted the same way (computer) |
| Record on the demo | Early Folly: refused on 5 of 10 lanes, with no way forward | The message says what plays the lane and which key to press | The first ten minutes, using only what the screen says (computer, PR 978) |
| Reach EXPORT | Early Folly: 30 clicks, past 27 empty slots | 4 | The knob skips what's empty (computer, PR 1125) |
| Find the knob for a word | Early Folly: names up to 58 pixels from their knobs, and keys named by old functions | Names sit over their knobs. Keys are called what is printed on them | Measured from the published board drawing. A test walks every page (PRs 397, 412, 623) |
| Turn a knob fast | Early Folly: clicks lost to bounce | No miscounts in a short board check | Knobs are sampled on a timer. The first version froze the device (board, PRs 703, 707) |

## The sounds you get with it

|  | Stock | Nemesis | Folly |
| --- | --- | --- | --- |
| Songs to start from | Five projects on its card | Three | 35 Starters in six packs, and a demo |
| Kits | Five on its card | Not counted | 59: 15 built in, 44 on the card |
| Sounds | 2,500 samples on its card | 200 presets | 552 preset files on the card, and 420 samples in eight packs, all free to share |
| Ready-made parts | Seven fill types | Euclid rhythms | 135 phrases, and 43 cards to play over a song |

The rule that keeps it honest: a feature ships with the sounds that show it, and a check lists any that doesn't.

## Performance

The chip has 0.73 milliseconds to make each block of sound. Percentages are shares of that. All of these are from the board unless they say otherwise.

| What | Before | After | How |
| --- | --- | --- | --- |
| Late blocks, full mix with amp, reverb, chorus and compressor all playing | 37 with load control helping, 100 without (card K3) | 0, and load control took nothing away (K12, K13) | Lighter effects, a flatter worst beat, and voices that cost less for the same sound. K3's mix had the shared delay in it too, 3% of a block; the later one does not |
| Heaviest block of that mix | 171% (K3) | 75% (K13) | The same work |
| Dropouts in the first second, the six dearest sounds under a full mix | 30 (K9) | 0 (K10) | Load control looks ahead and acts at 90%, where it had acted after the miss (PR 970) |
| Late blocks in a minute, every song knob and the pedal at once | 1,925 | 0 (K11) | Sound is made one block ahead, so a heavy block borrows from the light one after it, for 0.73 ms more delay (PR 1491) |
| The sequencer, when ten sounds land on one beat | 24% | 16% | Smaller numbers, one search in place of five, and the next step's sounds built early (cards K2 to K3, PRs 295, 299). With more features it is 19% on K10 |
| Delay, the shared one | 6.9% (K1) | 2.8% (K12) | Settled knobs are read once a block, not once a sample. The first round's output was identical (PRs 222, 1594) |
| Reverb | 11.6% (K1) | 4.7% in the full mix, 4.1% in the demo (K13) | The same trick, then PLATE, a lean design made for small chips. Then its short delay lines moved into the chip's own memory (PR 1268) |
| Amp at full quality | 9.7% (K7) | 4.1% (K12) | Filters with nothing to do are skipped, and its state stays in registers (PRs 1399, 1573) |
| Amp, the light version | 9.4% | 2.5% | A light version the load control can swap in (PR 586) |
| Power-on to sound, on a test card | 9.6 s | 4.8 s (K13; 3.3 to 7.2 s since K9) | The SD card's clock went from 3.75 to 24 MHz, and the card check moved behind the first picture (PRs 705, 864). About 2.2 s of it is the test's own check of the whole card. A player's own start hasn't been timed |
| Power-on to the first picture | 1.14 s (K11) | 1.00 s (K13) | Less is read before it is drawn |
| Worst wait for a key press, one scripted test | 20.8 ms | 10.9 ms | Drawing in slices (card K1, PR 234). By hand the longest wait was 74 ms in 14 minutes on K9, and 23.9 ms in 8 minutes on K12 |
| Fast memory left free | 13.7 KB | 69.4 KB | Ten lanes borrow voices and amps from one shared pool. As it stood on 19 December (firmware build, PRs 219, 229, 231) |
| Synth voices | 16 | 24 | Smaller voices in the same memory, and the one you'd miss least gives way (code, PR 877) |

**The road wasn't straight.** Dropouts in the full mix went 30, 37, 19, 0, 0, 1, 0 on the first cards. The later zeros up to K11 flatter it: load control had switched the amp and the reverb off to get there. K12 is the first card where everything played and nothing was late.

| Average / heaviest block | K11 | K12 | K13 |
| --- | --- | --- | --- |
| Demo | 31.8 / 55.9% | 24.2 / 42.9% | 24.8 / 43.0% |
| Full mix | 48.0 / 84.1% (thinned) | 36.1 / 74.8% | 36.3 / 74.8% |
| Every voice | 46.4 / 81.4% | 39.9 / 81.3% | 39.6 / 81.0% |
| Songs | 38.9 / 111.1% | 29.9 / 97.3% | 32.2 / 97.8% |
| Everything at once | 63.4 / 107.6% | 49.3 / 93.6% | 49.4 / 90.2% |

A block over 100% is on time if the one after it is light, because sound is made a block ahead. K12 had no late block and no crash in 25 runs, and K13 none in 34.

**The same sound for less.** Engine by engine, the instructions a voice takes: METAL 40% fewer (PR 1290), DRUM 37% (1275), FM 29% (1281), MODAL 18% (1303), STRING 14 to 17% with the output the same to the bit (1312). PRISM had been called near its floor; it then lost another 35% across the Starters, with a difference 102 dB down or more (1592). These are counted in the emulator.

**The worst beat.** When ten sounds start together, all their work lands in the same 0.73 milliseconds. The clock did 64-bit division, which this chip does in software, so the numbers were made to fit in 32. The queue shuffled whole notes of 128 bytes; now it shuffles one-byte slot numbers and the notes stay put. Each step searched its settings five times, and now does it once. Together that took the worst step from 36,600 instructions to 15,900 in the emulator, with every hit and sample the same. Then the part of the program that isn't in a hurry began building the next step's sounds ahead of time.

**What the board taught**

- The peak mattered, not the average. On K13 the full mix averages 36%, and its heaviest block takes 75%.
- The real ceiling was about 93%, because the audio code can start some 50 microseconds late. Making sound one block ahead lifted it: a heavy block may now run over, if the next is light.
- Models flatter you. One change saved 12% in the emulator and 5% on the board.
- Two ideas that looked right on paper gained nothing there, and came out: fetching the next step early, and merging the reverb's loops. A third, moving the reverb to fast memory, looked too small to keep on card K4. A better version of it on K12 took the reverb from 7.4% to 4.7%.
- Slower was right. The inherited 550 MHz clock ran without a setting the chip's maker requires above 520. Folly runs at 520, for about 5%.
- The governor that sheds load came from Nemesis. A test of many held voices broke it: 91 dropouts. It capped held notes while the released ones rang on.
- A model needs the whole instrument. Ours read songs 8 to 18 points low, because it played them without their card kits (fixed in PR 1664).
- Slow memory costs the peak. With a third of the sound code run from the outside memory, the songs' heaviest blocks rose 9 to 18 points on K13, so that idea came out.

**Three effects on a lane** cost 8.5 points on the demo and 11.8 on the full mix (K12), where the estimate had said 16. One effect costs 1.3 to 3.2.

## When something goes wrong

| What | Before | Folly | How, and where it's proven |
| --- | --- | --- | --- |
| A crash | Stock restarts. Nemesis stopped until you switched it off | It restarts into the song you had, and writes the cause on the card | Five kinds of crash caused on purpose, five restarts. After two crashes in a row it sets the song aside and starts clean (board, PRs 674, 955) |
| The plug is pulled while it plays | Nemesis: unsaved work is lost | The song came back both times it was tried | It writes the song in small pieces as it plays (board, PR 675; always on since PR 1536) |
| Switch off after you stop | Nemesis: the same | The song is kept a moment after your hands are still, and waits for you (PR 628) | Early versions lost the player's clock setting. Fixed (computer) |
| A stuck wire to the keys, lights or sound chip | Nemesis: needed a restart | It frees itself: keys 3 of 3, lights 3 of 3, sound 5 of 5 | Faults caused on purpose (board, PRs 630, 955) |
| The card fails or is pulled out | Early Folly: one failed save blocked every save after it | One fault costs one save, and a card put back works again | Cards that refuse, die or are pulled are faked in a test (computer, PR 643) |
| Choosing a long sample | Early Folly: keys went dead for up to 449 ms, STOP included | Samples load 4 ms at a time, and the old one plays until the new one is ready | The 449 ms is from the board. The cure is tested on a computer (PR 662) |
| A long evening | Not measured | The demo ran two hours, 38 times through, with no dropout | Board, card K9 |
| Hands doing anything at all | Not measured | 89.7 hours of random play after the one crash it found was fixed: 467,750 actions | Computer, with memory checks on (PR 1007) |
| Songs from older builds | Early Folly: some old sounds loaded as one plain tone | They keep their sound, and one test holds it | Converted as they load (computer, PRs 866, 1175) |

## Newcomers, players and engineers

- The manual is built from the firmware's own lists of keys, knobs and pages. A name the device doesn't have fails the check (PR 645). Its first beat is played by a test (PR 821).
- Its lessons are filmed from scripts, so a broken lesson fails a test (PR 990).
- An engineer can go from a clean copy to every check passing in about 8 minutes, on four cores.
- Changes of every kind were tried as a newcomer. A saved setting and a half-finished engine could go wrong in silence. Tests now catch both (PRs 991, 1005, 1012).
- A new World, card or preset is one row and maybe a file. A test names what a new engine still lacks (PR 1012).
- Nobody outside the project has yet made a song on it unaided.

## Good failures

| What happened | Why | What changed |
| --- | --- | --- |
| A fix for sticky knobs froze the device at the first turn | The device's own start-up program leaves switches on that the emulator never had | Every firmware build is started in the emulator with every interrupt left on (fix PR 707, check PR 732) |
| Playing a card and saving changed the song, for 20 of 30 cards | Each feature passed its tests alone | A save takes a clean copy, and temporary changes have one owner |
| Controls passed their tests and did nothing | The tests read the stored value | A test turns each control and asks what changed in the sound, the hits or the picture |
| Songs in a set drifted up to 12 dB | Each was matched to the last one as it was being played | It holds within 1.5 dB after twelve songs (computer, PR 1171) |
| Turned knobs reached the sound up to 23 ms late | A change to save work let the main loop name what had moved, and it could fall behind the song | Two builds replay the same random sessions, and must sound the same. It was taken back, repaired and landed again (PRs 1588, 1604, 1611) |
| A song landing while SOUNDS was open crashed the device | The picture read the sample before the first one (card K11) | Fixed in PR 1554, and later cards play that moment on purpose |
| A DELAY on a lane never fell silent, and its feedback could reach +30 dB | It was safe alone, not after another effect | Random chains are played at their extremes (PR 1441) |
| Test instructions named a key nobody could find | They said "OK", and no key says OK. It has three bars on it | Keys are named by what is printed on them |
