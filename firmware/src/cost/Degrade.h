#ifndef __COST_DEGRADE_H
#define __COST_DEGRADE_H

#include <stdint.h>
#include <string.h>

#include "core/capacity/LaneFx.h"
#include "cost/CostTable.h"
#include "cost/FxCost.h"

// What to give up, and in what order, when the CPU is about to run out. A step only bypasses an option; a patch keeps
// its settings. A rung of kShedOrder is walked part by part from the LOWEST priority up, taking the action that saves
// the most until none applies. The delay (its echoes are rhythm) and the compressor (a level jump) are in no rung.
namespace cost {

enum class Action : uint8_t {
    StealVoice,
    AmpLite,
    AmpOff,
    ReverbOff,
    ChorusOff,
    CompOff,
    // the lane's next detail rung: COLOUR's (bits, rate, filter quality), then its engine
    // row's own
    Detail,
    LaneFxLite,   // the lane's effects take their cheaper way
    LaneFx,   // the dearest effect left in the lane's slots, an amp last
    Count
};
static_assert(static_cast<int>(Action::Count) <= 16, "an action mask is 16 bits");

constexpr int kMaxRows = 11;   // one per sound (app::kSounds) and one for the shared effects
// ten sounds at most 8 voices, kDetails and the rest each, and the effects' (a full ladder stops here)
constexpr int kMaxSteps = 240;
constexpr int kDetails = 8;   // COLOUR's three, then an engine row's own (PRISM's four are the most)
using cap::kLaneFx;

// All an Action may change in a part: it is tried on this much and put back.
struct PartState {
    uint8_t voices = 4;
    uint8_t amp = 0;   // 0 off, 1 clean .. 4 bass (a cost per part, whatever its voices)
    bool ampLite = false;   // its LITE voicing (fx/AmpLite.h)
    uint8_t fx = 0;   // the shared effects (fxBus): FxBit mask
    uint8_t detail = 0;
    uint8_t slots = 0;   // effects taken from the lane's slots
    bool slotsLite = false;   // those left run in their cheaper way
};
struct PartDesc : PartState {
    uint8_t priority = 0;   // higher = kept longer. Equal priorities degrade the later part first.
    bool sampler = false;   // no costly options, only voices
    // the shared effects as one more "part": no voices
    bool fxBus = false;
    // Cumulative per detail rung: COLOUR's units for the lane, and each voice's from its engine row's cost() after its
    // shed(). colourMask and engineMask: the shed masks the host applies at that count. Only rungs that save something
    // are listed.
    uint8_t details = 0;
    float voiceAt[kDetails + 1] = {};
    float laneAt[kDetails + 1] = {};
    uint8_t colourMask[kDetails + 1] = {};
    uint8_t engineMask[kDetails + 1] = {};
    // Cumulative, the dearest going first and an amp last: what is left to pay, and the records out by then
    // (LaneChain::shed)
    uint8_t slotsHeld = 0;
    float slotsAt[kLaneFx + 1] = {};
    uint8_t slotsMask[kLaneFx + 1] = {};
    float slotsMore = 0.0f;   // what they cost more until slotsLite (slotsAt is the cost after it)
    uint8_t slotsLiteMask = 0;   // the records that have a cheaper way
};

struct Rung {
    uint16_t actions;
};
constexpr uint16_t bit(Action a) { return static_cast<uint16_t>(1u << static_cast<int>(a)); }
// A new rung is a row here and an Action, nothing else.
constexpr Rung kShedOrder[] = {
    {bit(Action::Detail)},
    // the same amp and effects in a cheaper way
    {static_cast<uint16_t>(bit(Action::AmpLite) | bit(Action::LaneFxLite))},
    {bit(Action::AmpOff)},   // the amp, faded out
    {bit(Action::LaneFx)},   // one by one, an amp last: it is the sound the lane was given
    {static_cast<uint16_t>(bit(Action::ChorusOff) | bit(Action::ReverbOff))},
    {bit(Action::StealVoice)},   // voices last: down to one per part, lowest priority first
};
constexpr int kShedRungs = static_cast<int>(sizeof(kShedOrder) / sizeof(kShedOrder[0]));

struct Step {
    uint8_t part = 0;
    Action action = Action::StealVoice;
    uint16_t savedMilli = 0;   // thousandths of a unit
    float saved() const { return (float)savedMilli * 0.001f; }
};

inline float voiceUnit(const PartDesc& p) { return p.sampler ? kSamplerVoice : p.voiceAt[p.detail]; }
inline float partCost(const PartDesc& p) {
    if (p.fxBus) return fxCost(p.fx);
    return static_cast<float>(p.voices) * voiceUnit(p) + p.laneAt[p.detail] + ampCost(p.amp, p.ampLite) +
        p.slotsAt[p.slots] + (p.slotsLite ? 0.0f : p.slotsMore);
}

// False: nothing to bypass, never counted as a step.
inline bool apply(PartDesc& p, Action a) {
    switch (a) {
        case Action::StealVoice:
            if (p.voices > 1) {
                --p.voices;
                return true;
            }
            return false;
        case Action::AmpLite:
            if (p.fxBus || p.amp == 0 || p.ampLite) return false;
            p.ampLite = true;
            return true;
        case Action::AmpOff:
            if (p.fxBus || p.amp == 0) return false;
            p.amp = 0;
            return true;
        case Action::ReverbOff:
            if (!p.fxBus || !(p.fx & kFxReverb)) return false;
            p.fx &= static_cast<uint8_t>(~kFxReverb);
            return true;
        case Action::ChorusOff:
            if (!p.fxBus || !(p.fx & kFxChorus)) return false;
            p.fx &= static_cast<uint8_t>(~kFxChorus);
            return true;
        case Action::Detail:
            if (p.fxBus || p.detail >= p.details) return false;
            ++p.detail;
            return true;
        case Action::LaneFxLite:
            if (p.fxBus || p.slotsLite || p.slotsMore <= 0.0f) return false;
            p.slotsLite = true;
            return true;
        case Action::LaneFx:
            if (p.fxBus || p.slots >= p.slotsHeld) return false;
            ++p.slots;
            return true;
        case Action::CompOff:
            if (!p.fxBus || !(p.fx & kFxComp)) return false;
            p.fx &= static_cast<uint8_t>(~kFxComp);
            return true;
        default: return false;
    }
}

// What the ladder is built from: build it again when this changes. The panel and the instrument both use it, so MIX
// names the governor's steps.
constexpr uint32_t kSignatureSeed = 2166136261u;
constexpr uint32_t signature(uint32_t v, uint32_t h) { return (h ^ v) * 16777619u; }
inline uint32_t signature(const PartDesc& p, uint32_t h) {
    const auto mix = [&](uint32_t v) { h = signature(v, h); };
    mix(p.voices);
    mix(p.priority);
    mix(p.sampler);
    mix(p.amp);
    mix(p.details);
    mix(p.slotsHeld);
    for (int k = 0; k <= p.details; ++k) {
        uint32_t a, b;
        memcpy(&a, &p.voiceAt[k], 4);
        memcpy(&b, &p.laneAt[k], 4);
        mix(a);
        mix(b);
    }
    for (int k = 0; k < p.slotsHeld; ++k) {
        uint32_t a;
        memcpy(&a, &p.slotsAt[k], 4);
        mix(a);
    }
    uint32_t more;
    memcpy(&more, &p.slotsMore, 4);
    mix(more);
    return h;
}

// Returns the number of steps (<= cap). `work` is the caller's copy of the parts and ends as on the last rung: the
// audio interrupt runs this, and a second copy was 1.6 KB of its stack.
inline int buildLadderIn(PartDesc* work, int n, Step* out, int cap) {
    if (n > kMaxRows) n = kMaxRows;
    uint8_t order[kMaxRows];   // lowest priority first; equal: the later part first
    for (int i = 0; i < n; ++i) order[i] = static_cast<uint8_t>(i);
    for (int i = 1; i < n; ++i)
        for (int j = i; j > 0; --j) {
            const PartDesc& a = work[order[j - 1]];
            const PartDesc& b = work[order[j]];
            if (b.priority < a.priority || (b.priority == a.priority && order[j] > order[j - 1])) {
                const uint8_t t = order[j];
                order[j] = order[j - 1];
                order[j - 1] = t;
            } else break;
        }
    int count = 0;
    auto push = [&](int part, Action a, float saved) {
        if (count < cap) {
            out[count].part = static_cast<uint8_t>(part);
            out[count].action = a;
            const float m = saved * 1000.0f + 0.5f;
            out[count].savedMilli = static_cast<uint16_t>(m > 65535.0f ? 65535.0f : m);
            ++count;
        }
    };

    for (int r = 0; r < kShedRungs; ++r) {
        const uint16_t mask = kShedOrder[r].actions;
        for (int k = 0; k < n; ++k) {
            const int q = order[k];
            PartDesc& p = work[q];
            for (;;) {   // the action that saves the most, again until none applies
                Action best = Action::Count;
                float bestSaved = 0.001f, now = -1.0f;
                const PartState was = p;
                for (uint32_t m = mask; m; m &= m - 1) {
                    const Action a = static_cast<Action>(__builtin_ctz(m));
                    if (!apply(p, a)) continue;
                    const float then = partCost(p);
                    static_cast<PartState&>(p) = was;
                    if (now < 0.0f) now = partCost(p);
                    if (now - then > bestSaved) {
                        bestSaved = now - then;
                        best = a;
                    }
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

// The lane's slots into `d`: each record's cost, full and in its cheaper way (the same, if none); 0 for one that gives
// nothing back. `last` (a bit each): records that go after the others.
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
        if (full[i] > lite[i]) {
            d.slotsMore += full[i] - lite[i];
            d.slotsLiteMask = static_cast<uint8_t>(d.slotsLiteMask | 1u << i);
        }
    }
    // added up each time, so the last is 0 exactly
    const auto left = [&] {
        float c = 0.0f;
        for (int i = 0; i < kLaneFx; ++i) c += units[i];
        return c;
    };
    d.slotsHeld = 0;
    d.slotsAt[0] = left();
    d.slotsMask[0] = 0;
    for (;;) {
        int top = 0;
        for (int i = 1; i < kLaneFx; ++i)
            if (sooner(i, top)) top = i;
        if (units[top] <= 0.0f) return;
        units[top] = 0.0f;
        const uint8_t before = d.slotsMask[d.slotsHeld++];
        d.slotsMask[d.slotsHeld] = static_cast<uint8_t>(before | 1u << top);
        d.slotsAt[d.slotsHeld] = left();
    }
}

inline PartDesc degraded(const PartDesc& base, int partIndex, const Step* ladder, int steps, int level) {
    PartDesc p = base;
    for (int i = 0; i < level && i < steps; ++i)
        if (ladder[i].part == partIndex) apply(p, ladder[i].action);
    return p;
}

}   // namespace cost

#endif
