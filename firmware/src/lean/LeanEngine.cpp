// The CATHODE engine row (C3, engines/Engine.h): CATHODE's table (engines/Cathode.cpp) played by the lean voice. A host row, not a kernel's:
// compile needs the patch maker and the shared tables, the voice is lean::Part's. Found through audio/HostRows.h, never engines::find().
//
// The patch is the lean voice's Params plus the lane state's address (the lane's arena) and the generation it was built at: a voice started on
// a patch that is rebuilt (a knob moved) takes the new values on its next render, its envelope carrying on, as lean::Part::setParams does.
// The lane state is what lean::Part holds for all its voices: the free-running LFO (advanced by the lane clock, ModIn::t, so the lane's
// several patches in one segment move it once), the note order and the noise seed.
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
};

struct Patch {
    lean::Params P;
    LaneState* st;
    uint32_t gen;
    float sr, cost, tail;
};
static_assert(sizeof(Patch) <= (size_t)cap::kPatchBytes, "CATHODE patch over the cap");
static_assert(sizeof(LaneState) <= 64, "CATHODE lane state: a few words of the lane's arena");

void init(void* arena, const HitCtx&) {
    if (arena) *static_cast<LaneState*>(arena) = LaneState{0.0f, 1.0f, 0u, 0u, 0x2545F491u, 0u};   // lean::Part's seed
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
    p->cost = cost::voiceCost(app::descOfPages(ap.p), app::kFwCost);
    const float a = p->P.atkMs, d = p->P.decMs, r = p->P.relMs;
    p->tail = (p->P.sustain > 0.0f ? a + d + r : a + d) * 0.001f;
}

void start(void* voice, const void* patch, const NoteEvent& ev, const HitCtx&) {
    const Patch& p = *static_cast<const Patch*>(patch);
    static uint32_t looseRng = 0x2545F491u, looseOrder = 0;   // no arena: one shared order and seed (the host always gives one)
    uint32_t& rng = p.st ? p.st->rng : looseRng;
    uint32_t& order = p.st ? p.st->order : looseOrder;
    lean::c3::start(voice, p.P, p.gen, ev.note, (float)ev.vel / 127.0f, p.sr, ++order, rng);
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
        lean::c3::render(voices[i], p.P, p.gen, e, l, r, n);
        if (lean::c3::sounding(voices[i])) still |= 1u << i;
    }
    return still;
}

float cost(const void* patch) { return static_cast<const Patch*>(patch)->cost; }
void shed(void*, uint16_t) {}   // the governor's CATHODE rungs (width, unison, drive...) arrive with the ten-lane governor rows (X04 phase 2c)
float tail(const void* patch) { return static_cast<const Patch*>(patch)->tail; }

}  // namespace

const EngineDesc kDesc = {
    core::unit::Cathode, "CATHODE",
    kParamDefs, (uint8_t)kParams,
    kPages, kPageCount,
    sizeof(Patch), (uint16_t)cap::kVoiceBytes, sizeof(LaneState),   // the voice: lean::Part::Voice, held to the slot in LeanPart.cpp
    0,
    {},   // no listen points yet: the lean voice reads none (a LISTEN on CATHODE is a later, additive row change)
    init, compile, start, release, render, cost, shed, tail,
};

}  // namespace cathode
}  // namespace engines
