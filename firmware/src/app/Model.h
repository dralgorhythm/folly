#ifndef __APP_MODEL_H
#define __APP_MODEL_H

#include <stdint.h>
#include <string.h>

#include "app/Energy.h"
#include "app/FxSettings.h"
#include "app/Mover.h"
#include "app/Params.h"
#include "app/Roles.h"
#include "app/SampleLib.h"
#include "app/Theory.h"
#include "core/Capacity.h"
#include "core/capacity/Movers.h"
#include "core/capacity/Starters.h"
#include "fx/lane/Slots.h"
#include "core/Id.h"
#include "core/Landing.h"
#include "core/ParamId.h"
#include "cost/CostTable.h"

// A project as plain data. The audio interrupt reads it while the UI edits it: every field must hold a valid value at
// all times. No pointers: it is copied, saved and undone with memcpy.
namespace app {

constexpr int kLanes = cap::kLanes;
constexpr int kLocksPerStep = cap::kLocksPerStep;

struct Range {
    int16_t lo, hi;
};
namespace lim {
constexpr Range kBpm{40, 240}, kSwing{0, 50}, kKey{0, 11}, kLevel{0, 127}, kPrio{0, 3};
constexpr Range kTrim{-600, 240};   // 0.1 dB
constexpr Range kRoot{12, 108};   // a MIDI note
// the position a knob, a key or a Phrase gives a step's note, as its lane counts it. A stored note is not clamped
constexpr Range kNote{-24, 24};
constexpr Range kVel{1, 127}, kGate{1, 188}, kProb{0, 100}, kInv{0, 3}, kStrum{0, 120};
constexpr Range kArpOct{1, 4}, kArpGate{5, 100};
constexpr Range kRowTimes{1, 16}, kRowMove{-7, 7}, kRampBars{0, 8}, kMidiCh{0, 16}, kMidiNote{0, 127}, kOutNote{0, 128},
    kPatch{0, 128};
constexpr Range kMicro{-cap::kTicksPerStep / 2, cap::kTicksPerStep / 2 - 1};   // ticks
constexpr Range kLean{-cap::kTicksPerStep / 2, cap::kTicksPerStep / 2};
constexpr Range kAccent{-100, 100};   // % (app/Accent.h): below 0 the beats, above 0 every third step
constexpr Range kWorldKnob{0, 127}, kQuantize{0, 100}, kDepth{-1000, 1000};
// BASE and RANGE in degrees; STRAY and WANDER in %; a chord is a degree, I..VII
constexpr Range kBase{-21, 21}, kRange{0, 14}, kStray{0, 100}, kWander{0, 100}, kChordDegree{0, 6};
constexpr Range kChordRate{1, cap::kGroundBars};   // bars per chord
constexpr Range kChordPush{-1, 2};   // steps early (below 0: late)
constexpr Range kStack{0, 3}, kSpread{0, 2};   // app::Stack; SPREAD: close, open, wide
constexpr int voicesMax(bool sampler) { return sampler ? 8 : 5; }
}

struct Lock {
    uint8_t key;
    uint8_t pad;
    int16_t value;
};

struct Arp {
    uint8_t mode;
    uint8_t rate;
    uint8_t oct;   // 1..4
    uint8_t gate;   // %
};

struct LaneMidi {
    uint8_t ch;   // 0 off, 1..16
    // the lane's note on a shared channel; a sampler lane alone on its channel plays around it
    uint8_t note;
};
// All 0: heard here and sent out unchanged.
enum LanePlays : uint8_t { PLAYS_BOTH, PLAYS_OUT, PLAYS_HERE, kLanePlays };   // append-only
struct LaneOut {
    uint8_t ch;   // SENDS TO: 0 the lane's input channel (app/MidiMap.h channelOut), 1..16
    uint8_t note;   // AS NOTE: 0 as played, else this note + 1
    uint8_t plays;
    uint8_t patch;   // PATCH: 0 sends none, 1..128
};

// Shared by every lane that plays the sample. A step's locks win over a slice's settings.
constexpr int kSliceMaps = 16;
enum : uint8_t { SLICE_REVERSE = 1, SLICE_MUTED = 2 };
// from this bit up, first slice only: the SWING in the loop, taken off the song (REC, in bars), else 0
constexpr int kSliceSwing = 2;
// NoteStart::sliceRev: reversed against its own setting; in a loop a World turned round
enum : uint8_t { HIT_FLIPPED = 1, HIT_LOOP_BACK = 2 };
constexpr int kLoopParts = 256;   // a byte's (NoteStart::sliceAt)
struct Slice {
    uint32_t start;   // frame
    int8_t pitch;   // semitones, -24..24
    uint8_t level;   // 0..127, 127 as recorded
    uint8_t flags;
    uint8_t pad;
};
struct SliceMap {
    int16_t sample;   // -1: free
    uint8_t count;   // 0..kSlices
    uint8_t pad;
    uint32_t frames;   // the sample's length when cut: a different file of that name must be cut again
    Slice s[kSlices];
};

constexpr int kLoopFits = 32;
struct LoopFit {
    int16_t sample;   // -1: free
    int16_t wantS, wantE;   // the START and END it was found from
    uint8_t algo, search;
    uint8_t fadeKey;
    uint8_t corr;   // 0..100: how alike the two ends are
    // loopInKey. Not 0: the lap is `start` to `end`, and START (END in REVERSE) stays where the knob says
    int16_t wantIn;
    uint32_t frames;   // as SliceMap::frames
    uint32_t start, end;
};
inline uint8_t loopFadeKey(const int16_t* lp) {
    return lp[LP_AUTO] == AUTO_POWER ? (uint8_t)(lp[LP_XFADE] | (lp[LP_UNIT] << 7)) : 0;
}
// sm[6]: SAMPLE's REVERSE, which plays the once part at the other end
inline int16_t loopInKey(const int16_t* sm, const int16_t* lp) { return sm[6] == 1 ? (int16_t)-lp[LP_IN] : lp[LP_IN]; }

constexpr int kDrumChannel = 10, kDrumLane = 7;
void defaultMidi(LaneMidi midi[kLanes]);

constexpr int kSounds = cap::kSounds;   // lane i plays sound i
static_assert(kSounds == kLanes, "a lane owns its sound");
inline constexpr const char* kPartName[kSounds] = {"A", "B", "C", "D", "E", "F", "G", "H", "I", "J"};
inline constexpr uint32_t kPartHex[kSounds] = {0xd9773f, 0x5cb8b0, 0xd0607e, 0xd6e04a, 0x8db45a,
                                               0x9a87c8, 0x5f86bf, 0x6fc2a2, 0xc9564a, 0xdda3b4};
using SoundId = uint8_t;
constexpr int kVoiceBudget = cost::kVoiceBudget;   // in plain voices
constexpr int kMaxSteps = cap::kMaxSteps;
constexpr int kGrounds = cap::kGrounds;

}   // namespace app

// ==== The project
namespace core {
struct ParamDef;
}
namespace app {
using core::UnitId;

enum StepFlag : uint8_t { kStepOn = 1 };
// A kind below kCondAofB; from it up, A of B (bits 0..2 = A - 1, bits 3..5 = B - 1, 1 <= A <= B, 2 <= B).
enum Cond : uint8_t { COND_ALWAYS = 0, COND_FILL, COND_NOT_FILL, COND_FIRST, kCondBasic, kCondAofB = 0x40 };
constexpr uint8_t condAofB(int a, int b) { return (uint8_t)(kCondAofB | ((b - 1) << 3) | (a - 1)); }
constexpr int condA(uint8_t c) { return (c & 7) + 1; }
constexpr int condB(uint8_t c) { return ((c >> 3) & 7) + 1; }
static_assert(cap::kCondCycle <= 8, "A and B are three bits each");

struct StepCore {
    uint8_t flags_;   // StepFlag, then the note's marks (app/Lens.h). Use stepOn, stepMarks
    // semitones over ROOT (a sampler: over the sample's pitch), before the lane's PITCH. Use stepNote
    int8_t note_;
    uint8_t vel;
    uint8_t gate;   // read through gateLen
    uint8_t prob;   // %
    int8_t micro;   // timing offset, ticks
    uint8_t energy;   // bits 0..1 lowest Energy, 2..3 highest, 4..6 ratchet count - 1
    uint8_t cond;
};
static_assert(sizeof(StepCore) == 8, "a step core is 8 bytes");
static_assert(cap::kRanks <= 4 && cap::kRatchets <= 8, "the energy byte holds two 2-bit levels and a 3-bit ratchet");
// In 32nds of a step: a gate up to 127 is that many; from 128 each is a whole step, 4 to 64.
constexpr int kGatePerStep = 32, kGateWhole = 128, kGateBias = kGateWhole - kGateWhole / kGatePerStep;
constexpr int kNewGate = 20;   // a new lane's GATE, and a new step's
constexpr int gateLen(int gate) { return gate < kGateWhole ? gate : (gate - kGateBias) * kGatePerStep; }
constexpr uint8_t gateOf(int len) {
    return (uint8_t)(len < lim::kGate.lo    ? lim::kGate.lo
                         : len < kGateWhole ? len
                         : (len + kGatePerStep / 2) / kGatePerStep + kGateBias > lim::kGate.hi
                         ? lim::kGate.hi
                         : (len + kGatePerStep / 2) / kGatePerStep + kGateBias);
}
static_assert(gateLen(kGateWhole) == kGateWhole && gateLen(lim::kGate.hi) == cap::kMaxSteps * kGatePerStep,
              "the two halves meet, and the longest note is the longest lane");
constexpr int energyLo(const StepCore& s) { return s.energy & 3; }
constexpr int energyHi(const StepCore& s) { return (s.energy >> 2) & 3; }
constexpr int ratchet(const StepCore& s) { return ((s.energy >> 4) & 7) + 1; }
constexpr uint8_t packEnergy(int lo, int hi, int ratchets) { return (uint8_t)(lo | (hi << 2) | ((ratchets - 1) << 4)); }
// Nothing else may name note_ or flags_ (tools/step_doors_lint.py), but a whole StepCore may be copied, compared or
// cleared. The lint can't see a step copied between a Phrase and a lane, or lanes of two homes, which mixes up
// positions and pitches: use phraseNotch and setStepNotch (app/Spelling.h). The flags byte is full: a new flag goes in
// the free bit 7 of energy, vel or prob.
constexpr uint8_t kStepKnown = 0xff;   // the flag bits a load keeps
constexpr bool stepOn(const StepCore& s) { return s.flags_ & kStepOn; }
// a masked merge compiles to one exclusive or
__attribute__((always_inline)) constexpr void setStepOn(StepCore& s, bool on) {
    s.flags_ = (uint8_t)(s.flags_ ^ ((s.flags_ ^ (on ? kStepOn : 0)) & kStepOn));
}
__attribute__((always_inline)) constexpr int stepNote(const StepCore& s) { return s.note_; }
// not clamped
__attribute__((always_inline)) constexpr void setStepNote(StepCore& s, int note) { s.note_ = (int8_t)note; }
// Only for code that carries flags a field at a time (the song file, sanitizeStep).
__attribute__((always_inline)) constexpr uint8_t stepMarks(const StepCore& s) { return (uint8_t)(s.flags_ & ~kStepOn); }
__attribute__((always_inline)) constexpr void setStepMarks(StepCore& s, uint8_t marks) {
    s.flags_ = (uint8_t)((s.flags_ & kStepOn) | (marks & ~kStepOn));
}
// A Phrase's step holds a position, counted by the lane that plays it in degrees, chord tones or semitones; `above` is
// one semitone over or under it. A printed hit may hold a position too (PrintPlan).
constexpr uint8_t kPhraseOver = 2, kPhraseUnder = 4;   // in stepMarks
constexpr int phraseNotch(const StepCore& s) { return stepNote(s); }
constexpr int phraseAbove(const StepCore& s) {
    return (stepMarks(s) & (kPhraseOver | kPhraseUnder)) == kPhraseOver ? 1
        : (stepMarks(s) & (kPhraseOver | kPhraseUnder)) == kPhraseUnder ? -1
                                                                        : 0;
}
constexpr void setPhraseNotch(StepCore& s, int notch, int above = 0) {
    setStepNote(s, notch);
    setStepMarks(s, above > 0 ? kPhraseOver : above < 0 ? kPhraseUnder : 0);
}
// A fill counts as Peak. FIRST and A of B are judged by Sequencer::passes.
constexpr bool belowWindow(const StepCore& s, int energy) { return energy < energyLo(s); }
constexpr bool aboveWindow(const StepCore& s, int energy) { return energy > energyHi(s); }
constexpr bool condPlays(uint8_t cond, int energy) {
    return cond == COND_FILL ? energy == EN_PEAK : cond == COND_NOT_FILL ? energy != EN_PEAK : true;
}
__attribute__((always_inline)) constexpr bool playsAtAnyEnergy(const StepCore& s) {
    return (s.energy & 15) == (EN_PEAK << 2) && s.cond == COND_ALWAYS;
}

// Sorted by pool position, then key; at most cap::kLocksPerStep per step. A key is an engine parameter index, then:
enum LockStep : uint8_t { LS_CHORD, LS_INV, LS_SPREAD, LS_STRUM, kLockSteps };   // append-only
constexpr int kLockColour = cap::kSoundParams;   // + COLOUR parameter
constexpr int kLockStep = kLockColour + cap::kColourParams;   // + LockStep
constexpr int kLockFx = kLockStep + kLockSteps;   // + effect lock row (app/ParamIds.h kFxLocks)
// + record * cap::kFxValues + value, of the lane's own effects
constexpr int kLockSlot = kLockFx + app::kFxLockRows;
constexpr int kSlotKeys = cap::kLaneFx * cap::kFxValues, kLockEnd = kLockSlot + kSlotKeys;
static_assert(kLockEnd <= 256, "a lock key is a byte");
// files store r * kSlotStride + k, whatever cap::kFxValues is
constexpr int kSlotStride = 16;
static_assert(cap::kFxValues <= kSlotStride && cap::kLaneFx * kSlotStride <= 256, "a value has its place in a byte");
constexpr uint8_t slotLockKey(int record, int value) { return (uint8_t)(kLockSlot + record * cap::kFxValues + value); }
// Run-time keys: + COLOUR parameter (its two sends use PG_FXSEND). fxSet / fxRelease hold it for the step
// (audio/Resolver.h).
constexpr int kRtColourLock = app::kRtFxLock + app::kFxLockRows;
static_assert(kRtColourLock + cap::kColourParams <= 256, "a run-time COLOUR lock key is a byte");
constexpr int kRtSlotLock = kRtColourLock + cap::kColourParams;   // + (key - kLockSlot)
static_assert(kRtSlotLock + kSlotKeys <= 256, "a run-time lock key of a lane's effect is a byte");
inline bool rtSlotLock(uint8_t key) { return key >= kRtSlotLock && key < kRtSlotLock + kSlotKeys; }
inline bool rtColourLock(uint8_t key) { return key >= kRtColourLock && key < kRtColourLock + cap::kColourParams; }
// StepLock::key is an IN-MEMORY encoding: never write it to a file, a card, a MIDI map or the web schema. It moves with
// cap::kSoundParams and does not say whose engine it is. Store lockParam()'s ParamId, or the LockStep value; on load
// map it back with lockKeyOf() and drop a lock it refuses. Change an engine only through setEngine(), which clears the
// lane's engine locks in every Ground, so they never land on the new engine's same index.
struct StepLock {
    uint16_t pos;   // stepPos
    uint8_t key;
    uint8_t pad;
    int16_t value;
};

// append-only. Only older files store SRC_WORLD (sanitize converts it): a World plays OVER a lane (LaneHead::over)
enum Source : uint8_t { SRC_STEPS, SRC_EUCLID, SRC_WORLD, SRC_FOLLOW, SRC_PHRASE, kSources };
// append-only: a phrase step per lane step, per two, two per one
enum PhraseRate : uint8_t { PR_NORMAL, PR_HALF, PR_DOUBLE, kPhraseRates };
// world only; both; only where both agree; steps silence it
enum Combine : uint8_t { COMB_WORLD, COMB_BOTH, COMB_AGREE, COMB_STEPS_SILENCE, kCombines };
enum EnergyResponse : uint8_t { ER_OFF, ER_ACCENT, ER_RATCHET, ER_BOTH, kEnergyResponses };
// At Peak a kick gets no roll; any other lane, when FILL brought it there, rolls its last hit of the bar.
constexpr EnergyResponse defaultResponse(Role r) { return r == Role::Kick ? ER_ACCENT : ER_BOTH; }
constexpr int kThinAll = 100;
struct LaneHead {
    uint8_t under;   // Source of the lane's own pattern
    uint8_t world;
    uint8_t follow;   // SRC_FOLLOW: never itself
    uint8_t channel;
    uint8_t combine;
    uint8_t energy;   // EnergyResponse
    uint8_t len;
    uint8_t euK, euR;   // SRC_EUCLID: hits 0..len, rotation 0..len-1
    uint8_t root;
    uint8_t gate;   // the gate new steps get
    int8_t lean;   // every hit sounds this many ticks early (below 0) or late; its own tick does not change
    Arp arp;
    // harmony (all 0: FREE)
    // app::Follow; AUTO goes by Sound::role. A new lane is AUTO (freshLane); a file without the field reads FREE
    uint8_t pitch;
    int8_t base;   // in degrees: where a KEY or CHORD lane sits, from its root
    uint8_t range;   // degrees a world hit's value spreads over, either side of BASE
    uint8_t stray;   // chance in % that a note lands one notch off
    uint8_t unused;   // must read as 0: an older song may hold any value here (LaneBytes.h)
    int8_t accent;   // app/Accent.h
    uint16_t phrase;   // a Phrase::id in Project::phrases; 0 none (the lane is silent)
    uint8_t rotate;   // the step the phrase starts on
    // PhraseRates: the phrase's, SPEED from kOwnRateAt; RIDE from kRideAt
    uint8_t rates;
    // length of the other kind of source: a phrase has its own (lanePlays). 0: not known
    uint8_t lenAway;
    // how far ROOT sat over the key note when the steps were written, and the scale (app/Lens.h homeOf). Never set by a
    // knob
    uint8_t home;
    uint8_t over;   // 1: a World plays over the lane
    uint8_t rests;   // THIN (app/Thin.h): share of hits that rest, %
};
inline bool inWorld(const LaneHead& h, int slot) { return h.over && h.world == slot; }
inline uint8_t seatOf(const LaneHead& h) { return h.over ? (uint8_t)(h.world + 1) : (uint8_t)0; }   // from 1; 0: none
inline bool ownSounds(const LaneHead& h) { return !h.over || h.combine == COMB_BOTH; }
inline uint8_t heardFrom(const LaneHead& h) { return h.over ? (uint8_t)SRC_WORLD : h.under; }
// AGREE and STEPS_SILENCE need steps
inline int lastMeanwhile(const LaneHead& h) {
    return h.under <= SRC_EUCLID ? kCombines - 1 : h.under == SRC_PHRASE ? (int)COMB_BOTH : (int)COMB_WORLD;
}
// LENGTH stays (lanePlays trades it with a phrase's)
inline void setSource(LaneHead& h, uint8_t source) {
    h.over = source == SRC_WORLD;
    if (!h.over) h.under = source;
}
inline void intoWorld(LaneHead& h, int slot, int channel, uint8_t combine = COMB_WORLD) {
    h.over = 1;
    h.world = (uint8_t)slot;
    h.channel = (uint8_t)channel;
    h.combine = combine;
}
// Under a World or not. The lane's length and a phrase's change places when it goes on or comes off one.
void lanePlays(LaneHead& h, uint8_t source);
// A card lends the lane a phrase of length `len`. To undo it, pass back the length returned.
// laneLent's `source`: the Source's bits, and the one that says under a World
constexpr uint8_t kLentSource = 7, kLentOver = 8;
static_assert(kSources <= kLentOver, "a Source more is the bit that says under a World: give a card's record another");
uint8_t laneLent(LaneHead& h, uint8_t source, uint8_t len);
constexpr int kOwnRateAt = 2;
constexpr uint8_t kRatesMask = (1u << kOwnRateAt) - 1u;
static_assert(kPhraseRates <= kRatesMask + 1, "a rate fits its bits");
// RIDE: the world slot, from 1, that sets the order the lane reads its steps in; 0 none.
constexpr int kRideAt = 4;
inline uint8_t rideOf(const LaneHead& h) { return (uint8_t)(h.rates >> kRideAt & 7); }
static_assert(cap::kWorldSlots <= 7, "RIDE has three bits");
inline void setRide(LaneHead& h, int slot) {
    h.rates = (uint8_t)((h.rates & ((1u << kRideAt) - 1u)) | slot << kRideAt);
}
inline uint8_t stepRate(const LaneHead& h) { return (uint8_t)(h.rates >> kOwnRateAt & kRatesMask); }
inline void setStepRate(LaneHead& h, int r) {
    h.rates = (uint8_t)((h.rates & ~(kRatesMask << kOwnRateAt)) | r << kOwnRateAt);
}
inline uint8_t phraseRate(const LaneHead& h) { return h.rates & kRatesMask; }
// SPEED as heard: only when the lane plays its own steps
inline uint8_t ownRate(const LaneHead& h) { return h.under <= SRC_EUCLID ? stepRate(h) : (uint8_t)PR_NORMAL; }
inline bool canRide(const LaneHead& h) {
    return heardFrom(h) <= SRC_EUCLID ? stepRate(h) == PR_NORMAL
                                      : heardFrom(h) == SRC_PHRASE && phraseRate(h) == PR_NORMAL;
}
// `away` steps on from `place`, wrapped in a world's two bars (worlds/World.h kRideStep)
inline uint32_t riddenPlace(uint32_t place, uint32_t away, uint32_t len) {
    constexpr uint32_t kRound = 2 * cap::kStepsPerBar;
    const uint32_t w = place % kRound;
    return (place - w + (w + away) % kRound) % len;
}
// The low byte of what a world asked of the lane for the line shown (worlds/World.h; of kRideHeld only a part). `away`:
// Transport::rideAway, 0 as written.
uint32_t rideAsked(const LaneHead& h, uint32_t away);
float riddenPlace(const LaneHead& h, float place, uint32_t away, int len);
inline void setRates(LaneHead& h, int both) {
    h.rates = (uint8_t)((h.rates & ~((1u << 2 * kOwnRateAt) - 1u)) | (unsigned)both);
}
inline void setPhraseRate(LaneHead& h, int r) { h.rates = (uint8_t)((h.rates & ~kRatesMask) | r); }

// Where a lane at `rate` is on step line `place` of pass `pass` of a Ground `len` steps long. HALF spreads one pass
// over two, DOUBLE plays two in one. `k`: 1 half a step on (DOUBLE only). False: no step starts here.
struct OwnPlace {
    uint32_t place, pass;
};
inline bool ownPlace(uint8_t rate, uint32_t place, uint32_t pass, uint32_t len, int k, OwnPlace& o) {
    if (rate == PR_HALF) {
        const uint32_t run = (pass & 1u) * len + place;
        o = {run / 2, pass / 2};
        return !(run & 1u) && !k;
    }
    if (rate != PR_DOUBLE) {
        o = {place, pass};
        return !k;
    }
    const uint32_t run = 2 * place + (uint32_t)k;
    o = run < len ? OwnPlace{run, 2 * pass} : OwnPlace{run - len, 2 * pass + 1};
    return true;
}

inline float stepSounding(const LaneHead& h, float place, uint32_t pass, int len) {
    const uint8_t rate = ownRate(h);
    if (rate == PR_HALF) place = (place + (float)((int)(pass & 1u) * len)) / 2.0f;
    else if (rate == PR_DOUBLE) place = 2.0f * place < (float)len ? 2.0f * place : 2.0f * place - (float)len;
    const int whole = (int)place;
    return h.len ? (float)(whole % h.len) + (place - (float)whole) : 0.0f;
}

// ---- a world slot's setup; the running state is worlds/WorldHost.h's Slot
// Append-only: files store the enum, never ticks.
enum QGrid : uint8_t { QG_16, QG_8, QG_4, QG_32, QG_16T, QG_8T, kQGrids };
constexpr int qGridTicks(uint8_t g) {
    return g == QG_8  ? cap::kTicksPerStep * 2
        : g == QG_4   ? cap::kTicksPerStep * 4
        : g == QG_32  ? cap::kTicksPerStep / 2
        : g == QG_16T ? cap::kTicksPerStep * 2 / 3
        : g == QG_8T  ? cap::kTicksPerStep * 4 / 3
                      : cap::kTicksPerStep;
}
constexpr uint8_t kHearNone = 0xff;
struct WorldSetup {
    UnitId type;   // kNoUnit: empty. An id this build lacks is kept
    uint8_t knobs[cap::kWorldKnobs];
    uint8_t mischief;
    uint8_t quantize;
    uint8_t cycle;   // in bars, 0 off
    // the lane on its input bus (C2), or kHearNone. If this slot or a higher one plays it, only the lane's own steps
    // are heard
    uint8_t hear;
    uint8_t grid;
    uint8_t pad[3];
    uint32_t seed;
};

// ---- a Ground's progression, as degrees of the project's key and scale
enum Advance : uint8_t { ADV_BAR, ADV_WORLD, kAdvances };   // append-only: every RATE bars, or a world channel's hit
// append-only bits: from the parallel major or minor (app::parallelScale)
enum SlotFlag : uint8_t { kSlotBorrow = 1 };
constexpr uint8_t kSlotFlags = kSlotBorrow;
struct ChordSlot {
    uint8_t degree;
    uint8_t flags;   // unknown bits load as 0
};
// Every field's 0 must mean "as the Ground has it": older songs, and writers of `slots` alone, rely on it.
struct ChordOwn {
    uint8_t beats;   // 0: the Ground's RATE, in bars
    int8_t push;   // steps its change lands before its line (below 0: after)
    uint8_t stack;   // 0: the Ground's STACK; else ChordKind + 1 (Theory.h)
    uint8_t voice;   // ownInv, ownSpread, ownOctave
    // the bass under it: 0 the root, k the k-th note up, kBassHold the note before
    uint8_t bass;
};
constexpr uint8_t kBassHold = 0xff;
constexpr int kOwnInvs = 6, kOwnSpreads = 4;   // NEAR and five inversions; the Ground's and three
// 0 NEAR: led from the chord before; else the inversion + 1
inline int ownInv(const ChordOwn& o) { return o.voice & 7; }
// 0 the Ground's SPREAD; else lim::kSpread + 1
inline int ownSpread(const ChordOwn& o) { return o.voice >> 3 & 3; }
inline int ownOctave(const ChordOwn& o) { return (o.voice >> 5 & 3) == 2 ? -1 : (o.voice >> 5 & 3) == 1 ? 1 : 0; }
inline uint8_t ownVoice(int inv, int spread, int octave) {
    return (uint8_t)((inv & 7) | (spread & 3) << 3 | (octave < 0 ? 2 : octave > 0 ? 1 : 0) << 5);
}
struct Progression {
    ChordSlot slots[cap::kChordSlots];
    ChordOwn own[cap::kChordSlots];
    uint8_t length;   // from 1
    uint8_t rate;
    uint8_t wander;   // the chance a slot plays a close relative
    uint8_t advance;
    uint8_t world;
    uint8_t channel;
    uint8_t turnaround;   // 1: a held FILL's last bar plays V and resolves on I
    uint8_t stack;   // Theory.h Stack
    uint8_t spread;   // close, open (every other note up an octave), wide (open, the bass an octave down)
};

constexpr uint32_t kDefaultSeed = 0x9e3779b9u;   // Sequencer::kSeed's value
constexpr uint16_t kFollowBpm = 0;
constexpr uint8_t kFollowSwing = 0xff;
constexpr uint32_t laneFxBit(int lane, int record) { return 1u << (lane * cap::kLaneFx + record); }
static_assert(cap::kLanes * cap::kLaneFx <= 32, "laneFxOff has a bit for every record");
constexpr uint32_t kLaneFxOffAll = laneFxBit(cap::kLanes, 0) - 1;

struct Ground {
    uint8_t bars;
    uint8_t swing;   // kFollowSwing or lim::kSwing
    uint16_t bpm;   // kFollowBpm or lim::kBpm
    uint8_t rampBars;   // bars to slide from the previous Ground's tempo (TempoSlide); 0: a jump
    uint8_t rest;   // EnergyLevel: FILL lifts from here, nine dots + FILL drains from here
    uint16_t nLocks;
    uint32_t seed;
    LaneHead lanes[cap::kLanes];
    WorldSetup worlds[cap::kWorldSlots];
    Progression prog;
    StepCore steps[cap::kGroundSteps];   // lane i's at i * cap::kMaxSteps
    StepLock locks[cap::kGroundLocks];   // the first nLocks, sorted by (pos, key)
    uint8_t fxOff;   // a bit per effect that is off while this Ground plays (FxOff)
    // the length it last fitted itself to (groundFit), 0: none. While `bars` equals it, the length follows the content
    // (barsToFit)
    uint8_t fitted;
    uint8_t pad[4];   // all the padding before the next field: two blank Grounds must be the same bytes
    // a bit per lane's own effect that is off (laneFxBit)
    uint32_t laneFxOff;
    // Bit j of locked[i] clear: step j of lane i holds no locks, so the sequencer skips searching the pool (cold
    // SDRAM). Never saved. The lock functions below keep it (it may be set with no lock left, never clear with one);
    // sanitize() rebuilds it exactly.
    uint64_t locked[cap::kLanes];
};
static_assert(cap::kMaxSteps <= 64, "a lane's steps fit Ground::locked's word");
inline int stepPos(int lane, int step) { return lane * cap::kMaxSteps + step; }
inline bool mayHaveLocks(const Ground& g, int lane, int step) { return (g.locked[lane] >> step) & 1u; }
inline StepCore& stepAt(Ground& g, int lane, int step) { return g.steps[stepPos(lane, step)]; }
inline const StepCore& stepAt(const Ground& g, int lane, int step) { return g.steps[stepPos(lane, step)]; }
inline bool followsProject(const Ground& g) { return g.bpm == kFollowBpm; }
// ---- a progression as a line of steps (ADVANCE BAR)
inline int progLength(const Progression& p) {
    return p.length < 1 ? 1 : p.length > cap::kChordSlots ? cap::kChordSlots : p.length;
}
inline int slotSteps(const Progression& p, int i) {
    const int b = p.own[i].beats;
    return b ? b * cap::kStepsPerBeat : (p.rate > 0 ? p.rate : 1) * cap::kStepsPerBar;
}
inline int progSteps(const Progression& p) {
    int n = 0;
    for (int i = 0, len = progLength(p); i < len; ++i) n += slotSteps(p, i);
    return n;
}
struct ChordSpot {
    uint8_t slot;
    uint16_t into, left;
};   // steps since its change, and until the next
// The chord sounding `pos` steps in. A chord is at least a beat and a push at most two steps, so pushed changes keep
// their order.
inline ChordSpot chordSpot(const Progression& p, uint32_t pos) {
    const int len = progLength(p), bar = (p.rate > 0 ? p.rate : 1) * cap::kStepsPerBar;
    int16_t line[cap::kChordSlots + 1];
    int total = 0;
    bool plain = true;
    for (int i = 0; i < len; ++i) {
        const ChordOwn& o = p.own[i];
        line[i] = (int16_t)total;
        total += o.beats ? o.beats * cap::kStepsPerBeat : bar;
        plain = plain && !o.beats && !o.push;
    }
    line[len] = (int16_t)total;
    const int at = (int)(pos % (uint32_t)total);
    if (plain || len < 2) {
        const int slot = plain ? at / bar : 0;
        return {(uint8_t)slot, (uint16_t)(at - line[slot]), (uint16_t)(line[slot + 1] - at)};
    }
    int slot = -1, start = 0, next = -1;
    for (int i = 0; i < len; ++i) {
        const int c = line[i] - p.own[i].push;
        if (c <= at) {
            slot = i;
            start = c;
        } else {
            next = c;
            break;
        }
    }
    const int first = total - p.own[0].push;
    // the first is late: the last one still sounds
    if (slot < 0) {
        slot = len - 1;
        start = line[slot] - p.own[slot].push - total;
    }
    if (first <= at) {
        slot = 0;
        start = first;
        next = total + line[1] - p.own[1].push;
    }   // the first is early
    else if (next < 0)
        next = first;
    return {(uint8_t)slot, (uint16_t)(at - start), (uint16_t)(next - at)};
}
// The end of a FOLLOW chain, or `lane` itself when it follows none. -1: a loop. inWorld(lane): a World plays it, so it
// follows nobody.
template <class In>
inline int echoes(const Ground& g, int lane, In&& inWorld) {
    const auto follows = [&](int l) { return g.lanes[l].under == SRC_FOLLOW && !inWorld(l); };
    int t = lane;
    for (int hop = 0; hop < cap::kLanes && t < cap::kLanes && follows(t); ++hop) t = g.lanes[t].follow;
    return t < cap::kLanes && !follows(t) ? t : -1;
}
inline bool stepPlays(const Ground& g, int lane, int i, bool fill) {
    const LaneHead& h = g.lanes[lane];
    if (h.under != SRC_EUCLID || !h.len) return stepOn(stepAt(g, lane, i));
    const int k = fill ? (h.euK * 2 < h.len ? h.euK * 2 : h.len) : h.euK;
    return euclidHit(h.len, k, h.euR, i % h.len);
}

// The hits HITS counts: a Euclid rhythm's, else the written ones.
int laneHits(const Ground& g, int lane);
void fitHits(LaneHead& h);   // into its length (on a phrase: into kMaxSteps)
// Turns a Euclid rhythm's hits into written steps; a world's, a phrase's and a followed lane's are not.
void laneToSteps(Ground& g, int lane);
// The written steps stay unheard; a hit takes the settings of the step under it. From written steps, it starts at the
// first. The caller must hold the audio.
void spreadHits(Ground& g, int lane, int k);
int hitsSometimes(const Ground& g, int lane);   // hits on steps that don't play every time
// a rhythm with no hits gets as many as the lane has written (none: four)
void dealHits(Ground& g, int lane);
// One step on (dir 1) or back (-1), with the locks. The caller must hold the audio.
void turnSteps(Ground& g, int lane, int dir);

// lockParam: false for a step extra (then lockStep gives it, else -1). lockKeyOf: -1 when the unit is neither `engine`
// nor COLOUR, or the index is too high.
bool lockParam(uint8_t key, UnitId engine, core::ParamId* out);
int lockStep(uint8_t key);
int lockKeyOf(core::ParamId p, UnitId engine);
constexpr uint8_t lockKeyOfStep(LockStep e) { return (uint8_t)(kLockStep + e); }

// The lock pool. `pos`: stepPos.
// returns the count; *first: where they start
int findLocks(const Ground& g, int pos, int* first);
int16_t lockValue(const Ground& g, int pos, uint8_t key, int16_t otherwise);
// false: the step or the pool is full (nothing changes)
bool setLock(Ground& g, int pos, uint8_t key, int16_t value);
void removeLock(Ground& g, int pos, uint8_t key);
void clearLocks(Ground& g, int pos);
void clearLaneLocks(Ground& g, int lane);
// A bit per lane whose engine changed, from bit 16 one per record (laneFxBit) whose effect did.
using LockLoss = uint64_t;
struct Sound;
LockLoss lockLoss(int lane, const Sound& was, const Sound& now);
constexpr uint32_t marksLost(LockLoss m) { return (uint32_t)(m >> 16); }
constexpr LockLoss laneLoss(int lane) {
    return (LockLoss)1 << lane | (LockLoss)((1u << cap::kLaneFx) - 1) << (16 + lane * cap::kLaneFx);
}
constexpr bool lockLost(LockLoss lost, int lane, uint8_t key) {
    if (key < kLockColour) return (lost >> lane) & 1;
    return key >= kLockSlot && ((lost >> (16 + lane * cap::kLaneFx + (key - kLockSlot) / cap::kFxValues)) & 1);
}
void clearLaneEngineLocks(Ground& g, int lane);   // key < kLockColour
// Replaces the lane's locks by room for *n and returns where it starts. *n is cut to what the pool holds; the caller
// must write exactly that many there, sorted by (pos, key), each inside the lane.
int openLaneLocks(Ground& g, int lane, int* n);
void markLocks(Ground& g, int lane);   // rebuilds its Ground::locked bits. Code that writes locks itself must call it

struct Sound {
    UnitId engine;   // kNoUnit: silent. An id this build lacks plays silent and is saved back
    int16_t preset;   // the preset list's number, -1 none
    uint8_t voices;
    uint8_t priority;   // the governor gives up the highest last
    uint8_t mute;
    uint8_t midiCh;   // 0 off
    uint8_t midiNote;
    uint8_t role;   // app::Role: set by a kit or a preset; NONE for a sound made by hand
    // 0.1 dB, under COLOUR LEVEL: a preset or kit sets it, so LEVEL stays the player's mix
    int16_t trim;
    int16_t params[cap::kSoundParams];   // by ParamDef index; past the engine's count: 0
    int16_t colour[cap::kColourParams];
    Mover movers[cap::kMovers];   // app/Mover.h
    fx::lane::Settings slots;
    // last, away from what every kit changes: UNDO also stores the bytes between two changes
    LaneOut out;
};

struct LaneWired {
    uint8_t ch, note;
    LaneOut out;
};
// CHOKE: a hit ends what the other lanes of its group play. 0: in none. A sample lane's is its own parameter, which
// steps can lock; every other lane's lies beside its effects' order.
constexpr int kChokes = 4;
inline int16_t& chokeOf(Sound& s) {
    return s.engine == core::unit::Sampler ? s.params[lanePageIndex(PG_SAMP) * kParamsPerPage + 7] : s.slots.choke;
}
inline int chokeOf(const Sound& s) { return chokeOf(const_cast<Sound&>(s)); }
inline LaneWired wiredAs(const Sound& s) { return {s.midiCh, s.midiNote, s.out}; }
inline void wire(Sound& s, const LaneWired& w) {
    s.midiCh = w.ch;
    s.midiNote = w.note;
    s.out = w.out;
}

// Append-only. PUNCH: everything TEMP moved jumps back; GLIDE: the listen points glide back, the rest jumps.
enum TempRelease : uint8_t { TEMP_PUNCH, TEMP_GLIDE, kTempReleases };
// Append-only. On the global grid, never a lane's own step.
enum TempLand : uint8_t { TEMP_LAND_16TH, TEMP_LAND_BEAT, TEMP_LAND_BAR, kTempLands };
// Read-only. A rhythm phrase's notes are unused. The file (PHRS) stores its fields, never this image.
constexpr int kPhraseName = 12;
struct Phrase {
    uint16_t id;   // 0: empty. A lane names its phrase by id, never by place
    uint8_t kind;   // app::Role (isPhraseKind); NONE: any
    uint8_t len;
    char name[kPhraseName];   // NUL-terminated
    StepCore steps[cap::kPhraseSteps];   // past `len`: a new step's values
};
static_assert(sizeof(Phrase) == 528, "a phrase is 16 B of head and 512 B of steps");

struct RowSlot {
    uint8_t ground;
    uint8_t times;
    int8_t move;   // MOVE: scale steps up or down (Harmony::carried). 1.0 plays the part where it was, and saves it so
    // 0 the project's own sounds, a factory kit's id + 1, or from kSlotKitNamed a name in Project::rowKits
    uint8_t kit;
};
constexpr uint8_t kSlotKitNamed = 128;
struct RowEvent {
    uint8_t slot;
    uint8_t pad;
    uint16_t step;   // from the slot's first step line, through its repeats
    core::Landing what;   // grid unused; a kind app::rowStores (app/Row.h), or a later build's, kept and not played
};
static_assert(sizeof(RowSlot) == 4 && sizeof(RowEvent) == 10, "the song row's records: 4 B a slot, 10 B a change");

// A knob move in the song (app/SongMoves.h). Append-only: stored by value.
enum class MoveKind : uint8_t {
    Sound,   // unit: the lane's engine; index: its ParamDef index; at: the lane
    Colour,   // core::unit::Colour; index: its ParamDef index; at: the lane
    Listen,   // index: the mover whose DEPTH it is; at: the lane, or kMixLane
    Fx,   // unit, index: the effect's ParamId; at: the lane of an amp, else 0
    World,   // unit: the world; index: its knob, or kKnobMischief; at: the world slot
    Energy,
    // unit: the effect in one of the lane's slots; index: its record * kSlotStride + the value's; at: the lane
    Slot,
    Thin,
};
struct SongKnob {
    UnitId unit;
    MoveKind kind;
    uint8_t index, at;
};
struct SongMove {
    UnitId unit;
    uint16_t step : 15;
    // 1: jumps there on that line (TEMP let go). 0: glides from the move before
    uint16_t jump : 1;
    int16_t value;
    MoveKind kind;
    uint8_t index, at;
    uint8_t slot;
};
static_assert(sizeof(SongMove) == 10, "a knob move: 10 B");
struct MoveList {   // in moveKey order (app/SongMoves.h)
    SongMove v[cap::kSongMoves];
    uint16_t n;
};
// A card the project minted (app/Mint.h). Its moves are app::CardFx by value (CardDo and CardTarget are append-only).
struct MintFx {
    uint8_t what;   // CardDo
    uint8_t target;   // CardTarget
    uint8_t index;
    uint8_t ramp;
    int16_t by;
    uint16_t arg;
};
struct MintedCard {
    uint16_t id;   // kMintBase + its number; 0: free
    uint8_t slot;   // CardSlot
    uint8_t life;   // bars; 0 stays
    uint8_t nFx;
    uint8_t pad;
    char name[12];   // never renamed
    MintFx fx[cap::kMintFx];
};
static_assert(sizeof(MintFx) == 8 && sizeof(MintedCard) == 18 + 8 * cap::kMintFx,
              "a minted card is 18 B and 8 B a move");

struct Project {
    char name[16];
    uint16_t bpm;
    uint8_t swing;
    uint8_t key;
    uint8_t scale;
    uint8_t master;
    uint8_t tempRelease;
    uint8_t tempLand;
    // a card id per lane key (app/Cards.h), 0 empty; one this build lacks is kept and plays nothing
    uint16_t hand[cap::kHandSlots];
    // Runtime, never stored. idle: a bit per sound nothing plays and that is not sounding (refreshIdle, main loop).
    // ampHeld: a bit per sound holding an amp slot (copied from FxSection by the instrument, for the cost model).
    uint16_t idle;
    uint16_t ampHeld;
    Sound sounds[cap::kLanes];
    FxSettings fx;
    Mover mixMovers[cap::kMovers];
    Ground grounds[cap::kGrounds];
    SliceMap slices[kSliceMaps];
    LoopFit loops[kLoopFits];
    Phrase phrases[cap::kProjectPhrases];   // copied in when a lane takes one: the project plays without the card
    MoveList moves;   // must lie before `row`: UNDO looks here only when told
    RowSlot row[cap::kRowSlots];   // rowLen of them (0: no row, PLAY loops the Ground on show)
    // in (slot, step) order; equal ones in the order they were added
    RowEvent rowEvents[cap::kRowEvents];
    // "": free
    char rowKits[cap::kRowKits][sizeof(name)];
    uint16_t nRowEvents;
    uint8_t rowLen;
    uint8_t rowLoop;   // at the end: 1 back to the first slot, 0 stop
    uint8_t kit;   // 0 none
    uint8_t hears;   // what Folly listens to: 0 LINE IN, 1 to 10 a lane
    uint8_t lineGain;   // the line input's: 0..15, 1.5 dB each
    uint8_t lineSide;   // audio::Hearing::Channel: both, the left one, the right one
    uint16_t mints;   // minted so far: a number is never used twice, so a stored hand or row means one card
    MintedCard minted[cap::kMintedCards];
    // measured on save (audio/Loudness.h), quarter dB below full scale; 0: never
    uint8_t loud;
};
inline const char* rowKitName(const Project& pj, uint8_t kit) {
    const int i = kit - kSlotKitNamed;
    return i >= 0 && i < cap::kRowKits && pj.rowKits[i][0] ? pj.rowKits[i] : nullptr;
}
inline bool rowNamesKit(const Project& pj) {
    for (int s = 0; s < pj.rowLen; ++s)
        if (pj.row[s].kit >= kSlotKitNamed) return true;
    return false;
}
// Everything that asks for a Ground's tempo or swing must read these. `own`: a Ground's field read earlier.
inline int bpmOf(const Project& pj, uint16_t own) { return own == kFollowBpm ? pj.bpm : own; }
inline int swingOf(const Project& pj, uint8_t own) { return own == kFollowSwing ? pj.swing : own; }
inline int bpmOf(const Project& pj, const Ground& g) { return bpmOf(pj, g.bpm); }
// From the tempo heard when a Ground landed to its own over its first `rampBars`, in whole BPM. It changes every second
// step: SWING moves the one between.
struct TempoSlide {
    int from = 0;   // the tempo it left; 0: no slide
    uint32_t at = 0;   // steps since the Ground landed
    void land(int heard) {
        from = heard;
        at = 0;
    }
    static uint32_t steps(const Ground& g) {
        return g.bpm == kFollowBpm ? 0 : (uint32_t)g.rampBars * cap::kStepsPerBar;
    }
    bool on(const Ground& g) const { return from && at < steps(g); }
    int bpm(const Project& pj, const Ground& g) const {
        const int to = bpmOf(pj, g);
        if (!on(g)) return to;
        const int len = (int)steps(g), far = to > from ? to - from : from - to,
                  gone = (far * (int)(at & ~1u) + len / 2) / len;
        return to > from ? from + gone : from - gone;
    }
};
inline int swingOf(const Project& pj, const Ground& g) { return swingOf(pj, g.swing); }
// The Ground's own value if it has one, else the project's.
inline uint16_t& bpmHome(Project& pj, Ground& g) { return g.bpm == kFollowBpm ? pj.bpm : g.bpm; }
inline uint8_t& swingHome(Project& pj, Ground& g) { return g.swing == kFollowSwing ? pj.swing : g.swing; }
// main.cpp news two (live and scratch) on the SDRAM heap.
static_assert(
    sizeof(Ground) == 8800,
    "Ground changed size. A new field: write it at the END of its record in ProjectFile.cpp, read it last with its default, clamp it in sanitize(), then set the size here");
static_assert(
    sizeof(Project) == 170432,
    "Project changed size. A new field: write it at the END of its section in ProjectFile.cpp, read it last with its default, clamp it in sanitize(), then set the size here");

// nullptr: an id this build lacks. Passed in so that the model links no engine code.
using ParamsOf = const core::ParamDef* (*)(UnitId unit, int* count);

void freshStep(StepCore& s, int gate);
void makeGround(Ground& g);
// the engine's defaults and COLOUR's (paramsOf may be null: all 0)
void makeSound(Sound& s, UnitId engine, ParamsOf paramsOf);
void makeProject(Project& pj, ParamsOf paramsOf);
// tenths of a semitone: the TUNE that plays a note as written, and an octave
constexpr int kPlainTune = 600, kTuneOctave = 120;
// semitones, in whole octaves
int tunedBy(UnitId engine, const int16_t* params, ParamsOf paramsOf);
// puts this sound where its role plays, whatever its TUNE
int homeRoot(int role, UnitId engine, const int16_t* params, ParamsOf paramsOf);
// ROOT for a new sound: its role's place if the role changed (unless notes were set by hand: OWN NOTES, IN KEY, TO
// CHORD), else as heard before
int rootWith(const LaneHead& h, const Sound& was, const Sound& is, ParamsOf paramsOf);
// clears its engine locks in every Ground
void setEngine(Project& pj, int lane, UnitId engine, ParamsOf paramsOf);
// Clamps any bytes to a valid project. Idempotent; a valid project comes out byte-identical. With paramsOf, a known
// unit's values are clamped to its table and zeroed past its count; an unknown id's are kept.
void sanitize(Project& pj, ParamsOf paramsOf);
uint32_t chokedBy(const Project& pj, int lane);   // a bit per lane of its CHOKE group, itself too; 0: in none
void sanitize(Ground& g);

int findPhrase(const Project& pj, uint16_t id);   // its slot in pj.phrases, or -1
// nullptr, a missing id, plays silence
inline const Phrase* phraseAt(const Project& pj, uint16_t id) {
    const int i = findPhrase(pj, id);
    return i < 0 ? nullptr : &pj.phrases[i];
}
// For Energy to thin a phrase; 0 always plays.
constexpr uint8_t metricRank(int stepInBar) {
    return stepInBar % cap::kStepsPerBar == 0      ? 0
        : stepInBar % (cap::kStepsPerBar / 4) == 0 ? 1
        : stepInBar % 2 == 0                       ? 2
                                                   : 3;
}
static_assert(metricRank(0) == 0 && metricRank(4) == 1 && metricRank(6) == 2 && metricRank(7) == 3 &&
                  metricRank(16) == 0,
              "bar, beat, eighth, sixteenth");
// A phrase made from a lane's steps. Only this project has it, so scrolling must never push it out of the table.
constexpr uint16_t kOwnPhraseId0 = 0xff00;
constexpr bool isOwnPhrase(uint16_t id) { return id >= kOwnPhraseId0 && id < kOwnPhraseId0 + cap::kOwnPhrases; }
// a free id, else one no lane plays (it is replaced); 0: all are played
uint16_t nextOwnPhrase(const Project& pj);
bool phraseInUse(const Project& pj, uint16_t id);
// Its slot: its own, a free one, or one no lane plays. -1: every slot is played (nothing changes). `spare`: ids that
// keep their places though no lane plays them
int keepPhrase(Project& pj, const Phrase& ph, const uint16_t* spare = nullptr, int nSpare = 0);
void sanitize(Phrase& ph);   // past len, fresh steps (id 0: all zero)

// ---- a sampler sound's value 0 is its sample
const SliceMap* findSlices(const Project& pj, int sample);
// its own, a free one, or one whose sample nothing plays (nullptr: all in use)
SliceMap* sliceMapFor(Project& pj, int sample);
const LoopFit* findLoopFit(const Project& pj, int sample, int wantS, int wantE, int algo, int search, int fadeKey,
                           int wantIn);
// a free one, or one no sampler asks for (nullptr: all in use)
LoopFit* loopFitFor(Project& pj);
// samples a sound or a sample lock names, below count
void samplesUsed(const Project& pj, SampleSet& used, int count);
// A sampler lane whose new sample is still loading plays the one before (SampleItem::standIn). lastHad: what each lane
// last had in memory, + 1 (0: nothing in this song)
void keepLanesSounding(const Project& pj, SampleLib& lib, int16_t lastHad[cap::kLanes]);
// map[old] < 0 leaves the reference
void remapSamples(Project& pj, const int16_t* map, int count);

int16_t sendToColour(int send);   // 0..127 as COLOUR's REVERB or DELAY (0..1000)
// exact for every send value. Inline: the resolver's interrupt code
inline int16_t sendFromColour(int v) { return (int16_t)((v * 127 + 500) / 1000); }
// 0..127. DELAY and REVERB live in the sound's COLOUR; CHORUS is the send of the slot that holds it.
int sendOf(const Project& pj, int sound, int e);
const char* sendName(const Project& pj, int slot);
void setSend(Project& pj, int sound, int e, int v);   // clamped to 0..127
// a bit per effect (0 delay, 1 reverb, 2 chorus) a sound other than `except` uses
uint8_t sendsInUse(const Project& pj, int except = -1);
bool applyPresetFx(Project& pj, int sound, int id);   // the sends go through setSend
// two 0..127 levels as COLOUR LEVEL (0.1 dB; 127 x 127 is 0 dB exactly)
int16_t levelToColour(int partLevel, int laneLevel);
// A stored lock key as the instrument reads it (app::lockKey(page, slot); a send as PG_FXSEND, its value back to
// 0..127), or -1.
int runtimeLock(uint8_t key, bool sampler, int16_t* value);
int lockFromRuntime(uint8_t key, bool sampler);   // and back, -1 if it has none (a send's value: sendToColour)
// Sets Project::idle: sounds with no engine, or no lane step or Euclid hit on any Ground. `busy`: a bit per sound
// sounding now. Main loop.
void refreshIdle(Project& pj, uint32_t busy = 0);
bool lanePlaysOn(const Project&, const Ground&, int lane);
// a sampler loop in SYNC plays whenever the song does; the lane's own steps are not heard, and no Ground counts as
// filled for it
bool loopRuns(const Project&, const LaneHead&, int lane);
// Bars to hear all of it once, from 1.
int groundFit(const Project& pj, const Ground& g);
// The length the Ground should have now: its own once BARS was turned, else what fits. In the song it only grows:
// shorter would drop the changes past its end. fitBars: the caller must hold the audio, unless `pj` is a copy.
int barsToFit(const Project& pj, int ground);
void fitBars(Project& pj, int ground, int bars);
bool groundEmpty(const Project& pj, const Ground& g);
bool lanePlays(const Project& pj, int lane);

// Rows on PROJECTS above the card's: DEMO, an empty song, then one from each Starter (FactoryProjects.cpp).
constexpr int kFactoryProjects = 1 + cap::kStarters + 1;
constexpr int kDemoRow = -kFactoryProjects, kEmptyRow = kDemoRow + 1, kNewRow = kEmptyRow + 1;
constexpr int kFileRow = -127;   // no row: a song file outside the slots (CardFiles::openSong)
const char* factoryProjectName(int i);
class KitBank;
// kits: the card's, for a Starter that plays one
void makeFactoryProject(int i, Project& pj, const KitBank* kits = nullptr);
void makeDefaultProject(Project& pj);
void makeNewProject(Project& pj);
void makeDemoV0(Project& pj);
bool makeDemo(Project& pj);   // loaded at boot when there is no project. False: a preset it names does not exist
void makeDemoSong(Project& pj);
void makeStressProject(Project& pj);
void makeVoiceStressProject(Project& pj);
void makeExactScene(Project& pj);   // the audio golden's (tests/audio, exact-v10)

}   // namespace app

#endif
