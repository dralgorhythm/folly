// The instrument's C3 host (firmware/src/audio/EngineLanes.h, X04 #138 phase 2): ten lanes bound through the engine registry, drawing voices
// from the one shared pool, with COLOUR after each lane's sum. Drum (mono, many voices) and Metal (kOneObject) are the registered engines it
// is tested with; they stand for every C3 row.
#include <cmath>
#include <cstdio>
#include <vector>

#include "audio/EngineLanes.h"
#include "core/Id.h"
#include "engines/Colour.h"
#include "engines/Registry.h"

namespace colour = engines::colour;

static int gFail = 0, gChecks = 0;
#define CHECK(c)                                                                     \
    do {                                                                             \
        ++gChecks;                                                                   \
        if (!(c)) { ++gFail; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } \
    } while (0)

namespace {
constexpr float kSr = 44100.0f;

struct Values {
    int16_t engine[cap::kSoundParams] = {};
    int16_t colour[cap::kColourParams] = {};
    explicit Values(core::UnitId id) {
        if (const engines::EngineDesc* d = engines::find(id))
            for (int i = 0; i < d->nParams; ++i) engine[i] = d->params[i].def;
        for (int i = 0; i < colour::kParams; ++i) colour[i] = colour::kParamDefs[i].def;
    }
};

// A polyphonic engine of the test's own (the registered ones are all kOneObject today): a decaying sine per voice, parameter 0 its decay.
namespace fake {
const core::ParamDef kParams[] = {{"DECAY", 0, 1000, 300, core::Display{}, 0, nullptr}};
const engines::PageDef kPages[] = {{"POLY", engines::Group::Excite, {0, engines::kNoParam, engines::kNoParam, engines::kNoParam, engines::kNoParam, engines::kNoParam, engines::kNoParam, engines::kNoParam}}};
struct Patch { float k; };
struct Voice { float ph, amp, k; };
void init(void*, const engines::HitCtx&) {}
void compile(const int16_t* v, const engines::HitCtx& c, void* p) { static_cast<Patch*>(p)->k = std::exp(-1.0f / (0.001f * (float)(v[0] + 10) * c.sampleRate)); }
void start(void* v, const void* p, const core::NoteEvent& e, const engines::HitCtx&) {
    Voice& x = *static_cast<Voice*>(v);
    x.ph = 0; x.amp = (float)e.vel / 127.0f; x.k = static_cast<const Patch*>(p)->k;
}
void release(void* v) { static_cast<Voice*>(v)->k *= 0.999f; }
uint32_t render(void* const* vs, int nv, const void*, const engines::ModIn&, float* l, float* r, int n) {
    uint32_t alive = 0;
    for (int i = 0; i < nv; ++i) {
        Voice& x = *static_cast<Voice*>(vs[i]);
        for (int j = 0; j < n; ++j) { const float y = std::sin(x.ph) * x.amp; l[j] += y; if (r) r[j] += y; x.ph += 0.06f; x.amp *= x.k; }
        if (x.amp > 1e-4f) alive |= 1u << i;
    }
    return alive;
}
float cost(const void*) { return 1.0f; }
void shed(void*, uint16_t) {}
float tail(const void*) { return 1.0f; }
const engines::EngineDesc kDesc = {(core::UnitId)59999, "POLY", kParams, 1, kPages, 1, sizeof(Patch), sizeof(Voice), 0, 0,
                                   {}, init, compile, start, release, render, cost, shed, tail};
}  // namespace fake

core::NoteEvent hit(int lane, uint8_t vel = 110) {
    core::NoteEvent e{};
    e.lane = (uint8_t)lane;
    e.step = core::kNoStep;
    e.note = 60;
    e.vel = vel;
    e.ratchet = 1;
    return e;
}

// Renders n samples of `lane` in segments of 16; returns the peak.
float run(audio::EngineLanes& h, int lane, int n, std::vector<float>* keep = nullptr) {
    float peak = 0;
    for (int i = 0; i < n; i += audio::EngineLanes::kSeg) {
        const int m = n - i < audio::EngineLanes::kSeg ? n - i : audio::EngineLanes::kSeg;
        float l[audio::EngineLanes::kSeg] = {}, r[audio::EngineLanes::kSeg] = {};
        h.render(lane, l, r, m);
        for (int j = 0; j < m; ++j) {
            peak = std::fmax(peak, std::fmax(std::fabs(l[j]), std::fabs(r[j])));
            if (keep) keep->push_back(l[j]);
        }
    }
    return peak;
}
}  // namespace

int main() {
    const Values drum(core::unit::Drum), metal(core::unit::Metal);
    Values poly(core::kNoUnit);
    poly.engine[0] = fake::kParams[0].def;

    {   // ten lanes, each on a registered engine, each sounds; the voices go back to the pool when the tails end
        audio::VoicePool pool;
        pool.init(cap::kVoices);
        audio::EngineLanes h;
        h.init(kSr, &pool, nullptr, nullptr);
        for (int l = 0; l < cap::kLanes; ++l) {
            const bool m = l % 2;
            h.bind(l, m ? core::unit::Metal : core::unit::Drum, m ? metal.engine : drum.engine, m ? metal.colour : drum.colour, 4, 1);
            CHECK(h.engine(l) != nullptr);
            CHECK(h.start(l, hit(l)) != audio::EngineLanes::kNoVoice);
        }
        CHECK(pool.inUse() == cap::kLanes);
        for (int l = 0; l < cap::kLanes; ++l) CHECK(run(h, l, 512) > 1e-3f);
        for (int l = 0; l < cap::kLanes; ++l) run(h, l, (int)kSr * 8);
        CHECK(pool.inUse() == 0);
        for (int l = 0; l < cap::kLanes; ++l) CHECK(!h.busy(l) && h.cost(l) == 0.0f);
    }

    {   // a lane holds at most its VOICES: the oldest goes, in place, and the pool does not grow
        audio::VoicePool pool;
        pool.init(cap::kVoices);
        audio::EngineLanes h;
        h.init(kSr, &pool, nullptr, nullptr);
        h.bind(0, &fake::kDesc, poly.engine, poly.colour, 2, 1);
        for (int k = 0; k < 5; ++k) { h.start(0, hit(0)); run(h, 0, 64); }
        CHECK(h.sounding(0) == 2);
        CHECK(pool.inUse() == h.sounding(0));
    }

    {   // a kOneObject engine re-strikes its one object: one voice however often it is hit
        audio::VoicePool pool;
        pool.init(cap::kVoices);
        audio::EngineLanes h;
        h.init(kSr, &pool, nullptr, nullptr);
        h.bind(3, core::unit::Metal, metal.engine, metal.colour, 4, 1);
        for (int k = 0; k < 4; ++k) { CHECK(h.start(3, hit(3)) != audio::EngineLanes::kNoVoice); run(h, 3, 256); }
        CHECK(h.sounding(3) == 1 && pool.inUse() == 1);
    }

    {   // a full pool: another lane's oldest voice is taken (with a steal fade on its lane), never more voices than the pool has
        audio::VoicePool pool;
        pool.init(2);
        audio::EngineLanes h;
        h.init(kSr, &pool, nullptr, nullptr);
        for (int l = 0; l < 3; ++l) h.bind(l, &fake::kDesc, poly.engine, poly.colour, 4, 1);
        h.start(0, hit(0));
        h.start(1, hit(1));
        CHECK(pool.inUse() == 2);
        CHECK(h.start(2, hit(2)) != audio::EngineLanes::kNoVoice);
        CHECK(pool.inUse() == 2 && pool.steals() == 1);
        CHECK(h.sounding(0) == 0 && h.sounding(1) == 1 && h.sounding(2) == 1);
        CHECK(h.busy(0));             // lane 0's fade still plays
        CHECK(run(h, 0, 64) > 0.0f);  // ... and is heard, then gone
    }

    {   // locks: a note with its own values gets its own patch and sounds different; the patch is freed with its voice
        audio::VoicePool pool;
        pool.init(cap::kVoices);
        audio::EngineLanes h;
        h.init(kSr, &pool, nullptr, nullptr);
        h.bind(0, &fake::kDesc, poly.engine, poly.colour, 4, 1);
        std::vector<float> plain, locked;
        h.start(0, hit(0));
        run(h, 0, 2048, &plain);
        h.stopAll(0);
        Values lk(poly);
        lk.engine[0] = 20;   // a much shorter decay
        h.start(0, hit(0), lk.engine);
        run(h, 0, 2048, &locked);
        double diff = 0;
        for (size_t i = 0; i < plain.size() && i < locked.size(); ++i) diff += std::fabs((double)plain[i] - locked[i]);
        CHECK(diff > 1e-3);
        // every voice of the pool may hold a locked patch at once
        h.stopAll(0);
        h.bind(0, &fake::kDesc, poly.engine, poly.colour, cap::kVoices, 1);
        for (int k = 0; k < cap::kVoices; ++k) CHECK(h.start(0, hit(0), lk.engine) != audio::EngineLanes::kNoVoice);
        CHECK(pool.inUse() == cap::kVoices);
        run(h, 0, (int)kSr * 8);
        CHECK(pool.inUse() == 0);
        CHECK(h.start(0, hit(0), lk.engine) != audio::EngineLanes::kNoVoice);   // (the patches came back with the voices)
    }

    {   // a release reaches its own note only; an engine change lets go of everything; an unknown id plays silent
        audio::VoicePool pool;
        pool.init(cap::kVoices);
        audio::EngineLanes h;
        h.init(kSr, &pool, nullptr, nullptr);
        h.bind(0, core::unit::Drum, drum.engine, drum.colour, 4, 1);
        const int32_t a = h.start(0, hit(0));
        h.release(0, a ^ 1);   // a stale handle
        h.release(0, a);
        h.bind(0, core::unit::Metal, metal.engine, metal.colour, 4, 2);
        CHECK(pool.inUse() == 0);
        h.bind(0, (core::UnitId)60000, drum.engine, drum.colour, 4, 3);
        CHECK(h.engine(0) == nullptr && h.start(0, hit(0)) == audio::EngineLanes::kNoVoice);
        CHECK(run(h, 0, 256) < 1e-6f);
    }

    {   // COLOUR's sends are the lane's (design L7): REVERB and DELAY come from its values
        audio::VoicePool pool;
        pool.init(cap::kVoices);
        audio::EngineLanes h;
        h.init(kSr, &pool, nullptr, nullptr);
        Values v(core::unit::Drum);
        v.colour[colour::REVERB] = 500;
        v.colour[colour::DELAY] = 250;
        h.bind(0, core::unit::Drum, v.engine, v.colour, 4, 1);
        CHECK(std::fabs(h.sendReverb(0) - 0.5f) < 1e-6f && std::fabs(h.sendDelay(0) - 0.25f) < 1e-6f);
        v.colour[colour::REVERB] = 0;
        h.bind(0, core::unit::Drum, v.engine, v.colour, 4, 1);   // same generation: nothing recompiles
        CHECK(std::fabs(h.sendReverb(0) - 0.5f) < 1e-6f);
        h.bind(0, core::unit::Drum, v.engine, v.colour, 4, 2);
        CHECK(h.sendReverb(0) == 0.0f);
    }

    std::printf("%d checks, %d failed\n", gChecks, gFail);
    return gFail ? 1 : 0;
}
