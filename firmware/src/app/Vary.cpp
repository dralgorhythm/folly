#include "app/Vary.h"

#include "app/KnobTravel.h"
#include "core/Random.h"
#include "engines/Registry.h"

namespace app {
namespace {

// of a knob's travel: the least and the most it goes, all the way
constexpr float kLeast = 0.05f, kMost = 0.25f;
// for a sound's length (a closed hat stays closed), and for what strikes or opens it: a little less and it is hardly
// there
constexpr float kCareful = 0.08f;
constexpr float kClose =
    0.04f;   // METAL's filters, some five semitones; how deep a hit bends; DRUM's second layer against its first

bool same(const char* a, const char* b) {
    while (*a && *a == *b) ++a, ++b;
    return *a == *b;
}
bool among(const char* name, const char* const* names, int n) {
    for (int i = 0; i < n; ++i)
        if (same(name, names[i])) return true;
    return false;
}

// how far this knob may go; 0: it stays
float most(const core::ParamDef& d) {
    using core::Display;
    if (!(d.flags & core::kLive)) return 0.0f;
    static constexpr const char* kStay[] = {"LEVEL A", "LO LEVEL", "HI LEVEL", "DRIVE", "SUSTAIN", "STRETCH"};
    static constexpr const char* kCloseBy[] = {"LEVEL B", "LOW CUT", "LO FREQ", "HI FREQ", "BEND A", "BEND B", "BEND"};
    static constexpr const char* kCare[] = {"HARDNESS", "CUTOFF", "F ENV", "PRESS",
                                            "SPEED",    "TUBE",   "DAMP",  "POSITION"};
    const auto is = [&](const auto& names) { return among(d.name, names, (int)(sizeof names / sizeof *names)); };
    if (is(kStay)) return 0.0f;
    if (is(kCloseBy)) return kClose;
    if (d.show == Display::Ms || is(kCare)) return kCareful;
    switch (d.show) {
        case Display::Permille:
        case Display::Bipolar:
        case Display::TenthMs:
        case Display::CentiHz: return kMost;
        default: return 0.0f;   // Pitch and Semis tune the sound
    }
}

}   // namespace

int vary(core::UnitId engine, int16_t* params, int amount, uint32_t seed) {
    const engines::EngineDesc* d = engines::find(engine);
    if (!d || amount <= 0) return 0;
    int n = 0;
    for (int i = 0; i < d->nParams; ++i) {
        const core::ParamDef& p = d->params[i];
        const float far = most(p);
        if (far <= 0.0f || !params[i]) continue;
        const uint32_t r = core::nth(seed, (uint32_t)i + 1);
        float by = kLeast + (kMost - kLeast) * (float)(r >> 16) * (1.0f / 65536.0f);
        if (by > far) by = far;
        const float at = travelOf(p, p.hi, params[i]);
        // away from the end it would run into
        const bool up = (r & 1) ? at + by <= 1.0f : at - by < 0.0f;
        by *= (float)amount * (1.0f / (float)kVaryFull);
        int to = travelAt(p, p.hi, up ? at + by : at - by);
        if (params[i] > 0 ? to <= 0 : to >= 0) to = params[i] > 0 ? 1 : -1;   // never off, nor a bend the other way
        n += to != params[i];
        params[i] = (int16_t)to;
    }
    return n;
}

}   // namespace app
