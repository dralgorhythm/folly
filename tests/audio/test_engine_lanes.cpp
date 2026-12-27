// The instrument's C3 host (firmware/src/audio/EngineLanes.h, X04 #138 phase 2): ten lanes bound through the engine registry, drawing voices
// from the one shared pool, with COLOUR after each lane's sum. Drum (mono, many voices) and Metal (kOneObject) are the registered engines it
// is tested with; they stand for every C3 row.
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "core/capacity/Voices.h"
#include "audio/ChordCap.h"
#include "audio/EngineLanes.h"
#include "core/Id.h"
#include "core/Random.h"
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
int gDetune = 0;   // the last start()'s NoteEvent::detune (DRIFT's pitch)
float gGone = 0;   // not 0: every voice's level becomes this (a filter gone), and such a voice never says it has ended
void start(void* v, const void* p, const core::NoteEvent& e, const engines::HitCtx&) {
    gDetune = e.detune;
    Voice& x = *static_cast<Voice*>(v);
    x.ph = 0; x.amp = (float)e.vel / 127.0f; x.k = static_cast<const Patch*>(p)->k;
}
void release(void* v) { static_cast<Voice*>(v)->k *= 0.999f; }
uint32_t render(void* const* vs, int nv, const void*, const engines::ModIn&, float* l, float* r, int n) {
    uint32_t alive = 0;
    for (int i = 0; i < nv; ++i) {
        Voice& x = *static_cast<Voice*>(vs[i]);
        if (gGone != 0) x.amp = gGone;
        for (int j = 0; j < n; ++j) { const float y = std::sin(x.ph) * x.amp; l[j] += y; if (r) r[j] += y; x.ph += 0.06f; x.amp *= x.k; }
        if (!(x.amp <= 1e-4f)) alive |= 1u << i;
    }
    return alive;
}
float cost(const void*) { return 1.0f; }
void shed(void*, uint16_t) {}
float tail(const void*) { return 1.0f; }
const engines::EngineDesc kDesc = {(core::UnitId)59999, "POLY", kParams, 1, kPages, 1, sizeof(Patch), sizeof(Voice), 0, 0,
                                   {}, init, compile, start, release, render, cost, shed, tail, nullptr};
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

    {   // a BODY patch waits for its turn, and the lane loses its engine meanwhile, in the same generation: nothing waits any more
        const Values modal(core::unit::Modal);
        audio::VoicePool pool;
        pool.init(cap::kVoices);
        audio::EngineLanes h;
        h.init(kSr, &pool, nullptr, nullptr);
        h.bind(0, core::unit::Modal, modal.engine, modal.colour, 1, 1);
        h.bind(0, core::kNoUnit, nullptr, nullptr, 1, 1);
        for (int i = 0; i < 2 * cap::kLanes; ++i) h.settleChanges();
        CHECK(!h.engine(0));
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

    {   // W13 B: a full pool takes the quietest falling voice (C3 level() times the lane's gain), not the oldest; a drum's held hit falls on
        // its own (kDecaysHeld), so it is ranked like a released one. The tail rung ends what is under -40 dB after the lane's gain.
        audio::VoicePool pool;
        pool.init(2);
        audio::EngineLanes h;
        h.init(kSr, &pool, nullptr, nullptr);
        h.faderOutside(true);   // as the instrument: the sound's LEVEL is the lane's gain
        for (int l = 0; l < 3; ++l) h.bind(l, core::unit::Drum, drum.engine, drum.colour, 4, 1);
        h.start(0, hit(0, 127));
        h.start(1, hit(1, 20));   // younger, quieter
        run(h, 0, 2048);
        run(h, 1, 2048);
        CHECK(h.start(2, hit(2)) != audio::EngineLanes::kNoVoice);
        CHECK(h.sounding(0) == 1 && h.sounding(1) == 0 && pool.steals() == 1);
        // the lane's gain counts: lane 0 at -50 dB is a tail, lane 2 at full is not
        h.setGain(0, 0.003f);
        CHECK(pool.endQuiet(0.01f, 100.0f) > 0.0f);
        CHECK(h.sounding(0) == 0 && h.sounding(2) == 1 && pool.tailsEnded() == 1);
        CHECK(h.busy(0) && run(h, 0, 64) > 0.0f);   // it fades on its lane
        h.setGain(2, 1.0f, 0.003f);   // a fader past the lane counts the same
        CHECK(pool.endQuiet(0.01f, 100.0f) > 0.0f && h.sounding(2) == 0);
    }

    {   // a chord wider than what is left keeps its top note, then its lowest; one that fits keeps every note
        const uint8_t up[4] = {48, 51, 55, 60}, down[3] = {67, 63, 60};
        CHECK(audio::chordKept(up, 4, 1) == 0x8 && audio::chordKept(up, 4, 2) == 0x9 && audio::chordKept(up, 4, 3) == 0xB);
        CHECK(audio::chordKept(down, 3, 1) == 0x1 && audio::chordKept(down, 3, 2) == 0x3);
        CHECK((audio::chordKept(up, 4, 4) & 0xF) == 0xF && (audio::chordKept(up, 1, 4) & 1));
    }

    {   // a cap lowered under sounding voices: trimOne ends the surplus one a call, through the fade, and leaves a lane at its cap alone
        audio::VoicePool pool;
        pool.init(cap::kVoices);
        audio::EngineLanes h;
        h.init(kSr, &pool, nullptr, nullptr);
        h.bind(0, &fake::kDesc, poly.engine, poly.colour, 4, 1);
        for (int k = 0; k < 4; ++k) h.start(0, hit(0));
        CHECK(h.sounding(0) == 4 && !h.trimOne());
        h.bind(0, &fake::kDesc, poly.engine, poly.colour, 2, 1);
        CHECK(h.trimOne() && h.sounding(0) == 3);
        CHECK(h.trimOne() && h.sounding(0) == 2 && !h.trimOne());
        CHECK(pool.inUse() == 2 && h.busy(0));
    }

    {   // lent tails: a chord lane's released notes ring on over its VOICES when the next chord lands, one chord's worth, while there is room;
        // a held note, a lane of one voice, and a lane with no room give theirs up; trimOne takes the lent ones first
        struct Rig {
            audio::VoicePool pool;
            audio::EngineLanes h;
            Rig(const Values& v, int voices, float room) {
                pool.init(cap::kVoices);
                h.init(kSr, &pool, nullptr, nullptr);
                h.bind(0, &fake::kDesc, v.engine, v.colour, voices, 1);
                h.setTailRoom(room);
            }
            void chord(int n, bool let) {
                int32_t id[4];
                for (int k = 0; k < n; ++k) id[k] = h.start(0, hit(0));
                run(h, 0, 32);
                for (int k = 0; k < n && let; ++k) h.release(0, id[k]);
            }
        };
        Rig room(poly, 3, 100.0f);
        room.chord(3, true);
        room.chord(3, true);
        CHECK(room.h.sounding(0) == 6);   // both chords ring
        room.chord(3, true);
        CHECK(room.h.sounding(0) == 6);   // and never a third
        CHECK(room.h.trimOne() && room.h.sounding(0) == 5);
        Rig held(poly, 3, 100.0f);
        held.chord(3, false);
        held.chord(3, false);
        CHECK(held.h.sounding(0) == 3);
        Rig mono(poly, 1, 100.0f);
        mono.chord(1, true);
        mono.chord(1, true);
        CHECK(mono.h.sounding(0) == 1);
        Rig none(poly, 3, 0.0f);
        none.chord(3, true);
        none.chord(3, true);
        CHECK(none.h.sounding(0) == 3);
        Rig one(poly, 3, 1.5f);   // room for one voice of cost 1
        one.chord(3, true);
        one.chord(3, true);
        CHECK(one.h.sounding(0) == 4);
    }

    {   // a chord on the lane's spare: its notes share one copy, a later spare never reaches them, and the copy goes with its last voice
        const auto two = [&](bool chord, bool move) {
            audio::VoicePool pool;
            pool.init(cap::kVoices);
            audio::EngineLanes h;
            h.init(kSr, &pool, nullptr, nullptr);
            h.bind(0, &fake::kDesc, poly.engine, poly.colour, 4, 1);
            Values other = poly;
            other.engine[0] = 900;
            h.compileSpare(0, other.engine);
            h.start(0, hit(0), nullptr, true);
            if (!chord) h.compileSpare(0, other.engine);   // the same values built again: a copy of its own
            h.start(0, hit(0), nullptr, true);
            if (move) h.compileSpare(0, poly.engine);
            std::vector<float> out;
            run(h, 0, 4096, &out);
            return out;
        };
        CHECK(two(true, false) == two(false, false) && two(true, true) == two(true, false));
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
        for (int l = 0; l < 2; ++l) h.bind(l, &fake::kDesc, poly.engine, poly.colour, cap::kLaneVoices, 1);
        for (int k = 0; k < cap::kVoices; ++k) CHECK(h.start(k / cap::kLaneVoices, hit(0), lk.engine) != audio::EngineLanes::kNoVoice);
        CHECK(pool.inUse() == cap::kVoices);
        for (int l = 0; l < 2; ++l) run(h, l, (int)kSr * 8);
        CHECK(pool.inUse() == 0);
        CHECK(h.start(0, hit(0), lk.engine) != audio::EngineLanes::kNoVoice);   // (the patches came back with the voices)
    }

    {   // a kit gives every lane another engine, or none, in one block: no ringing lane steps, dark or not,
        // though the kit's fader is on at once, and each is silent soon after
        audio::VoicePool pool;
        pool.init(cap::kVoices);
        audio::EngineLanes h;
        h.init(kSr, &pool, nullptr, nullptr);
        const Values next(core::unit::Fm);
        Values dark(poly);
        dark.colour[colour::FILTER] = -300;
        for (int l = 0; l < cap::kLanes; ++l) h.bind(l, &fake::kDesc, poly.engine, l % 2 ? dark.colour : poly.colour, 1, 1);
        for (int l = 0; l < cap::kLanes; ++l) h.start(l, hit(l));
        std::vector<float> out[cap::kLanes];
        for (int l = 0; l < cap::kLanes; ++l) h.setGain(l, 1.0f, 0.25f);
        for (int l = 0; l < cap::kLanes; ++l) run(h, l, 560, &out[l]);   // (near a crest: a cut there is a step as high as the note)
        for (int l = 0; l < cap::kLanes; ++l) h.leave(l, out[l].back() * 0.25f, out[l].back() * 0.25f);
        for (int l = 0; l < cap::kLanes; ++l) h.bind(l, l % 3 ? core::unit::Fm : core::kNoUnit, next.engine, next.colour, 1, 2);
        CHECK(pool.inUse() == 0);
        for (int l = 0; l < cap::kLanes; ++l) {
            const size_t at = out[l].size();
            const float fader = l % 2 ? 1.0f : 0.1f;
            h.setGain(l, 1.0f, fader);
            run(h, l, 256, &out[l]);
            for (size_t i = 0; i < out[l].size(); ++i) out[l][i] *= i < at ? 0.25f : fader;   // (as heard)
            float own = 0.0f, after = 0.0f;
            for (size_t i = 1; i < out[l].size(); ++i) { float& worst = i < at ? own : after; worst = std::max(worst, std::fabs(out[l][i] - out[l][i - 1])); }
            CHECK(std::fabs(out[l][at - 1]) > 5.0f * own);   // it was cut high
            CHECK(after <= own);
            CHECK(!h.busy(l) && out[l].back() == 0.0f);
        }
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

    {   // DRIFT (design L22, #197): at 0 every hit is identical whatever the seed and tick; at full, hits differ within the bounds, and a
        // seed replays them exactly
        auto one = [&](int16_t drift, uint32_t seed, core::Tick tick, std::vector<float>& out, int* detune, core::Origin o = core::Origin::Step) {
            audio::VoicePool pool;
            pool.init(cap::kVoices);
            audio::EngineLanes h;
            h.init(kSr, &pool, nullptr, nullptr);
            Values v = poly;
            v.colour[colour::DRIFT] = drift;
            h.bind(2, &fake::kDesc, v.engine, v.colour, 4, 1);
            h.setSeed(seed);
            run(h, 2, 48);   // the lane's clock moves (a live hit draws from it)
            core::NoteEvent e = hit(2);
            e.tick = tick;
            e.origin = o;
            fake::gDetune = 99;
            h.start(2, e);
            *detune = fake::gDetune;
            out.clear();
            run(h, 2, 512, &out);
        };
        std::vector<float> ref, y;
        int det = 0;
        one(0, 1, 0, ref, &det);
        CHECK(det == 0);
        bool same = true;
        for (uint32_t seed : {1u, 7u, 0xdeadbeefu})
            for (core::Tick t : {0u, 24u, 96u, 12345u}) { one(0, seed, t, y, &det); same = same && y == ref && det == 0; }
        CHECK(same);   // bit for bit (std::vector ==)

        const float lo = std::pow(10.0f, -colour::kDriftDb / 20.0f) - 1e-4f, hi = std::pow(10.0f, colour::kDriftDb / 20.0f) + 1e-4f;
        float gMin = 10, gMax = 0;
        int dMin = 99, dMax = -99;
        bool inBounds = true, replays = true;
        for (core::Tick t = 0; t < 32 * 24; t += 24) {
            one(1000, 7, t, y, &det);
            const float g = y[300] / ref[300];   // past the ramp: the fake voice is a pure sine, so the sum is scaled by the hit's gain alone
            inBounds = inBounds && g >= lo && g <= hi && det >= -colour::kDriftCents && det <= colour::kDriftCents;
            gMin = std::fmin(gMin, g); gMax = std::fmax(gMax, g);
            dMin = std::min(dMin, det); dMax = std::max(dMax, det);
            std::vector<float> again;
            int det2 = 0;
            one(1000, 7, t, again, &det2);
            replays = replays && again == y && det2 == det;
        }
        CHECK(inBounds);
        CHECK(replays);
        CHECK(20.0f * std::log10(gMax / gMin) > 1.0f);   // 32 hits use the range, not one value
        CHECK(dMax - dMin >= 10);
        std::vector<float> a, b;
        one(1000, 7, 0, a, &det);
        one(1000, 8, 0, b, &det);
        CHECK(a != b);   // another seed, other dice
        one(1000, 7, 999, a, &det, core::Origin::Live);   // a live hit: the lane's clock is its tick, not the event's
        one(1000, 7, 0, b, &det, core::Origin::Live);
        CHECK(a == b);
    }

    {   // O23: a value turned under a sounding note is faded to, never stepped: FILTER off, on and through its centre, PAN, DRIVE and BITS. The
        // voice is a pure sine, so any step stands out in the second difference (the sine's own is 0.06^2 of its level).
        const auto turn = [&](int param, int from, int to, bool strike) {
            audio::VoicePool pool;
            pool.init(cap::kVoices);
            audio::EngineLanes h;
            h.init(kSr, &pool, nullptr, nullptr);
            h.faderOutside(true);
            Values v = poly;
            v.engine[0] = 1000;
            v.colour[param] = (int16_t)from;
            h.bind(0, &fake::kDesc, v.engine, v.colour, 1, 1);
            h.start(0, hit(0, 127));
            std::vector<float> out;
            run(h, 0, 1600, &out);
            v.colour[param] = (int16_t)to;
            h.bind(0, &fake::kDesc, v.engine, v.colour, 1, 2);
            if (strike) h.start(0, hit(0, 127));
            run(h, 0, 800, &out);
            return out;
        };
        const auto worst = [](const std::vector<float>& x) {
            float w = 0;
            for (size_t i = 1500; i + 1 < x.size(); ++i) w = std::fmax(w, std::fabs(x[i + 1] - 2.0f * x[i] + x[i - 1]));
            return w;
        };
        const struct { int param, from, to; } kTurns[] = {{colour::FILTER, -300, 300}, {colour::FILTER, 300, -300}, {colour::FILTER, 0, -400}, {colour::FILTER, -400, 0},
                                                          {colour::FILTER, 0, 500},    {colour::PAN, 0, 1000},      {colour::PAN, 1000, -1000},  {colour::DRIVE, 0, 300}};
        const float still = worst(turn(colour::PAN, 0, 0, false));
        for (const auto& t : kTurns) {
            const float w = worst(turn(t.param, t.from, t.to, false));
            if (w > still + 0.03f) std::printf("  param %d, %d to %d: a step of %.3f (still %.3f)\n", t.param, t.from, t.to, (double)w, (double)still);
            CHECK(w <= still + 0.03f);
        }
        // a hit takes its step's values from its first sample (a lock), and a turn has landed after kMove samples
        const std::vector<float> lock = turn(colour::PAN, 0, 1000, true), turned = turn(colour::PAN, 0, 1000, false);
        CHECK(std::fabs(lock[1610]) == 0.0f && std::fabs(turned[1610]) > 0.0f);
        bool gone = true;
        for (size_t i = 1600 + colour::kMove; i < turned.size(); ++i) gone = gone && turned[i] == 0.0f;
        CHECK(gone);
    }

    {   // colour::drift: each offset within its bound, centred, and the bound reached
        colour::Patch p{};
        p.drift = 1.0f;
        double sumDb = 0, sumC = 0, maxDb = 0, maxO = 0;
        int maxC = 0;
        bool ok = true;
        const int n = 100000;
        for (int k = 0; k < n; ++k) {
            const colour::Drift d = colour::drift(p, core::rnd(1, 0, (core::Tick)k, core::purpose::DriftLevel), core::rnd(1, 0, (core::Tick)k, core::purpose::DriftPitch),
                                                       core::rnd(1, 0, (core::Tick)k, core::purpose::DriftTone));
            const double db = 20.0 * std::log10(d.gain);
            ok = ok && std::fabs(db) <= colour::kDriftDb + 1e-3 && std::abs(d.cents) <= colour::kDriftCents && std::fabs(d.oct) <= colour::kDriftOct;
            sumDb += db; sumC += d.cents;
            maxDb = std::fmax(maxDb, std::fabs(db)); maxC = std::max(maxC, std::abs((int)d.cents)); maxO = std::fmax(maxO, std::fabs(d.oct));
        }
        CHECK(ok);
        CHECK(std::fabs(sumDb / n) < 0.02 && std::fabs(sumC / n) < 0.2);
        CHECK(maxDb > 1.3 && maxC >= 14 && maxO > 0.22);
        p.drift = 0.0f;
        const colour::Drift none = colour::drift(p, 1, 2, 3);
        CHECK(none.gain == 1.0f && none.cents == 0 && none.oct == 0.0f);
    }

    {   // lay(): the patch after some values moved equals compile() of the new values, bit for bit, whatever moved (a step's COLOUR locks)
        uint32_t q = 99;
        auto rnd = [&]() { q = q * 1664525u + 1013904223u; return q >> 8; };
        bool same = true;
        for (int n = 0; n < 4000 && same; ++n) {
            int16_t a[cap::kColourParams] = {}, b[cap::kColourParams] = {};
            for (int i = 0; i < colour::kParams; ++i) {
                const core::ParamDef& d = colour::kParamDefs[i];
                a[i] = (int16_t)(rnd() % 3 == 0 ? d.def : d.lo + (int)(rnd() % (uint32_t)(d.hi - d.lo + 1)));
                b[i] = a[i];
            }
            uint32_t moved = 0;
            for (int k = 0, m = 1 + (int)(rnd() % 4); k < m; ++k) {
                const int i = (int)(rnd() % colour::kParams);
                const core::ParamDef& d = colour::kParamDefs[i];
                b[i] = (int16_t)(rnd() % 4 == 0 ? d.def : d.lo + (int)(rnd() % (uint32_t)(d.hi - d.lo + 1)));
                moved |= 1u << i;
            }
            colour::Patch laid, whole;
            colour::compile(a, kSr, laid);
            colour::lay(b, moved, kSr, laid);
            colour::compile(b, kSr, whole);
            same = memcmp(&laid, &whole, sizeof whole) == 0;
        }
        CHECK(same);
    }

    {   // DRIFT's tone moves the cutoff only while FILTER runs
        int16_t v[cap::kColourParams] = {};
        for (int i = 0; i < colour::kParams; ++i) v[i] = colour::kParamDefs[i].def;
        auto render = [&](int16_t filter, float oct) {
            v[colour::FILTER] = filter;
            colour::Patch p; colour::State s;
            colour::compile(v, kSr, p);
            colour::reset(s);
            colour::Drift d;
            d.oct = oct;
            colour::hit(s, p, 1.0f, d);
            std::vector<float> out(256), l(256), r(256);
            uint32_t q = 5;
            for (float& x : out) { q = q * 1664525u + 1013904223u; x = (int32_t)q * (0.5f / 2147483648.0f); }
            colour::process(s, p, kSr, out.data(), nullptr, l.data(), r.data(), 256);
            return l;
        };
        CHECK(render(-300, 0.2f) != render(-300, 0.0f));
        CHECK(render(0, 0.2f) == render(0, 0.0f));
    }

    {   // a hit's detune (DRIFT's pitch, design L22; N00b #357) reaches every engine row: +100 cents plays as the note a semitone up, bit for bit
        // (an unpitched hit too), and detune 0 is the note itself
        for (core::UnitId id : {core::unit::Drum, core::unit::Metal, core::unit::Fm, core::unit::Modal, core::unit::String}) {
            const engines::EngineDesc* d = engines::find(id);
            CHECK(d != nullptr);
            if (!d) continue;
            const Values v(id);
            auto one = [&](int note, int detune) {
                audio::VoicePool pool;
                pool.init(cap::kVoices);
                audio::EngineLanes h;
                h.init(kSr, &pool, nullptr, nullptr);
                h.bind(0, d, v.engine, nullptr, 1, 1);
                core::NoteEvent e = hit(0);
                e.note = (int8_t)note;
                e.detune = (int8_t)detune;
                h.start(0, e);
                std::vector<float> out;
                run(h, 0, 4096, &out);
                return out;
            };
            const std::vector<float> up = one(61, 0), at = one(60, 0);
            CHECK(one(60, 100) == up);
            CHECK(at != up);
            CHECK(one(60, 0) == at);
            if (id == core::unit::Drum) CHECK(one(-1, 100) != one(-1, 0));   // DRUM: an unpitched hit moves too
        }
    }
    {   // movers on FILTER, LEVEL and PAN (W100): they reach the sound, step nowhere, and leave it as it was, sample for sample
        struct Move { float filter, level, pan; };
        struct Two { std::vector<float> l, r; };
        const auto swing = [&](int filter, int pan, const auto& moveAt, int turnPanAt = -1) {
            audio::VoicePool pool;
            pool.init(cap::kVoices);
            audio::EngineLanes h;
            h.init(kSr, &pool, nullptr, nullptr);
            h.faderOutside(true);
            Values v = poly;
            v.engine[0] = 1000;
            v.colour[colour::FILTER] = (int16_t)filter;
            v.colour[colour::PAN] = (int16_t)pan;
            h.bind(0, &fake::kDesc, v.engine, v.colour, 1, 1);
            h.start(0, hit(0, 127));
            Two out;
            for (int b = 0; b < 300; ++b) {
                if (b == turnPanAt) { v.colour[colour::PAN] = 400; h.recolour(0, v.colour, 1u << colour::PAN); }
                const Move m = moveAt(b);
                h.move(0, m.filter, m.level, m.pan);
                for (int k = 0; k < 2; ++k) {
                    float l[16] = {}, r[16] = {};
                    h.render(0, l, r, 16);
                    out.l.insert(out.l.end(), l, l + 16);
                    out.r.insert(out.r.end(), r, r + 16);
                }
            }
            return out;
        };
        const auto worst = [](const std::vector<float>& x) {
            float w = 0;
            for (size_t i = 200; i + 1 < x.size(); ++i) w = std::fmax(w, std::fabs(x[i + 1] - 2.0f * x[i] + x[i - 1]));
            return w;
        };
        const auto peak = [](const std::vector<float>& x, int fromBlock, int toBlock) {
            float w = 0;
            for (int i = fromBlock * 32; i < toBlock * 32; ++i) w = std::fmax(w, std::fabs(x[(size_t)i]));
            return w;
        };
        const auto rest = [](int) { return Move{0, 0, 0}; };
        for (int filter : {0, -200, 300})
            for (int pan : {0, -600, 1000}) {
                const Two still = swing(filter, pan, rest);
                for (int target = 0; target < 3; ++target)
                    for (int square = 0; square < 2; ++square) {   // blocks 60 to 160: a square's edges are the hardest thing a mover does
                        const Two y = swing(filter, pan, [&](int b) {
                            if (b < 60 || b >= 160) return Move{0, 0, 0};
                            const float w = square ? (b / 20 % 2 ? 1.0f : -1.0f) : std::sin((float)(b - 60) * 0.1f);
                            return Move{target == 0 ? w : 0, target == 1 ? w : 0, target == 2 ? w : 0};
                        });
                        const float a = std::fmax(worst(y.l), worst(y.r)), b = std::fmax(worst(still.l), worst(still.r));
                        if (a > b + 0.03f) std::printf("  filter %d pan %d target %d square %d: a step of %.3f (still %.3f)\n", filter, pan, target, square, (double)a, (double)b);
                        CHECK(a <= b + 0.03f);
                        CHECK(y.l != still.l || y.r != still.r);
                        bool same = true;   // home again: from block 260 the lane is the one no mover touched (a filter's ringing long gone)
                        for (size_t i = 260 * 32; i < y.l.size(); ++i) same = same && std::fabs(y.l[i] - still.l[i]) < 1e-5f && std::fabs(y.r[i] - still.r[i]) < 1e-5f;
                        CHECK(same);
                    }
            }
        const Two still = swing(0, 0, rest);
        const Two shut = swing(0, 0, [](int b) { return Move{b < 60 ? 0.0f : -1.0f, 0, 0}; });   // FILTER at 0 has no filter: the mover opens one, and shuts it to 625 Hz
        const Two quiet = swing(0, 0, [](int b) { return Move{0, b < 60 ? 0.0f : -1.0f, 0}; });
        const Two loud = swing(0, 0, [](int b) { return Move{0, b < 60 ? 0.0f : 1.0f, 0}; });
        const Two left = swing(0, 0, [](int b) { return Move{0, 0, b < 60 ? 0.0f : -1.0f}; });
        const Two back = swing(0, 1000, [](int b) { return Move{0, 0, b < 60 ? 0.0f : -1.0f}; });   // from hard right, back to the centre: both sides whole
        const float at = peak(still.l, 100, 120);
        CHECK(peak(shut.l, 100, 120) < 0.95f * at);
        CHECK(peak(quiet.l, 100, 120) == 0.0f);
        CHECK(std::fabs(peak(loud.l, 100, 120) - 2.0f * at) < 0.01f * at);
        CHECK(peak(left.r, 100, 120) == 0.0f && std::fabs(peak(left.l, 100, 120) - at) < 0.01f * at);
        CHECK(std::fabs(peak(back.l, 100, 120) - at) < 0.01f * at && std::fabs(peak(back.r, 100, 120) - at) < 0.01f * at);
        // the knob turned while a mover holds PAN: the sound follows both
        const Two turned = swing(0, 0, [](int b) { return Move{0, 0, b < 60 || b >= 160 ? 0.0f : 0.2f}; }, 100);
        CHECK(std::fabs(peak(turned.l, 120, 140) - 0.4f * peak(still.l, 120, 140)) < 0.01f * at);
        CHECK(std::fabs(peak(turned.l, 200, 220) - 0.6f * peak(still.l, 200, 220)) < 0.01f * at);
    }
    {   // A voice whose sound is no number, or far over full scale, whatever made it so: the lane ends its voices in that block, nothing of it is heard
        // (not by COLOUR either, whose filters would keep it), and the next note sounds as a first one does. An engine that keeps what rings from note
        // to note (MODAL) stayed silent for good.
        Values dark(fake::kDesc.id);
        dark.engine[0] = fake::kParams[0].def;
        for (int i = 0; i < colour::kParams; ++i) dark.colour[i] = colour::kParamDefs[i].def;
        for (const float gone : {std::nanf(""), INFINITY, -INFINITY, 1e7f, -1e7f}) {
            audio::VoicePool pool;
            pool.init(cap::kVoices);
            audio::EngineLanes h;
            h.init(kSr, &pool, nullptr, nullptr);
            h.bind(0, &fake::kDesc, dark.engine, dark.colour, 4, 1);
            for (int i = 0; i < 2 * cap::kLanes; ++i) h.settleChanges();
            std::vector<float> first, with, after;
            h.start(0, hit(0), nullptr, false);
            run(h, 0, 2048, &first);
            for (int i = 0; i < 3; ++i) h.start(0, hit(0), nullptr, false);
            run(h, 0, 512, &first);
            CHECK(h.sounding(0) == 4);
            fake::gGone = gone;
            run(h, 0, 64, &with);
            fake::gGone = 0;
            bool silent = true;
            for (const float x : with) silent = silent && x == 0.0f;
            CHECK(silent);
            CHECK(h.sounding(0) == 0 && pool.inUse() == 0 && h.goneEnded() == 1);
            run(h, 0, 4096, &with);
            h.start(0, hit(0), nullptr, false);
            run(h, 0, 2048, &after);
            bool same = true;
            for (int i = 0; i < 2048; ++i) same = same && after[i] == first[i];
            CHECK(same);
        }
    }
    {   // No engine stops on a value its knob cannot hold, and none answers with a sample that is no number. An engine's compile() trusts its values; the
        // song's reader and each knob keep them in range, and what is left is a write the audio interrupt got into (a knob's range read, a kit landing, the
        // value written to another engine). So a value that reads a table or bounds a loop is clamped where the engine reads it (the add-a-kernel skill),
        // and this walks the registry to see that it is: every engine there is, by itself, a new one too, with any int16 in every parameter, by each way a
        // sound is compiled (the lane's own patch, a note's locks, a patch made a step ahead). MODAL never came back from the first three (#2165).
        alarm(240);
        static const int16_t kNeverCameBack[][16] = {   // count-ok: MODAL's sixteen
            {850, -52, 4, 144, 2, 500, 500, 110, 0, 36, 3050, 1000, 0, 193, 677, 168},
            {650, 0, 0, 0, 1, 0, 0, 266, 508, 301, 6645, 30, 2, 80, 399, 0},
            {550, 60, 8, 200, 4, 600, 1000, 3200, 150, 400, 8000, 60, 0, 135, 0, 0}};
        const auto sounds = [](const engines::EngineDesc* d, const int16_t* v, int how, std::vector<float>& out) {   // returns the times the lane ended a voice gone
            audio::VoicePool pool;
            pool.init(cap::kVoices);
            audio::EngineLanes h;
            h.init(kSr, &pool, nullptr, nullptr);
            const Values plain(d->id);
            h.bind(0, d->id, how == 0 ? v : plain.engine, plain.colour, 1, 1);
            for (int i = 0; i < 2 * cap::kLanes; ++i) h.settleChanges();
            if (how == 2) h.compileSpare(0, v);
            h.start(0, hit(0, 100), how == 1 ? v : nullptr, how == 2);   // count-ok: a step's velocity as it is written, and the next note's is another
            run(h, 0, 4096, &out);
            h.bind(0, d->id, plain.engine, plain.colour, 1, 1);   // and the sound a player would put back, that note still ringing: the lane comes back
            for (int i = 0; i < 2 * cap::kLanes; ++i) h.settleChanges();
            h.start(0, hit(0), nullptr, false);
            run(h, 0, 4096, &out);
            return h.goneEnded();
        };
        int engines = 0, outside = 0, trials = 0;
        const auto tried = [&](const engines::EngineDesc* d, const Values& wild, const char* what) {
            ++trials;
            for (int i = 0; i < d->nParams; ++i) outside += wild.engine[i] < d->params[i].lo || wild.engine[i] > d->params[i].hi;
            for (int how = 0; how < 3; ++how) {
                std::vector<float> a;
                bool numbers = sounds(d, wild.engine, how, a) == 0 && !a.empty();   // (the lane would end such a voice and be silent: the engine is what is tried here)
                for (const float x : a) numbers = numbers && std::fabs(x) < audio::EngineLanes::kGone;   // (60 dB over full scale: a filter gone, not a level turned up; no number fails it too)
                if (!numbers) {
                    std::printf("   %s, %s, way %d: a sample that is no number:", d->name, what, how);
                    for (int i = 0; i < d->nParams; ++i) if (wild.engine[i] < d->params[i].lo || wild.engine[i] > d->params[i].hi) std::printf(" %s=%d", d->params[i].name, wild.engine[i]);
                    std::printf("\n");
                }
                CHECK(numbers);
            }
        };
        const auto i16 = [](int at) { return (int16_t)(at > 32767 ? 32767 : at < -32768 ? -32768 : at); };
        for (int k = 0; k < engines::count(); ++k) {
            const engines::EngineDesc* const d = engines::at(k);
            if (!d->compile) continue;
            ++engines;
            if (d->id == core::unit::Modal) for (const auto& never : kNeverCameBack) {
                Values wild(d->id);
                for (int i = 0; i < d->nParams; ++i) wild.engine[i] = never[i];
                tried(d, wild, "a sound that never came back");
            }
            for (int all = 0; all < 4; ++all) {   // every value just over, just under, and at each end of int16
                Values wild(d->id);
                for (int i = 0; i < d->nParams; ++i) wild.engine[i] = i16(all == 0 ? d->params[i].hi + 1 : all == 1 ? d->params[i].lo - 1 : all == 2 ? 32767 : -32768);
                tried(d, wild, "every value outside");
            }
            for (int i = 0; i < d->nParams; ++i) {   // one value outside, near and far, the rest as a new sound has them, and as each preset has them
                const core::ParamDef& pd = d->params[i];
                for (int base = -1; base < d->presets.count; ++base)
                    for (const int at : {-32768, pd.lo - 100, pd.lo - 1, pd.hi + 1, pd.hi + 100, 2 * pd.hi + 50, 32767}) {
                        if (at < -32768 || at > 32767 || (at >= pd.lo && at <= pd.hi)) continue;
                        Values wild(d->id);
                        if (base >= 0) for (int j = 0; j < d->nParams; ++j) wild.engine[j] = d->presets.values(base)[j];
                        wild.engine[i] = (int16_t)at;
                        tried(d, wild, base < 0 ? "one value outside" : d->presets.name(base));
                    }
                for (int o = 0; o < engines::count(); ++o) {   // what the one door gives: a value another engine's knob at that place could hold
                    const engines::EngineDesc* const from = engines::at(o);
                    if (from == d || i >= from->nParams) continue;
                    for (const int at : {(int)from->params[i].lo, (int)from->params[i].hi, (from->params[i].lo + from->params[i].hi) / 2}) {
                        if (at >= pd.lo && at <= pd.hi) continue;
                        Values wild(d->id);
                        wild.engine[i] = (int16_t)at;
                        tried(d, wild, "another engine's value");
                    }
                }
            }
            uint32_t rnd = 0x9E3779B9u * (uint32_t)(k + 1);
            for (int mix = 0; mix < 600; ++mix) {   // a third of them anywhere, the rest as a new sound has them
                Values wild(d->id);
                for (int i = 0; i < d->nParams; ++i) {
                    rnd = rnd * 1664525u + 1013904223u;
                    if ((rnd >> 28) < 5) wild.engine[i] = (int16_t)(rnd >> 8);
                }
                tried(d, wild, "a mix");
            }
        }
        std::printf("  values outside their knobs' ranges: %d engines, %d sounds, %d values outside, all came back\n", engines, trials, outside);
        CHECK(engines >= 8 && outside > 15000);   // count-ok: the engines there are, and that the trials were outside at all
        alarm(0);
    }
    std::printf("%d checks, %d failed\n", gChecks, gFail);
    return gFail ? 1 : 0;
}
