// The reverb's three engines have their lines in one room (fx/FxReverb.h): it is as large as the largest needs and no
// larger, no engine writes past what it asked for, only the running one writes at all, and none ever hears what another
// left, however a change of model is cut short.
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

#include "fx/FxReverb.h"

using fx::FxReverb;
static constexpr float kSr = 44100.0f;
static constexpr int kBlock = 32, kModels = fx::kReverbModelCount;
static int fails = 0;
static void ok(bool c, const char* what, double v = 0.0) {
    if (!c) ++fails;
    if (!c || v != 0.0) std::printf("%s %s: %.0f\n", c ? "ok" : "FAIL", what, v);
}

static uint32_t rng = 1;
static float noise() {
    rng = rng * 1664525u + 1013904223u;
    return (float)(int32_t)rng * 4.6e-10f;
}
struct Out {
    float l[kBlock], r[kBlock];
};
static Out run(FxReverb& rv, bool loud) {
    float in[kBlock];
    for (float& x : in) x = loud ? noise() : 0.0f;
    Out o;
    rv.process(in, o.l, o.r, kBlock);
    return o;
}
static float peak(const Out& o) {
    float p = 0.0f;
    for (int i = 0; i < kBlock; ++i) {
        if (!std::isfinite(o.l[i]) || !std::isfinite(o.r[i])) return 1e9f;
        p = fmaxf(p, fmaxf(fabsf(o.l[i]), fabsf(o.r[i])));
    }
    return p;
}
static void set(FxReverb& rv, float size = 0.6f, float decay = 2.5f, float pre = 20.0f, float mod = 0.3f) {
    rv.set(size, decay, 6000.0f, pre, 1.0f, mod, 120.0f, 1.0f);
}
static std::unique_ptr<FxReverb> make(int model) {
    std::unique_ptr<FxReverb> rv(new FxReverb);
    rv->prepare(kSr);
    rv->setModel(model);
    set(*rv);
    return rv;
}
static constexpr float kPoison = 1e6f;   // what another engine left, but louder
static void poison(FxReverb& rv) {
    for (float& x : rv.room()) x = kPoison;
}
// The model a change goes to is heard from here on: silence in, so all that comes out would be another's.
// The Hall's denormal guard, 1e-20 a sample, is all a silent engine holds.
static constexpr float kSilent = 1e-15f;
static bool silent(FxReverb& rv, bool wasHall = false) {
    bool is = true;
    for (int b = 0; b < 2200; ++b) {   // 1.6 s: longer than any line
        // The filters to the Hall's half rate and back are no part of the room, and keep its last samples for one
        // block.
        const float most = wasHall && b < 20 ? 0.01f : kSilent;
        is = peak(run(rv, false)) < most && is;
    }
    return is;
}

int main() {
    char what[160];

    // ---- as large as the largest needs
    size_t most = 0;
    for (int m = 0; m < kModels; ++m) {
        const auto rv = make(m);
        const size_t wants = rv->wants(m);
        most = wants > most ? wants : most;
        // from its first sample: what lies past its own share must stay as it was, and its own is all used
        for (size_t i = wants; i < rv->room().size(); ++i) rv->room()[i] = kPoison;
        for (int b = 0; b < 12000; ++b) {
            if (b % 100 == 0) {   // every knob at both ends, SIZE and ROOM's growth gliding under the sound
                const int k = b / 100;
                set(*rv, k & 1 ? 1.0f : 0.0f, k & 2 ? 12.0f : 0.2f, k & 4 ? 200.0f : 0.0f, k & 8 ? 1.0f : 0.0f);
                rv->setCharacter(k & 16 ? 1.0f : 0.0f);
            }
            run(*rv, true);
        }
        size_t used = 0, past = 0;
        for (size_t i = 0; i < rv->room().size(); ++i) {
            if (i < wants && rv->room()[i] != 0.0f) used = i + 1;
            if (i >= wants && rv->room()[i] != kPoison) ++past;
        }
        std::snprintf(what, sizeof what, "%s, the last sample it used of the %d it asked for",
                      fx::kReverbModels[m].name, (int)wants);
        ok(used <= wants && used + wants / 64 >= wants, what, (double)used);
        std::snprintf(what, sizeof what, "%s writes past its share", fx::kReverbModels[m].name);
        if (past) ok(false, what, (double)past);
    }
    {
        const auto rv = make(0);
        ok(rv->room().size() == most, "the room is what the largest engine asks for, in samples",
           (double)rv->room().size());
        ok(rv->room().size() * sizeof(float) <= 256u * 1024u, "the room in bytes", (double)rv->room().size() * 4);
    }

    // ---- an idle engine's setters write nothing: every model asked for in turn, the audio not run
    for (int m = 0; m < kModels; ++m) {
        const auto rv = make(m);
        run(*rv, true);
        poison(*rv);
        for (int k = 0; k < 4 * kModels; ++k) {
            rv->setModel(k % kModels);
            set(*rv, k & 1 ? 1.0f : 0.0f, k & 2 ? 40.0f : 0.5f, 200.0f, 1.0f);
            rv->setCharacter(k & 4 ? 1.0f : 0.0f);
        }
        size_t moved = 0;
        for (float x : rv->room()) moved += x != kPoison;
        std::snprintf(what, sizeof what, "setters write into %s's room", fx::kReverbModels[m].name);
        if (moved) ok(false, what, (double)moved);
    }

    // ---- none hears another: from every model to every other, the room full to its end as the change comes
    int pairs = 0, cuts = 0;
    for (int from = 0; from < kModels; ++from)
        for (int to = 0; to < kModels; ++to) {
            if (from == to) continue;
            const auto rv = make(from);
            for (int b = 0; b < 40; ++b) run(*rv, true);
            rv->setModel(to);
            int b = 0;
            while (rv->model() != to && b++ < 200) run(*rv, false);
            // the last block turned to the new model and silenced its first slice, so the change is made to begin again
            poison(*rv);
            rv->setModel(from);
            rv->wake();
            const bool back = silent(*rv, from == FxReverb::HALL);
            rv->setModel(to);
            const bool there = silent(*rv);
            std::snprintf(what, sizeof what, "%s to %s and back lets the room's old sound through",
                          fx::kReverbModels[from].name, fx::kReverbModels[to].name);
            if (!(rv->model() == to && back && there)) ok(false, what);
            ++pairs;
        }

    // ---- a clear cut short: `a` is being silenced when the effect wakes on `b`, which fills the room, and `a` comes
    // back
    for (int a = 0; a < kModels; ++a)
        for (int b = 0; b < kModels; ++b)
            for (int slices : {1, 2, 5, 9}) {
                if (a == b) continue;
                const auto rv = make(b);
                run(*rv, true);
                rv->setModel(a);
                rv->wake();
                for (int k = 0; k < slices; ++k) run(*rv, false);
                rv->setModel(b);
                rv->wake();
                for (int k = 0; k < 200; ++k) run(*rv, true);
                poison(*rv);
                rv->setModel(a);
                rv->wake();
                const bool is = silent(*rv);
                std::snprintf(what, sizeof what, "%s, cut short after %d slices by %s, comes back with its sound",
                              fx::kReverbModels[a].name, slices, fx::kReverbModels[b].name);
                if (!(rv->model() == a && is)) ok(false, what);
                ++cuts;
            }

    // ---- and it sounds as if it had the room to itself: after a change, the same samples as one that never had
    // another
    for (int from = 0; from < kModels; ++from)
        for (int to = 0; to < kModels; ++to) {
            if (from == to) continue;
            const auto rv = make(from), alone = make(to);
            for (int b = 0; b < 300; ++b) run(*rv, true);
            rv->reset();
            rv->setModel(to);
            rv->setCharacter(fx::kReverbModels[to].characterDef);
            bool same = true;
            for (int b = 0; b < 1500; ++b) {
                float in[kBlock];
                for (float& x : in) x = noise();
                if (b % 50 == 0) {
                    set(*rv, b % 100 ? 0.9f : 0.3f);
                    set(*alone, b % 100 ? 0.9f : 0.3f);
                }
                Out p, q;
                rv->process(in, p.l, p.r, kBlock);
                alone->process(in, q.l, q.r, kBlock);
                for (int i = 0; i < kBlock; ++i) same = same && p.l[i] == q.l[i] && p.r[i] == q.r[i];
            }
            std::snprintf(what, sizeof what, "%s after %s is not %s alone", fx::kReverbModels[to].name,
                          fx::kReverbModels[from].name, fx::kReverbModels[to].name);
            if (!same) ok(false, what);
        }

    std::printf("%s fx_reverb_room: %d changes and %d that were cut short\n", fails ? "FAIL" : "ok", pairs, cuts);
    return fails ? 1 : 0;
}
