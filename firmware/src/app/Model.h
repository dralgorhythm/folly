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

// Everything that makes a project: the mockup's S.patterns, S.parts and S.songs as plain data. Every field holds a valid value at all
// times (the sequencer reads it from the audio interrupt while the UI edits it), and nothing in here points anywhere, so a project is
// copied, saved and undone with memcpy.
namespace app {

constexpr int kLanes = cap::kLanes;
constexpr int kLocksPerStep = cap::kLocksPerStep;

// The limits of the project's numbers: one home for each, read by the knobs (app/Bindings.cpp), the file check (ProjectFile.cpp sanitize) and the
// screens that turn them by hand, so a knob can never set what a load would clamp, or the reverse.
struct Range { int16_t lo, hi; };
namespace lim {
constexpr Range kBpm{40, 240}, kSwing{0, 50}, kKey{0, 11}, kLevel{0, 127}, kPrio{0, 3};
constexpr Range kTrim{-600, 240};   // a sound's loudness match, 0.1 dB
constexpr Range kRoot{12, 108};                      // a lane's root, a MIDI note
constexpr Range kNote{-24, 24};                      // the position a knob, a key or a Phrase gives a step's note, as its lane counts (app/Spelling.h); a slice's pitch too. Not what a step stores: that is not clamped
constexpr Range kVel{1, 127}, kGate{1, 188}, kProb{0, 100}, kInv{0, 3}, kStrum{0, 120};
constexpr Range kArpOct{1, 4}, kArpGate{5, 100};
constexpr Range kRowTimes{1, 16}, kRampBars{0, 8}, kMidiCh{0, 16}, kMidiNote{0, 127}, kOutNote{0, 128}, kPatch{0, 128};
constexpr Range kMicro{-cap::kTicksPerStep / 2, cap::kTicksPerStep / 2 - 1};   // a step's timing offset, ticks
constexpr Range kLean{-cap::kTicksPerStep / 2, cap::kTicksPerStep / 2};          // a whole lane's, on top of its steps' own
constexpr Range kAccent{-100, 100};                 // % (app/Accent.h): under 0 the beats, over 0 every third step
constexpr Range kWorldKnob{0, 127}, kQuantize{0, 100}, kDepth{-1000, 1000};
// harmony (design section 14), in degrees of the project scale: a lane's BASE, how far a hit's value reaches (RANGE) and how much further at
// raised Energy (REACH, gone: its byte has to read 0); STRAY and WANDER are chances in %; a progression's chord is a degree, I..VII
constexpr Range kBase{-21, 21}, kRange{0, 14}, kStray{0, 100}, kWander{0, 100}, kChordDegree{0, 6};
constexpr Range kChordRate{1, cap::kGroundBars};     // bars per chord
constexpr Range kChordPush{-1, 2};                   // steps early: a sixteenth late, on its line, a sixteenth early, an eighth
constexpr Range kStack{0, 3}, kSpread{0, 2};         // every chord lane's chord: STACK triad, seventh, ninth, ninth with its flat ninths; SPREAD close, open, wide (app::Stack)
constexpr int voicesMax(bool sampler) { return sampler ? 8 : 5; }   // a part's VOICES, from 1
}

// A parameter locked to one step (a p-lock).
struct Lock {
    uint8_t key;     // lockKey(page, param)
    uint8_t pad;
    int16_t value;
};


struct Arp {
    uint8_t mode;    // kArpModes
    uint8_t rate;    // index into kArpRates
    uint8_t oct;     // 1..4
    uint8_t gate;    // 5..100 %
};


// A lane's MIDI: the channel it listens and sends on, and (on a channel it shares with other lanes, as drum lanes on 10 do) the
// note that is it. Project-wide: lane n of every pattern.
struct LaneMidi {
    uint8_t ch;      // 0 off, 1..16
    uint8_t note;    // 0..127: the trigger note on a shared channel; a sampler lane alone on its channel plays around it
};
// Where a lane's notes go, set apart from what it hears. All 0: a song from before these had them.
enum LanePlays : uint8_t { PLAYS_BOTH, PLAYS_OUT, PLAYS_HERE, kLanePlays };   // here and at MIDI OUT, only out, only here. Append-only
struct LaneOut {
    uint8_t ch;      // SENDS TO: 0 as it hears (app/MidiMap.h channelOut), 1..16
    uint8_t note;    // AS NOTE: 0 as played, else this note + 1
    uint8_t plays;   // LanePlays
    uint8_t patch;   // PATCH: 0 leaves the machine's as it is, 1..128
};

// A sample cut into slices. It belongs to the sample, not to a lane: every lane that plays the sample plays the same slices. Each slice has settings of
// its own, on top of what a step's locks do to it.
constexpr int kSliceMaps = 16;
enum : uint8_t { SLICE_REVERSE = 1, SLICE_MUTED = 2 };
constexpr int kSliceSwing = 2;   // from this bit up, on the first slice alone: the SWING in the loop, taken off the song (REC, in bars). 0 else
// ... and how one hit plays it (NoteStart::sliceRev): the other way round than it is set, in a loop that a World turned round
enum : uint8_t { HIT_FLIPPED = 1, HIT_LOOP_BACK = 2 };
constexpr int kLoopParts = 256;   // count-ok: a byte's (NoteStart::sliceAt, a place in the loop)
struct Slice {
    uint32_t start;   // frame
    int8_t pitch;     // semitones, -24..24
    uint8_t level;    // 0..127, 127 as recorded
    uint8_t flags;    // SLICE_REVERSE, SLICE_MUTED, kSliceSwing
    uint8_t pad;
};
struct SliceMap {
    int16_t sample;   // the sample's number, -1: this map is free
    uint8_t count;    // slices, 0..kSlices
    uint8_t pad;
    uint32_t frames;  // the sample's length when it was cut: a different file of that name has to be cut again
    Slice s[kSlices];
};

// Loop points AUTO found. Like slices they go with the sample; a sample looped from other START and END, or another way, has an entry of its own.
constexpr int kLoopFits = 32;
struct LoopFit {
    int16_t sample;          // -1: this entry is free
    int16_t wantS, wantE;    // the START and END it was found from
    uint8_t algo, search;
    uint8_t fadeKey;         // the fade it was found for (loopFadeKey)
    uint8_t corr;            // 0..100: how alike the two ends are, for CURVE MATCH
    int16_t wantIn;          // and the LOOP IN (loopInKey): not 0, `start` to `end` is the lap, and START (END in REVERSE) stays where the knob says
    uint32_t frames;         // the sample's length then
    uint32_t start, end;
};
inline uint8_t loopFadeKey(const int16_t* lp) { return lp[LP_AUTO] == AUTO_POWER ? (uint8_t)(lp[LP_XFADE] | (lp[LP_UNIT] << 7)) : 0; }   // (matching zero crossings does not depend on it)
inline int16_t loopInKey(const int16_t* sm, const int16_t* lp) { return sm[6] == 1 ? (int16_t)-lp[LP_IN] : lp[LP_IN]; }   // count-ok: SAMPLE's REVERSE, which plays the once at the other end


constexpr int kDrumChannel = 10, kDrumLane = 7;   // General MIDI's, and the first lane that starts on it
void defaultMidi(LaneMidi midi[kLanes]);         // lanes 1-7 on channels 1-7; drum lanes 8-10 on 10 as kick 36, snare 38, closed hat 42

// A sound: what a lane plays (lane i plays sound i, from the cutover), and what the engine, the effects and the governor keep their state by.
constexpr int kSounds = cap::kSounds;
static_assert(kSounds == kLanes, "a lane owns its sound");
// A sound's letter and colour, by lane (today's seven part colours, then three more; the look's final palette is X05's).
inline constexpr const char* kPartName[kSounds] = {"A", "B", "C", "D", "E", "F", "G", "H", "I", "J"};
inline constexpr uint32_t kPartHex[kSounds] = {0xd9773f, 0x5cb8b0, 0xd0607e, 0xd6e04a, 0x8db45a, 0x9a87c8, 0x5f86bf, 0x6fc2a2, 0xc9564a, 0xdda3b4};
using SoundId = uint8_t;
constexpr int kVoiceBudget = cost::kVoiceBudget;   // in plain voices (cost/CostTable.h)
constexpr int kMaxSteps = cap::kMaxSteps;   // a lane's steps
constexpr int kGrounds = cap::kGrounds;

}  // namespace app

// ==== The v10 model (cutover X01, design §10.1 L1 to L3, design-audit 05 §3.2) =========================================================
// The project after the cutover: a lane owns its sound, rhythm lives in Grounds (steps, lane heads, world setups), and a step is an 8-byte
// StepCore with its locks in a sorted pool. It sits beside today's model until the cutover streams (X02 file, X03 sequencer, X04
// instrument, X05 UI, X06 content, X07 web) have moved onto it; then the old types above go and this namespace's types take their names.
// Same rules as above: every field valid at all times, no pointers, copied and undone with memcpy. sanitize() makes any bytes valid.
namespace core { struct ParamDef; }
namespace app {
namespace v10 {

using core::UnitId;

// ---- the step (L2)
enum StepFlag : uint8_t { kStepOn = 1 };
// The condition byte: a basic kind below kCondAofB; at or above it, A of B (A = bits 0..2 + 1, B = bits 3..5 + 1, 1 <= A <= B, 2 <= B).
enum Cond : uint8_t { COND_ALWAYS = 0, COND_FILL, COND_NOT_FILL, COND_FIRST, kCondBasic, kCondAofB = 0x40 };
constexpr uint8_t condAofB(int a, int b) { return (uint8_t)(kCondAofB | ((b - 1) << 3) | (a - 1)); }
constexpr int condA(uint8_t c) { return (c & 7) + 1; }
constexpr int condB(uint8_t c) { return ((c >> 3) & 7) + 1; }
static_assert(cap::kCondCycle <= 8, "A and B are three bits each");

struct StepCore {      // 8 bytes: the pool is cap::kGroundSteps of them
    uint8_t flags_;    // StepFlag, and above it the note's marks (app/Lens.h: the chord it was written over, kept): reached through stepOn and stepMarks, below
    int8_t note_;      // its pitch as it was written, in semitones over the lane's ROOT (a sampler: over the sample's own pitch): reached through stepNote, below.
                       // What it plays is the lane's PITCH's to say (app/Lens.h); what position it sits on, app/Spelling.h's
    uint8_t vel;       // lim::kVel
    uint8_t gate;      // lim::kGate, read through gateLen
    uint8_t prob;      // lim::kProb, %
    int8_t micro;      // timing offset in ticks, lim::kMicro (half a step each way, C1 §1.6)
    uint8_t energy;    // bits 0..1 the lowest Energy it plays at, 2..3 the highest, 4..6 ratchet count - 1
    uint8_t cond;      // Cond
};
static_assert(sizeof(StepCore) == 8, "design-audit 05 §3.2: a step core is 8 bytes");
static_assert(cap::kRanks <= 4 && cap::kRatchets <= 8, "the energy byte holds two 2-bit levels and a 3-bit ratchet");
// How long a note lasts, in 32nds of a step: a gate up to 127 is that many, and from 128 each is a whole step, 4 to 64 (four bars).
constexpr int kGatePerStep = 32, kGateWhole = 128, kGateBias = kGateWhole - kGateWhole / kGatePerStep;
constexpr int gateLen(int gate) { return gate < kGateWhole ? gate : (gate - kGateBias) * kGatePerStep; }
constexpr uint8_t gateOf(int len) {   // the gate nearest to a length
    return (uint8_t)(len < lim::kGate.lo ? lim::kGate.lo : len < kGateWhole ? len
                   : (len + kGatePerStep / 2) / kGatePerStep + kGateBias > lim::kGate.hi ? lim::kGate.hi : (len + kGatePerStep / 2) / kGatePerStep + kGateBias);
}
static_assert(gateLen(kGateWhole) == kGateWhole && gateLen(lim::kGate.hi) == cap::kMaxSteps * kGatePerStep, "the two halves meet, and the longest note is the longest lane");
constexpr int energyLo(const StepCore& s) { return s.energy & 3; }
constexpr int energyHi(const StepCore& s) { return (s.energy >> 2) & 3; }
constexpr int ratchet(const StepCore& s) { return ((s.energy >> 4) & 7) + 1; }   // 1..cap::kRatchets hits
constexpr uint8_t packEnergy(int lo, int hi, int ratchets) { return (uint8_t)(lo | (hi << 2) | ((ratchets - 1) << 4)); }
// The only doors to a step's note and flags (issue 1935): nothing else names note_ or flags_ (tools/step_doors_lint.py), so what a step stores
// can change here alone. A whole StepCore copied, compared or cleared carries both and needs no door. Each is always inlined: it costs what the field did.
// What no lint sees: a whole step copied between a Phrase and a lane carries a position into a pitch (or a pitch into a position), and so does a
// step copied between lanes of two homes. Go by phraseNotch and setStepNotch there (app/Spelling.h), as Starters.cpp and Clipboard.h's pasteStep do;
// setPhraseNotch, lens::atNotch and lens::spell are not confined either, and each makes the form it says.
// The flags byte is full (the on bit, seven bits of marks). A step's next flag goes in a bit its other bytes leave free: bit 7 of energy, of vel
// (lim::kVel ends at 127) or of prob (lim::kProb at 100), with a door like these; the song file has room for it as it stands.
constexpr uint8_t kStepKnown = 0xff;   // the flag bits a load keeps (sanitizeStep): the on bit and the note's marks
constexpr bool stepOn(const StepCore& s) { return s.flags_ & kStepOn; }
// The on bit alone: every other flag stays. (Written as a merge under the bit's mask, which the compiler folds: `setStepOn(s, !stepOn(s))` is one exclusive or.)
__attribute__((always_inline)) constexpr void setStepOn(StepCore& s, bool on) { s.flags_ = (uint8_t)(s.flags_ ^ ((s.flags_ ^ (on ? kStepOn : 0)) & kStepOn)); }
__attribute__((always_inline)) constexpr int stepNote(const StepCore& s) { return s.note_; }                 // the stored number: what it means is the lane's PITCH
__attribute__((always_inline)) constexpr void setStepNote(StepCore& s, int note) { s.note_ = (int8_t)note; }   // not clamped: a caller with a limit applies it
// The flag bits other than the on bit (none yet): only for what carries a whole step's flags a field at a time (the song file, sanitizeStep).
__attribute__((always_inline)) constexpr uint8_t stepMarks(const StepCore& s) { return (uint8_t)(s.flags_ & ~kStepOn); }
__attribute__((always_inline)) constexpr void setStepMarks(StepCore& s, uint8_t marks) { s.flags_ = (uint8_t)((s.flags_ & kStepOn) | (marks & ~kStepOn)); }
// A Phrase's step holds a position: whichever lane plays it counts it, in degrees, chord tones or semitones (a lane's own step holds a pitch
// and its marks: app/Spelling.h stepNotch, setStepNotch). And, where a lane's marks would be, `above`: one semitone over or under that position
// (a note between two of the scale's, a blue note under a chord tone), as a Starter's "3#" and "4b" are. The lane plays the position where it
// stands now and the semitone beside it. These name that, where code lays or reads a phrase's notes. A printed hit that is a position still
// (app/Print.h PrintPlan) is in this form too.
constexpr uint8_t kPhraseOver = 2, kPhraseUnder = 4;   // (of stepMarks: a phrase's step has no chord and no home to mark)
constexpr int phraseNotch(const StepCore& s) { return stepNote(s); }
constexpr int phraseAbove(const StepCore& s) { return (stepMarks(s) & (kPhraseOver | kPhraseUnder)) == kPhraseOver ? 1 : (stepMarks(s) & (kPhraseOver | kPhraseUnder)) == kPhraseUnder ? -1 : 0; }
constexpr void setPhraseNotch(StepCore& s, int notch, int above = 0) { setStepNote(s, notch); setStepMarks(s, above > 0 ? kPhraseOver : above < 0 ? kPhraseUnder : 0); }
// Energy against a step (design-audit 05 §4.1): it plays while its window holds the level, and its condition agrees. In a fill = at Peak.
// FIRST and A of B are not played yet (they play always, as before).
constexpr bool belowWindow(const StepCore& s, int energy) { return energy < energyLo(s); }
constexpr bool aboveWindow(const StepCore& s, int energy) { return energy > energyHi(s); }
constexpr bool condPlays(uint8_t cond, int energy) {
    return cond == COND_FILL ? energy == EN_PEAK : cond == COND_NOT_FILL ? energy != EN_PEAK : true;
}
__attribute__((always_inline)) constexpr bool playsAtAnyEnergy(const StepCore& s) { return (s.energy & 15) == (EN_PEAK << 2) && s.cond == COND_ALWAYS; }   // window 0..3, always

// A lock: a value held on one step. Pool position, then key, ascending; at most cap::kLocksPerStep per step. The key is the sound's own
// space: an engine parameter index, then COLOUR's, then the step's extras (a chord is locks too, so a plain step costs nothing for it).
enum LockStep : uint8_t { LS_CHORD, LS_INV, LS_SPREAD, LS_STRUM, kLockSteps };   // append-only
constexpr int kLockColour = cap::kSoundParams;                       // key kLockColour + i: COLOUR parameter i
constexpr int kLockStep = kLockColour + cap::kColourParams;          // key kLockStep + i: LockStep i
constexpr int kLockFx = kLockStep + kLockSteps;                     // key kLockFx + i: effect lock row i (app/ParamIds.h kFxLocks, X10b)
constexpr int kLockSlot = kLockFx + app::kFxLockRows;                // key kLockSlot + record * cap::kFxValues + k: value k of the lane's own effect in that record
constexpr int kSlotKeys = cap::kLaneFx * cap::kFxValues, kLockEnd = kLockSlot + kSlotKeys;
static_assert(kLockEnd <= 256, "a lock key is a byte");
constexpr int kSlotStride = 16;   // count-ok: a file's (a lock's index, a knob move's), whatever cap::kFxValues is: value k of record r is r * kSlotStride + k
static_assert(cap::kFxValues <= kSlotStride && cap::kLaneFx * kSlotStride <= 256, "a value has its place in a byte");
constexpr uint8_t slotLockKey(int record, int value) { return (uint8_t)(kLockSlot + record * cap::kFxValues + value); }
// A step's lock on its sound's COLOUR (any parameter but the two sends, which keep PG_FXSEND): run-time keys kRtColourLock + colour::Param.
// They ride the effects set (app::lockIsFx: fxSet / fxRelease hold them for the step), and the lane's COLOUR follows (audio/Resolver.h colour()).
constexpr int kRtColourLock = app::kRtFxLock + app::kFxLockRows;
static_assert(kRtColourLock + cap::kColourParams <= 256, "a run-time COLOUR lock key is a byte");
constexpr int kRtSlotLock = kRtColourLock + cap::kColourParams;       // ... and on its lane's own effects: kRtSlotLock + (key - kLockSlot), held the same way
static_assert(kRtSlotLock + kSlotKeys <= 256, "a run-time lock key of a lane's effect is a byte");
inline bool rtSlotLock(uint8_t key) { return key >= kRtSlotLock && key < kRtSlotLock + kSlotKeys; }
inline bool rtColourLock(uint8_t key) { return key >= kRtColourLock && key < kRtColourLock + cap::kColourParams; }
// StepLock::key is an IN-MEMORY encoding only: never written to a file, a card, a MIDI map or the web schema. Its boundaries are capacity
// constants (raising cap::kSoundParams moves every key above it) and it does not say whose engine it is. What is stored is the ParamId
// {unit, index} from lockParam(), or the LockStep value for a step extra; on load, lockKeyOf() maps it back and refuses (drop the lock) a
// unit that is neither the lane's engine, COLOUR nor a lockable effect (kLockFx). Changing a sound's engine goes through setEngine(), which clears that lane's
// engine-range locks in every Ground so they never retarget onto the new engine's same index (COLOUR and step-extra locks stay).
// For X02, which has the registries: check cap::kSoundParams >= every registered engine's nParams (and colour::kParams <= kColourParams).
struct StepLock {
    uint16_t pos;      // the step's pool position (lane * cap::kMaxSteps + step)
    uint8_t key;
    uint8_t pad;
    int16_t value;
};

// ---- the lane head (L1)
enum Source : uint8_t { SRC_STEPS, SRC_EUCLID, SRC_WORLD, SRC_FOLLOW, SRC_PHRASE, kSources };   // append-only: where a lane's own pattern comes from (a phrase: F01, design 15). SRC_WORLD is stored by older files alone (sanitize): a World plays OVER a lane (LaneHead::over), and heardFrom answers it
enum PhraseRate : uint8_t { PR_NORMAL, PR_HALF, PR_DOUBLE, kPhraseRates };   // append-only: a phrase step per lane step, per two, two per one
enum Combine : uint8_t { COMB_WORLD, COMB_BOTH, COMB_AGREE, COMB_STEPS_SILENCE, kCombines };   // world only, both, only where both agree, steps silence it
enum EnergyResponse : uint8_t { ER_OFF, ER_ACCENT, ER_RATCHET, ER_BOTH, kEnergyResponses };
// A lane's response at Peak by its sound's role (L13): kicks hold the floor (accent, no roll), every other lane accents
// and, when FILL brought it there, rolls its last hit of the bar. Content sets it where it places a kick; once sounds carry a role, new lanes take it from there.
constexpr EnergyResponse defaultResponse(Role r) { return r == Role::Kick ? ER_ACCENT : ER_BOTH; }
constexpr int kThinAll = 100;   // count-ok: LaneHead::rests is a percentage
struct LaneHead {
    uint8_t under;     // Source: the lane's own pattern, under a World when `over` is set
    uint8_t world;     // with `over`: the world slot, 0..cap::kWorldSlots-1
    uint8_t follow;    // SRC_FOLLOW: the lane it follows, never itself
    uint8_t channel;   // the world's channel it plays, 0..cap::kWorldChannels-1
    uint8_t combine;   // Combine: what the lane's own pattern does under its World
    uint8_t energy;    // EnergyResponse (FILL on a step lane, L13: ER_BOTH)
    uint8_t len;       // 1..cap::kMaxSteps
    uint8_t euK, euR;  // SRC_EUCLID: hits 0..len, rotation 0..len-1 (a lane on a phrase keeps the ones it had, whatever the phrase's length: fitHits)
    uint8_t root;      // lim::kRoot
    uint8_t gate;      // the gate new steps get
    int8_t lean;       // lim::kLean: every hit the lane sounds, this many ticks early (under 0) or late. When it sounds, never what it is: a hit's tick stays its own
    Arp arp;
    // harmony (design section 14; appended, all 0 in a new lane: FREE plays its notes as semitones, as before)
    uint8_t pitch;     // app::Follow: FREE, KEY (a step's note is a scale degree), CHORD (a chord tone of the Ground's chord), AUTO (by the sound's role,
                       // resolved from Sound::role by Harmony::followOf). A new lane is AUTO (freshLane); a file without the field reads FREE
    int8_t base;       // lim::kBase: the degree a KEY or CHORD lane sits on, from its root
    uint8_t range;     // lim::kRange: degrees a world hit's value spreads over, either side of BASE (0: every hit plays BASE); step lanes ignore it
    uint8_t stray;     // lim::kStray: the chance a note lands one notch off (app::stray), dealt from the Ground's seed
    uint8_t unused;    // 0. It was REACH: an older song may hold any value here, and it reads as 0 (LaneBytes.h)
    int8_t accent;     // lim::kAccent (app/Accent.h; in what was padding, 0 in every older lane): how hard the lane's hits are lifted and lowered by where they fall
    // phrases (design section 15, F01; appended, all 0 in a new lane). LENGTH is `len`: the phrase plays its first `len` steps, looping
    uint16_t phrase;   // SRC_PHRASE: the phrase's id (Phrase::id), found in Project::phrases; 0 none (the lane is silent)
    uint8_t rotate;    // the step it starts on, 0..cap::kPhraseSteps-1 (wraps at the phrase's length)
    uint8_t rates;     // two PhraseRates, read through phraseRate and ownRate below: the phrase's, and SPEED, that of the lane's own steps (above
                       // kOwnRateAt: 0, as written, in every file from before it)
    uint8_t lenAway;   // the length `len` is not: a phrase and the lane's other sources have one each (lanePlays; #1899). 0: that one is not known
    uint8_t home;      // where its steps' notes were written (issue 1935, app/Lens.h homeOf): how far its ROOT sat over the key note, and the scale. Set when
                       // an empty lane takes its first note (app/Spelling.h homeLane), never a knob
    uint8_t over;      // 1: a World plays over the lane (`world`, on `channel`). Its own pattern, whatever its source, stays as it is underneath
    uint8_t rests;     // THIN (app/Thin.h): the share of the lane's hits that rest, 0..kThinAll in percent. 0: none
};
inline bool inWorld(const LaneHead& h, int slot) { return h.over && h.world == slot; }
inline uint8_t seatOf(const LaneHead& h) { return h.over ? (uint8_t)(h.world + 1) : (uint8_t)0; }   // the World slot over it, from 1; 0: none
inline bool ownSounds(const LaneHead& h) { return !h.over || h.combine == COMB_BOTH; }   // the lane's own pattern is heard, alone or beside its World
inline uint8_t heardFrom(const LaneHead& h) { return h.over ? (uint8_t)SRC_WORLD : h.under; }   // what plays the lane now
inline int lastMeanwhile(const LaneHead& h) { return h.under <= SRC_EUCLID ? kCombines - 1 : h.under == SRC_PHRASE ? (int)COMB_BOTH : (int)COMB_WORLD; }   // the last of what it can do under a World: ON HITS and IN GAPS ask steps
inline void setSource(LaneHead& h, uint8_t source) { h.over = source == SRC_WORLD; if (!h.over) h.under = source; }   // LENGTH as it is (lanePlays trades it with a phrase's)
inline void intoWorld(LaneHead& h, int slot, int channel, uint8_t combine = COMB_WORLD) { h.over = 1; h.world = (uint8_t)slot; h.channel = (uint8_t)channel; h.combine = combine; }
// The lane's own pattern comes from `source` from now on, whether a World plays over it or not. A phrase plays at its own length and leaves the lane's: the two change places where the lane goes on a
// phrase and where it comes off one. One it has no length for keeps the one it plays.
void lanePlays(LaneHead& h, uint8_t source);
// The same for a card that lends the lane a phrase and takes it back: `len` is the length the source brings, and what comes back is the one to bring to undo it.
constexpr uint8_t kLentSource = 7, kLentOver = 8;   // laneLent's `source`: the bits that are the Source, and the one that says under a World
static_assert(kSources <= kLentOver, "a Source more is the bit that says under a World: give a card's record another");
uint8_t laneLent(LaneHead& h, uint8_t source, uint8_t len);
constexpr int kOwnRateAt = 2;   // count-ok: the bits a phrase's rate has
constexpr uint8_t kRatesMask = (1u << kOwnRateAt) - 1u;
static_assert(kPhraseRates <= kRatesMask + 1, "a rate fits its bits");
// RIDE: the world slot whose order the lane reads its steps in, 1 .. cap::kWorldSlots, 0 none. In the three bits of `rates` above SPEED's, which
// every file before it wrote as 0. (A build from before it finds SPEED out of range in such a song and plays the lane straight; saved there, the song has forgotten who rode.)
constexpr int kRideAt = 4;   // count-ok: the bits the two rates have
inline uint8_t rideOf(const LaneHead& h) { return (uint8_t)(h.rates >> kRideAt & 7); }
static_assert(cap::kWorldSlots <= 7, "RIDE has three bits");
inline void setRide(LaneHead& h, int slot) { h.rates = (uint8_t)((h.rates & ((1u << kRideAt) - 1u)) | slot << kRideAt); }
inline uint8_t stepRate(const LaneHead& h) { return (uint8_t)(h.rates >> kOwnRateAt & kRatesMask); }   // SPEED as it is set, whatever the lane plays now
inline void setStepRate(LaneHead& h, int r) { h.rates = (uint8_t)((h.rates & ~(kRatesMask << kOwnRateAt)) | r << kOwnRateAt); }   // (a turn of SPEED leaves RIDE alone)
inline uint8_t phraseRate(const LaneHead& h) { return h.rates & kRatesMask; }
inline uint8_t ownRate(const LaneHead& h) { return h.under <= SRC_EUCLID ? stepRate(h) : (uint8_t)PR_NORMAL; }   // SPEED as it is heard: a lane whose pattern is its own steps, beside a World's hits too
inline bool canRide(const LaneHead& h) {   // it reads steps of its own, or a phrase's, at the clock's pace: only then has a world's order a meaning
    return heardFrom(h) <= SRC_EUCLID ? stepRate(h) == PR_NORMAL : heardFrom(h) == SRC_PHRASE && phraseRate(h) == PR_NORMAL;
}
// The place in a Ground `len` steps long that a world names: `away` steps on from `place`, round the two bars it is in (worlds/World.h kRideStep)
inline uint32_t riddenPlace(uint32_t place, uint32_t away, uint32_t len) {
    constexpr uint32_t kRound = 2 * cap::kStepsPerBar;
    const uint32_t w = place % kRound;
    return (place - w + (w + away) % kRound) % len;
}
// What was asked of a lane for the line shown: the low byte of worlds/World.h's answer (kRideStep, kRideBack, kRideTwice; of kRideHeld only a part), from
// `away` as the sequencer read the slots' worlds for that line (Transport::rideAway). 0: as written. And where the lane is when that line is `place`
uint32_t rideAsked(const LaneHead& h, uint32_t away);
float riddenPlace(const LaneHead& h, float place, uint32_t away, int len);
inline void setRates(LaneHead& h, int both) { h.rates = (uint8_t)((h.rates & ~((1u << 2 * kOwnRateAt) - 1u)) | (unsigned)both); }   // SPEED and the phrase's in one, as a card keeps them (count-ok: two rates)
inline void setPhraseRate(LaneHead& h, int r) { h.rates = (uint8_t)((h.rates & ~kRatesMask) | r); }

// SPEED: where a lane that plays its own steps at `rate` is on step line `place` of pass `pass` of a Ground `len` steps long. HALF plays what it would
// play in one pass over two, and DOUBLE plays two passes in one, so the lane stays in step with the Ground whatever its LENGTH. `k`: 0 on the line, 1
// half a step on (DOUBLE alone has a step there). False: no step starts here.
struct OwnPlace { uint32_t place, pass; };   // the line and the pass a lane as written would be on
inline bool ownPlace(uint8_t rate, uint32_t place, uint32_t pass, uint32_t len, int k, OwnPlace& o) {
    if (rate == PR_HALF) {
        const uint32_t run = (pass & 1u) * len + place;
        o = {run / 2, pass / 2};
        return !(run & 1u) && !k;
    }
    if (rate != PR_DOUBLE) { o = {place, pass}; return !k; }
    const uint32_t run = 2 * place + (uint32_t)k;
    o = run < len ? OwnPlace{run, 2 * pass} : OwnPlace{run - len, 2 * pass + 1};
    return true;
}

// The step of a lane that sounds `place` steps (and a part of one) into pass `pass` of a Ground `len` steps long: the playhead on its own steps
inline float stepSounding(const LaneHead& h, float place, uint32_t pass, int len) {
    const uint8_t rate = ownRate(h);
    if (rate == PR_HALF) place = (place + (float)((int)(pass & 1u) * len)) / 2.0f;
    else if (rate == PR_DOUBLE) place = 2.0f * place < (float)len ? 2.0f * place : 2.0f * place - (float)len;
    const int whole = (int)place;
    return h.len ? (float)(whole % h.len) + (place - (float)whole) : 0.0f;
}

// ---- a world slot's setup: what a Ground stores, not the running state (worlds/WorldHost.h Slot)
// QUANTIZE's grid (worlds::quantize, worlds::lead take it in ticks). Append-only: files store the enum, never ticks.
enum QGrid : uint8_t { QG_16, QG_8, QG_4, QG_32, QG_16T, QG_8T, kQGrids };
constexpr int qGridTicks(uint8_t g) {
    return g == QG_8 ? cap::kTicksPerStep * 2 : g == QG_4 ? cap::kTicksPerStep * 4 : g == QG_32 ? cap::kTicksPerStep / 2
         : g == QG_16T ? cap::kTicksPerStep * 2 / 3 : g == QG_8T ? cap::kTicksPerStep * 4 / 3 : cap::kTicksPerStep;
}
constexpr uint8_t kHearNone = 0xff;
struct WorldSetup {
    UnitId type;       // a world's id (core/Id.h); kNoUnit: the slot is empty. An id this build lacks is kept as-is
    uint8_t knobs[cap::kWorldKnobs];   // lim::kWorldKnob
    uint8_t mischief;  // lim::kWorldKnob
    uint8_t quantize;  // lim::kQuantize, toward `grid`
    uint8_t cycle;     // CYCLE in bars, 0 off .. cap::kGroundBars
    uint8_t hear;      // the lane on its input bus (C2), or kHearNone. Of a lane this slot or a higher one plays it hears only the lane's own steps (coupling order)
    uint8_t grid;      // QGrid
    uint8_t pad[3];   // count-ok: padding bytes, not a count
    uint32_t seed;
};

// ---- a Ground's progression (design section 14.3): the chord the whole band hears, as degrees of the project's key and scale
enum Advance : uint8_t { ADV_BAR, ADV_WORLD, kAdvances };   // append-only: what moves it on, every RATE bars or a world channel's hit
enum SlotFlag : uint8_t { kSlotBorrow = 1 };   // append-only bits. BORROW: the chord comes from the parallel major or minor (app::parallelScale)
constexpr uint8_t kSlotFlags = kSlotBorrow;    // every known bit
struct ChordSlot {
    uint8_t degree;    // lim::kChordDegree, I..VII; its quality comes from the scale
    uint8_t flags;     // SlotFlag; unknown bits load as 0
};
// What a chord has of its own (the jetty, #1923). Every field's 0 is "as the Ground has it", so a song from before plays as it did, and
// whoever writes `slots` alone (a Starter, a Phrase, NEXT PART) writes chords a bar each.
struct ChordOwn {
    uint8_t beats;   // its length in beats, 1..cap::kChordBeats; 0: the Ground's RATE, in bars
    int8_t push;     // lim::kChordPush: steps its change lands before its line (below 0: after)
    uint8_t stack;   // 0: the Ground's STACK; else a ChordKind + 1 (Theory.h)
    uint8_t voice;   // ownInv, ownSpread, ownOctave below
    uint8_t bass;    // what a bass plays under it: 0 its root, k its k-th note up, kBassHold the note the chord before had
};
constexpr uint8_t kBassHold = 0xff;
constexpr int kOwnInvs = 6, kOwnSpreads = 4;   // stops: NEAR and five turns; the Ground's and three spreads
inline int ownInv(const ChordOwn& o) { return o.voice & 7; }              // 0 NEAR: led from the chord before; else the inversion + 1, pinned
inline int ownSpread(const ChordOwn& o) { return o.voice >> 3 & 3; }      // 0 the Ground's SPREAD; else lim::kSpread + 1
inline int ownOctave(const ChordOwn& o) { return (o.voice >> 5 & 3) == 2 ? -1 : (o.voice >> 5 & 3) == 1 ? 1 : 0; }   // -1, 0, 1 (0 is stored as 0)
inline uint8_t ownVoice(int inv, int spread, int octave) { return (uint8_t)((inv & 7) | (spread & 3) << 3 | (octave < 0 ? 2 : octave > 0 ? 1 : 0) << 5); }
struct Progression {
    ChordSlot slots[cap::kChordSlots];
    ChordOwn own[cap::kChordSlots];   // slot i's (appended; all 0 in an older song)
    uint8_t length;    // slots in use, 1..cap::kChordSlots
    uint8_t rate;      // lim::kChordRate
    uint8_t wander;    // lim::kWander: the chance a slot plays a close relative instead, dealt from the Ground's seed
    uint8_t advance;   // Advance
    uint8_t world;     // ADV_WORLD: the slot, 0..cap::kWorldSlots-1
    uint8_t channel;   // ADV_WORLD: its channel, 0..cap::kWorldChannels-1 (a change still lands on the beat or bar)
    uint8_t turnaround;   // 0 or 1: a held FILL's last bar plays V and resolves on I
    uint8_t stack;     // lim::kStack: how a CHORD lane's chord stacks thirds, Theory.h Stack (H03; appended)
    uint8_t spread;    // lim::kSpread: how it is voiced, 0 close, 1 open (every other note up an octave), 2 wide (open, the bass an octave down)
};

// ---- the Ground (L3): steps, lane heads, world types, seeds and knobs. Tempo and swing follow the project unless the Ground has its own
constexpr uint32_t kDefaultSeed = 0x9e3779b9u;   // Sequencer::kSeed's value: a new Ground plays today's dice
constexpr uint16_t kFollowBpm = 0;
constexpr uint8_t kFollowSwing = 0xff;
constexpr uint32_t laneFxBit(int lane, int record) { return 1u << (lane * cap::kLaneFx + record); }   // Ground::laneFxOff
static_assert(cap::kLanes * cap::kLaneFx <= 32, "laneFxOff has a bit for every record");   // count-ok: the bits of a word
constexpr uint32_t kLaneFxOffAll = laneFxBit(cap::kLanes, 0) - 1;

struct Ground {
    uint8_t bars;      // its length, 1..cap::kGroundBars: the wrap is a bar line; lanes cycle inside it
    uint8_t swing;     // kFollowSwing or lim::kSwing
    uint16_t bpm;      // kFollowBpm or lim::kBpm; lands on the bar line, as a jump or over rampBars
    uint8_t rampBars;  // lim::kRampBars: how long the tempo takes from the Ground before to its own (TempoSlide); 0: a jump
    uint8_t rest;      // EnergyLevel it rests at (L21, its ENERGY knob): FILL lifts from here, SHIFT + FILL drains from here
    uint16_t nLocks;   // locks in use, 0..cap::kGroundLocks
    uint32_t seed;     // the run seed every PLAY starts from (L25); the reseed action writes it
    LaneHead lanes[cap::kLanes];
    WorldSetup worlds[cap::kWorldSlots];
    Progression prog;  // a new Ground's is one slot on I: a drone
    StepCore steps[cap::kGroundSteps];   // lane i's steps at i * cap::kMaxSteps
    StepLock locks[cap::kGroundLocks];   // the first nLocks, sorted by (pos, key)
    uint8_t fxOff;     // a bit per effect that is off while this Ground plays (app/FxSettings.h FxOff); it sits in the alignment
    uint8_t fitted;    // the length it last fitted itself to (groundFit), 0: none. While `bars` is still that, it follows its lanes and chords (barsToFit)
    uint8_t pad[4];   // count-ok: padding bytes, not a count: all there are before the next field, so two blank Grounds are the same bytes
    uint32_t laneFxOff;   // a bit per lane's own effect that is off while this Ground plays (laneFxBit); it keeps its values, and the mark stays with the effect when it changes place
    // A bit per step that may hold locks (lane i, step j: bit j of locked[i]). Clear: the step holds none, so the sequencer skips the pool's
    // search (P11, K4: the search is cold SDRAM on every playing step). Derived, never saved: the lock functions below keep it (a bit may be
    // set with no lock left, never clear with one), sanitize() rebuilds it exactly. Not in a step's flags: a dozen writers assigned that byte whole when this was placed.
    uint64_t locked[cap::kLanes];
};
static_assert(cap::kMaxSteps <= 64, "a lane's steps fit Ground::locked's word");
inline int stepPos(int lane, int step) { return lane * cap::kMaxSteps + step; }
inline bool mayHaveLocks(const Ground& g, int lane, int step) { return (g.locked[lane] >> step) & 1u; }
inline StepCore& stepAt(Ground& g, int lane, int step) { return g.steps[stepPos(lane, step)]; }
inline const StepCore& stepAt(const Ground& g, int lane, int step) { return g.steps[stepPos(lane, step)]; }
inline bool followsProject(const Ground& g) { return g.bpm == kFollowBpm; }
// ---- a progression as a line of steps (ADVANCE BAR): slot i lasts slotSteps, and its change lands `push` steps before its line.
inline int progLength(const Progression& p) { return p.length < 1 ? 1 : p.length > cap::kChordSlots ? cap::kChordSlots : p.length; }
inline int slotSteps(const Progression& p, int i) {
    const int b = p.own[i].beats;
    return b ? b * cap::kStepsPerBeat : (p.rate > 0 ? p.rate : 1) * cap::kStepsPerBar;
}
inline int progSteps(const Progression& p) {
    int n = 0;
    for (int i = 0, len = progLength(p); i < len; ++i) n += slotSteps(p, i);
    return n;
}
struct ChordSpot { uint8_t slot; uint16_t into, left; };   // `into` steps since its change, `left` until the next
// The chord sounding `pos` steps into the progression (it comes round). A chord is a beat at least and a push two steps at most, so pushed
// changes keep their order. (One pass for the lengths, one for the place: the sequencer asks on every bar line.)
inline ChordSpot chordSpot(const Progression& p, uint32_t pos) {
    const int len = progLength(p), bar = (p.rate > 0 ? p.rate : 1) * cap::kStepsPerBar;
    int16_t line[cap::kChordSlots + 1];   // where each chord's line is, and the round's end
    int total = 0;
    bool plain = true;   // every chord the Ground's RATE long and on its line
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
        if (c <= at) { slot = i; start = c; }
        else { next = c; break; }
    }
    const int first = total - p.own[0].push;   // the first chord's change, next round
    if (slot < 0) { slot = len - 1; start = line[slot] - p.own[slot].push - total; }   // (the first is late: the last one, still)
    if (first <= at) { slot = 0; start = first; next = total + line[1] - p.own[1].push; }   // (the first is early)
    else if (next < 0) next = first;
    return {(uint8_t)slot, (uint16_t)(at - start), (uint16_t)(next - at)};
}
// Whether step i of lane `lane` plays (`fill`: a Euclid rhythm's hits doubled; the sequencer passes Energy at Lift or above, so the added
// hits are rank 2, as a world's). A Euclid lane's own steps are taps that flip its rhythm.
// The lane a FOLLOW lane echoes: a chain of FOLLOWs resolved to its end, or `lane` itself when it follows none. -1: a loop, it echoes nothing.
// inWorld(lane): a World plays it, so it follows nobody (asked of the lanes as they are, or as they will be: Transport::seat, seatOf).
template <class In>
inline int echoes(const Ground& g, int lane, In&& inWorld) {
    const auto follows = [&](int l) { return g.lanes[l].under == SRC_FOLLOW && !inWorld(l); };
    int t = lane;
    for (int hop = 0; hop < cap::kLanes && t < cap::kLanes && follows(t); ++hop) t = g.lanes[t].follow;
    return t < cap::kLanes && !follows(t) ? t : -1;
}
inline bool stepPlays(const Ground& g, int lane, int i, bool fill) {
    const LaneHead& h = g.lanes[lane];
    if (h.under != SRC_EUCLID || !h.len) return stepOn(stepAt(g, lane, i));   // (a rhythm plays its own hits: the written ones wait)
    const int k = fill ? (h.euK * 2 < h.len ? h.euK * 2 : h.len) : h.euK;
    return euclidHit(h.len, k, h.euR, i % h.len);
}

// The hits HITS counts: a STEPS lane's written ones, else the Euclid rhythm's.
int laneHits(const Ground& g, int lane);
void fitHits(LaneHead& h);   // its HITS and ROTATE inside its length (a phrase lane's: inside a lane)
// Lane `lane` plays its own steps from now on, whatever made its hits before. A rhythm's hits are written into them; a world's, a phrase's and a leader's are not.
void laneToSteps(Ground& g, int lane);
// Lane `lane` as a Euclid rhythm of `k` hits. The written steps stay as they are and don't sound; a hit plays the way the step it falls on is set.
// From written steps it starts where the first of them is, whatever rhythm the lane had (its SOURCE turned to EUCLID brings that one back). The caller holds the audio.
void spreadHits(Ground& g, int lane, int k);
int hitsSometimes(const Ground& g, int lane);   // how many of its hits fall on steps that don't play every time (PROB, PLAYS, ENERGY)
void dealHits(Ground& g, int lane);   // a rhythm that has no hits yet: as many as the lane has written, from the first of them (none written: four)
// The lane's steps one place on (dir 1) or back (-1), round its length, each with its locks. The caller holds the audio.
void turnSteps(Ground& g, int lane, int dir);

// Key <-> what it names, given the lane's engine. lockParam: false for a step extra (lockStep gives it, else -1). lockKeyOf: -1 when the
// unit is neither `engine` nor COLOUR, or the index is past what a sound holds.
bool lockParam(uint8_t key, UnitId engine, core::ParamId* out);
int lockStep(uint8_t key);
int lockKeyOf(core::ParamId p, UnitId engine);
constexpr uint8_t lockKeyOfStep(LockStep e) { return (uint8_t)(kLockStep + e); }

// The lock pool. Positions are pool positions (stepPos).
int findLocks(const Ground& g, int pos, int* first);                      // how many locks the step has; *first: where they start
int16_t lockValue(const Ground& g, int pos, uint8_t key, int16_t otherwise);
bool setLock(Ground& g, int pos, uint8_t key, int16_t value);             // false: the step or the pool is full (nothing changes)
void removeLock(Ground& g, int pos, uint8_t key);
void clearLocks(Ground& g, int pos);
void clearLaneLocks(Ground& g, int lane);
// What a change of sounds takes from the locks: a bit a lane whose engine is another, and from bit 16 one a record (laneFxBit) that holds another effect.
// Their locks named values of the old one.
using LockLoss = uint64_t;
struct Sound;
LockLoss lockLoss(int lane, const Sound& was, const Sound& now);
constexpr uint32_t marksLost(LockLoss m) { return (uint32_t)(m >> 16); }   // count-ok: LockLoss's halves: Ground::laneFxOff's bits of those records
constexpr LockLoss laneLoss(int lane) { return (LockLoss)1 << lane | (LockLoss)((1u << cap::kLaneFx) - 1) << (16 + lane * cap::kLaneFx); }   // count-ok: LockLoss's halves
constexpr bool lockLost(LockLoss lost, int lane, uint8_t key) {
    if (key < kLockColour) return (lost >> lane) & 1;
    return key >= kLockSlot && ((lost >> (16 + lane * cap::kLaneFx + (key - kLockSlot) / cap::kFxValues)) & 1);   // count-ok: LockLoss's halves
}
void clearLaneEngineLocks(Ground& g, int lane);                           // only its engine-range locks (key < kLockColour)
// Lane `lane`'s locks make way for *n new ones in one move of the pool's tail: returns where they start. The caller writes exactly *n there, sorted by
// (pos, key), each inside the lane. *n is cut to what the pool holds.
int openLaneLocks(Ground& g, int lane, int* n);
void markLocks(Ground& g, int lane);   // lane `lane`'s Ground::locked bits, exact from its locks (the lock functions call it; so may a writer)

// ---- the sound a lane owns (L3: sound, FX and mix per project; L7: level, pan and sends live in COLOUR)
struct Sound {
    UnitId engine;     // an engine's id; kNoUnit: silent. An id this build lacks plays silent and is saved back as it was
    int16_t preset;    // the preset list's number, -1 none
    uint8_t voices;    // 1..cap::kLaneVoices: most it takes from the shared pool
    uint8_t priority;  // lim::kPrio (what the governor gives up last)
    uint8_t mute;
    uint8_t midiCh;    // lim::kMidiCh, 0 off
    uint8_t midiNote;  // lim::kMidiNote: its note on a shared channel
    uint8_t role;      // app::Role it plays (design 16.2): set by a factory kit or a preset load; NONE for a sound made by hand
    int16_t trim;      // its loudness match in 0.1 dB (lim::kTrim), under COLOUR LEVEL: a preset or a kit brings it, so LEVEL stays the player's mix
    int16_t params[cap::kSoundParams];   // the engine's own, by its ParamDef index; past its count: 0
    int16_t colour[cap::kColourParams];  // COLOUR's, by its ParamDef index; past its count: 0
    Mover movers[cap::kMovers];          // what moves its knobs by itself (app/Mover.h, audio/Movers.h)
    fx::lane::Settings slots;            // its lane's own effects (fx/lane/Slots.h)
    LaneOut out;                         // what it sends. Last, away from what every kit changes: UNDO moves the bytes between two changes too
};

// What a lane keeps when another sound comes in, from a kit, a preset or a builder: how it is wired
struct LaneWired { uint8_t ch, note; LaneOut out; };
inline LaneWired wiredAs(const Sound& s) { return {s.midiCh, s.midiNote, s.out}; }
inline void wire(Sound& s, const LaneWired& w) { s.midiCh = w.ch; s.midiNote = w.note; s.out = w.out; }

// TEMP (design L12): on release everything it moved jumps home (PUNCH), or the listen points glide home and the rest jumps (GLIDE). Append-only.
enum TempRelease : uint8_t { TEMP_PUNCH, TEMP_GLIDE, kTempReleases };
// Where the release lands: the next 16th, beat or bar of the global grid, never a lane's own step. Append-only.
enum TempLand : uint8_t { TEMP_LAND_16TH, TEMP_LAND_BEAT, TEMP_LAND_BAR, kTempLands };
// ---- a phrase (design section 15, F01): a lane's worth of steps, read-only, scrolled through. A rhythm phrase's notes are unused; a melodic
// one's are positions, each with at most a semitone beside it (phraseNotch, phraseAbove; a KEY or CHORD lane plays them). Stored field by field
// in the file (PHRS), never as this image.
constexpr int kPhraseName = 12;
struct Phrase {
    uint16_t id;       // 0: an empty slot. Stable: a lane names its phrase by id, never by place
    uint8_t kind;      // app::Role, a phrase KIND (isPhraseKind); NONE: any
    uint8_t len;       // steps in use, 1..cap::kPhraseSteps
    char name[kPhraseName];   // NUL-terminated, capitals
    StepCore steps[cap::kPhraseSteps];   // past `len`: a new step's values
};
static_assert(sizeof(Phrase) == 528, "a phrase is 16 B of head and 512 B of steps");

// The song row (DECK's ROW face): Grounds in the order a song plays them, and the changes that land
// along the way. A change is the landing a hand posts (core/Landing.h), placed in a slot, so a slot that moves takes its changes with it.
struct RowSlot {
    uint8_t ground;    // 0..cap::kGrounds-1
    uint8_t times;     // lim::kRowTimes: how many times it plays before the next slot
    uint8_t flags;     // none yet
    uint8_t kit;       // the kit it plays on: 0 the project's own sounds, a factory kit's id + 1, or from kSlotKitNamed a name in Project::rowKits (rowKit; app/KitSwap.h, the song's kit)
};
constexpr uint8_t kSlotKitNamed = 128;   // RowSlot::kit from here on: the card's kit or the player's own that Project::rowKits[kit - kSlotKitNamed] names
struct RowEvent {
    uint8_t slot;      // the slot it is in
    uint8_t pad;       // count-ok: padding byte, not a count
    uint16_t step;     // steps from the slot's first step line, counted through its repeats
    core::Landing what;   // grid unused (the step says when); a kind app::rowStores (app/Row.h), or a later build's, kept and not played
};
static_assert(sizeof(RowSlot) == 4 && sizeof(RowEvent) == 10, "the song row's records: 4 B a slot, 10 B a change");

// A knob move in the song (app/SongMoves.h): the value a knob reached, `step` steps into slot `slot`. The knob is named by what it belongs to.
// Append-only: the file stores it by value.
enum class MoveKind : uint8_t {
    Sound,    // unit: the lane's engine; index: its ParamDef index; at: the lane
    Colour,   // unit: core::unit::Colour; index: COLOUR's ParamDef index; at: the lane
    Listen,   // index: the mover whose DEPTH it is; at: the lane, or kMixLane
    Fx,       // unit, index: the effect's ParamId; at: the lane of an amp, else 0
    World,    // unit: the world; index: its knob, or kKnobMischief; at: the world slot
    Energy,   // the Ground's resting ENERGY
    Slot,     // unit: the effect in one of the lane's slots; index: its record * kSlotStride + the value's; at: the lane
    Thin,     // the lane's THIN in the Ground (LaneHead::rests); at: the lane
};
constexpr int kMoveKinds = (int)MoveKind::Thin + 1;
struct SongKnob {
    UnitId unit;
    MoveKind kind;
    uint8_t index, at;
};
struct SongMove {
    UnitId unit;
    uint16_t step : 15;   // steps from the slot's first step line, as a RowEvent's
    uint16_t jump : 1;    // the knob is there on that line at once, and rests till then where it was (TEMP let go). 0: it glides there from the move before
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
// A card the project minted (app/Mint.h; design 13.3): what TEMP held, kept as a card of its own. Its moves are app::CardFx by value
// (app/Cards.h: CardDo and CardTarget are append-only), so the model does not need the deck.
struct MintFx {
    uint8_t what;     // CardDo
    uint8_t target;   // CardTarget
    uint8_t index;
    uint8_t ramp;
    int16_t by;
    uint16_t arg;
};
struct MintedCard {
    uint16_t id;      // kMintBase + its number in this project (Project::mints when it was made); 0: free
    uint8_t slot;     // CardSlot: the table slot it lands on
    uint8_t life;     // bars before it lifts itself; 0 stays
    uint8_t nFx;
    uint8_t pad;      // count-ok: padding byte, not a count
    char name[12];    // made from what it moves and its number ("LOWEST 03"): never renamed (design 11.4)
    MintFx fx[cap::kMintFx];
};
static_assert(sizeof(MintFx) == 8 && sizeof(MintedCard) == 18 + 8 * cap::kMintFx, "a minted card is 18 B and 8 B a move");

struct Project {
    char name[16];
    uint16_t bpm;      // lim::kBpm
    uint8_t swing;     // lim::kSwing
    uint8_t key;       // lim::kKey
    uint8_t scale;     // kScales
    uint8_t master;    // lim::kLevel
    uint8_t tempRelease;   // TempRelease: what TEMP's release does (design L12), per project, an INFO row
    uint8_t tempLand;      // TempLand: the global grid line it lands on
    uint16_t hand[cap::kHandSlots];   // the hand (design L15): a card id per lane key, 0 empty. Ids are the deck's (app/Cards.h); one this build
                                      // lacks is kept as it is and plays nothing
    // Runtime, never stored (the file writes fields by name): a bit per sound nothing plays and that is not sounding (refreshIdle, main loop;
    // the voice budget and the degrade ladder skip it), and a bit per sound holding an amp slot (FxSection's, copied in by the instrument
    // for the cost model). One home each, as today's Project had them.
    uint16_t idle;
    uint16_t ampHeld;
    Sound sounds[cap::kLanes];           // lane i plays sounds[i]
    FxSettings fx;                       // shared effects; X04 re-keys the per-part rows (sends move to COLOUR, amps are insert slots)
    Mover mixMovers[cap::kMovers];       // what moves the mix by itself (MixTarget): with the effects, so a kit brings its own
    Ground grounds[cap::kGrounds];
    SliceMap slices[kSliceMaps];         // these go with the sample, as today
    LoopFit loops[kLoopFits];
    Phrase phrases[cap::kProjectPhrases];   // the phrases its lanes play (F01), copied in when a lane takes one: the project plays without the card
    MoveList moves;                         // the song's knob moves; before `row`: UNDO looks here only when told
    RowSlot row[cap::kRowSlots];            // the song row: slots 0..rowLen-1 play in order (0: no row, PLAY loops the Ground on show)
    RowEvent rowEvents[cap::kRowEvents];    // its changes, 0..nRowEvents-1, in (slot, step) order; equal ones in the order they were added
    char rowKits[cap::kRowKits][sizeof(name)];   // the kits of the card's and the player's own that slots play on, by name (a file stores no position); "": free
    uint16_t nRowEvents;
    uint8_t rowLen;
    uint8_t rowLoop;   // at the end: 1 back to the first slot, 0 stop
    uint8_t kit;       // the factory kit its sounds came from (a Starter's, or one swapped in), 0 none: whose role alternates it scrolls (16.7a)
    uint16_t mints;    // cards minted in this project so far: the next one's number (a number is never used twice, so a stored hand or row means one card)
    MintedCard minted[cap::kMintedCards];   // its own cards (app/Mint.h); id 0: free
    uint8_t loud;      // how loud it plays, measured (audio/Loudness.h), in quarter dB below full scale; 0: never measured. Written when it is saved
};
// The name slot kit `kit` goes by on the card, null: the player's own sounds, a factory kit, or no name at all.
inline const char* rowKitName(const Project& pj, uint8_t kit) {
    const int i = kit - kSlotKitNamed;
    return i >= 0 && i < cap::kRowKits && pj.rowKits[i][0] ? pj.rowKits[i] : nullptr;
}
// A slot of its song row plays on a kit the card holds.
inline bool rowNamesKit(const Project& pj) {
    for (int s = 0; s < pj.rowLen; ++s) if (pj.row[s].kit >= kSlotKitNamed) return true;
    return false;
}
// The tempo and swing a Ground plays at: its own, or the project's when it follows (kFollowBpm, kFollowSwing: each on its own). THE one place
// that says so: the sequencer, the TEMPO and SWING knobs, the exports, the delay's synced time and the MIDI clock out all read these.
// (`own`: a Ground's bpm or swing field as someone read it earlier; the sequencer holds the playing Ground's from its last step line.)
inline int bpmOf(const Project& pj, uint16_t own) { return own == kFollowBpm ? pj.bpm : own; }
inline int swingOf(const Project& pj, uint8_t own) { return own == kFollowSwing ? pj.swing : own; }
inline int bpmOf(const Project& pj, const Ground& g) { return bpmOf(pj, g.bpm); }
// The tempo between two Grounds: from the one heard when a Ground landed to its own over its first `rampBars`, a share every second step (SWING moves
// the step between, and the pair stays as long as its tempo says), in whole BPM, so everything that asks the tempo gets the same one.
struct TempoSlide {
    int from = 0;      // the tempo it left; 0: none, and it is there already
    uint32_t at = 0;   // steps since the Ground landed
    void land(int heard) { from = heard; at = 0; }
    static uint32_t steps(const Ground& g) { return g.bpm == kFollowBpm ? 0 : (uint32_t)g.rampBars * cap::kStepsPerBar; }
    bool on(const Ground& g) const { return from && at < steps(g); }
    int bpm(const Project& pj, const Ground& g) const {
        const int to = bpmOf(pj, g);
        if (!on(g)) return to;
        const int len = (int)steps(g), far = to > from ? to - from : from - to, gone = (far * (int)(at & ~1u) + len / 2) / len;
        return to > from ? from + gone : from - gone;
    }
};
inline int swingOf(const Project& pj, const Ground& g) { return swingOf(pj, g.swing); }
// Where TEMPO and SWING write: what is heard. A Ground with its own is turned itself; one that follows turns the project's.
inline uint16_t& bpmHome(Project& pj, Ground& g) { return g.bpm == kFollowBpm ? pj.bpm : g.bpm; }
inline uint8_t& swingHome(Project& pj, Ground& g) { return g.swing == kFollowSwing ? pj.swing : g.swing; }
// Pinned so growth is deliberate (the same on ARM, host and WASM). Lives where today's Project does: main.cpp news two (live and scratch) on
// the SDRAM heap, 2 x 169,792 B today. Grow either: change the number here and say so in the PR.
constexpr size_t kMoreWorlds = (size_t)(cap::kWorldSlots - 2) * sizeof(WorldSetup);   // count-ok: what DBOY_FOUR_WORLDS adds to a Ground
static_assert(sizeof(Ground) == 8760 + kMoreWorlds, "Ground changed size. A new field: write it at the END of its record in ProjectFile.cpp, read it last with its default, clamp it in sanitize(), then set the size here");   // #2018: +24 B (whether a World plays over a lane, and room for THIN, 2 B a lane, rounded up)   // #1899: +16 B (the length a lane is not playing, 1 B a lane and 1 B of padding, rounded up)   // #1923: +96 B (sixteen chords for eight, and 5 B each of its own)   // SLIDE: +40 B (10 sounds x 4 B)   // laneFxOff: +4 B, +4 B alignment   // F01: +48 B phrase, ROTATE, RATE in the lane heads (+5 B each, less 2 B of alignment)   // P11: +80 B the locked bits, +4 B alignment   // H02: +50 B harmony in the lane heads, +24 B the progression, +2 B alignment; H03: +1 B STACK/SPREAD, +3 B alignment
static_assert(sizeof(Project) == 169792 + cap::kGrounds * kMoreWorlds, "Project changed size. A new field: write it at the END of its section in ProjectFile.cpp, read it last with its default, clamp it in sanitize(), then set the size here");   // where a lane sends (LaneOut): +40 B (10 lanes x 4 B)   // LOW CUT, TILT and WIDTH, and the mix's nine: +56 B (10 lanes x 4 B in COLOUR's room of 24, 18 B)   // an effect's eleventh value: +80 B (10 sounds x 8 B)   // the mix's four movers: +56 B   // LOW FREQ and HIGH FREQ: +40 B (ten lanes x 4 B; the mix's 4 B sit in the alignment)   // #2018: +384 B (16 Grounds x 24 B)   // #1899: +256 B (16 Grounds x 16 B)   // #1923: +1,536 B (16 Grounds x 96 B)   // laneFxOff: +128 B (16 Grounds x 8 B)   // a lane's LOW, MID, HIGH and COMP: +40 B (10 sounds x 4 B)   // the mix's DRIVE, BITS, RATE and INTO REVERB: +8 B   // a lane's own effects: +680 B (10 sounds x 68 B)   // four movers a sound in place of LISTEN's columns: +320 B (10 sounds x 32 B)   // knob moves: +10,248 B (1,024 x 10 B, the count and the 8-byte alignment)   // minted cards: +528 B (8 cards x 66 B; the count sits in the alignment)   // DUCK SOURCE: +8 B (2 B and the 8-byte alignment)   // song row: +1,408 B (32 slots x 4 B, 128 changes x 10 B, 4 B of counts, into the kit id's alignment)   // role scroll: +8 B the kit id (1 B and the 8-byte alignment), at the end   // F01: +9,216 B (16 phrases x 528 B, 16 Grounds x 48 B)   // P05: +16 B the hand (ten card ids, 20 B, into X10b's alignment); P11: +1,344 B (16 Grounds x 84 B locked bits and alignment)   // H02: +1,216 B (16 Grounds x 76 B harmony); H03: +64 B (16 Grounds x 4 B); X04: +72 B FxSettings by sound (10 rows, was 7), +4 B the runtime idle and ampHeld bits; X10: +8 B DELAY and REVERB MODEL, CHARACTER; N09: +4 B COMP DUCK DEPTH, RELEASE; X10b: +10 B PUNCH (3) and SLOTS (2), +6 B alignment

// What a unit's parameters are, for sanitize and the builders: the registry's table for `unit` (an engine, or core::unit::Colour) and its
// count, or nullptr for an id this build lacks. Passed in so the model links no engine code (X02 hands it the registries).
using ParamsOf = const core::ParamDef* (*)(UnitId unit, int* count);

void freshStep(StepCore& s, int gate);                               // off, velocity 100, `gate`, always, every Energy, one hit
void makeGround(Ground& g);                                          // one bar, follows the project, ten empty step lanes, empty world slots
void makeSound(Sound& s, UnitId engine, ParamsOf paramsOf);          // the engine's defaults and COLOUR's (paramsOf may be null: all 0)
void makeProject(Project& pj, ParamsOf paramsOf);
// Give lane `lane` another engine: its parameters go to the engine's defaults and its engine-range locks are cleared in every Ground.
constexpr int kPlainTune = 600, kTuneOctave = 120;   // tenths of a semitone: the Pitch TUNE that plays a note as it is written, and an octave
int tunedBy(UnitId engine, const int16_t* params, ParamsOf paramsOf);   // how far a sound's own TUNE moves its notes, in whole octaves of semitones (a bass made to be played from the middle keys: -24)
int homeRoot(int role, UnitId engine, const int16_t* params, ParamsOf paramsOf);   // the lane ROOT that puts this sound where its role plays, whatever its TUNE
int rootWith(const LaneHead& h, const Sound& was, const Sound& is, ParamsOf paramsOf);   // the lane's ROOT once it plays `is`: of another role, where that role plays (not where a hand has said its own notes: OWN NOTES, IN KEY, TO CHORD); in another octave of TUNE, as heard before
void setEngine(Project& pj, int lane, UnitId engine, ParamsOf paramsOf);                    // silent sounds, empty Grounds: the stub every cutover stream starts on
// Clamp everything to a valid value: a loaded file, a fuzzer's bytes. Idempotent; a valid project comes out byte-identical. With paramsOf,
// each known unit's values are clamped to its table and zeroed past its count; an unknown id's values are kept as they are.
void sanitize(Project& pj, ParamsOf paramsOf);
void sanitize(Ground& g);

// ---- phrases (F01): the project's table, by id
int findPhrase(const Project& pj, uint16_t id);       // its slot in pj.phrases, or -1
inline const Phrase* phraseAt(const Project& pj, uint16_t id) {   // read-only, for the sequencer (F02): nullptr, a missing id, plays silence
    const int i = findPhrase(pj, id);
    return i < 0 ? nullptr : &pj.phrases[i];
}
// A phrase step's metric rank by its place in the bar (design 15: Energy thins a phrase as it thins a world): the downbeat 0 (it always plays),
// the other beats 1, the eighths 2, the sixteenths 3. Positional, so nothing is stored or worked out per phrase.
constexpr uint8_t metricRank(int stepInBar) {
    return stepInBar % cap::kStepsPerBar == 0 ? 0 : stepInBar % (cap::kStepsPerBar / 4) == 0 ? 1 : stepInBar % 2 == 0 ? 2 : 3;
}
static_assert(metricRank(0) == 0 && metricRank(4) == 1 && metricRank(6) == 2 && metricRank(7) == 3 && metricRank(16) == 0, "bar, beat, eighth, sixteenth");
// A phrase made from a lane's own steps (design 15). Its id is kOwnPhraseId0 + k (k < cap::kOwnPhrases) and its name MINE k + 1: it lives in this
// project alone, so scrolling never pushes it out of the table.
constexpr uint16_t kOwnPhraseId0 = 0xff00;
constexpr bool isOwnPhrase(uint16_t id) { return id >= kOwnPhraseId0 && id < kOwnPhraseId0 + cap::kOwnPhrases; }
uint16_t nextOwnPhrase(const Project& pj);           // the id for a new one: a free one, else the first that no lane plays (it is replaced); 0: all are played
bool phraseInUse(const Project& pj, uint16_t id);    // a lane of some Ground plays it (SRC_PHRASE with that id)
// The slot that holds `ph` now: its own (same id: overwritten), a free one, or one no lane plays. -1: every slot is played (nothing changes).
int keepPhrase(Project& pj, const Phrase& ph, const uint16_t* spare = nullptr, int nSpare = 0);   // `spare`: ids that keep their places though no lane plays them now
void sanitize(Phrase& ph);                            // len, kind, name and steps valid; past len, fresh steps (id 0: all zero)

// ---- samples, slices and loop fits (as today's model had them: they go with the sample, and a sampler sound's value 0 is its sample)
const SliceMap* findSlices(const Project& pj, int sample);   // the sample's slices, or nullptr
SliceMap* sliceMapFor(Project& pj, int sample);              // ... a map for it: its own, a free one, or one of a sample nothing plays (nullptr: all in use)
const LoopFit* findLoopFit(const Project& pj, int sample, int wantS, int wantE, int algo, int search, int fadeKey, int wantIn);
LoopFit* loopFitFor(Project& pj);                            // an entry to fill: a free one, or one no sampler sound asks for (nullptr: all in use)
void samplesUsed(const Project& pj, SampleSet& used, int count);  // every sample a sound (core::playsSample) or a step's sample lock names: used[i] for i < count
// A sampler lane whose sample was just picked and is still on its way plays the one it had (SampleItem::standIn). lastHad: what each lane last had in
// memory, + 1 (0: nothing in this song)
void keepLanesSounding(const Project& pj, SampleLib& lib, int16_t lastHad[cap::kLanes]);
void remapSamples(Project& pj, const int16_t* map, int count);   // every sample reference through map[old] (an entry < 0 leaves it)

// ---- sends and levels, by sound
int16_t sendToColour(int send);               // an effects send (0..127) as COLOUR's REVERB or DELAY (0..1000)
inline int16_t sendFromColour(int v) { return (int16_t)((v * 127 + 500) / 1000); }   // ... and back (exact for every send value; inline: the resolver's interrupt code)
// A sound's effect sends on FxSection's scale (0..127). DELAY and REVERB live in its COLOUR (design L7: level, pan and the sends have one
// home), so FxSend's DELAY and REVERB columns are retired and read by nothing. CHORUS is FxSend's one live column until X10 makes the chorus a
// swap-in for a send slot (T25a). `e` past kSendsUsed: 0, and nothing is written.
int sendOf(const Project& pj, int sound, int e);
const char* sendName(const Project& pj, int slot);       // a send's one name wherever it has a knob: the effect its slot holds
void setSend(Project& pj, int sound, int e, int v);       // v held to 0..127
uint8_t sendsInUse(const Project& pj, int except = -1);   // a bit per effect (0 delay, 1 reverb, 2 chorus) a sound other than `except` sends to
bool applyPresetFx(Project& pj, int sound, int id);       // app::applyPresetFx (Params.h) on a project: the sends go where they live (setSend)
int16_t levelToColour(int partLevel, int laneLevel);   // two 0..127 levels as COLOUR LEVEL (0.1 dB; 127 x 127 is 0 dB exactly)
// A v10 lock key as today's instrument reads a step's locks (app::lockKey(page, slot); a send as PG_FXSEND, its value back to 0..127), or
// -1 for a key it has no place for (COLOUR's other values; a step extra). The flip's seam: the sequencer hands the instrument these until the
// C3 host plays sounds by their own keys (X04 phase 2).
int runtimeLock(uint8_t key, bool sampler, int16_t* value);
int lockFromRuntime(uint8_t key, bool sampler);   // ... and back: today's key as a v10 one, -1 if it has none (a send's value: sendToColour)
// Project::idle from the Grounds: a sound with no engine, or no lane step or Euclid hit on any Ground (`busy`: a bit per sound sounding now,
// played from MIDI, say). Main loop.
void refreshIdle(Project& pj, uint32_t busy = 0);
// Something in the song plays this lane: steps, a Euclid rhythm, a world, another lane or a phrase. (refreshIdle asks less: what the voice budget
// must hold room for before it sounds.)
bool lanePlaysOn(const Project&, const Ground&, int lane);   // on one Ground
bool loopRuns(const Project&, const LaneHead&, int lane);    // a sampler loop in SYNC: it plays whenever the song does, with no step on the lane, and the lane's own steps are not heard. No Ground counts as filled for it
// The bars it takes to hear all of it once: its longest lane that plays by its own length, or its chords. 1..cap::kGroundBars.
int groundFit(const Project& pj, const Ground& g);
// The length Ground `ground` should have now: its own once BARS was turned, else what is in it. In the song it only grows: getting shorter would drop
// the changes past its new end. fitBars gives it that length (audio held, unless `pj` is a copy).
int barsToFit(const Project& pj, int ground);
void fitBars(Project& pj, int ground, int bars);
// Nothing in the Ground plays, whatever its lanes are set to.
bool groundEmpty(const Project& pj, const Ground& g);
bool lanePlays(const Project& pj, int lane);

}  // namespace v10

// The cutover's type flip (X04): the project everything runs on is the v10 one. (The namespace goes when the last stream has moved, X09.)
using namespace v10;   // v10 is the model

// The firmware's own rows on PROJECTS, above the card's slots: DEMO, an empty song, then a new one from each Starter. And the other projects the firmware
// builds: the boot and empty projects, the demo play-through's and the board's stress scene, written on the v10 model (FactoryProjects.cpp, X06).
constexpr int kFactoryProjects = 1 + cap::kStarters + 1;
constexpr int kDemoRow = -kFactoryProjects, kEmptyRow = kDemoRow + 1, kNewRow = kEmptyRow + 1;   // DEMO's row, the empty song's, and the first Starter's (however many follow, the empty one stays near)
const char* factoryProjectName(int i);          // row kDemoRow + i's
class KitBank;
void makeFactoryProject(int i, Project& pj, const KitBank* kits = nullptr);   // kits: the card's, for a Starter that plays one
void makeDefaultProject(Project& pj);
void makeNewProject(Project& pj);
void makeDemoV0(Project& pj);
bool makeDemo(Project& pj);          // the demo set (D02): boot loads it when there is no project (L17). False: a preset it names does not exist
void makeDemoSong(Project& pj);     // ... and the set as a song: the row that plays it with no hands on it, round and round, for a soak and a shop window
void makeStressProject(Project& pj);
void makeVoiceStressProject(Project& pj);   // the stress scene asking for every voice of the pool (board K6)
void makeExactScene(Project& pj);   // the flip's proof (tests/audio exact-v10): renders bit-identically through the converter

}  // namespace app

#endif
