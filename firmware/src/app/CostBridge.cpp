#include "core/capacity/Voices.h"
#include "app/CostBridge.h"
#include "audio/Sounds.h"
#include "engines/ColourParams.h"
#include "engines/InRange.h"
#include "engines/Registry.h"
#include "fx/lane/LaneFx.h"

namespace app {
namespace snd = audio::sounds;
static_assert(kSounds + 1 <= cost::kMaxRows, "the degrade ladder has a row per sound and one for the shared effects");

const char* const kActionNames[] = {"release oldest voice", "amp to lite", "amp off",
                                    "delay off", "reverb off", "chorus off", "compressor off", "less detail", "effects to lite", "an effect off"};
static_assert(sizeof(kActionNames) / sizeof(kActionNames[0]) == (size_t)cost::Action::Count, "a name for every action");

// One half of a lane's detail rungs (cost::Action::Detail), cumulative: what is left to pay after each, and the shed mask it means. A rung that
// saves next to nothing (under kWorth) is folded into the next: the sound would lose something and the load would not notice.
constexpr float kWorth = 0.03f;   // voice units
struct Rungs {
    int n = 0;
    float cost[cost::kDetails + 1] = {};
    uint8_t mask[cost::kDetails + 1] = {};
    void add(float c, int k) { if (c < cost[n] - kWorth) { ++n; cost[n] = c; mask[n] = (uint8_t)((1u << k) - 1); } }
};
// A lane's movers, whatever rung it is on: they are not given up.
static float moverUnits(const Sound& so) {
    float u = 0.0f;
    for (const Mover& m : so.movers) if (m.source != MSRC_OFF && m.depth) u += cost::kMover;
    if (u == 0.0f) return u;
    if (moved(so.movers, cap::kMovers, MTGT_FILTER)) u += cost::kMoverFilter;
    if (moved(so.movers, cap::kMovers, MTGT_LEVEL) || moved(so.movers, cap::kMovers, MTGT_PAN)) u += cost::kMoverGain;
    return u;
}
// A lane's LOW, MID, HIGH and COMP: not given up either
static float stripUnits(const Sound& so) {
    bool on = false;
    for (int i = 0; i <= MTGT_COMP - MTGT_LOW; ++i) on = on || so.colour[engines::colour::LOW + i] || moved(so.movers, cap::kMovers, (uint8_t)(MTGT_LOW + i));
    const int16_t* const c = so.colour;
    const auto turned = [&](bool off, uint8_t target) { return !off || moved(so.movers, cap::kMovers, target); };
    float u = on || turned(c[engines::colour::TILT] == 0, MTGT_TILT) ? cost::kStrip : 0.0f;
    if (turned(c[engines::colour::LOW_CUT] <= 20, MTGT_LOW_CUT)) u += cost::kStripCut;   // count-ok: fx::LowCut::kOffHz
    if (turned(c[engines::colour::WIDTH] == 100, MTGT_WIDTH)) u += cost::kStripWidth;
    return u;
}
// COLOUR's (bits, rate, drive, filter quality), for the lane, with its movers and its strip
static Rungs colourRungs(const Sound& so) {
    namespace col = engines::colour;
    Rungs r;
    r.cost[0] = col::costOf(so.colour, 0);
    for (int k = 1; k <= col::kShedRungs; ++k) r.add(col::costOf(so.colour, (uint8_t)((1u << k) - 1)), k);
    if (const float held = moverUnits(so) + stripUnits(so); held > 0.0f)
        for (int k = 0; k <= r.n; ++k) r.cost[k] += held;
    return r;
}
// ...and an engine row's own shed() rungs, for a voice (nullptr: the sampler, costed by its voices)
static Rungs engineRungs(const Sound& so, const engines::EngineDesc* row) {
    constexpr int kEngineRungs = 8;   // count-ok: the most rung bits an engine's shed() is asked for
    constexpr float kSr = 44100.0f;   // (the cost does not depend on it)
    Rungs r;
    if (!row || !row->compile || !row->cost) return r;
    alignas(16) unsigned char b[cap::kPatchBytes];
    const engines::HitCtx ctx{kSr, nullptr, nullptr, nullptr, nullptr, true};
    int16_t v[cap::kSoundParams];
    engines::inRangeCopy(*row, so.params, v);   // (the song itself, and a kit may be landing in it)
    row->compile(v, ctx, b);
    r.cost[0] = row->cost(b);
    for (int k = 1; row->shed && k <= kEngineRungs && r.n < cost::kDetails - engines::colour::kShedRungs; ++k) {
        row->shed(b, (uint8_t)((1u << k) - 1));   // (each rung on the one before, no fresh copy: a mask holds the ones below it)
        r.add(row->cost(b), k);
    }
    bool turned = moved(so.movers, cap::kMovers, MTGT_PITCH);
    for (int i = 0; i < cap::kListenPoints; ++i) turned |= moved(so.movers, cap::kMovers, (uint8_t)i);
    for (int k = 0; k <= r.n && turned; ++k) r.cost[k] += cost::kMoverVoice;
    return r;
}
// The two as the ladder walks them: COLOUR's first, then the row's.
static void setDetails(cost::PartDesc& d, const Rungs& colour, const Rungs& engine) {
    d.details = (uint8_t)(colour.n + engine.n);
    for (int i = 0; i <= d.details; ++i) {
        const int ci = i < colour.n ? i : colour.n, ei = i - ci;
        d.laneAt[i] = colour.cost[ci];
        d.colourMask[i] = colour.mask[ci];
        d.voiceAt[i] = engine.cost[ei];
        d.engineMask[i] = engine.mask[ei];
    }
}
static_assert(engines::colour::kShedRungs < cost::kDetails, "a lane has room for COLOUR's rungs and its engine's");

// Amps run in cap::kAmpSlots shared slots (FxSection::bindAmps): only a part holding one is costed, and one waiting for a slot plays dry.
// A part keeps its slot while an amp turned off fades out (a few ms through its model): costed as CLEAN, the lightest model, until then.
static uint8_t ampOf(const Project& pj, int part) { return (snd::ampHeld(pj) >> part) & 1 ? (uint8_t)clampi(snd::ampModel(pj, part), 1, 4) : 0; }

cost::PartDesc partDesc(const Project& pj, int part, uint8_t priorityOverride) {
    cost::PartDesc d = partDesc(pj, part, pj.sounds[part]);
    const fx::lane::Units u = fx::lane::unitsOf(pj.sounds[part].slots);   // (the instrument lays its own, with what a Ground or a switch has off)
    cost::setSlots(d, u.full, u.lite, u.last);
    if (priorityOverride != 0xFF) d.priority = priorityOverride;
    return d;
}

cost::PartDesc partDesc(const Project& pj, int part, const Sound& so) {
    cost::PartDesc d;
    const bool smp = so.engine == core::unit::Sampler;
    setDetails(d, colourRungs(so), engineRungs(so, smp ? nullptr : engines::find(so.engine)));
    d.voices = so.voices;
    d.priority = so.priority;
    d.sampler = smp;
    d.amp = ampOf(pj, part);
    return d;
}

void recolourDesc(const Project& pj, int part, const Sound& so, cost::PartDesc& d) {
    int at = d.details;                              // the engine's rungs start where its mask is still empty
    while (at > 0 && d.engineMask[at]) --at;
    Rungs engine;
    engine.n = d.details - at;
    for (int i = 0; i <= engine.n; ++i) { engine.cost[i] = d.voiceAt[at + i]; engine.mask[i] = d.engineMask[at + i]; }
    setDetails(d, colourRungs(so), engine);
    d.amp = ampOf(pj, part);
}

// INTO REVERB is up, or a mover may turn it up. (Out of fxMaskOf, which lies in ITCM)
__attribute__((noinline)) static bool intoReverb(const Project& pj) { return pj.fx.punch[kPunchInto] > 0 || moved(pj.mixMovers, cap::kMovers, MIX_INTO); }

// The shared effects as one more part of the ladder: what is in use is what some part sends to, or the compressor being on. It has the
// lowest priority, so (among equals the later part going first) the effects are given up before any part's own options.
uint8_t fxMaskOf(const Project& pj, uint32_t idleParts) {
    static constexpr uint8_t kSlotBit[SLOT_EFFECTS] = {cost::kFxDelay, cost::kFxReverb, cost::kFxChorus};
    uint8_t m = 0;
    for (int p = 0; p < kSounds; ++p) {
        if ((idleParts >> p) & 1) continue;
        for (int s = 0; s < cap::kSendSlots; ++s)   // a sound's send s feeds the effect in slot s (X10b)
            if (sendOf(pj, p, s) > 0 || moved(pj.sounds[p].movers, cap::kMovers, (uint8_t)(MTGT_SEND_A + s))) m |= kSlotBit[clampi(pj.fx.slots[s], 0, SLOT_EFFECTS - 1)];
    }
    if ((m & cost::kFxDelay) && intoReverb(pj)) m |= cost::kFxReverb;   // INTO REVERB: what DELAY gives back wakes it
    if (pj.fx.comp[0] != 0) m |= cost::kFxComp;
    return m;
}

cost::PartDesc fxDesc(const Project& pj) {
    cost::PartDesc d;
    d.fxBus = true;
    d.voices = 0;
    d.priority = 0;
    d.fx = fxMaskOf(pj, snd::idle(pj));
    return d;
}

float partCost(const Project& pj, int part) { return cost::partCost(partDesc(pj, part)); }

int fitVoicesToBudget(Project& pj, int part) {
    while (snd::voices(pj, part) > 1 && partCost(pj, part) + fxCostOf(pj) > (float)kVoiceBudget) snd::setVoices(pj, part, snd::voices(pj, part) - 1);
    return snd::voices(pj, part);
}

float fxCostOf(const Project& pj) { return cost::partCost(fxDesc(pj)); }

float voiceTotal(const Project& pj) {
    float t = fxCostOf(pj);
    for (int i = 0; i < kSounds; ++i) if (!snd::idleSound(pj, i)) t += partCost(pj, i);
    return t;
}

void buildLadder(const Project& pj, Ladder& out) {
    cost::PartDesc sounds[kSounds];
    for (int i = 0; i < kSounds; ++i) sounds[i] = partDesc(pj, i);
    buildLadder(pj, sounds, out);
}

void buildLadder(const Project& pj, const cost::PartDesc* sounds, Ladder& out) {
    cost::PartDesc parts[kSounds + 1];
    for (int i = 0; i < kSounds; ++i) {
        parts[i] = sounds[i];
        if (snd::idleSound(pj, i)) { parts[i].voices = 1; parts[i].sampler = true; parts[i].amp = 0; parts[i].slotsHeld = 0; parts[i].slotsAt[0] = parts[i].slotsMore = 0.0f; }   // nothing to give up on it
    }
    parts[kSounds] = fxDesc(pj);   // the shared effects: the ladder's last "part"
    out.count = cost::buildLadderIn(parts, kSounds + 1, out.steps, cost::kMaxSteps);
}

cost::PartDesc degradedPart(const Project& pj, int part, const Ladder& l, int level) {
    return cost::degraded(part >= kSounds ? fxDesc(pj) : partDesc(pj, part), part, l.steps, l.count, level);
}

float effTotal(const Project& pj, const Ladder& l, int level) {
    float t = 0;
    for (int i = 0; i <= kSounds; ++i) if (i == kSounds || !snd::idleSound(pj, i)) t += cost::partCost(degradedPart(pj, i, l, level));
    return t;
}

void describeStep(Text& out, const cost::Step& s) {
    out.add(s.part >= kSounds ? "FX" : kPartName[s.part]).add(": ").add(kActionNames[(int)s.action]).add(" (-").fixed(s.saved(), 2).ch(')');
}

}  // namespace app
