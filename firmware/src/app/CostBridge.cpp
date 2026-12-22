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

// A lane's detail rungs (cost::Action::Detail), cumulative: COLOUR's first (bits, rate, drive, filter quality), then an engine row's own
// shed() rungs; a rung that saves nothing is folded into the next. `row`: the lane's engine row (nullptr: the sampler, costed by its voices).
static void laneDetails(const Sound& so, const engines::EngineDesc* row, cost::PartDesc& d) {
    namespace col = engines::colour;
    constexpr int kEngineRungs = 8;   // count-ok: the most rung bits an engine's shed() is asked for
    constexpr float kSr = 44100.0f;   // (the cost does not depend on it)
    float lane[cost::kDetails + 1], voice[cost::kDetails + 1];
    uint8_t cm[cost::kDetails + 1] = {}, em[cost::kDetails + 1] = {};
    int nc = 0, ne = 0;
    lane[0] = col::costOf(so.colour, 0);
    for (int k = 1; k <= col::kShedRungs; ++k) {
        const uint8_t m = (uint8_t)((1u << k) - 1);
        const float c = col::costOf(so.colour, m);
        if (c < lane[nc] - 1e-4f) { ++nc; lane[nc] = c; cm[nc] = m; }
    }
    voice[0] = 0.0f;
    if (row && row->compile && row->cost) {
        alignas(16) unsigned char b[cap::kPatchBytes], t[cap::kPatchBytes];
        const engines::HitCtx ctx{kSr, nullptr, nullptr, nullptr};
        row->compile(so.params, ctx, b);
        voice[0] = row->cost(b);
        for (int k = 1; row->shed && k <= kEngineRungs && nc + ne < cost::kDetails; ++k) {
            memcpy(t, b, row->patchBytes);
            const uint8_t m = (uint8_t)((1u << k) - 1);
            row->shed(t, m);
            const float c = row->cost(t);
            if (c < voice[ne] - 1e-4f) { ++ne; voice[ne] = c; em[ne] = m; }
        }
    }
    d.details = (uint8_t)(nc + ne);
    for (int i = 0; i <= d.details; ++i) {
        const int ci = i < nc ? i : nc, ei = i > nc ? i - nc : 0;
        d.laneAt[i] = lane[ci];
        d.colourMask[i] = cm[ci];
        d.voiceAt[i] = voice[ei];
        d.engineMask[i] = em[ei];
    }
}

cost::PartDesc partDesc(const Project& pj, int part, uint8_t priorityOverride) {
    cost::PartDesc d;
    const bool smp = snd::sampler(pj, part);
    if (smp) {
        // NO_DESC: one audible slot, nothing else (the sampler's cost is its voice count), and the lane's COLOUR
        d.voice = cost::VoiceDesc();
        laneDetails(pj.sounds[part], nullptr, d);
    } else {
        d.row = true;   // an engine row (an id this build lacks plays silent: no cost)
        laneDetails(pj.sounds[part], engines::find(snd::kind(pj, part)), d);
    }
    d.voices = (uint8_t)snd::voices(pj, part);
    d.priority = priorityOverride != 0xFF ? priorityOverride : (uint8_t)snd::priority(pj, part);
    d.sampler = smp;
    // Amps run in cap::kAmpSlots shared slots (FxSection::bindAmps): only a part holding one is costed, and one waiting for a slot plays dry.
    // A part keeps its slot while an amp turned off fades out (a few ms through its model): costed as CLEAN, the lightest model, until then.
    d.amp = (snd::ampHeld(pj) >> part) & 1 ? (uint8_t)clampi(snd::ampModel(pj, part), 1, 4) : 0;
    return d;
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
    out.count = cost::buildLadder(parts, kSounds + 1, kFwCost, out.steps, cost::kMaxSteps);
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
