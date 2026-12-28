// The demo project. Its content is a matter of taste: changing it is the owner's call.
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

namespace app {

// Ten lanes, one sound each: KICK, CLAP, HAT, RIDE, PERC, TOM, BASS, STAB, BELL, TUNE. Four 4-bar Grounds: 1 loose, 1b
// build, 2 break, 3 tight. World A is Fireflies (HAT, RIDE, BELL), B Sandpile (PERC, TOM). Lanes the set brings in
// later start muted. The script: tests/play/scripts/demo.play.
namespace {
enum DemoLane { D_KICK, D_CLAP, D_HAT, D_RIDE, D_PERC, D_TOM, D_BASS, D_STAB, D_BELL, D_TUNE, kDemoLanes };
static_assert(kDemoLanes == cap::kLanes, "the set has a sound on every lane");
enum DemoGround { G_LOOSE, G_BUILD, G_BREAK, G_TIGHT, kDemoGrounds };
constexpr int kDemoBars = 4;   // PRINT needs a phrase: 64-step lanes
constexpr int kDemoSteps = kDemoBars * cap::kStepsPerBar;
// From a scan of seeds with the set's script: it fires once in 88 bars, inside the bars PRINT keeps. A change can fail
// the PRINT and feel checks.
constexpr uint32_t kFirefliesSeed = 156;
constexpr uint8_t kLooseMischief = 1;
// From a scan with "Fill writer" from PLAY; holds while the world runs on from PLAY.
constexpr uint32_t kSandpileSeed = 4865;
constexpr int kSwing58 = 16, kSwing54 = 8;
// STAB's resting cutoff, and how far TENSION opens it, of 1000
constexpr int16_t kStabCutoff = 300, kStabListen = 1000;
// 0.1 dB, from renders with the board's lean voice (the plain host render_song plays every engine as a sine).
constexpr int16_t kLevel[kDemoLanes] = {-80, -83, -20, -91, 60, 60, 60, -117, -148, -85};
constexpr uint8_t kPercUnder = 43, kTomUnder = 44;   // their own steps, under Sandpile
constexpr int16_t kDrift = 250;   // per mille, while the set is loose
constexpr int16_t kDuck[kDemoLanes] = {0, 0, 0, 0, 0, 0, 700, 750, 0, 450};   // per mille, under the kick
constexpr int16_t kPan[kDemoLanes] = {0, 0, 300, -450, 650, -400, 0, 0, 300, -150};
constexpr int16_t kReverb[kDemoLanes] = {0, 160, 0, 120, 200, 300, 0, 220, 420, 520},
                  kDelay[kDemoLanes] = {0, 0, 0, 0, 250, 0, 0, 160, 260, 280};
// Per mille, 0 open.
constexpr int16_t kFilter[kDemoLanes] = {0, 0, 200, 0, 0, -250, 0, 0, -260, 0};
// COLOUR LOUD as tools/phrase_level.py measures it (TOM: the preset's).
constexpr uint8_t kLoud[kDemoLanes] = {9, 17, 26, 27, 51, 21, 28, 14, 19, 22};
// Set for avalanches at velocities 20 to 73, so a hard hit is held down.
constexpr int16_t kTomDrive = 400, kTomHeld = -600;
constexpr int16_t kPercTrim = 140;   // 0.1 dB
constexpr int16_t kBellIndex = 280;   // of 1000: at the preset's 450 the bell fills 2 to 8 kHz
constexpr int kClapLate = 5;   // ticks behind the beat

// Repeated over the lane: x a hit, X an accent, o a quiet one. Set ROOT and PITCH first: hits go on the lane's resting
// position.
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
    intoWorld(h, slot, channel, combine);
    h.len = kDemoSteps;
}

// `tones`: chord tones from the root (0 the root, 2 the fifth), repeated over the hits; `wholeChord` sounds the chord.
void chordLane(const Project& pj, Ground& g, int lane, const char* hits, const int8_t* tones, int nTones,
               bool wholeChord = false) {
    LaneHead& h = g.lanes[lane];
    h.pitch = (uint8_t)Follow::Chord;   // before its notes: they are written as the lane counts
    steps(pj, g, lane, hits);
    int k = 0;
    for (int i = 0; i < kDemoSteps; ++i) {
        StepCore& st = stepAt(g, lane, i);
        if (!stepOn(st)) continue;
        setStepNotch(pj, g, lane, i, tones[(k++) % nTones]);
        st.gate = h.gate;
        // the Ground's whole chord (Harmony::stepNotes); the type is a flag
        if (wholeChord) setLock(g, stepPos(lane, i), lockKeyOfStep(LS_CHORD), 1);
    }
}

// A bar each, as degrees of A minor (0 is I). `borrowSlot` takes its chord from A major.
void progression(Ground& g, const uint8_t (&degrees)[kDemoBars], int borrowSlot = -1) {
    Progression& p = g.prog;
    for (int i = 0; i < kDemoBars; ++i) p.slots[i] = {degrees[i], (uint8_t)(i == borrowSlot ? kSlotBorrow : 0)};
    p.length = kDemoBars;
    p.rate = 1;
    p.advance = ADV_BAR;
}

// Semitones from A4, sounding as written: the one outside A minor is kept (keepStep).
struct TuneNote {
    uint8_t step;
    int8_t note;
    uint8_t gate;
};   // 32nds of a step
void tune(const Project& pj, Ground& g, int which) {
    static constexpr TuneNote kLoose[] = {{18, 9, 127}, {24, 7, 127}, {50, 5, 127}, {56, 2, 127}};
    static constexpr TuneNote kBuild[] = {{2, 7, 127}, {10, 3, 127}, {18, 2, 127}, {26, 5, 90},  {34, 0, 127},
                                          {40, 7, 90}, {44, 3, 90},  {48, 2, 127}, {56, -2, 127}};
    static constexpr TuneNote kBreak[] = {{0, 7, 127},   {6, 3, 120},  {10, 5, 127}, {16, 2, 127},
                                          {26, 5, 127},  {32, 3, 127}, {38, 7, 120}, {42, 12, 127},
                                          {48, 10, 127}, {56, 5, 120}, {60, 7, 110}};
    static constexpr TuneNote kTight[] = {{0, 12, 40}, {3, 7, 30},  {6, 10, 30},  {10, 7, 60}, {16, 12, 40},
                                          {19, 8, 30}, {22, 7, 30}, {26, 3, 60},  {32, 7, 40}, {35, 10, 30},
                                          {38, 3, 30}, {42, 7, 60}, {48, 10, 40}, {51, 5, 30}, {54, 2, 30},
                                          {58, 5, 40}, {62, 7, 40}};
    const TuneNote* n = which == G_LOOSE ? kLoose : which == G_BUILD ? kBuild : which == G_BREAK ? kBreak : kTight;
    const size_t count = which == G_LOOSE ? sizeof kLoose
        : which == G_BUILD                ? sizeof kBuild
        : which == G_BREAK                ? sizeof kBreak
                                          : sizeof kTight;
    LaneHead& h = g.lanes[D_TUNE];
    h.len = kDemoSteps;
    h.pitch = (uint8_t)Follow::InKey;
    h.root = 69;   // A4
    for (size_t i = 0; i < count / sizeof(TuneNote); ++i) {
        StepCore& st = stepAt(g, D_TUNE, n[i].step);
        setStepNotch(pj, g, D_TUNE, n[i].step, n[i].note);
        // outside the key: IN KEY would move it
        if (scaleNote(h.root + n[i].note, pj.key, pj.scale) != h.root + n[i].note) keepStep(g, D_TUNE, n[i].step);
        setStepOn(st, true);
        st.vel = i % 4 == 0 ? 112 : 96;
        st.gate = n[i].gate;
    }
}

// Steps that play only from LIFT up (l) or at PEAK (p).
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
    g.bpm = which == G_LOOSE ? kFollowBpm : which == G_TIGHT ? 124 : 116;   // Ground 1 follows the project
    g.swing = which == G_LOOSE ? kFollowSwing : which == G_TIGHT ? 0 : kSwing54;
    WorldSetup& a = g.worlds[0];
    a.type = core::unit::Fireflies;
    // Fireflies' "Scattered" (worlds/Fireflies.cpp; the model links no world code)
    static const uint8_t kScattered[] = {64, 44, 0, 127};
    static_assert(sizeof kScattered == sizeof a.knobs, "a world's knobs");
    memcpy(a.knobs, kScattered, sizeof a.knobs);
    a.seed = kFirefliesSeed;
    a.mischief = which == G_LOOSE ? kLooseMischief : 0;
    WorldSetup& b = g.worlds[1];
    b.type = core::unit::Sandpile;
    static const uint8_t kFillWriter[] = {40, 96, 127, 80};   // Sandpile's "Fill writer" (worlds/Sandpile.cpp)
    memcpy(b.knobs, kFillWriter, sizeof b.knobs);
    b.seed = kSandpileSeed;

    static const uint8_t kLoose[kDemoBars] = {0, 3, 0, 6}, kBuild[kDemoBars] = {0, 6, 5, 6},
                         kBreak[kDemoBars] = {5, 6, 0, 6}, kTight[kDemoBars] = {0, 5, 2, 6};
    if (which == G_LOOSE) progression(g, kLoose, 1);   // IV borrowed: D major in A minor
    else progression(g, which == G_BUILD ? kBuild : which == G_BREAK ? kBreak : kTight);
    if (which != G_BREAK) steps(pj, g, D_KICK, "X...x...x...x...");
    if (which == G_BUILD || which == G_TIGHT) {   // Ground 1's are played by hand
        steps(pj, g, D_CLAP, "....x.......x...");
        for (int i = 0; i < kDemoSteps; ++i) stepAt(g, D_CLAP, i).micro = kClapLate;
    }
    if (which == G_LOOSE) steps(pj, g, D_HAT, "..x.o.x.o.x.", 12);
    else steps(pj, g, D_HAT, which == G_BREAK ? "..o...o...o...x." : "o.x.o.x.o.x.o.xo");
    onWorld(g, D_HAT, 0, 0, COMB_BOTH);
    onWorld(g, D_RIDE, 0, 1);
    onWorld(g, D_PERC, 1, worlds::sandpile::kGrain);
    onWorld(g, D_TOM, 1, worlds::sandpile::kSlip);
    onWorld(g, D_BELL, 0, 2);
    g.lanes[D_BASS].root = 33;   // A1
    g.lanes[D_BASS].gate = 12;
    static const int8_t kBassTones[] = {0, 0, 0, 2, 0, 0};
    chordLane(pj, g, D_BASS, which == G_BREAK ? "x.......x......." : "x..x..x.x..x..x.", kBassTones, 6);
    g.lanes[D_STAB].root = 57;   // A3
    g.lanes[D_STAB].gate = which == G_BREAK ? 90 : 10;
    static const int8_t kRoot[] = {0};
    if (which == G_BUILD) chordLane(pj, g, D_STAB, "......x.........", kRoot, 1, true);
    if (which == G_BREAK) chordLane(pj, g, D_STAB, "x...............", kRoot, 1, true);
    if (which == G_TIGHT) chordLane(pj, g, D_STAB, "..x...x...x..x..", kRoot, 1, true);
    LaneHead& bell = g.lanes[D_BELL];
    bell.pitch = (uint8_t)Follow::Chord;
    bell.root = 57;
    bell.base = 3;
    bell.range = 4;
    bell.stray = 10;
    LaneHead& tom = g.lanes[D_TOM];   // on purpose: avalanches never chase the chords
    tom.pitch = (uint8_t)Follow::Key;
    tom.root = 57;   // A3
    tom.range = 3;
    // What the World lanes play when a player takes them out of it: soft, as they are mixed for a World's light taps.
    steps(pj, g, D_RIDE, "o...o...o..oo...");
    steps(pj, g, D_PERC, "..o...o.o...o...");
    steps(pj, g, D_TOM, "..........o.....");
    steps(pj, g, D_BELL, "......x.....o...");
    for (int i = 0; i < kDemoSteps; ++i) {
        if (StepCore& st = stepAt(g, D_PERC, i); stepOn(st)) st.vel = kPercUnder;
        if (StepCore& st = stepAt(g, D_TOM, i); stepOn(st)) st.vel = kTomUnder;
    }
    tune(pj, g, which);
    if (which == G_TIGHT) {
        const int duck = lockKeyOf(core::ParamId{core::unit::FxComp, (uint8_t)kFxDuckDepth}, core::unit::Drum);
        for (const int lane : {(int)D_KICK, (int)D_HAT})
            for (int i = 0; i < kDemoSteps; ++i)
                if (stepOn(stepAt(g, lane, i)))
                    setLock(g, stepPos(lane, i), (uint8_t)(kLockColour + engines::colour::DRIFT), 0);
        for (int i = 0; i < kDemoSteps; ++i)
            if (duck >= 0 && stepOn(stepAt(g, D_KICK, i))) setLock(g, stepPos(D_KICK, i), (uint8_t)duck, 100);
    }
    // ENERGY down: only the kick on the Ground's own one stays of KICK, CLAP and STAB.
    if (which != G_BREAK)
        for (const int lane : {(int)D_KICK, (int)D_CLAP, (int)D_STAB})
            for (int i = lane == D_KICK ? 1 : 0; i < kDemoSteps; ++i) {
                StepCore& st = stepAt(g, lane, i);
                if (stepOn(st)) st.energy = packEnergy(EN_GROUND, energyHi(st), ratchet(st));
            }
    // ENERGY up. Ground 1's claps are played by hand, so none wait there.
    static constexpr int kWaits[] = {D_KICK, D_CLAP, D_HAT}, kWaitLanes = sizeof kWaits / sizeof kWaits[0];
    // a bar of KICK, CLAP and HAT: l from LIFT, p at PEAK, only where the lane has no hit
    static const char* const kWaiting[kDemoGrounds][kWaitLanes] = {
        {"..........l....p", nullptr, nullptr},
        {"..........l....p", ".......l.p......", "...l...p...l...p"},
        {nullptr, nullptr, "l...l...l...l..."},
        {".......p..l...l.", ".......l.p....l.", ".l.....p.l...p.."},
    };
    for (int k = 0; k < kWaitLanes; ++k)
        if (kWaiting[which][k]) waiting(pj, g, kWaits[k], kWaiting[which][k]);
}

// noinline: a page's key can lead to makeDemo from deep down, so the copies stay off the stack (tools/stack_check.py).
[[gnu::noinline]] void soundsFromV0(Project& pj) {
    struct From {
        int lane, v0;
    };   // its lane in DEMO V0
    // STAB keeps V0's sends only
    static constexpr From kFrom[] = {{D_PERC, 1}, {D_BASS, 0}, {D_STAB, 3}, {D_TUNE, 4}};
    constexpr int kKept = (int)(sizeof(kFrom) / sizeof(kFrom[0]));
    // not all ten: 2 KB of the stack
    const Sound kept[kKept] = {pj.sounds[kFrom[0].v0], pj.sounds[kFrom[1].v0], pj.sounds[kFrom[2].v0],
                               pj.sounds[kFrom[3].v0]};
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

// The four drums from our packs: each keeps its lane's place, sends, DUCK and DRIFT, as loud as the sound it replaces
// (tests/app/test_demo_drums.cpp). A kit is heard whole or not at all: one missing on the card, and the firmware's own
// four play.
[[gnu::noinline]] void cardDrums(Project& pj) {
    using namespace engines;
    static constexpr struct {
        uint8_t lane;
        const char* sample;
        int16_t drive, loud, level, trim;
    } kDrums[] = {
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
        for (const int c :
             {(int)colour::PAN, (int)colour::REVERB, (int)colour::DELAY, (int)colour::DRIFT, (int)colour::DUCK})
            s.colour[c] = was.colour[c];
        s.colour[colour::DRIVE] = d.drive;
        s.colour[colour::LOUD] = d.loud;
        s.colour[colour::LEVEL] = d.level;
        putKitSound(pj.sounds[d.lane], s);   // the lane keeps its mute and MIDI
    }
}
}   // namespace

bool makeDemo(Project& pj) {
    bool found = true;
    makeDemoV0(pj);   // the sampler and bass sounds and the effects; the rest is rebuilt here
    LaneWired wired[cap::kLanes];
    for (int l = 0; l < cap::kLanes; ++l) wired[l] = wiredAs(pj.sounds[l]);
    soundsFromV0(pj);
    using namespace engines;
    found &= enginePreset(pj.sounds[D_KICK], core::unit::Drum, "KICK");
    found &= enginePreset(pj.sounds[D_CLAP], core::unit::Drum, "CLAP");
    found &= enginePreset(pj.sounds[D_HAT], core::unit::Metal, "CLOSED HAT");
    found &= enginePreset(pj.sounds[D_RIDE], core::unit::Metal, "CYMBAL");
    found &= enginePreset(pj.sounds[D_TOM], core::unit::Modal, "MARIMBA");
    found &= enginePreset(pj.sounds[D_BELL], core::unit::Fm, "BELL");
    pj.sounds[D_BELL].params[fm::INDEX] = kBellIndex;
    {   // low: the listen below opens it
        const LaneWired as = wiredAs(pj.sounds[D_STAB]);
        found &= enginePreset(pj.sounds[D_STAB], core::unit::Prism, "HYPER");
        wire(pj.sounds[D_STAB], as);
        pj.sounds[D_STAB].params[prism::CUTOFF] = kStabCutoff;
    }
    {   // a sine with a slow swell
        Sound& s = pj.sounds[D_TUNE];
        found &= enginePreset(s, core::unit::Prism, "SAW BASS");
        static constexpr struct {
            uint8_t key;
            int16_t v;
        } kOndes[] = {{prism::SHAPE, 0},      {prism::TIMBRE, 0},     {prism::SUB, 0},       {prism::CUTOFF, 450},
                      {prism::RESO, 0},       {prism::FTYPE, 0},      {prism::FENV, 0},      {prism::DRIVE, 0},
                      {prism::ATTACK, 80},    {prism::DECAY, 4000},   {prism::SUSTAIN, 850}, {prism::RELEASE, 700},
                      {prism::LFO_RATE, 560}, {prism::LFO_DEPTH, 80}, {prism::TUNE, 600}};
        for (const auto& k : kOndes) s.params[k.key] = k.v;
        vibratoMoves(s);
        s.preset = -1;
    }
    for (const int l : {(int)D_KICK, (int)D_CLAP, (int)D_HAT, (int)D_RIDE, (int)D_TOM, (int)D_BELL, (int)D_TUNE})
        wire(pj.sounds[l], wired[l]);
    freshFx(pj, {D_KICK, D_CLAP, D_HAT, D_RIDE, D_TOM, D_BELL, D_TUNE});
    for (int l = 0; l < cap::kLanes; ++l) pj.sounds[l].mute = 0;
    for (const int l : {(int)D_RIDE, (int)D_PERC, (int)D_TOM, (int)D_BELL}) pj.sounds[l].mute = 1;
    pj.sounds[D_STAB].voices = 3;
    // TOM and BELL have no role: one would move their PITCH AUTO off the notes their worlds play.
    static constexpr Role kLaneRole[kDemoLanes] = {Role::Kick, Role::Snare, Role::Hat,   Role::Ride, Role::Perc,
                                                   Role::None, Role::Bass,  Role::Chord, Role::None, Role::Lead};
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
    pj.sounds[D_PERC].colour[engines::colour::BITS] = 213;   // about 8 bits
    cardDrums(pj);
    pj.fx.comp[kFxDuckDepth] = 0;   // no pump until Ground 3's kicks
    pj.sounds[D_BELL].movers[0] = moverOn(moverWorld(0, 2), 0, 600);
    pj.sounds[D_STAB].movers[2] = moverOn(moverWorld(1, 0), 2, kStabListen);
    pj.sounds[D_TOM].colour[engines::colour::DRIVE] = kTomDrive;
    pj.sounds[D_TOM].movers[0] = moverOn(MSRC_VEL, MTGT_LEVEL, kTomHeld, MFOL_PER_HIT);
    // BROKEN TOY, its TONE down: the bell's lane stands no louder.
    putLaneEffect(pj, D_BELL, 0, {core::unit::LaneDelay, {500, 2, 11, 500, 600, 450, 0, 400, 750}});
    strcpy(pj.name, "DEMO");
    pj.bpm = 100;
    pj.swing = kSwing58;
    pj.key = 9;   // A
    pj.scale = 2;   // MINOR
    for (Ground& g : pj.grounds) makeGround(g);
    for (int i = 0; i < kDemoGrounds; ++i) demoGround(pj, pj.grounds[i], i);
    for (Ground& g : pj.grounds) g.lanes[D_KICK].energy = defaultResponse(Role::Kick);
    // The first four, on the first lane keys, reach all three places of the table. cardId runs at compile time: no keys
    // in flash. Fireflies Wake, Nothing on the One, Chop It Up, Throw It to the Hall
    constexpr uint16_t kHand[] = {cardId("M01"), cardId("D01"), cardId("M13"), cardId("M02"),
                                  // Another Drummer, Deep Water, Drums Only
                                  cardId("M30"), cardId("D07"), cardId("M20")};
    static_assert(kHand[0] && kHand[1] && kHand[2] && kHand[3] && kHand[4] && kHand[5] && kHand[6],
                  "the demo's cards are in the deck");
    for (int i = 0; i < (int)(sizeof kHand / sizeof kHand[0]); ++i) pj.hand[i] = kHand[i];
    refreshIdle(pj);
    constexpr uint8_t kLoud = 91;   // over its four Grounds (tests/app/golden/starter_levels.txt)
    pj.loud = kLoud;
    return found;
}

// The set as its script plays it, 88 bars, less what only hands do. It starts by saying which lanes sound and ends with
// every card and FILL let go, so each time round is the same.
void makeDemoSong(Project& pj) {
    using core::LandKind;
    static constexpr struct {
        uint8_t ground, bars;
    } kSlots[] = {{G_LOOSE, 32}, {G_BUILD, 16}, {G_BREAK, 16}, {G_TIGHT, 24}};
    constexpr uint8_t kEMajor = 4 | core::kChordTapBorrow;   // A minor's V, with its major third
    constexpr uint8_t kWhen = (uint8_t)CardSlot::When, kWhere = (uint8_t)CardSlot::Where;
    // of the 88, from 1
    static constexpr struct {
        uint8_t bar, step;
        LandKind kind;
        uint8_t a;
        uint16_t v;
    } kSong[] = {
        {1, 0, LandKind::MuteSet, D_KICK, 0},
        {1, 0, LandKind::MuteSet, D_CLAP, 0},
        {1, 0, LandKind::MuteSet, D_HAT, 0},
        {1, 0, LandKind::MuteSet, D_RIDE, 1},
        {1, 0, LandKind::MuteSet, D_PERC, 1},
        {1, 0, LandKind::MuteSet, D_TOM, 1},
        {1, 0, LandKind::MuteSet, D_BASS, 0},
        {1, 0, LandKind::MuteSet, D_STAB, 0},
        {1, 0, LandKind::MuteSet, D_BELL, 1},
        {1, 0, LandKind::MuteSet, D_TUNE, 0},
        {9, 0, LandKind::MuteSet, D_RIDE, 0},
        {9, 0, LandKind::MuteSet, D_BELL, 0},
        {17, 0, LandKind::CardLand, D_KICK, cardId("M01")},   // Fireflies Wake
        {25, 0, LandKind::MuteSet, D_PERC, 0},
        {25, 0, LandKind::MuteSet, D_TOM, 0},
        {31, 8, LandKind::Fill, FH_FILL, 0},
        {33, 0, LandKind::Fill, FH_NONE, 0},
        // Nothing on the One, over Fireflies Wake
        {45, 0, LandKind::CardLand, D_KICK, cardId("D01")},
        {48, 0, LandKind::CardLift, kWhen, 0},
        {47, 8, LandKind::Fill, FH_FILL, 0},
        {49, 0, LandKind::Fill, FH_NONE, 0},
        {55, 8, LandKind::Fill, FH_DRAIN, 0},
        {56, 8, LandKind::Fill, FH_NONE, 0},
        {61, 0, LandKind::CardLand, D_KICK, cardId("M02")},   // Throw It to the Hall
        {63, 0, LandKind::Fill, FH_FILL, 0},
        {64, 8, LandKind::Chord, kEMajor, 0},
        {65, 0, LandKind::CardLift, kWhere, 0},
        {65, 0, LandKind::Fill, FH_NONE, 0},
        {73, 0, LandKind::CardLand, D_KICK, cardId("M13")},   // lifts itself after two bars
        {81, 0, LandKind::CardLift, kWhen, 0},
        {81, 0, LandKind::MuteSet, D_KICK, 1},
        {82, 0, LandKind::MuteSet, D_CLAP, 1},
        {82, 0, LandKind::MuteSet, D_HAT, 1},
        {83, 0, LandKind::MuteSet, D_RIDE, 1},
        {83, 0, LandKind::MuteSet, D_PERC, 1},
        {84, 0, LandKind::MuteSet, D_TOM, 1},
        {84, 0, LandKind::MuteSet, D_BASS, 1},
        {85, 0, LandKind::MuteSet, D_STAB, 1},
        {85, 0, LandKind::MuteSet, D_TUNE, 1},
    };
    while (pj.rowLen) rowSlotRemove(pj, pj.rowLen - 1);
    int first = 1;
    for (const auto& s : kSlots) {
        const int at = pj.rowLen;
        rowSlotInsert(pj, at, s.ground);
        pj.row[at].times = (uint8_t)(s.bars / kDemoBars);
        for (const auto& e : kSong)
            if (e.bar >= first && e.bar < first + s.bars)
                rowEventAdd(pj, at, (uint32_t)(e.bar - first) * cap::kStepsPerBar + e.step,
                            core::Landing{e.kind, core::LandGrid::Step, e.a, 0, e.v});
        first += s.bars;
    }
    pj.rowLoop = 1;
}

}   // namespace app
