#ifndef __COST_DEGRADE_H
#define __COST_DEGRADE_H

#include <stdint.h>
#include <string.h>

#include "cost/CostTable.h"
#include "cost/FxCost.h"

// What to give up, and in what order, when the CPU is about to run out. Nothing is deleted: a patch keeps all its settings, and each step only
// BYPASSES a costly option until the load drops again (the governor walks back up the ladder).
//
// The order is a table (kShedOrder below; design section 12.3, extending L7): each rung is a set of actions. A rung is walked part by part from
// the LOWEST priority up, and on each part it takes the action of its set that saves the most, again, until none applies; then the next rung.
// Voices go last. The delay (its echoes are rhythm) and the compressor (a level jump) are in no rung: the governor never sheds them.
namespace cost {

enum class Action : uint8_t { StealVoice, AmpLite, AmpOff, DelayOff, ReverbOff, ChorusOff, CompOff,
                              Detail,   // the lane's next detail rung: COLOUR's (bits, rate, filter quality), then its engine row's own
                              LaneFxLite,   // the effects in the lane's slots that have a cheaper way take it
                              LaneFx,   // the dearest effect the lane still has in its slots, an amp after the others (fx/lane)
                              Count };
static_assert(static_cast<int>(Action::Count) <= 16, "an action mask is 16 bits");

constexpr int kMaxRows = 11;    // the ladder's rows: one per sound (app::kSounds, ten lanes) and one for the shared effects
constexpr int kMaxSteps = 240;  // ten sounds at most 8 voices, kDetails and the rest of the shed order each, and the effects' (a full ladder stops here)
constexpr int kDetails = 8;     // a lane's detail rungs at most: COLOUR's three, then an engine row's own (PRISM's four are the most)
constexpr int kLaneFx = 3;      // effects in a lane's slots (cap::kLaneFx)

// What an Action changes in a part, and nothing else: it is tried on this much and put back.
struct PartState {
    uint8_t voices = 4;
    uint8_t amp = 0;           // the part's amp insert: 0 off, 1 clean .. 4 bass (a cost per part, whatever its voices)
    bool ampLite = false;      // ...stepped to its LITE voicing (fx/AmpLite.h)
    uint8_t fx = 0;            // the shared effects' (fxBus): FxBit mask
    uint8_t detail = 0;        // detail rungs taken
    uint8_t slots = 0;         // effects taken from the lane's slots
    bool slotsLite = false;    // ... and those left run in their cheaper way
};
struct PartDesc : PartState {
    uint8_t priority = 0;      // higher = kept longer. Equal priorities degrade the later part first.
    bool sampler = false;      // a sampler part has no costly options, only voices
    // The shared effects (delay, reverb, chorus, master compressor) are one more "part" in the ladder: no voices, the bits of what is in use.
    bool fxBus = false;
    // A lane's detail (Action::Detail), cumulative per rung taken: COLOUR's units for the lane (laneAt, whatever its voices) and each voice's units
    // (voiceAt; a sampler's is kSamplerVoice) from its engine row's cost() after its shed(). colourMask/engineMask: the shed masks that rung count
    // means (the host applies them). Only rungs that save something are listed.
    uint8_t details = 0;
    float voiceAt[kDetails + 1] = {};
    float laneAt[kDetails + 1] = {};
    uint8_t colourMask[kDetails + 1] = {};
    uint8_t engineMask[kDetails + 1] = {};
    // The lane's slots, cumulative as well, the dearest effect going first and an amp last: what is left to pay, and the records that are out by then (LaneChain::shed)
    uint8_t slotsHeld = 0;
    float slotsAt[kLaneFx + 1] = {};
    uint8_t slotsMask[kLaneFx + 1] = {};
    float slotsMore = 0.0f;    // what they cost more until slotsLite (slotsAt is what they cost then)
    uint8_t slotsLiteMask = 0; // the records that have a cheaper way
};

// One rung of the shed order: a mask of Actions (bit n = Action n).
struct Rung {
    uint16_t actions;
};
constexpr uint16_t bit(Action a) { return static_cast<uint16_t>(1u << static_cast<int>(a)); }
// The shed order. A new rung (COLOUR detail at the cutover, reverb modulation and a lighter reverb network from the effects work, punch) is a row
// here and an Action, nothing else.
constexpr Rung kShedOrder[] = {
    {bit(Action::Detail)},       // the sound's detail first: a lane's COLOUR and engine-row rungs
    {static_cast<uint16_t>(bit(Action::AmpLite) | bit(Action::LaneFxLite))},   // insert quality: the same model in a short chain (fx/AmpLite.h), about a quarter of the cost
    {bit(Action::AmpOff)},       // then the insert itself, faded out
    {bit(Action::LaneFx)},       // then the lane's own effects, faded out one by one: a small reverb, then an echo, a crusher (by what they cost), and an amp last: it is the sound the lane was given
    // the sends: off stands in for "a lighter reverb network" until the effects work gives the reverb one
    {static_cast<uint16_t>(bit(Action::ChorusOff) | bit(Action::ReverbOff))},
    {bit(Action::StealVoice)},   // voices last: down to one per part, lowest priority first
};
constexpr int kShedRungs = static_cast<int>(sizeof(kShedOrder) / sizeof(kShedOrder[0]));

struct Step {
    uint8_t part = 0;
    Action action = Action::StealVoice;
    uint16_t savedMilli = 0;   // cost saved when this step is applied, in thousandths of a voice unit (a step is 4 bytes: the ladders are long)
    float saved() const { return (float)savedMilli * 0.001f; }
};

inline float voiceUnit(const PartDesc& p) { return p.sampler ? kSamplerVoice : p.voiceAt[p.detail]; }
inline float partCost(const PartDesc& p) {
    if (p.fxBus) return fxCost(p.fx);
    return static_cast<float>(p.voices) * voiceUnit(p) + p.laneAt[p.detail] + ampCost(p.amp, p.ampLite) + p.slotsAt[p.slots] + (p.slotsLite ? 0.0f : p.slotsMore);
}
inline float totalCost(const PartDesc* p, int n) {
    float c = 0.0f;
    for (int i = 0; i < n; ++i) c += partCost(p[i]);
    return c;
}

// Apply one action to a part. Returns true if it changed something (an action with nothing to bypass is skipped, never counted as a step).
inline bool apply(PartDesc& p, Action a) {
    switch (a) {
        case Action::StealVoice: if (p.voices > 1) { --p.voices; return true; } return false;
        case Action::AmpLite: if (p.fxBus || p.amp == 0 || p.ampLite) return false; p.ampLite = true; return true;
        case Action::AmpOff: if (p.fxBus || p.amp == 0) return false; p.amp = 0; return true;
        case Action::DelayOff: if (!p.fxBus || !(p.fx & kFxDelay)) return false; p.fx &= static_cast<uint8_t>(~kFxDelay); return true;
        case Action::ReverbOff: if (!p.fxBus || !(p.fx & kFxReverb)) return false; p.fx &= static_cast<uint8_t>(~kFxReverb); return true;
        case Action::ChorusOff: if (!p.fxBus || !(p.fx & kFxChorus)) return false; p.fx &= static_cast<uint8_t>(~kFxChorus); return true;
        case Action::Detail: if (p.fxBus || p.detail >= p.details) return false; ++p.detail; return true;
        case Action::LaneFxLite: if (p.fxBus || p.slotsLite || p.slotsMore <= 0.0f) return false; p.slotsLite = true; return true;
        case Action::LaneFx: if (p.fxBus || p.slots >= p.slotsHeld) return false; ++p.slots; return true;
        case Action::CompOff: if (!p.fxBus || !(p.fx & kFxComp)) return false; p.fx &= static_cast<uint8_t>(~kFxComp); return true;
        default: return false;
    }
}

// What the ladder is built from, folded into `h`: whoever keeps a ladder builds it again when this changes. The panel and the instrument both ask
// here, so the ladder MIX names a step of is the one the governor walks.
constexpr uint32_t kSignatureSeed = 2166136261u;
constexpr uint32_t signature(uint32_t v, uint32_t h) { return (h ^ v) * 16777619u; }
inline uint32_t signature(const PartDesc& p, uint32_t h) {
    const auto mix = [&](uint32_t v) { h = signature(v, h); };
    mix(p.voices); mix(p.priority); mix(p.sampler); mix(p.amp); mix(p.details); mix(p.slotsHeld);
    for (int k = 0; k <= p.details; ++k) { uint32_t a, b; memcpy(&a, &p.voiceAt[k], 4); memcpy(&b, &p.laneAt[k], 4); mix(a); mix(b); }
    for (int k = 0; k < p.slotsHeld; ++k) { uint32_t a; memcpy(&a, &p.slotsAt[k], 4); mix(a); }
    uint32_t more;
    memcpy(&more, &p.slotsMore, 4);
    mix(more);
    return h;
}

// Build the whole ladder for the current set of parts, at most kMaxRows. Returns the number of steps (<= cap). `work` is the caller's own copy of the parts and
// ends as they are on the last rung: the audio interrupt runs this, and a second copy was 1.6 KB of its stack.
inline int buildLadderIn(PartDesc* work, int n, Step* out, int cap) {
    if (n > kMaxRows) n = kMaxRows;
    uint8_t order[kMaxRows];                      // parts by priority, lowest first; equal priority: later part first
    for (int i = 0; i < n; ++i) order[i] = static_cast<uint8_t>(i);
    for (int i = 1; i < n; ++i)
        for (int j = i; j > 0; --j) {
            const PartDesc& a = work[order[j - 1]]; const PartDesc& b = work[order[j]];
            if (b.priority < a.priority || (b.priority == a.priority && order[j] > order[j - 1])) { const uint8_t t = order[j]; order[j] = order[j - 1]; order[j - 1] = t; }
            else break;
        }
    int count = 0;
    auto push = [&](int part, Action a, float saved) { if (count < cap) { out[count].part = static_cast<uint8_t>(part); out[count].action = a; const float m = saved * 1000.0f + 0.5f; out[count].savedMilli = static_cast<uint16_t>(m > 65535.0f ? 65535.0f : m); ++count; } };

    for (int r = 0; r < kShedRungs; ++r) {
        const uint16_t mask = kShedOrder[r].actions;
        for (int k = 0; k < n; ++k) {
            const int q = order[k];
            PartDesc& p = work[q];
            for (;;) {   // the action of this rung that saves the most on this part, again, until none applies
                Action best = Action::Count; float bestSaved = 0.001f, now = -1.0f;
                const PartState was = p;
                for (uint32_t m = mask; m; m &= m - 1) {
                    const Action a = static_cast<Action>(__builtin_ctz(m));
                    if (!apply(p, a)) continue;
                    const float then = partCost(p);
                    static_cast<PartState&>(p) = was;
                    if (now < 0.0f) now = partCost(p);
                    if (now - then > bestSaved) { bestSaved = now - then; best = a; }
                }
                if (best == Action::Count) break;
                apply(p, best);
                push(q, best, bestSaved);
            }
        }
    }
    return count;
}

inline int buildLadder(const PartDesc* parts, int n, Step* out, int cap) {
    if (n > kMaxRows) n = kMaxRows;
    PartDesc work[kMaxRows];
    for (int i = 0; i < n; ++i) work[i] = parts[i];
    return buildLadderIn(work, n, out, cap);
}

// The lane's slots into `d`: what each record costs, and in its cheaper way (the same, if it has none); 0 for one that gives nothing back (empty, or
// its WET at 0). They go by what they cost in the cheaper way, for that rung comes first, and the records in `last` (a bit each) after the others.
inline void setSlots(PartDesc& d, const float full[kLaneFx], const float lite[kLaneFx], uint8_t last) {
    float units[kLaneFx];
    const auto sooner = [&](int a, int b) {   // does record a go before b
        if ((units[a] > 0.0f) != (units[b] > 0.0f)) return units[a] > 0.0f;
        if (((last >> a) ^ (last >> b)) & 1u) return ((last >> b) & 1u) != 0;
        return units[a] > units[b];
    };
    d.slotsMore = 0.0f;
    d.slotsLiteMask = 0;
    for (int i = 0; i < kLaneFx; ++i) {
        units[i] = lite[i];
        if (full[i] > lite[i]) { d.slotsMore += full[i] - lite[i]; d.slotsLiteMask = static_cast<uint8_t>(d.slotsLiteMask | 1u << i); }
    }
    const auto left = [&] { float c = 0.0f; for (int i = 0; i < kLaneFx; ++i) c += units[i]; return c; };   // (added up each time, so the last is 0 exactly)
    d.slotsHeld = 0;
    d.slotsAt[0] = left();
    d.slotsMask[0] = 0;
    for (;;) {
        int top = 0;
        for (int i = 1; i < kLaneFx; ++i) if (sooner(i, top)) top = i;
        if (units[top] <= 0.0f) return;
        units[top] = 0.0f;
        const uint8_t before = d.slotsMask[d.slotsHeld++];
        d.slotsMask[d.slotsHeld] = static_cast<uint8_t>(before | 1u << top);
        d.slotsAt[d.slotsHeld] = left();
    }
}

// The part as it runs at ladder level `level` (the first `level` steps applied).
inline PartDesc degraded(const PartDesc& base, int partIndex, const Step* ladder, int steps, int level) {
    PartDesc p = base;
    for (int i = 0; i < level && i < steps; ++i)
        if (ladder[i].part == partIndex) apply(p, ladder[i].action);
    return p;
}

}  // namespace cost

#endif
