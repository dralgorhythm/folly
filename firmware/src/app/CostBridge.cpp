#include "app/CostBridge.h"
#include "audio/Sounds.h"
#include "engines/ColourParams.h"
#include "engines/Registry.h"

namespace app {
namespace snd = audio::sounds;
static_assert(kSounds + 1 <= cost::kMaxRows, "the degrade ladder has a row per sound and one for the shared effects");

const char* const kActionNames[] = {"release oldest voice", "unison width off", "unison off", "filter drive off", "cross-mod off",
                                    "fold off", "converter off", "heavy filter to light", "filter 2 off", "amp to lite", "amp off",
                                    "delay off", "reverb off", "chorus off", "compressor off", "less detail"};

// One half of a lane's detail rungs (cost::Action::Detail), cumulative: what is left to pay after each, and the shed mask it means. A rung that
// saves next to nothing (under kWorth) is folded into the next: the sound would lose something and the load would not notice.
constexpr float kWorth = 0.03f;   // voice units
struct Rungs {
    int n = 0;
    float cost[cost::kDetails + 1] = {};
    uint8_t mask[cost::kDetails + 1] = {};
    void add(float c, int k) { if (c < cost[n] - kWorth) { ++n; cost[n] = c; mask[n] = (uint8_t)((1u << k) - 1); } }
};
// COLOUR's (bits, rate, drive, filter quality), for the lane
static Rungs colourRungs(const Sound& so) {
    namespace col = engines::colour;
    Rungs r;
    r.cost[0] = col::costOf(so.colour, 0);
    for (int k = 1; k <= col::kShedRungs; ++k) r.add(col::costOf(so.colour, (uint8_t)((1u << k) - 1)), k);
    return r;
}
// ...and an engine row's own shed() rungs, for a voice (nullptr: the sampler, costed by its voices)
static Rungs engineRungs(const Sound& so, const engines::EngineDesc* row) {
    constexpr int kEngineRungs = 8;   // count-ok: the most rung bits an engine's shed() is asked for
    constexpr float kSr = 44100.0f;   // (the cost does not depend on it)
    Rungs r;
    if (!row || !row->compile || !row->cost) return r;
    alignas(16) unsigned char b[cap::kPatchBytes], t[cap::kPatchBytes];
    const engines::HitCtx ctx{kSr, nullptr, nullptr, nullptr};
    row->compile(so.params, ctx, b);
    r.cost[0] = row->cost(b);
    for (int k = 1; row->shed && k <= kEngineRungs && r.n < cost::kDetails - engines::colour::kShedRungs; ++k) {
        memcpy(t, b, row->patchBytes);
        row->shed(t, (uint8_t)((1u << k) - 1));
        r.add(row->cost(t), k);
    }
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
    cost::PartDesc d;
    const bool smp = snd::sampler(pj, part);
    if (smp) {
        // NO_DESC: one audible slot, nothing else (the sampler's cost is its voice count), and the lane's COLOUR
        d.voice = cost::VoiceDesc();
    } else {
        d.row = true;   // an engine row (an id this build lacks plays silent: no cost)
    }
    setDetails(d, colourRungs(pj.sounds[part]), engineRungs(pj.sounds[part], smp ? nullptr : engines::find(snd::kind(pj, part))));
    d.voices = (uint8_t)snd::voices(pj, part);
    d.priority = priorityOverride != 0xFF ? priorityOverride : (uint8_t)snd::priority(pj, part);
    d.sampler = smp;
    d.amp = ampOf(pj, part);
    return d;
}

void recolourDesc(const Project& pj, int part, cost::PartDesc& d) {
    int at = d.details;                              // the engine's rungs start where its mask is still empty
    while (at > 0 && d.engineMask[at]) --at;
    Rungs engine;
    engine.n = d.details - at;
    for (int i = 0; i <= engine.n; ++i) { engine.cost[i] = d.voiceAt[at + i]; engine.mask[i] = d.engineMask[at + i]; }
    setDetails(d, colourRungs(pj.sounds[part]), engine);
    d.amp = ampOf(pj, part);
}

// The shared effects as one more part of the ladder: what is in use is what some part sends to, or the compressor being on. It has the
// lowest priority, so (among equals the later part going first) the effects are given up before any part's own options.
uint8_t fxMaskOf(const Project& pj, uint32_t idleParts) {
    static constexpr uint8_t kSlotBit[SLOT_EFFECTS] = {cost::kFxDelay, cost::kFxReverb, cost::kFxChorus};
    uint8_t m = 0;
    for (int p = 0; p < kSounds; ++p) {
        if ((idleParts >> p) & 1) continue;
        for (int s = 0; s < cap::kSendSlots; ++s)   // a sound's send s feeds the effect in slot s (X10b)
            if (sendOf(pj, p, s) > 0) m |= kSlotBit[clampi(pj.fx.slots[s], 0, SLOT_EFFECTS - 1)];
    }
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

float partCost(const Project& pj, int part) { return cost::partCost(partDesc(pj, part), kFwCost); }

int fitVoicesToBudget(Project& pj, int part) {
    while (snd::voices(pj, part) > 1 && partCost(pj, part) + fxCostOf(pj) > (float)kVoiceBudget) snd::setVoices(pj, part, snd::voices(pj, part) - 1);
    return snd::voices(pj, part);
}

float fxCostOf(const Project& pj) { return cost::partCost(fxDesc(pj), kFwCost); }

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
        if (snd::idleSound(pj, i)) { parts[i].voices = 1; parts[i].sampler = true; parts[i].amp = 0; }   // nothing to give up on it
    }
    parts[kSounds] = fxDesc(pj);   // the shared effects: the ladder's last "part"
    out.count = cost::buildLadderIn(parts, kSounds + 1, kFwCost, out.steps, cost::kMaxSteps);
}

cost::PartDesc degradedPart(const Project& pj, int part, const Ladder& l, int level) {
    return cost::degraded(part >= kSounds ? fxDesc(pj) : partDesc(pj, part), part, l.steps, l.count, level);
}

float effTotal(const Project& pj, const Ladder& l, int level) {
    float t = 0;
    for (int i = 0; i <= kSounds; ++i) if (i == kSounds || !snd::idleSound(pj, i)) t += cost::partCost(degradedPart(pj, i, l, level), kFwCost);
    return t;
}

void describeStep(Text& out, const cost::Step& s) {
    out.add(s.part >= kSounds ? "FX" : kPartName[s.part]).add(": ").add(kActionNames[(int)s.action]).add(" (-").fixed(s.saved(), 2).ch(')');
}

}  // namespace app
