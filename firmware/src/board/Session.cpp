#include "board/Session.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board/Card.h"
#include "board/CrashGuard.h"
#include "main.h"

namespace board {
namespace {

// K0 (docs/BOARD_TESTING.md). Append-only in spirit: a later session is a new table.
const SessionRun kK0[] = {
    {"baseline 550", 550, SessionScene::Boot, 1, LoadNone, 90},
    {"baseline 520", 520, SessionScene::Boot, 1, LoadNone, 90},
    {"stress 520", 520, SessionScene::Stress, 0, LoadNone, 60},
    {"stress 550", 550, SessionScene::Stress, 0, LoadNone, 60},
    {"stress+io 520", 520, SessionScene::Stress, 0, LoadBrowse, 60},
    {"screen tour 520", 520, SessionScene::Stress, 0, LoadTour, 64},
};
// K1: where the stress peak and the effects' cycles go, the display split over passes, and key taps (S07) with each
const SessionRun kK1[] = {
    // first, while the person who powered it on is still there: the screen asks for the taps (DEMO V0 playing)
    {"taps pass 0", 520, SessionScene::Boot, 1, LoadTaps, 40, 0},
    {"taps pass 4000", 520, SessionScene::Boot, 1, LoadTaps, 40, 4000},
    // then on its own
    {"stress split", 520, SessionScene::Stress, 0, LoadNone, 60},
    {"stress+comp", 520, SessionScene::Stress, 0, LoadNone, 60, 0, FxComp},
    {"stress+chorus", 520, SessionScene::Stress, 0, LoadNone, 60, 0, FxChorus},
    {"stress+amp", 520, SessionScene::Stress, 0, LoadNone, 60, 0, FxAmp},
    {"tour pass 0", 520, SessionScene::Stress, 0, LoadTour, 64, 0},
    {"tour pass 4000", 520, SessionScene::Stress, 0, LoadTour, 64, 4000},
};
// K2 (issue #183): the v10 project saved, the board switched off and on by hand, the save loaded
// and played; a full mix with the governor on; the reverb's cost split into maths and cache misses (P09 #242); where note starts go
const SessionRun kK2[] = {
    {"save + full mix gov", 520, SessionScene::Stress, 1, LoadSave, 60, 4000, FxFull},
    {"load after power", 520, SessionScene::Stress, 1, LoadPowerOn, 40, 4000, FxFull},
    {"stress split", 520, SessionScene::Stress, 0, LoadNone, 60, 4000},
    {"reverb only", 520, SessionScene::Stress, 0, LoadNone, 60, 4000, FxReverbOnly},
    {"reverb short lines", 520, SessionScene::Stress, 0, LoadNone, 60, 4000, FxReverbShort},
    {"tour pass 4000", 520, SessionScene::Stress, 0, LoadTour, 72, 4000},
};
// K3 (issue #184): does the full mix hold the 85% line with the governor after the sequencer fix
// (#295); FILL's last step with every lane rolling; the demo set with the governor; the stress split for the sequencer's worst block (QEMU seq.step against board cycles)
const SessionRun kK3[] = {
    {"full mix gov", 520, SessionScene::Stress, 1, LoadNone, 60, 4000, FxFull},
    {"full mix no gov", 520, SessionScene::Stress, 0, LoadNone, 60, 4000, FxFull},
    {"stress split", 520, SessionScene::Stress, 0, LoadNone, 60, 4000},
    {"stress fill", 520, SessionScene::Stress, 0, LoadFill, 60, 4000},
    {"full mix fill gov", 520, SessionScene::Stress, 1, LoadFill, 60, 4000, FxFull},
    {"demo set gov", 520, SessionScene::Demo, 1, LoadNone, 60, 4000},
    {"demo v0 gov", 520, SessionScene::DemoV0, 1, LoadNone, 40, 4000},
    {"stress screen flips", 520, SessionScene::Stress, 0, LoadBrowse, 40, 4000},   // STEP redrawn every 2 s: does prebuild keep up (ahead late)
    {"tour pass 4000", 520, SessionScene::Stress, 0, LoadTour, 72, 4000},
};
// K4: the demo set with the worlds driving its lanes (W00), H05 pitch, DUCK and the boot-built CATHODE tables (#363); every run also
// reports its first second apart (first_second), so worst_block and load_max are the steady state
const SessionRun kK4[] = {
    {"demo set gov", 520, SessionScene::Demo, 1, LoadNone, 60, 4000},
    {"demo full gov", 520, SessionScene::DemoFull, 1, LoadNone, 60, 4000},
    {"demo full no gov", 520, SessionScene::DemoFull, 0, LoadNone, 60, 4000},
    {"demo full fill", 520, SessionScene::DemoFull, 1, LoadFill, 60, 4000},
    {"full mix gov", 520, SessionScene::Stress, 1, LoadNone, 60, 4000, FxFull},
    {"stress split", 520, SessionScene::Stress, 0, LoadNone, 60, 4000},
    {"demo v0 gov", 520, SessionScene::DemoV0, 1, LoadNone, 40, 4000},
    {"plate only", 520, SessionScene::Stress, 0, LoadNone, 60, 4000, FxReverbOnly},     // #361: PLATE's cost as built
    {"plate cached", 520, SessionScene::Stress, 0, LoadNone, 60, 4000, FxReverbShort},  // (its ring was folded to 16 KB then. The gap was not all of the misses: the rest of the block emptied the cache each time. FxPlate has no such probe now)
};
// K5: DEMO V0 played by hand (the play-along on the run sheet); the log is written at the person's STOP, or after 15 minutes
const SessionRun kK5[] = {
    {"play-along", 520, SessionScene::DemoV0, 1, LoadByHand, 900, 4000},
    {"free play", 520, SessionScene::DemoV0, 1, LoadByHand, 900, 4000},
};
// K6 (refreshed 2026-12-21 after the perf wave): the default build. W1's seq at -O2 (stress split: against K4), the int16 DELAY line (W4: stress
// split's delay row against K4's 1.45 u), PLATE as built (fuse OFF), the full mix with an AMP on lane 1 under the governor (W17: the ladder steps it
// to LITE before OFF) and without, the amp held at LITE (its cost beside the full amp's), the pool asked for more voices than it has, the demo,
// the card's timing, then the run sheet's checks by hand
const SessionRun kK6[] = {
    {"stress split", 520, SessionScene::Stress, 0, LoadNone, 60, 4000},
    {"plate only", 520, SessionScene::Stress, 0, LoadNone, 60, 4000, FxReverbOnly},
    {"full mix gov", 520, SessionScene::Stress, 1, LoadNone, 60, 4000, FxFull},
    {"full mix no gov", 520, SessionScene::Stress, 0, LoadNone, 60, 4000, FxFull},
    {"full mix amp lite", 520, SessionScene::Stress, 0, LoadNone, 60, 4000, FxFullLite},
    {"voices gov", 520, SessionScene::StressVoices, 1, LoadNone, 60, 4000},
    {"demo full gov", 520, SessionScene::DemoFull, 1, LoadNone, 60, 4000},
    {"demo set gov", 520, SessionScene::Demo, 1, LoadNone, 60, 4000},
    {"card browse", 520, SessionScene::Demo, 1, LoadBrowse, 40, 4000},   // audit fix 4: a card WAV every 2 s, timed (storage row)
    {"checks by hand", 520, SessionScene::Demo, 1, LoadByHand, 900, 4000},   // the run sheet's look-and-listen checks, ended at STOP
};
// K7 (D05): the first card without CATHODE, built with the SD clock at 24 MHz (-DDBOY_SD_CLKDIV=5 -DDBOY_SD_FLOW=ON). The person first, while they
// are at the board: someone plays the demo (D05), then the run sheet's checks. Then by itself: the pool asked for more than it has on PRISM (K6: 91
// overruns), the full mix, the stress step, the demo, a project saved by K2 with CATHODE sounds, and last the card soak, which writes
const SessionRun kK7[] = {
    {"D05 by hand", 520, SessionScene::Demo, 1, LoadByHand, 3600, 4000},
    {"checks by hand", 520, SessionScene::Demo, 1, LoadByHand, 3600, 4000},
    {"voices gov", 520, SessionScene::StressVoices, 1, LoadNone, 60, 4000},
    {"full mix gov", 520, SessionScene::Stress, 1, LoadNone, 60, 4000, FxFull},
    {"full mix no gov", 520, SessionScene::Stress, 0, LoadNone, 60, 4000, FxFull},
    {"stress split", 520, SessionScene::Stress, 0, LoadNone, 60, 4000},
    {"demo full gov", 520, SessionScene::DemoFull, 1, LoadNone, 60, 4000},
    {"demo set gov", 520, SessionScene::Demo, 1, LoadNone, 60, 4000},
    {"old project", 520, SessionScene::Demo, 1, LoadOldProject, 30, 4000},
    {"card soak", 520, SessionScene::Demo, 1, LoadSoak, 900, 4000},
};
// K8: what is staged and off by default, on in one build (crash guard, both recoveries, the song kept while it
// plays) and proven by drills that only these runs start. The person first: they play, then pull the power. Then by itself, and last the two hours
const SessionRun kK8[] = {
    {"play by hand", 520, SessionScene::Kept, 1, LoadByHand, 3600, 4000},
    {"power pulls", 520, SessionScene::Kept, 1, LoadByHand, 3600, 4000},
    {"recovery drill", 520, SessionScene::Demo, 1, LoadRecoveryDrill | LoadTour, 130, 4000},
    {"crash drill", 520, SessionScene::Kept, 1, LoadCrashDrill, 30, 4000},
    {"demo full gov", 520, SessionScene::DemoFull, 1, LoadNone, 60, 4000},
    {"demo set gov", 520, SessionScene::Demo, 1, LoadNone, 60, 4000},
    {"voices gov", 520, SessionScene::StressVoices, 1, LoadNone, 60, 4000},
    {"presets dry", 520, SessionScene::Presets, 1, LoadNone, 60, 4000},
    {"presets full mix", 520, SessionScene::Presets, 1, LoadNone, 60, 4000, FxFull},
    {"views", 520, SessionScene::Views, 1, LoadViews, 300, 4000},
    {"worlds full mix", 520, SessionScene::Worlds, 1, LoadWorlds, 300, 4000, FxFull},
    {"two hours", 520, SessionScene::Kept, 1, LoadLong, 7200, 4000},
};
// K9: the release candidate. One run by hand, then by itself: every load, late block, frame time and the memory, and the demo for two hours. The fault
// drills are in it only when its build has them (K8 not run yet).
const SessionRun kK9[] = {
    {"play by hand", 520, SessionScene::Kept, 1, LoadByHand, 3600, 4000},
#if DBOY_RECOVERY_DRILL
    {"recovery drill", 520, SessionScene::Demo, 1, LoadRecoveryDrill | LoadTour, 130, 4000},
#endif
#if DBOY_CRASH_DRILL
    {"crash drill", 520, SessionScene::Kept, 1, LoadCrashDrill, 30, 4000},
#endif
    {"demo full gov", 520, SessionScene::DemoFull, 1, LoadNone, 60, 4000},
    {"full mix gov", 520, SessionScene::Stress, 1, LoadBrowse, 60, 4000, FxFull},
    {"voices gov", 520, SessionScene::StressVoices, 1, LoadNone, 60, 4000},
    {"presets full mix", 520, SessionScene::Presets, 1, LoadNone, 60, 4000, FxFull},
    {"songs", 520, SessionScene::Demo, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Songs},
    {"chords", 520, SessionScene::Chords, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Chords},
    {"moves", 520, SessionScene::Stress, 1, LoadNone, 1200, 4000, FxFull, SessionParts::Moves},
    {"views", 520, SessionScene::Views, 1, LoadViews, 600, 4000},
    {"engine views", 520, SessionScene::Engines, 1, LoadViews, 900, 4000},
    {"worlds full mix", 520, SessionScene::Worlds, 1, LoadWorlds, 600, 4000, FxFull},
#if DBOY_SDRAM_TEST
    {"memory", 520, SessionScene::Demo, 1, LoadMemory, 10, 4000},
#endif
    {"the demo, two hours", 520, SessionScene::Kept, 1, LoadShow, 7200, 4000},
};
// K10: two builds of one commit on one card, the packed code against the plain one. By hand and then by itself on the packed build, which waits
// in the card's root; then the same without the hands on the plain one, which the session fetches from _next: so the board is left with the plain one.
const SessionRun kK10[] = {
    {"play by hand", 520, SessionScene::Kept, 1, LoadByHand, 3600, 4000},
    {"demo full gov", 520, SessionScene::DemoFull, 1, LoadNone, 60, 4000},
    {"full mix gov", 520, SessionScene::Stress, 1, LoadBrowse, 60, 4000, FxFull},
    {"voices gov", 520, SessionScene::StressVoices, 1, LoadNone, 60, 4000},   // these four as on K9, line by line: its late blocks (W28, W29)
    {"presets full mix", 520, SessionScene::Presets, 1, LoadNone, 60, 4000, FxFull},
    {"chords", 520, SessionScene::Chords, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Chords},
    {"moves", 520, SessionScene::Stress, 1, LoadNone, 1200, 4000, FxFull, SessionParts::Moves},
    {"all at once", 520, SessionScene::AtOnce, 1, LoadNone, 120, 4000, FxPlain, SessionParts::AtOnce},
    {"grain", 520, SessionScene::Grains, 0, LoadNone, 30, 4000},
    {"grain octave up", 520, SessionScene::GrainsUp, 0, LoadNone, 30, 4000},
    {"views", 520, SessionScene::Views, 1, LoadViews, 600, 4000},
    {"engine views", 520, SessionScene::Engines, 1, LoadViews, 900, 4000},
    {"pages full mix", 520, SessionScene::Stress, 1, LoadViews, 600, 4000, FxFull},   // knobs turning on pages while the mix is at its dearest: both want the SDRAM
    {"worlds full mix", 520, SessionScene::Worlds, 1, LoadWorlds, 600, 4000, FxFull},
    {"the demo, three laps", 520, SessionScene::Kept, 1, LoadShow, 600, 4000},
};
// K11: one build, after K10. What changed since, and K9's and K10's scenes again to compare. `moves` loads one song over another as it plays (W35).
const SessionRun kK11[] = {
    {"play by hand", 520, SessionScene::Kept, 1, LoadByHand, 3600, 4000},
    {"demo full gov", 520, SessionScene::DemoFull, 1, LoadNone, 60, 4000},
    {"full mix gov", 520, SessionScene::Stress, 1, LoadBrowse, 60, 4000, FxFull},
    {"voices gov", 520, SessionScene::StressVoices, 1, LoadNone, 60, 4000},
    {"presets full mix", 520, SessionScene::Presets, 1, LoadNone, 60, 4000, FxFull},
    {"songs", 520, SessionScene::Demo, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Songs},
    {"chords", 520, SessionScene::Chords, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Chords},
    {"moves", 520, SessionScene::Stress, 1, LoadNone, 1200, 4000, FxFull, SessionParts::Moves},
    {"all at once", 520, SessionScene::AtOnce, 1, LoadNone, 120, 4000, FxPlain, SessionParts::AtOnce},
    {"views", 520, SessionScene::Views, 1, LoadViews, 600, 4000},
    {"engine views", 520, SessionScene::Engines, 1, LoadViews, 900, 4000},
    {"worlds full mix", 520, SessionScene::Worlds, 1, LoadWorlds, 600, 4000, FxFull},
    {"the demo, three laps", 520, SessionScene::Kept, 1, LoadShow, 600, 4000},
};
// K12: three builds of one commit, and each plays only what its question needs. The first plays by hand, then everything the card has to answer. Last
// the card installs the release (PLAY), so the board is left with the build to play on.
const SessionRun kK12[] = {
    {"play by hand", 520, SessionScene::Kept, 1, LoadByHand, 3600, 4000},
    {"demo full gov", 520, SessionScene::DemoFull, 1, LoadNone, 60, 4000},
    {"full mix gov", 520, SessionScene::Stress, 1, LoadBrowse, 60, 4000, FxFull},
    {"voices gov", 520, SessionScene::StressVoices, 1, LoadNone, 60, 4000},
    {"presets full mix", 520, SessionScene::Presets, 1, LoadNone, 60, 4000, FxFull},
    {"songs", 520, SessionScene::Demo, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Songs},
    {"moves", 520, SessionScene::Stress, 1, LoadNone, 1200, 4000, FxFull, SessionParts::Moves},
    {"all at once", 520, SessionScene::AtOnce, 1, LoadNone, 120, 4000, FxPlain, SessionParts::AtOnce},
    {"vending", 520, SessionScene::Demo, 0, LoadNone, 60, 4000, FxPlain, SessionParts::Vending},   // the two heaviest songs that ship, without the governor and with it
    {"mirror", 520, SessionScene::Demo, 0, LoadNone, 60, 4000, FxPlain, SessionParts::Mirror},
    {"vending gov", 520, SessionScene::Demo, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Vending},
    {"mirror gov", 520, SessionScene::Demo, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Mirror},
    {"slots", 520, SessionScene::DemoFull, 0, LoadNone, 300, 4000, FxPlain, SessionParts::Slots},   // #1239: what a lane's own effects cost, a line a part; then beside the dearest mix there is, as the governor leaves it
    {"slots full mix gov", 520, SessionScene::Stress, 1, LoadNone, 300, 4000, FxFull, SessionParts::Slots},
    {"twelve effects gov", 520, SessionScene::Demo, 1, LoadNone, 200, 4000, FxPlain, SessionParts::Twelve},   // #1427: what the governor leaves of them
    {"views", 520, SessionScene::Views, 1, LoadViews, 600, 4000},
    {"engine views", 520, SessionScene::Engines, 1, LoadViews, 900, 4000},
};
const SessionRun kK12B[] = {   // DBOY_AHEAD_LOAD: does the load control, judging the block ahead too, give the effects back, and is no block late whatever a player does
    {"twelve effects gov", 520, SessionScene::Demo, 1, LoadNone, 200, 4000, FxPlain, SessionParts::Twelve},
    {"all at once", 520, SessionScene::AtOnce, 1, LoadNone, 120, 4000, FxPlain, SessionParts::AtOnce},
    {"moves", 520, SessionScene::Stress, 1, LoadNone, 1200, 4000, FxFull, SessionParts::Moves},
    {"vending gov", 520, SessionScene::Demo, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Vending},
    {"mirror gov", 520, SessionScene::Demo, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Mirror},
};
const SessionRun kK12C[] = {   // DBOY_FILL_LOAD: how slow the pages get
    {"moves", 520, SessionScene::Stress, 1, LoadNone, 1200, 4000, FxFull, SessionParts::Moves},
    {"all at once", 520, SessionScene::AtOnce, 1, LoadNone, 120, 4000, FxPlain, SessionParts::AtOnce},
    {"views", 520, SessionScene::Views, 1, LoadViews, 600, 4000},
};
// K13: up to four builds of one commit. K13 is DBOY_PACKED_SOUND, by hand first; K13B is main as it is, the same runs, and what the others are held against;
// K13C is DBOY_PLATE_FETCH and K13D is DBOY_PACKED_PANEL, each with the runs its question needs. Last the release, as on K12.
const SessionRun kK13[] = {
    {"play by hand", 520, SessionScene::Kept, 1, LoadByHand, 3600, 4000},
    {"demo full gov", 520, SessionScene::DemoFull, 1, LoadNone, 60, 4000},
    {"full mix gov", 520, SessionScene::Stress, 1, LoadBrowse, 60, 4000, FxFull},
    {"voices gov", 520, SessionScene::StressVoices, 1, LoadNone, 60, 4000},
    {"every engine gov", 520, SessionScene::Engines, 1, LoadNone, 60, 4000},   // STRING, GRAIN and the sampler, which no Starter has together
    {"songs", 520, SessionScene::Demo, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Songs},
    {"vending gov", 520, SessionScene::Demo, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Vending},
    {"mirror gov", 520, SessionScene::Demo, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Mirror},
    {"slots", 520, SessionScene::DemoFull, 0, LoadNone, 300, 4000, FxPlain, SessionParts::Slots},
    {"all at once", 520, SessionScene::AtOnce, 1, LoadNone, 120, 4000, FxPlain, SessionParts::AtOnce},
    {"hands gov", 520, SessionScene::Demo, 1, LoadNone, 200, 4000, FxPlain, SessionParts::Hands},
    {"every knob gov", 520, SessionScene::Stress, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Retune},
    {"reverbs", 520, SessionScene::Stress, 1, LoadNone, 200, 4000, FxFull, SessionParts::Reverbs},
    {"moves", 520, SessionScene::Stress, 1, LoadNone, 1200, 4000, FxFull, SessionParts::Moves},
    {"views", 520, SessionScene::Views, 1, LoadViews, 600, 4000},
};
const SessionRun kK13C[] = {
    {"reverbs", 520, SessionScene::Stress, 1, LoadNone, 200, 4000, FxFull, SessionParts::Reverbs},
};
const SessionRun kK13D[] = {
    {"demo full gov", 520, SessionScene::DemoFull, 1, LoadNone, 60, 4000},
    {"full mix gov", 520, SessionScene::Stress, 1, LoadBrowse, 60, 4000, FxFull},
    {"moves", 520, SessionScene::Stress, 1, LoadNone, 1200, 4000, FxFull, SessionParts::Moves},
    {"views", 520, SessionScene::Views, 1, LoadViews, 600, 4000},
};
// K14 (#1674): three builds of one commit. K14 has everything new switched on (DBOY_SMALL_SOUND, FINDS, KNOCK, BAD_LINE, ICE, COMB, BOW, RIDE), by hand first; K14B is
// DBOY_SMALL_SOUND alone and K14C is main as it is: both play K14's runs from kK14Own on. Last K14D, DBOY_SDRAM_BL1 on two runs, and the release.
const SessionRun kK14[] = {
    {"play by hand", 520, SessionScene::Kept, 1, LoadByHand, 3600, 4000},
    {"new effects gov", 520, SessionScene::Demo, 1, LoadNone, 200, 4000, FxPlain, SessionParts::NewFx},
    {"new pages gov", 520, SessionScene::Demo, 1, LoadNone, 100, 4000, FxPlain, SessionParts::NewPages},
    {"new world gov", 520, SessionScene::Demo, 1, LoadNone, 120, 4000, FxPlain, SessionParts::NewWorld},
    {"new engine gov", 520, SessionScene::Stress, 1, LoadNone, 140, 4000, FxPlain, SessionParts::NewEngine},
    {"demo full gov", 520, SessionScene::DemoFull, 1, LoadNone, 60, 4000},
    {"full mix gov", 520, SessionScene::Stress, 1, LoadBrowse, 60, 4000, FxFull},
    {"all at once", 520, SessionScene::AtOnce, 1, LoadNone, 120, 4000, FxPlain, SessionParts::AtOnce},
    {"voices gov", 520, SessionScene::StressVoices, 1, LoadNone, 60, 4000},
    {"every engine gov", 520, SessionScene::Engines, 1, LoadNone, 60, 4000},
    {"songs", 520, SessionScene::Demo, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Songs},
    {"vending gov", 520, SessionScene::Demo, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Vending},
    {"mirror gov", 520, SessionScene::Demo, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Mirror},
    {"twelve effects gov", 520, SessionScene::Demo, 1, LoadNone, 200, 4000, FxPlain, SessionParts::Twelve},
    {"slots", 520, SessionScene::DemoFull, 0, LoadNone, 300, 4000, FxPlain, SessionParts::Slots},
    {"hands gov", 520, SessionScene::Demo, 1, LoadNone, 200, 4000, FxPlain, SessionParts::Hands},
    {"every knob gov", 520, SessionScene::Stress, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Retune},
    {"moves", 520, SessionScene::Stress, 1, LoadNone, 1200, 4000, FxFull, SessionParts::Moves},
    {"views", 520, SessionScene::Views, 1, LoadViews, 600, 4000},
};
constexpr int kK14Own = 5, kK14Shared = (int)(sizeof(kK14) / sizeof(kK14[0])) - kK14Own;
const SessionRun* const kK14Bl1 = kK14 + kK14Own + 1;   // the full mix, and everything at once
// K15 (#1680): K15 has everything new switched on, by hand first. K15B is main with nothing staged and K15C is the last commit before the sound's code went small
// (#1709): both play kK15Shared of K15's runs, those that made it dear on K14, so the two give its price. Last the release.
const SessionRun kK15[] = {
    {"play by hand", 520, SessionScene::Kept, 1, LoadByHand, 3600, 4000},
    {"new pages gov", 520, SessionScene::Demo, 1, LoadNone, 120, 4000, FxPlain, SessionParts::NewPages},
    {"new world gov", 520, SessionScene::Demo, 1, LoadNone, 240, 4000, FxPlain, SessionParts::NewWorld},
    {"new engine gov", 520, SessionScene::Stress, 1, LoadNone, 140, 4000, FxPlain, SessionParts::NewEngine},
    {"new effects gov", 520, SessionScene::Demo, 1, LoadNone, 200, 4000, FxPlain, SessionParts::NewFx},
    {"full mix gov", 520, SessionScene::Stress, 1, LoadBrowse, 60, 4000, FxFull},
    {"all at once", 520, SessionScene::AtOnce, 1, LoadNone, 120, 4000, FxPlain, SessionParts::AtOnce},
    {"every engine gov", 520, SessionScene::Engines, 1, LoadNone, 60, 4000},
    {"songs", 520, SessionScene::Demo, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Songs},
    {"vending gov", 520, SessionScene::Demo, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Vending},
    {"mirror gov", 520, SessionScene::Demo, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Mirror},
    {"twelve effects gov", 520, SessionScene::Demo, 1, LoadNone, 200, 4000, FxPlain, SessionParts::Twelve},
    {"hands gov", 520, SessionScene::Demo, 1, LoadNone, 200, 4000, FxPlain, SessionParts::Hands},
    {"every knob gov", 520, SessionScene::Stress, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Retune},
    {"moves", 520, SessionScene::Stress, 1, LoadNone, 1200, 4000, FxFull, SessionParts::Moves},
    {"slots", 520, SessionScene::DemoFull, 0, LoadNone, 300, 4000, FxPlain, SessionParts::Slots},
    {"demo full gov", 520, SessionScene::DemoFull, 1, LoadNone, 60, 4000},
    {"voices gov", 520, SessionScene::StressVoices, 1, LoadNone, 60, 4000},
    {"views", 520, SessionScene::Views, 1, LoadViews, 600, 4000},
    {"engine views", 520, SessionScene::Engines, 1, LoadViews, 900, 4000},   // the pages polished since K12 (#1722)
};
constexpr int kK15Own = 5, kK15Shared = 10;
// K16 (#1776): what a player gets, then K16B, the same commit with DBOY_SOUND_IN_SRAM, LAMP and CREASE on kK16Shared of its runs (#1176), then the release. The heaviest scenes and every song again, then an hour of hands at random, six runs of ten minutes
// on a kept song in a folder of its own. No run waits for a person.
const SessionRun kK16[] = {
    {"new pages gov", 520, SessionScene::Demo, 1, LoadNone, 120, 4000, FxPlain, SessionParts::NewPages},
    {"new world gov", 520, SessionScene::Demo, 1, LoadNone, 240, 4000, FxPlain, SessionParts::NewWorld},
    {"new engine gov", 520, SessionScene::Stress, 1, LoadNone, 140, 4000, FxPlain, SessionParts::NewEngine},
    {"slots", 520, SessionScene::DemoFull, 0, LoadNone, 300, 4000, FxPlain, SessionParts::Slots},
    {"full mix gov", 520, SessionScene::Stress, 1, LoadBrowse, 60, 4000, FxFull},
    {"all at once", 520, SessionScene::AtOnce, 1, LoadNone, 120, 4000, FxPlain, SessionParts::AtOnce},
    {"every engine gov", 520, SessionScene::Engines, 1, LoadNone, 60, 4000},
    {"songs", 520, SessionScene::Demo, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Songs},
    {"vending gov", 520, SessionScene::Demo, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Vending},
    {"mirror gov", 520, SessionScene::Demo, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Mirror},
    {"twelve effects gov", 520, SessionScene::Demo, 1, LoadNone, 200, 4000, FxPlain, SessionParts::Twelve},
    {"every knob gov", 520, SessionScene::Stress, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Retune},
    {"hands 0 to 9", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 0},
    {"hands 10 to 19", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 10},
    {"hands 20 to 29", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 20},
    {"hands 30 to 39", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 30},
    {"hands 40 to 49", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 40},
    {"hands 50 to 59", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 50},
    {"views", 520, SessionScene::Views, 1, LoadViews, 600, 4000},
};
constexpr int kK16Own = 3, kK16Shared = 7;
// K17 (#1825): main as a player gets it, the release candidate. K14C's runs again, so main now is held against main then, every page and picture after its polish, and
// another hour of hands. K17B, if something new still waits for a card, plays kK17Shared of them with it on. Then the release.
const SessionRun kK17[] = {
    {"new pages gov", 520, SessionScene::Demo, 1, LoadNone, 120, 4000, FxPlain, SessionParts::NewPages},
    {"new world gov", 520, SessionScene::Demo, 1, LoadNone, 240, 4000, FxPlain, SessionParts::NewWorld},
    {"new engine gov", 520, SessionScene::Stress, 1, LoadNone, 140, 4000, FxPlain, SessionParts::NewEngine},
    {"new effects gov", 520, SessionScene::Demo, 1, LoadNone, 240, 4000, FxPlain, SessionParts::NewFx},
    {"slots", 520, SessionScene::DemoFull, 0, LoadNone, 300, 4000, FxPlain, SessionParts::Slots},
    {"full mix gov", 520, SessionScene::Stress, 1, LoadBrowse, 60, 4000, FxFull},
    {"all at once", 520, SessionScene::AtOnce, 1, LoadNone, 120, 4000, FxPlain, SessionParts::AtOnce},
    {"every engine gov", 520, SessionScene::Engines, 1, LoadNone, 60, 4000},
    {"songs", 520, SessionScene::Demo, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Songs},
    {"vending gov", 520, SessionScene::Demo, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Vending},
    {"mirror gov", 520, SessionScene::Demo, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Mirror},
    {"twelve effects gov", 520, SessionScene::Demo, 1, LoadNone, 200, 4000, FxPlain, SessionParts::Twelve},
    {"hands gov", 520, SessionScene::Demo, 1, LoadNone, 200, 4000, FxPlain, SessionParts::Hands},
    {"every knob gov", 520, SessionScene::Stress, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Retune},
    {"moves", 520, SessionScene::Stress, 1, LoadNone, 1200, 4000, FxFull, SessionParts::Moves},
    {"views", 520, SessionScene::Views, 1, LoadViews, 600, 4000},
    {"engine views", 520, SessionScene::Engines, 1, LoadViews, 900, 4000},
    {"hands 60 to 69", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 60},
    {"hands 70 to 79", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 70},
    {"hands 80 to 89", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 80},
    {"hands 90 to 99", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 90},
    {"hands 100 to 109", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 100},
    {"hands 110 to 119", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 110},
};
constexpr int kK17Own = 4, kK17Shared = 7;
// K18 (#1825): the next candidate, short. What K17's log asked for: songs saved and loaded while one plays, SOUNDS with the card's whole library, the effects' prices again, and
// new hands. The first two write the card in the two orders there are: the first new file of a start and the first look at PROJECTS each may read all the card's clusters.
const SessionRun kK18[] = {
    {"projects first", 520, SessionScene::Demo, 1, LoadNone, 60, 4000, FxPlain, SessionParts::Opens},
    {"saves and loads", 520, SessionScene::Kept, 1, LoadNone, 400, 4000, FxPlain, SessionParts::Saves},
    {"sound lists", 520, SessionScene::Demo, 1, LoadNone, 120, 4000, FxPlain, SessionParts::Lists},
    {"new effects gov", 520, SessionScene::Demo, 1, LoadNone, 240, 4000, FxPlain, SessionParts::NewFx},
    {"slots", 520, SessionScene::DemoFull, 0, LoadNone, 300, 4000, FxPlain, SessionParts::Slots},
    {"new engine gov", 520, SessionScene::Stress, 1, LoadNone, 180, 4000, FxPlain, SessionParts::NewEngine},
    {"full mix gov", 520, SessionScene::Stress, 1, LoadBrowse, 60, 4000, FxFull},
    {"songs", 520, SessionScene::Demo, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Songs},
    {"twelve effects gov", 520, SessionScene::Demo, 1, LoadNone, 200, 4000, FxPlain, SessionParts::Twelve},
    {"moves", 520, SessionScene::Stress, 1, LoadNone, 1200, 4000, FxFull, SessionParts::Moves},
    {"views", 520, SessionScene::Views, 1, LoadViews, 600, 4000},
    {"hands 120 to 129", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 120},
    {"hands 130 to 139", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 130},
    {"hands 140 to 149", 520, SessionScene::Kept, 1, LoadNone, 600, 4000, FxPlain, SessionParts::Random, 140},
};
struct Table { const char* id; const SessionRun* runs; int count; const char* then = nullptr; };   // then: the card's next build plays that one, or is a release if no table has the name
#define DBOY_TABLE(id, t, ...) {id, t, (int)(sizeof(t) / sizeof(t[0])), ##__VA_ARGS__}
// A card that compares builds of one commit: the first, then up to three more, each the same runs without the hands.
#define DBOY_NEXT_BUILD(id, t, then) {id, t + 1, (int)(sizeof(t) / sizeof(t[0])) - 1, then}
#define DBOY_BUILDS(id, t) DBOY_NEXT_BUILD(id "A", t, id "B"), DBOY_NEXT_BUILD(id "B", t, id "C"), DBOY_NEXT_BUILD(id "C", t, nullptr), {id, t, (int)(sizeof(t) / sizeof(t[0])), id "A"}
const Table kTables[] = {DBOY_BUILDS("K10", kK10), DBOY_BUILDS("K11", kK11),
                         DBOY_TABLE("K12B", kK12B, "K12C"), DBOY_TABLE("K12C", kK12C, "PLAY"), DBOY_TABLE("K12", kK12, "K12B"),   // (before K1: a name is found by how it begins)
                         DBOY_NEXT_BUILD("K13B", kK13, "K13C"), DBOY_TABLE("K13C", kK13C, "K13D"), DBOY_TABLE("K13D", kK13D, "PLAY"), DBOY_TABLE("K13", kK13, "K13B"),
                         {"K14B", kK14 + kK14Own, kK14Shared, "K14C"}, {"K14C", kK14 + kK14Own, kK14Shared, "K14D"}, {"K14D", kK14Bl1, 2, "PLAY"}, DBOY_TABLE("K14", kK14, "K14B"),
                         DBOY_TABLE("K18", kK18, "PLAY"),
                         {"K17B", kK17 + kK17Own, kK17Shared, "PLAY"}, DBOY_TABLE("K17", kK17, "K17B"),
                         {"K16B", kK16 + kK16Own, kK16Shared, "PLAY"}, DBOY_TABLE("K16", kK16, "K16B"),
                         {"K15B", kK15 + kK15Own, kK15Shared, "K15C"}, {"K15C", kK15 + kK15Own, kK15Shared, "PLAY"}, DBOY_TABLE("K15", kK15, "K15B"),
                         DBOY_TABLE("K9", kK9), DBOY_TABLE("K8", kK8), DBOY_TABLE("K7", kK7), DBOY_TABLE("K6", kK6), DBOY_TABLE("K4", kK4), DBOY_TABLE("K5", kK5), DBOY_TABLE("K3", kK3), DBOY_TABLE("K2", kK2), DBOY_TABLE("K1", kK1),
                         DBOY_TABLE("K0", kK0)};
const Table* gTable = kBoardSessions ? &kTables[(int)(sizeof(kTables) / sizeof(kTables[0])) - 1] : nullptr;   // K0. (A player's build names no table, so the linker leaves them all out)
bool gPoweredOn = false, gAwaitPower = false, gAgain = false, gActive = false;

// RTC backup registers: kept across a system reset while the board has power (VBAT or not), lost at power-off
constexpr uint32_t kMagic = 0x4B30524Eu;   // "K0RN"
void backupOpen() {
    RCC->APB4ENR |= RCC_APB4ENR_RTCAPBEN;
    (void)RCC->APB4ENR;
    PWR->CR1 |= PWR_CR1_DBP;
    while (!(PWR->CR1 & PWR_CR1_DBP)) {
    }
}
bool backupValid() { return RTC->BKP0R == kMagic; }
// BKP1R: the run the registers were set for; BKP2R: the bits below
constexpr uint32_t kBit520 = 1u, kBitMemory = 2u;   // (kBitMemory: test the SDRAM on the way up)

bool readRunFile(char* t, size_t cap) {   // NEMRUN.TXT: "K0" to start, "K0 next=N" after a run, "K0 done" at the end
    if (!card.readIfPresent("NEMRUN.TXT", t, cap)) return false;
    if (strncmp(t, "K4 done", 7) == 0) { snprintf(t, cap, "K5"); }   // one card: the automatic K4 runs, then K5 by hand
    for (const Table& tb : kTables)
        if (strncmp(t, tb.id, strlen(tb.id)) == 0) { gTable = &tb; return true; }
    return false;   // not a session this build knows
}
// The session is over: what NEMRUN.TXT says then. A card with more builds goes on with the next it holds: the bootloader installs what is in the root.
int sessionEnd(char* t, size_t cap) {
    char waits[40], root[40];
    for (const char* next = gTable->then; next;) {
        snprintf(waits, sizeof(waits), "_next/Drumboy_Pro_Fw_%s.bin", next);
        snprintf(root, sizeof(root), "Drumboy_Pro_Fw_%s.bin", next);
        const bool found = card.moveFile(waits, root);
        const char* after = nullptr;
        bool release = true;
        for (const Table& tb : kTables) if (strcmp(tb.id, next) == 0) { after = tb.then; release = false; }
        if (found && release) {   // a release writes NEMDIAG.TXT over at every STOP: the session's goes by its own name, and the release starts one
            card.moveFile("NEMDIAG.TXT", "NEMDIAG_CARD.TXT");
            card.append("NEMDIAG.TXT", "\r\n", 2);
        }
        if (found) return snprintf(t, cap, "%s\r\n", next);
        next = after;
    }
    return snprintf(t, cap, "%s done\r\n", gTable->id);
}
void saySkipped(int run) {
    char h[80];
    const int n = snprintf(h, sizeof(h), "\r\n=== %s run %d/%d did not finish (hang or power cut): skipped\r\n", gTable->id, run + 1, gTable->count);
    writeDiag(h, (size_t)n);
}

}  // namespace

int sessionClock(int buildMhz) {
    if (!kBoardSessions) return buildMhz;
    backupOpen();
    if (!backupValid()) return buildMhz;
    return (RTC->BKP2R & kBit520) ? 520 : 550;
}

bool sessionMemoryTest() { return kBoardSessions && backupValid() && (RTC->BKP2R & kBitMemory); }

const char* sessionId() { return kBoardSessions ? gTable->id : ""; }
bool sessionActive() { return kBoardSessions && gActive; }
static bool gDiagKeeps = false;
void diagKeeps() { gDiagKeeps = true; }
bool writeDiag(const char* text, size_t n) {
    constexpr const char* kFile = "NEMDIAG.TXT";
    char first[2];
    if (sessionActive() || (gDiagKeeps && card.readIfPresent(kFile, first, sizeof(first)))) return card.append(kFile, text, n);
    return card.rewriteIfPresent(kFile, text, n);
}
bool sessionAgain() { return gAgain; }
bool sessionPoweredOn() { return gPoweredOn; }
bool sessionAwaitingPower() { return gAwaitPower; }

void sessionHome() {
    char t[48];
    if (!kBoardSessions || !readRunFile(t, sizeof(t))) return;
    const int at = planRun(t, gTable->runs, gTable->count, false).index;
    if (at >= gTable->count) return;
    if (gTable->runs[at].parts >= SessionParts::Saves) playIn(kHandsHome);   // (Saves, Opens and Random: those that write songs)
}

const SessionRun* sessionBegin(int& index, int& count, bool& done) {
    char t[48];
    done = false;
    if (!kBoardSessions) return nullptr;
    // why this boot happened: power-on and brown-out set their flags; a reset (NVIC_SystemReset) sets only SFTRSTF. The backup registers are the second witness (lost at power-off), in case the bootloader cleared the flags.
    backupOpen();
    gPoweredOn = (resetFlags() & (RCC_RSR_PORRSTF | RCC_RSR_BORRSTF)) != 0 || !backupValid();
    gActive = readRunFile(t, sizeof(t));
    if (!gActive) {   // no session: forget anything a earlier one left
        backupOpen();
        RTC->BKP0R = 0;
        return nullptr;
    }
    const int kRunCount = gTable->count;
    count = kRunCount;
    const RunPlan plan = planRun(t, gTable->runs, kRunCount, !gPoweredOn && crashDrilling());
    index = plan.index;
    gAgain = plan.again;
    if (index >= kRunCount) {
        if (plan.skipped >= 0) {
            saySkipped(plan.skipped);
            char d[16];
            const int dn = sessionEnd(d, sizeof(d));
            card.rewriteIfPresent("NEMRUN.TXT", d, (size_t)dn);
            if (strstr(d, "done") == nullptr) NVIC_SystemReset();
        }
        done = true;
        RTC->BKP0R = 0;
        return nullptr;
    }
    const SessionRun& r = gTable->runs[index];
    if ((r.load & LoadPowerOn) && !gPoweredOn) {   // asks for the power cycle; NEMRUN.TXT keeps naming this run, so switching off is not a hang
        gAwaitPower = true;   // the backup registers stay set: a power-off clears them
        return &r;
    }
    const char last = gTable->id[strlen(gTable->id) - 1];
    if (last >= 'A' && last <= 'E' && last != kCardBuild[0] && !gPoweredOn) {   // the bootloader did not see the next build after a reset: it will after a power cycle
        gAwaitPower = true;
        return &r;
    }
    const uint32_t want = r.mhz == 520 ? kBit520 : 0u;
    const uint32_t have = SystemCoreClock < 535000000u ? kBit520 : 0u;
    if (want != have && !(backupValid() && RTC->BKP1R == (uint32_t)index)) {   // once per run: if the restart did not take, play it as it is
        RTC->BKP0R = kMagic;
        RTC->BKP1R = (uint32_t)index;
        RTC->BKP2R = want;
        NVIC_SystemReset();
    }
    // A run that never finished (a hang, or power cut while it played) is logged and skipped: NEMRUN.TXT already names the next one
    // while this one plays, so a power cycle moves on instead of hanging in the same place again.
    if (plan.skipped >= 0) saySkipped(plan.skipped);
    char w[40];
    const int n = (r.load & LoadByHand)   // a person's run comes back after a power cut, until they end it: it is never skipped as a hang
                      ? snprintf(w, sizeof(w), "%s next=%d\r\n", gTable->id, index)
                      : snprintf(w, sizeof(w), "%s next=%d running=%d\r\n", gTable->id, index + 1, index);
    card.rewriteIfPresent("NEMRUN.TXT", w, (size_t)n);
    return &r;
}

void sessionFinish(int index, const char* block, size_t n) {
    if (!kBoardSessions) return;
    writeDiag(block, n);
    char t[32];
    const int next = index + 1;
    const int kRunCount = gTable->count;
    const int len = next >= kRunCount ? sessionEnd(t, sizeof(t)) : snprintf(t, sizeof(t), "%s next=%d\r\n", gTable->id, next);
    card.rewriteIfPresent("NEMRUN.TXT", t, (size_t)len);
    if (next >= kRunCount) {
        RTC->BKP0R = 0;   // the next boot is the build as it is, and shows K0 DONE from the file
    } else {
        const SessionRun& r = gTable->runs[next];
        RTC->BKP0R = kMagic;
        RTC->BKP1R = (uint32_t)next;
        RTC->BKP2R = (r.mhz == 520 ? kBit520 : 0u) | (r.load & LoadMemory ? kBitMemory : 0u);
    }
    NVIC_SystemReset();
}

}  // namespace board
