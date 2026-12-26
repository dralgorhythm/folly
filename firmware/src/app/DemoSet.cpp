// THE DEMO SET (D02 #177): the performable set on the v10 model. Its content is a matter of taste, so changing it is the owner's call; the
// factory builders (FactoryProjects.cpp) are X06's and are regenerated on their own.
#include <string.h>

#include <initializer_list>

#include "app/Cards.h"
#include "app/FactoryKits.h"
#include "app/FxSettings.h"
#include "app/Kit.h"
#include "app/Model.h"
#include "app/Params.h"
#include "app/Row.h"
#include "app/SampleLib.h"
#include "app/Spelling.h"
#include "engines/ColourParams.h"
#include "engines/Fm.h"
#include "engines/Prism.h"
#include "engines/Registry.h"
#include "worlds/Sandpile.h"
#include "app/Deck.h"
#include "app/Energy.h"
#include "app/OldLfo.h"

namespace app {

// ---- THE DEMO SET (D02 #177): the performable set's skeleton on the v10 model.
// Ten lanes, one sound each (1, 2, 3 and 5 are recordings with the card in: cardDrums): 1 KICK, 2 CLAP (Drum); 3 HAT, 4 RIDE (Metal); 5 PERC (sampler); 6 TOM (Modal); 7 BASS, 8 STAB (Cathode);
// 9 BELL (FM); 10 AIR (sampler). Four 4-bar Grounds: 1 "loose" 100 swung, 1b "build" 116, 2 "break" (no kick, the relative major's chords),
// 3 "tight" 124 straight. World A is Fireflies (HAT both ways, RIDE, BELL), world B Sandpile (PERC the trickle, TOM the avalanches as
// marimba runs). The sound brief: the drums DRIFT and the hat runs 12 against 16 while the set is loose, and
// both straighten in Ground 3, where BASS, STAB and AIR pump under the kick (DUCK). The lanes the set brings in later start muted. Cathode and sampler sounds come from DEMO V0 (lanes 1, 2, 4, 5 there) until those engines are registry rows (X04 phase 2).
// Boot loads it when there is no project (L17). D03 and D04 grow it; the script is tests/play/scripts/demo.play.
namespace {
enum DemoLane { D_KICK, D_CLAP, D_HAT, D_RIDE, D_PERC, D_TOM, D_BASS, D_STAB, D_BELL, D_TUNE, kDemoLanes };
static_assert(kDemoLanes == cap::kLanes, "the set has a sound on every lane");
enum DemoGround { G_LOOSE, G_BUILD, G_BREAK, G_TIGHT, kDemoGrounds };
constexpr int kDemoBars = 4;                 // PRINT needs a phrase: 64-step lanes
constexpr int kDemoSteps = kDemoBars * cap::kStepsPerBar;
// Fireflies' seed and Ground 1's MISCHIEF (1 of 127, a 0.2% chance per flash): with the set's script, Mischief fires once in 88 bars, in bar 21,
// inside the bars PRINT keeps at 24.4 (feel test 11). From a scan of seeds 1 to 320 with MISCHIEF 1 to 8 (D04, 2026-12-21): of the seeds that fire
// once inside bars 21 to 24, the first that keeps every PRINT and feel check green.
constexpr uint32_t kFirefliesSeed = 156;
constexpr uint8_t kLooseMischief = 1;
// Sandpile's seed: with "Fill writer" from PLAY, the 16 phrases of a 64-bar run release (cells) 12 11 11 2 10 2 19 9 21 16 3 2 3 1 7 78. The
// first avalanche the set lets you hear (bars 25 to 28) is a real one, the break loads quietly, and the phrase ending bar 64 is the set's
// biggest by 3.7 times (a scan of seeds 1 to 20,000 with the demo deputy's bounds, 2026-12-20). Holds while the world runs on from PLAY.
constexpr uint32_t kSandpileSeed = 4865;
constexpr int kSwing58 = 16, kSwing54 = 8;
constexpr int16_t kStabCutoff = 300, kStabListen = 1000;   // STAB's resting cutoff (of 1000) and how far Sandpile TENSION opens it
// The mix: COLOUR LEVEL in 0.1 dB per lane, from renders of each lane alone on the lean voice, the board's (never the plain host render_song: it
// plays every engine row as a sine). 2026-12-22, after it was heard as harsh and unbalanced: the kick leads but isn't the whole mix, HAT and
// RIDE hold the top, and BELL (darker, lower, nearer the middle) no longer fills 1 to 8 kHz by itself.
constexpr int16_t kLevel[kDemoLanes] = {-80, -83, -20, -91, 60, 60, 60, -117, -148, -85};
constexpr uint8_t kPercUnder = 43, kTomUnder = 44;   // PERC's and TOM's own steps, under Sandpile
constexpr int16_t kDrift = 250;     // KICK, CLAP and HAT while the set is loose (COLOUR DRIFT, per mille); Ground 3 locks it off but on CLAP
constexpr int16_t kDuck[kDemoLanes] = {0, 0, 0, 0, 0, 0, 700, 750, 0, 450};   // COLOUR DUCK under the kick; Ground 3's kicks raise the depth
// The room (2026-12-21, C2): the kick, the bass and the stab hold the middle; the two worlds' lanes sit either side of it, and the tune, the
// bell and the tom share one long room.
constexpr int16_t kPan[kDemoLanes] = {0, 0, 300, -450, 650, -400, 0, 0, 300, -150};
constexpr int16_t kReverb[kDemoLanes] = {0, 160, 0, 120, 200, 300, 0, 220, 420, 520}, kDelay[kDemoLanes] = {0, 0, 0, 0, 250, 0, 0, 160, 260, 280};
// COLOUR FILTER (per mille, 0 open): the closed hat thinned from below, the marimba and the bell darker, so the tune and the cymbals have the top
constexpr int16_t kFilter[kDemoLanes] = {0, 0, 200, 0, 0, -250, 0, 0, -260, 0};
// COLOUR LOUD: how loud each runs into DRIVE on its own pattern, as tools/phrase_level.py measures a preset's (TOM: the preset's)
constexpr uint8_t kLoud[kDemoLanes] = {9, 17, 26, 27, 51, 21, 28, 14, 19, 22};
// TOM's avalanches come at velocities 20 to 73 and its LEVEL is set for them, so a tap, at 100, stood over the whole song (#1619): a hard hit is held down
constexpr int16_t kTomDrive = 400, kTomHeld = -600;
constexpr int16_t kPercTrim = 140;   // 0.1 dB: the trickle's hits are soft, and LEVEL alone left it 44 dB under the mix
constexpr int16_t kBellIndex = 280;   // FM INDEX (of 1000): at the preset's 450 the bell alone filled 2 to 8 kHz
constexpr int kClapLate = 5;        // ticks: the clap sits behind the beat

// A rhythm as it reads, repeated over the lane: x a hit, X an accent, o a quiet one, . nothing. Each hit is on the lane's resting position (app/Spelling.h
// placeStep), so the lane's ROOT and PITCH are set before this.
void steps(const Project& pj, Ground& g, int lane, const char* hits, int len = kDemoSteps) {
    LaneHead& h = g.lanes[lane];
    h.len = (uint8_t)len;
    const int n = (int)strlen(hits);
    for (int i = 0; i < len; ++i) {
        const char c = hits[i % n];
        if (c == '.') continue;
        StepCore& st = stepAt(g, lane, i);
        placeStep(pj, g, lane, i);
        st.vel = c == 'X' ? 124 : c == 'o' ? 64 : 100;
    }
}

void onWorld(Ground& g, int lane, int slot, int channel, uint8_t combine = COMB_WORLD) {
    LaneHead& h = g.lanes[lane];
    h.source = SRC_WORLD;
    h.world = (uint8_t)slot;
    h.channel = (uint8_t)channel;
    h.combine = combine;
    h.len = kDemoSteps;
}

// Bass and chords follow the Ground's chord (design section 14, PITCH = CHORD): a step's note is a chord tone counted from the root (0 the
// root, 2 the fifth), so the progression moves them and nobody re-enters notes. `tones` repeats over the hits; `wholeChord` sounds the chord.
void chordLane(const Project& pj, Ground& g, int lane, const char* hits, const int8_t* tones, int nTones, bool wholeChord = false) {
    LaneHead& h = g.lanes[lane];
    h.pitch = (uint8_t)Follow::Chord;   // (before its notes: they are written as the lane counts)
    steps(pj, g, lane, hits);
    int k = 0;
    for (int i = 0; i < kDemoSteps; ++i) {
        StepCore& st = stepAt(g, lane, i);
        if (!stepOn(st)) continue;
        setStepNotch(pj, g, lane, i, tones[(k++) % nTones]);
        st.gate = h.gate;
        // a chord step on a CHORD lane plays the Ground's whole chord, STACK deep and voice-led (Harmony::stepNotes); the type is a flag
        if (wholeChord) setLock(g, stepPos(lane, i), lockKeyOfStep(LS_CHORD), 1);
    }
}

// The Ground's progression: four chords a bar each, as degrees of A minor (0 is I). BORROW takes the chord from A major (T33 as
// amended 2026-12-20: Ground 1 Am D Am G, 1b Am G F G, the break F G Am G (F Lydian's float on A minor's notes), Ground 3 Am F C G).
void progression(Ground& g, const uint8_t (&degrees)[kDemoBars], int borrowSlot = -1) {
    Progression& p = g.prog;
    for (int i = 0; i < kDemoBars; ++i) p.slots[i] = {degrees[i], (uint8_t)(i == borrowSlot ? kSlotBorrow : 0)};
    p.length = kDemoBars;
    p.rate = 1;
    p.advance = ADV_BAR;
}

// The tune, written: one four-bar line that the set tells four times. Ground 1 has only its answers (two notes over the borrowed D and the G), 1b
// the whole line starting late in each bar, the break the line in full, long notes over F Lydian, and Ground 3 the same notes chopped to 16ths.
// Semitones from A4, IN KEY: the lane's own notes, fitted to the scale as they play. Each sounds as it is written here, so the one note outside
// A minor, the F sharp over the borrowed D, is kept (keepStep) and sounds an F sharp (before issue 1935 a step could not hold it, and it sounded an F
// against the chord's F sharp). The G at the end of the break leads back to the E it starts on.
struct TuneNote { uint8_t step; int8_t note; uint8_t gate; };   // gate: 32nds of a step, 127 about four steps
void tune(const Project& pj, Ground& g, int which) {
    static constexpr TuneNote kLoose[] = {{18, 9, 127}, {24, 7, 127}, {50, 5, 127}, {56, 2, 127}};
    static constexpr TuneNote kBuild[] = {{2, 7, 127}, {10, 3, 127}, {18, 2, 127}, {26, 5, 90}, {34, 0, 127}, {40, 7, 90}, {44, 3, 90}, {48, 2, 127}, {56, -2, 127}};
    static constexpr TuneNote kBreak[] = {{0, 7, 127}, {6, 3, 120}, {10, 5, 127}, {16, 2, 127}, {26, 5, 127}, {32, 3, 127}, {38, 7, 120}, {42, 12, 127},
                                          {48, 10, 127}, {56, 5, 120}, {60, 7, 110}};
    static constexpr TuneNote kTight[] = {{0, 12, 40}, {3, 7, 30}, {6, 10, 30}, {10, 7, 60}, {16, 12, 40}, {19, 8, 30}, {22, 7, 30}, {26, 3, 60}, {32, 7, 40}, {35, 10, 30},
                                          {38, 3, 30}, {42, 7, 60}, {48, 10, 40}, {51, 5, 30}, {54, 2, 30}, {58, 5, 40}, {62, 7, 40}};
    const TuneNote* n = which == G_LOOSE ? kLoose : which == G_BUILD ? kBuild : which == G_BREAK ? kBreak : kTight;
    const size_t count = which == G_LOOSE ? sizeof kLoose : which == G_BUILD ? sizeof kBuild : which == G_BREAK ? sizeof kBreak : sizeof kTight;
    LaneHead& h = g.lanes[D_TUNE];
    h.len = kDemoSteps;
    h.pitch = (uint8_t)Follow::InKey;
    h.root = 69;   // A4
    for (size_t i = 0; i < count / sizeof(TuneNote); ++i) {
        StepCore& st = stepAt(g, D_TUNE, n[i].step);
        setStepNotch(pj, g, D_TUNE, n[i].step, n[i].note);
        if (scaleNote(h.root + n[i].note, pj.key, pj.scale) != h.root + n[i].note) keepStep(g, D_TUNE, n[i].step);   // (outside the key: IN KEY would move it)
        setStepOn(st, true);
        st.vel = i % 4 == 0 ? 112 : 96;
        st.gate = n[i].gate;
    }
}

// Steps that play only from LIFT up (l) or at PEAK (p), quieter than the beat they decorate
void waiting(const Project& pj, Ground& g, int lane, const char* bar) {
    for (int i = 0; i < g.lanes[lane].len; ++i) {
        const char c = bar[i % cap::kStepsPerBar];
        StepCore& st = stepAt(g, lane, i);
        if (c == '.' || stepOn(st)) continue;
        placeStep(pj, g, lane, i);
        st.vel = 72;
        st.energy = packEnergy(c == 'l' ? EN_LIFT : EN_PEAK, EN_PEAK, 1);
    }
}

void demoGround(const Project& pj, Ground& g, int which) {
    makeGround(g);
    g.bars = kDemoBars;
    g.bpm = which == G_LOOSE ? kFollowBpm : which == G_TIGHT ? 124 : 116;   // Ground 1 follows the project (100, 58%)
    g.swing = which == G_LOOSE ? kFollowSwing : which == G_TIGHT ? 0 : kSwing54;
    WorldSetup& a = g.worlds[0];
    a.type = core::unit::Fireflies;
    static const uint8_t kScattered[] = {64, 44, 0, 127};     // Fireflies' "Scattered" (worlds/Fireflies.cpp; the model links no world code)
    static_assert(sizeof kScattered == sizeof a.knobs, "a world's knobs");
    memcpy(a.knobs, kScattered, sizeof a.knobs);
    a.seed = kFirefliesSeed;
    a.mischief = which == G_LOOSE ? kLooseMischief : 0;   // the one surprise, in Ground 1
    WorldSetup& b = g.worlds[1];
    b.type = core::unit::Sandpile;
    static const uint8_t kFillWriter[] = {40, 96, 127, 80};   // Sandpile's "Fill writer" (worlds/Sandpile.cpp)
    memcpy(b.knobs, kFillWriter, sizeof b.knobs);
    b.seed = kSandpileSeed;

    static const uint8_t kLoose[kDemoBars] = {0, 3, 0, 6}, kBuild[kDemoBars] = {0, 6, 5, 6}, kBreak[kDemoBars] = {5, 6, 0, 6},
                         kTight[kDemoBars] = {0, 5, 2, 6};
    if (which == G_LOOSE) progression(g, kLoose, 1);   // IV borrowed: D major in A minor
    else progression(g, which == G_BUILD ? kBuild : which == G_BREAK ? kBreak : kTight);
    if (which != G_BREAK) steps(pj, g, D_KICK, "X...x...x...x...");
    if (which == G_BUILD || which == G_TIGHT) {   // Ground 1's are played by hand, then recorded
        steps(pj, g, D_CLAP, "....x.......x...");
        for (int i = 0; i < kDemoSteps; ++i) stepAt(g, D_CLAP, i).micro = kClapLate;
    }
    if (which == G_LOOSE) steps(pj, g, D_HAT, "..x.o.x.o.x.", 12);   // 3 against 4: the loop comes round a beat early every bar
    else steps(pj, g, D_HAT, which == G_BREAK ? "..o...o...o...x." : "o.x.o.x.o.x.o.xo");
    onWorld(g, D_HAT, 0, 0, COMB_BOTH);
    onWorld(g, D_RIDE, 0, 1);
    onWorld(g, D_PERC, 1, worlds::sandpile::kGrain);
    onWorld(g, D_TOM, 1, worlds::sandpile::kSlip);
    onWorld(g, D_BELL, 0, 2);
    g.lanes[D_BASS].root = 33;   // A1
    g.lanes[D_BASS].gate = 12;
    static const int8_t kBassTones[] = {0, 0, 0, 2, 0, 0};   // the root, with a fifth on the bar's fourth hit
    chordLane(pj, g, D_BASS, which == G_BREAK ? "x.......x......." : "x..x..x.x..x..x.", kBassTones, 6);
    g.lanes[D_STAB].root = 57;   // A3
    g.lanes[D_STAB].gate = which == G_BREAK ? 90 : 10;
    static const int8_t kRoot[] = {0};
    if (which == G_BUILD) chordLane(pj, g, D_STAB, "......x.........", kRoot, 1, true);
    if (which == G_BREAK) chordLane(pj, g, D_STAB, "x...............", kRoot, 1, true);
    if (which == G_TIGHT) chordLane(pj, g, D_STAB, "..x...x...x..x..", kRoot, 1, true);
    LaneHead& bell = g.lanes[D_BELL];   // the Fireflies arpeggio: chord tones either side of the root, a slip now and then (STRAY)
    bell.pitch = (uint8_t)Follow::Chord;
    bell.root = 57;   // A3, sitting an octave up (BASE 3 chord tones): the hits walk A4 to a ninth either side
    bell.base = 3;
    bell.range = 4;
    bell.stray = 10;
    LaneHead& tom = g.lanes[D_TOM];     // the contrast: avalanches walk the scale and never chase the chords
    tom.pitch = (uint8_t)Follow::Key;
    tom.root = 57;    // A3
    tom.range = 3;
    // what the World lanes play when a player takes them out of it: soft, and quiet under the World that plays them now
    steps(pj, g, D_RIDE, "o...o...o..oo...");
    steps(pj, g, D_PERC, "..o...o.o...o...");
    steps(pj, g, D_TOM, "..........o.....");
    steps(pj, g, D_BELL, "......x.....o...");
    for (int i = 0; i < kDemoSteps; ++i) {   // (softer than `o`: both are mixed for a World that taps them lightly)
        if (StepCore& st = stepAt(g, D_PERC, i); stepOn(st)) st.vel = kPercUnder;
        if (StepCore& st = stepAt(g, D_TOM, i); stepOn(st)) st.vel = kTomUnder;
    }
    tune(pj, g, which);
    if (which == G_TIGHT) {   // tight: no drift on the machine half, and the kick drives the pump
        const int duck = lockKeyOf(core::ParamId{core::unit::FxComp, (uint8_t)kFxDuckDepth}, core::unit::Drum);
        for (const int lane : {(int)D_KICK, (int)D_HAT})
            for (int i = 0; i < kDemoSteps; ++i)
                if (stepOn(stepAt(g, lane, i))) setLock(g, stepPos(lane, i), (uint8_t)(kLockColour + engines::colour::DRIFT), 0);
        for (int i = 0; i < kDemoSteps; ++i)
            if (duck >= 0 && stepOn(stepAt(g, D_KICK, i))) setLock(g, stepPos(D_KICK, i), (uint8_t)duck, 100);
    }
    // ENERGY down at BREAK, or a drain (SHIFT + FILL): the floor and the stab step out, and only the kick on the Ground's own one stays. The
    // break is stripped already.
    if (which != G_BREAK)
        for (const int lane : {(int)D_KICK, (int)D_CLAP, (int)D_STAB})
            for (int i = lane == D_KICK ? 1 : 0; i < kDemoSteps; ++i) {
                StepCore& st = stepAt(g, lane, i);
                if (stepOn(st)) st.energy = packEnergy(EN_GROUND, energyHi(st), ratchet(st));
            }
    // ENERGY up: a few hits wait for LIFT, and a few more for PEAK (FILL is PEAK too). Ground 1's claps are played by hand, so none wait there.
    static constexpr int kWaits[] = {D_KICK, D_CLAP, D_HAT}, kWaitLanes = sizeof kWaits / sizeof kWaits[0];
    static const char* const kWaiting[kDemoGrounds][kWaitLanes] = {   // a bar of KICK, CLAP and HAT: l from LIFT, p at PEAK, only where the lane has no hit
        {"..........l....p", nullptr, nullptr},
        {"..........l....p", ".......l.p......", "...l...p...l...p"},
        {nullptr, nullptr, "l...l...l...l..."},
        {".......p..l...l.", ".......l.p....l.", ".l.....p.l...p.."},
    };
    for (int k = 0; k < kWaitLanes; ++k) if (kWaiting[which][k]) waiting(pj, g, kWaits[k], kWaiting[which][k]);
}

// Copies that stand on the stack only while they are used: a page's key can lead to makeDemo from deep down (tools/stack_check.py).
[[gnu::noinline]] void soundsFromV0(Project& pj) {
    struct From { int lane, v0; };   // the sounds that come from DEMO V0, and the lane each was on there
    static constexpr From kFrom[] = {{D_PERC, 1}, {D_BASS, 0}, {D_STAB, 3}, {D_TUNE, 4}};   // (STAB keeps V0's sends; its voice is PRISM's below)
    constexpr int kKept = (int)(sizeof(kFrom) / sizeof(kFrom[0]));
    const Sound kept[kKept] = {pj.sounds[kFrom[0].v0], pj.sounds[kFrom[1].v0], pj.sounds[kFrom[2].v0], pj.sounds[kFrom[3].v0]};   // (not all ten: 2 KB of the stack)
    const FxSettings fx = pj.fx;
    for (int i = 0; i < kKept; ++i) {
        const From& f = kFrom[i];
        pj.sounds[f.lane] = kept[i];
        memcpy(pj.fx.amp[f.lane], fx.amp[f.v0], sizeof fx.amp[0]);
        memcpy(pj.fx.send[f.lane], fx.send[f.v0], sizeof fx.send[0]);
    }
}
[[gnu::noinline]] void freshFx(Project& pj, std::initializer_list<int> lanes) {
    FxSettings fresh;
    defaultFx(fresh);
    for (const int l : lanes) {
        memcpy(pj.fx.amp[l], fresh.amp[l], sizeof fresh.amp[0]);
        memcpy(pj.fx.send[l], fresh.send[l], sizeof fresh.send[0]);
    }
}

// The four drums the set opens with, as recordings from our packs (chosen by ear, #1550). Each lane keeps its place, sends, DUCK
// and DRIFT, and stands as loud as the sound it had (tests/app/test_demo_drums.cpp). With any of the four not on the card, or no card in, the set
// plays the firmware's own: a kit is heard whole or not at all.
[[gnu::noinline]] void cardDrums(Project& pj) {
    using namespace engines;
    static constexpr struct { uint8_t lane; const char* sample; int16_t drive, loud, level, trim; } kDrums[] = {
        {D_KICK, "BARN DRUMS/Parade Kick.wav", 250, 15, 60, 6},
        {D_CLAP, "BARN DRUMS/Fat Snare.wav", 300, 19, 45, 0},
        {D_HAT, "VAULT DRUMS/Dirty Hat.wav", 0, 21, -83, 0},
        {D_PERC, "VAULT DRUMS/Glitch Spill.wav", 0, 24, 60, 35},
    };
    constexpr int kCount = (int)(sizeof kDrums / sizeof kDrums[0]);
    const SampleLib* const lib = sampleLib();
    int at[kCount];
    for (int i = 0; i < kCount; ++i)
        if ((at[i] = lib ? lib->find(kDrums[i].sample) : -1) < 0) return;
    for (int i = 0; i < kCount; ++i) {
        const auto& d = kDrums[i];
        const Sound& was = pj.sounds[d.lane];
        Sound s;
        makeSound(s, core::unit::Sampler, paramsOf);
        defaultSampler(s.params);
        s.params[0] = (int16_t)at[i];
        s.priority = was.priority;
        s.role = was.role;
        s.trim = d.trim;
        for (const int c : {(int)colour::PAN, (int)colour::REVERB, (int)colour::DELAY, (int)colour::DRIFT, (int)colour::DUCK}) s.colour[c] = was.colour[c];
        s.colour[colour::DRIVE] = d.drive;
        s.colour[colour::LOUD] = d.loud;
        s.colour[colour::LEVEL] = d.level;
        putKitSound(pj.sounds[d.lane], s);   // (the lane keeps its mute and MIDI)
    }
}
}  // namespace

bool makeDemo(Project& pj) {
    bool found = true;   // every preset named below
    makeDemoV0(pj);   // the Cathode and sampler sounds and the effects; everything else is rebuilt here
    uint8_t midiCh[cap::kLanes], midiNote[cap::kLanes];
    for (int l = 0; l < cap::kLanes; ++l) { midiCh[l] = pj.sounds[l].midiCh; midiNote[l] = pj.sounds[l].midiNote; }
    soundsFromV0(pj);
    using namespace engines;
    found &= enginePreset(pj.sounds[D_KICK], core::unit::Drum, "KICK");
    found &= enginePreset(pj.sounds[D_CLAP], core::unit::Drum, "CLAP");
    found &= enginePreset(pj.sounds[D_HAT], core::unit::Metal, "CLOSED HAT");
    found &= enginePreset(pj.sounds[D_RIDE], core::unit::Metal, "CYMBAL");
    found &= enginePreset(pj.sounds[D_TOM], core::unit::Modal, "MARIMBA");
    found &= enginePreset(pj.sounds[D_BELL], core::unit::Fm, "BELL");
    pj.sounds[D_BELL].params[fm::INDEX] = kBellIndex;
    {   // STAB: PRISM's seven-saw HYPER (the Justice/hyperpop stab), its cutoff set low so the listen below opens it
        const uint8_t ch = pj.sounds[D_STAB].midiCh, note = pj.sounds[D_STAB].midiNote;
        found &= enginePreset(pj.sounds[D_STAB], core::unit::Prism, "HYPER");
        pj.sounds[D_STAB].midiCh = ch;
        pj.sounds[D_STAB].midiNote = note;
        pj.sounds[D_STAB].params[prism::CUTOFF] = kStabCutoff;
    }
    {   // TUNE: a sine with a slow swell and a shake, like an ondes (the Starter kit Night Map's lead)
        Sound& s = pj.sounds[D_TUNE];
        found &= enginePreset(s, core::unit::Prism, "SAW BASS");
        static constexpr struct { uint8_t key; int16_t v; } kOndes[] = {{prism::SHAPE, 0}, {prism::TIMBRE, 0}, {prism::SUB, 0}, {prism::CUTOFF, 450},
            {prism::RESO, 0}, {prism::FTYPE, 0}, {prism::FENV, 0}, {prism::DRIVE, 0}, {prism::ATTACK, 80}, {prism::DECAY, 4000}, {prism::SUSTAIN, 850},
            {prism::RELEASE, 700}, {prism::LFO_RATE, 560}, {prism::LFO_DEPTH, 80}, {prism::TUNE, 600}};
        for (const auto& k : kOndes) s.params[k.key] = k.v;
        s.preset = -1;
    }
    for (const int l : {(int)D_KICK, (int)D_CLAP, (int)D_HAT, (int)D_RIDE, (int)D_TOM, (int)D_BELL, (int)D_TUNE}) {
        pj.sounds[l].midiCh = midiCh[l];
        pj.sounds[l].midiNote = midiNote[l];
    }
    freshFx(pj, {D_KICK, D_CLAP, D_HAT, D_RIDE, D_TOM, D_BELL, D_TUNE});
    for (int l = 0; l < cap::kLanes; ++l) pj.sounds[l].mute = 0;
    for (const int l : {(int)D_RIDE, (int)D_PERC, (int)D_TOM, (int)D_BELL}) pj.sounds[l].mute = 1;   // the set brings them in (bars 9, 25)
    pj.sounds[D_STAB].voices = 3;   // chords
    // What a lane is called where its sound has no name, and which lanes a card for the drums, a bass or a chord finds. (TOM and BELL have none: a
    // role would move their PITCH AUTO off the notes their worlds play.)
    static constexpr Role kLaneRole[kDemoLanes] = {Role::Kick, Role::Snare, Role::Hat, Role::Ride, Role::Perc, Role::None, Role::Bass, Role::Chord, Role::None, Role::Lead};
    for (int l = 0; l < kDemoLanes; ++l) pj.sounds[l].role = (uint8_t)kLaneRole[l];
    for (int l = 0; l < cap::kLanes; ++l) {
        pj.sounds[l].colour[engines::colour::LEVEL] = kLevel[l];
        pj.sounds[l].colour[engines::colour::LOUD] = kLoud[l];
        pj.sounds[l].colour[engines::colour::DUCK] = kDuck[l];
        pj.sounds[l].colour[engines::colour::PAN] = kPan[l];
        pj.sounds[l].colour[engines::colour::FILTER] = kFilter[l];
        pj.sounds[l].colour[engines::colour::REVERB] = kReverb[l];
        pj.sounds[l].colour[engines::colour::DELAY] = kDelay[l];
    }
    for (const int l : {(int)D_KICK, (int)D_CLAP, (int)D_HAT}) pj.sounds[l].colour[engines::colour::DRIFT] = kDrift;
    pj.sounds[D_PERC].trim = kPercTrim;
    pj.sounds[D_PERC].colour[engines::colour::BITS] = 213;   // about 8 bits: grit you hear, not silence at the trickle's level   // digital grit in the organic groove (the glitch pole, as a thread)
    cardDrums(pj);
    pj.fx.comp[kFxDuckDepth] = 0;   // no pump until Ground 3's kicks lock it up
    // The set's listens: BELL's FM INDEX follows Fireflies' SPREAD (D03), so the bell is bright while the swarm is scattered and turns pure as
    // it locks; STAB's PRISM CUTOFF follows Sandpile's TENSION (D04, feel test 10), so the stab opens as the pile loads toward an avalanche.
    pj.sounds[D_BELL].movers[0] = moverOn(moverWorld(0, 2), 0, 600);
    pj.sounds[D_STAB].movers[2] = moverOn(moverWorld(1, 0), 2, kStabListen);
    pj.sounds[D_TOM].colour[engines::colour::DRIVE] = kTomDrive;
    pj.sounds[D_TOM].movers[0] = moverOn(MSRC_VEL, MTGT_LEVEL, kTomHeld, MFOL_PER_HIT);
    // BELL through DELAY's BROKEN TOY, its TONE down from 800: the broken echo is heard and the bell's lane stands no louder
    putLaneEffect(pj, D_BELL, 0, {core::unit::LaneDelay, {500, 2, 11, 500, 600, 450, 0, 400, 750}});
    strcpy(pj.name, "DEMO");
    pj.bpm = 100;
    pj.swing = kSwing58;
    pj.key = 9;     // A
    pj.scale = 2;   // MINOR
    for (Ground& g : pj.grounds) makeGround(g);
    for (int i = 0; i < kDemoGrounds; ++i) demoGround(pj, pj.grounds[i], i);
    for (Ground& g : pj.grounds) g.lanes[D_KICK].energy = defaultResponse(Role::Kick);   // the kick holds the floor under FILL
    // the hand (demo-plan 1a): a World Move (organic to locked), a Dare (awkward), a glitch Move and a throw, on the first four lane keys: together they
    // reach all three places of the table
    constexpr uint16_t kHand[] = {cardId("M01"), cardId("D01"), cardId("M13"), cardId("M02"),   // Fireflies Wake, Nothing on the One, Chop It Up, Throw It to the Hall (at compile time: no keys in flash)
                                         cardId("M30"), cardId("D07"), cardId("M20")};   // then for whoever plays on: Another Drummer, Deep Water, Drums Only
    static_assert(kHand[0] && kHand[1] && kHand[2] && kHand[3] && kHand[4] && kHand[5] && kHand[6], "the demo's cards are in the deck");
    for (int i = 0; i < (int)(sizeof kHand / sizeof kHand[0]); ++i) pj.hand[i] = kHand[i];
    refreshIdle(pj);
    oldLfosMove(pj);   // (TUNE's shake)
    constexpr uint8_t kLoud = 91;   // -22.7 dB over its four Grounds (tests/app/golden/starter_levels.txt)
    pj.loud = kLoud;
    return found;
}

// The set as its script plays it (tests/play/scripts/demo.play), 88 bars: Ground 1 for 32, 1b for 16, the break for 16, Ground 3 for 24. What only hands
// do is left out (the clap played in, PRINT, TEMP's wreck, the marimba by hand); the V under the last fill is the song's own. It starts by saying which
// lanes sound and ends with every card and FILL let go, so each time round is the same song. The BELL alone closes it and the kick opens the next.
void makeDemoSong(Project& pj) {
    using core::LandKind;
    static constexpr struct { uint8_t ground, bars; } kSlots[] = {{G_LOOSE, 32}, {G_BUILD, 16}, {G_BREAK, 16}, {G_TIGHT, 24}};
    constexpr uint8_t kEMajor = 4 | core::kChordTapBorrow;   // A minor's V, with its major third
    constexpr uint8_t kWhen = (uint8_t)CardSlot::When, kWhere = (uint8_t)CardSlot::Where;
    static constexpr struct { uint8_t bar, step; LandKind kind; uint8_t a; uint16_t v; } kSong[] = {   // bar: of the 88, from 1
        {1, 0, LandKind::MuteSet, D_KICK, 0}, {1, 0, LandKind::MuteSet, D_CLAP, 0}, {1, 0, LandKind::MuteSet, D_HAT, 0}, {1, 0, LandKind::MuteSet, D_RIDE, 1},
        {1, 0, LandKind::MuteSet, D_PERC, 1}, {1, 0, LandKind::MuteSet, D_TOM, 1}, {1, 0, LandKind::MuteSet, D_BASS, 0}, {1, 0, LandKind::MuteSet, D_STAB, 0},
        {1, 0, LandKind::MuteSet, D_BELL, 1}, {1, 0, LandKind::MuteSet, D_TUNE, 0},
        {9, 0, LandKind::MuteSet, D_RIDE, 0}, {9, 0, LandKind::MuteSet, D_BELL, 0},
        {17, 0, LandKind::CardLand, D_KICK, cardId("M01")},   // Fireflies Wake
        {25, 0, LandKind::MuteSet, D_PERC, 0}, {25, 0, LandKind::MuteSet, D_TOM, 0},   // every lane from here
        {31, 8, LandKind::Fill, FH_FILL, 0}, {33, 0, LandKind::Fill, FH_NONE, 0},
        {45, 0, LandKind::CardLand, D_KICK, cardId("D01")}, {48, 0, LandKind::CardLift, kWhen, 0},   // Nothing on the One, over Fireflies Wake
        {47, 8, LandKind::Fill, FH_FILL, 0}, {49, 0, LandKind::Fill, FH_NONE, 0},
        {55, 8, LandKind::Fill, FH_DRAIN, 0}, {56, 8, LandKind::Fill, FH_NONE, 0},
        {61, 0, LandKind::CardLand, D_KICK, cardId("M02")},   // Throw It to the Hall
        {63, 0, LandKind::Fill, FH_FILL, 0}, {64, 8, LandKind::Chord, kEMajor, 0},
        {65, 0, LandKind::CardLift, kWhere, 0}, {65, 0, LandKind::Fill, FH_NONE, 0},
        {73, 0, LandKind::CardLand, D_KICK, cardId("M13")},   // Chop It Up: two bars, and it lifts itself
        {81, 0, LandKind::CardLift, kWhen, 0}, {81, 0, LandKind::MuteSet, D_KICK, 1},   // the outro, two lanes a bar
        {82, 0, LandKind::MuteSet, D_CLAP, 1}, {82, 0, LandKind::MuteSet, D_HAT, 1}, {83, 0, LandKind::MuteSet, D_RIDE, 1}, {83, 0, LandKind::MuteSet, D_PERC, 1},
        {84, 0, LandKind::MuteSet, D_TOM, 1}, {84, 0, LandKind::MuteSet, D_BASS, 1}, {85, 0, LandKind::MuteSet, D_STAB, 1}, {85, 0, LandKind::MuteSet, D_TUNE, 1},
    };
    while (pj.rowLen) rowSlotRemove(pj, pj.rowLen - 1);
    int first = 1;
    for (const auto& s : kSlots) {
        const int at = pj.rowLen;
        rowSlotInsert(pj, at, s.ground);
        pj.row[at].times = (uint8_t)(s.bars / kDemoBars);
        for (const auto& e : kSong)
            if (e.bar >= first && e.bar < first + s.bars)
                rowEventAdd(pj, at, (uint32_t)(e.bar - first) * cap::kStepsPerBar + e.step, core::Landing{e.kind, core::LandGrid::Step, e.a, 0, e.v});
        first += s.bars;
    }
    pj.rowLoop = 1;
}

}  // namespace app
