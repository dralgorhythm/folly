// The CATHODE engine row (C3, engines/Engine.h): CATHODE's table (engines/Cathode.cpp) played by the lean voice. A host row, not a kernel's:
// compile needs the patch maker and the shared tables, the voice is lean::Part's. Found through audio/HostRows.h, never engines::find().
//
// The patch is the lean voice's Params plus the lane state's address (the lane's arena) and the generation it was built at: a voice started on
// a patch that is rebuilt (a knob moved) takes the new values on its next render, its envelope carrying on, as lean::Part::setParams does.
// The lane state is what lean::Part holds for all its voices: the free-running LFO (advanced by the lane clock, ModIn::t, so the lane's
// several patches in one segment move it once), the note order and the noise seed.
#include <math.h>
#include <new>
#include <string.h>

#include "app/CostBridge.h"
#include "audio/PatchMap.h"
#include "engines/Cathode.h"
#include "lean/LeanDsp.h"
#include "lean/LeanPart.h"

namespace engines {
namespace cathode {
namespace {

struct LaneState {
    float lfoPhase, lfoRate;   // the phase at sample tAt, and the rate it has run at since
    uint32_t tAt, order, rng, builds;
    const audio::SharedTables* tables;   // the voices follow their banks through it (bankGen)
};

struct Patch {
    lean::Params P;
    LaneState* st;
    uint32_t gen;
    float sr, cost;
    uint8_t f1, f2;   // the filters as cost::Filter (audio::Patch), for the HeavyToLight rung
};
static_assert(sizeof(Patch) <= (size_t)cap::kPatchBytes, "CATHODE patch over the cap");
static_assert(sizeof(LaneState) <= 64, "CATHODE lane state: a few words of the lane's arena");

constexpr int kOscs = 2;   // the lean voice's oscillators (Params::bank[])

cost::Filter filterOf(uint8_t model) {   // the lean model's cost family (cost::leanFilterExtra charges by family only)
    switch (model) {
        case lean::M_BP: return cost::Filter::BandPass;
        case lean::M_HP: return cost::Filter::HighPass;
        case lean::M_NOTCH: return cost::Filter::Notch;
        case lean::M_LADDER: return cost::Filter::Ladder24;
        case lean::M_ACID: return cost::Filter::Acid;
        case lean::M_SOVIET: return cost::Filter::SovietLp;
        case lean::M_CLASSIC: return cost::Filter::ClassicLp24;
        default: return cost::Filter::LowPass;
    }
}

// The cost model's view of what the voice will run, read off its Params (app::descOfPages' readings, after makeParams): a bank that is not in
// memory plays a basic shape and costs as one.
cost::VoiceDesc descOf(const lean::Params& P) {
    cost::VoiceDesc d;
    d.slot[0].audible = P.level[0] > 0.0f;
    d.slot[1].audible = P.level[1] > 0.0f;
    for (int s = 0; s < kOscs; ++s) if (P.bank[s] >= 0) d.slot[s].kind = cost::Osc::Wavetable;
    d.slot[0].unison = (uint8_t)(P.uniDetune > 0.0f ? P.unison : 1);
    d.slot[1].unison = 1;
    d.f1 = filterOf(P.model);
    d.f2 = filterOf(P.model2);
    d.f2On = P.f2on;
    d.route = P.f2route ? cost::Route::Parallel : cost::Route::Series;
    d.drive = P.drive > 0.0f ? 1.0f : 0.0f;
    d.ring = P.ring > 0.0f ? 1.0f : 0.0f;
    d.sync = P.sync > 0.0f ? 1.0f : 0.0f;
    d.width = P.uniWidth > 0.0f ? 1.0f : 0.0f;
    d.companding = P.gritOn ? 1.0f : 0.0f;
    d.pd1 = P.pd[0];
    d.pd2 = P.pd[1];
    d.sub = P.subLevel > 0.0f;
    d.noise = P.noise > 0.0f;
    d.hpf = P.hpf > 0.0f;
    d.clip = P.clip > 0.0f;
    return d;
}

void init(void* arena, const HitCtx& ctx) {
    if (arena) *static_cast<LaneState*>(arena) = LaneState{0.0f, 1.0f, 0u, 0u, 0x2545F491u, 0u, ctx.tables};   // lean::Part's seed
}

void compile(const int16_t* eff, const HitCtx& ctx, void* out) {
    Patch* p = new (out) Patch();
    app::Sound s{};
    memcpy(s.params, eff, sizeof(int16_t) * kParams);
    audio::Patch ap;
    audio::makePatch(s, nullptr, 0, 0, ap);   // the heavy-filter rule as the part's patch had it
    lean::makeParams(ap, *ctx.tables, p->P);
    p->st = static_cast<LaneState*>(ctx.arena);
    p->gen = p->st ? ++p->st->builds : 1u;
    p->sr = ctx.sampleRate;
    p->f1 = ap.f1;
    p->f2 = ap.f2;
    p->cost = cost::voiceCost(descOf(p->P), app::kFwCost);
}

void start(void* voice, const void* patch, const NoteEvent& ev, const HitCtx&) {
    const Patch& p = *static_cast<const Patch*>(patch);
    static uint32_t looseRng = 0x2545F491u, looseOrder = 0;   // no arena: one shared order and seed (the host always gives one)
    uint32_t& rng = p.st ? p.st->rng : looseRng;
    uint32_t& order = p.st ? p.st->order : looseOrder;
    lean::c3::start(voice, p.P, p.gen, p.st && p.st->tables ? (uint32_t)p.st->tables->bankGen : 0u, ev.note, (float)ev.vel / 127.0f, p.sr, ++order, rng, ev.detune);
}

void release(void* voice) { lean::c3::release(voice); }

uint32_t render(void* const* voices, int nv, const void* patch, const ModIn& mod, float* l, float* r, int n) {
    const Patch& p = *static_cast<const Patch*>(patch);
    float phase = 0.0f, rate = p.P.lfoRate;
    if (LaneState* st = p.st) {
        const uint32_t dt = mod.t - st->tAt;   // samples since the lane last rendered (wraps cleanly)
        if (dt) {
            st->lfoPhase += st->lfoRate * (float)dt / p.sr;
            st->lfoPhase -= (float)lean::floorInt(st->lfoPhase);
            st->tAt = mod.t;
        }
        phase = st->lfoPhase;
        st->lfoRate = rate;   // from here the LFO runs at this patch's rate (lean::Part: the latest note's or knob's; here the latest rendered)
    }
    const lean::Part::VoiceEnv e{p.sr, phase, rate, mod.bend, mod.wheel, mod.pressure, 1.0f};
    uint32_t still = 0;
    for (int i = 0; i < nv; ++i) {
        lean::c3::render(voices[i], p.P, p.gen, p.st ? p.st->tables : nullptr, e, l, r, n);
        if (lean::c3::sounding(voices[i])) still |= 1u << i;
    }
    return still;
}

float cost(const void* patch) { return static_cast<const Patch*>(patch)->cost; }

// The governor's rungs: a cost::Action mask (cost/Degrade.h), the same bypasses audio::makePatch makes for a degraded part, laid on the
// built Params (the host recompiles from the values before a shed, so a rung given back comes back). StealVoice is the host's (the lane's cap).
void shed(void* patch, uint16_t mask) {
    Patch& p = *static_cast<Patch*>(patch);
    lean::Params& P = p.P;
    auto on = [&](cost::Action a) { return (mask >> (int)a) & 1u; };
    if (on(cost::Action::WidthOff)) P.uniWidth = 0.0f;
    if (on(cost::Action::UnisonOff) && P.unison != 1) {
        P.unison = 1;
        P.uniWidth = 0.0f;
        for (int k = 0; k < lean::kMaxUnison; ++k) {   // makeParams' stack for one voice (N = 2)
            const float cents = P.uniDetune * 100.0f * ((float)k / (float)(2 - 1) - 0.5f);
            P.uniRatio[k] = exp2f(cents / 1200.0f);
        }
    }
    if (on(cost::Action::DriveOff)) P.drive = 0.0f;
    if (on(cost::Action::XmodOff)) P.sync = 0.0f;   // the ring costs nothing on the lean voice: it stays (makePatch)
    if (on(cost::Action::CompandOff)) { P.gritCompand = 0.0f; P.gritMix = 0.0f; P.gritOn = false; }
    if (on(cost::Action::HeavyToLight)) {
        bool fell = false;
        const cost::Filter f1 = (cost::Filter)p.f1, f2 = (cost::Filter)p.f2;
        if (cost::isHeavy(f1)) { P.model = lean::modelOfFilter((int)cost::lightFallback(f1)); fell = true; }
        if (P.f2on && cost::isHeavy(f2)) { P.model2 = lean::modelOfFilter((int)cost::lightFallback(f2)); fell = true; }
        if (fell) P.drive = 0.0f;
    }
    if (on(cost::Action::F2Off)) P.f2on = false;
    p.cost = cost::voiceCost(descOf(P), app::kFwCost);
}

float tail(const void* patch) {
    const lean::Params& P = static_cast<const Patch*>(patch)->P;
    return (P.sustain > 0.0f ? P.atkMs + P.decMs + P.relMs : P.atkMs + P.decMs) * 0.001f;
}

}  // namespace

const EngineDesc kDesc = {
    core::unit::Cathode, "CATHODE",
    kParamDefs, (uint8_t)kParams,
    kPages, kPageCount,
    sizeof(Patch), (uint16_t)cap::kVoiceBytes, sizeof(LaneState),   // the voice: lean::Part::Voice, held to the slot in LeanPart.cpp
    0,
    {},   // no listen points yet: the lean voice reads none (a LISTEN on CATHODE is a later, additive row change)
    init, compile, start, release, render, cost, shed, tail,
    nullptr,   // level(): unknown (CATHODE leaves before the tail rung needs it)
};

}  // namespace cathode
}  // namespace engines
