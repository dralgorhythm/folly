#include "app/Vary.h"

#include "app/KnobTravel.h"
#include "core/Random.h"
#include "engines/Registry.h"

namespace app {
namespace {

constexpr int kFew = 3;
// of a knob's travel: the least and the most it goes
constexpr float kNear = 0.06f, kNearMost = 0.16f, kFar = 0.05f, kFarMost = 0.25f;
// for a sound's length (a closed hat stays closed), and for what strikes or opens it: a little less and it is hardly there
constexpr float kCareful = 0.08f;

bool same(const char* a, const char* b) {
    while (*a && *a == *b) ++a, ++b;
    return *a == *b;
}
bool ends(const char* name, const char* with) {
    const char* e = name;
    while (*e) ++e;
    const char* w = with;
    while (*w) ++w;
    while (w > with && e > name)
        if (*--e != *--w) return false;
    return w == with;
}

bool moves(const core::ParamDef& d) {
    using core::Display;
    if (!(d.flags & core::kLive)) return false;
    switch (d.show) {
        case Display::Permille:
        case Display::Bipolar:
        case Display::Ms:
        case Display::TenthMs:
        case Display::CentiHz: break;   // no Pitch: it tunes the sound, or a filter against it
        default: return false;
    }
    // loudness, and MODAL's partials against each other
    return !ends(d.name, "LEVEL") && !ends(d.name, "LEVEL A") && !ends(d.name, "LEVEL B") && !same(d.name, "DRIVE") && !same(d.name, "SUSTAIN") &&
        !same(d.name, "STRETCH");
}

bool careful(const core::ParamDef& d) {
    if (d.show == core::Display::Ms) return true;
    static constexpr const char* kNames[] = {"HARDNESS", "CUTOFF", "F ENV", "PRESS", "SPEED"};
    for (const char* n : kNames)
        if (same(d.name, n)) return true;
    return false;
}

void move(const core::ParamDef& d, int16_t& v, float least, float most, uint32_t r) {
    float by = least + (most - least) * (float)(r >> 16) * (1.0f / 65536.0f);
    if (by > kCareful && careful(d)) by = kCareful;
    const float at = travelOf(d, d.hi, v);
    // away from the end it would run into
    float to = (r & 1) ? at + by : at - by;
    if (to < 0.0f || to > 1.0f) to = (r & 1) ? at - by : at + by;
    v = (int16_t)travelAt(d, d.hi, to);
}

}   // namespace

bool canVary(core::UnitId engine, const engines::PageDef* page) {
    const engines::EngineDesc* d = engines::find(engine);
    if (!d || !page) return false;
    for (const uint8_t k : page->knob)
        if (k < d->nParams && moves(d->params[k])) return true;
    return false;
}

int vary(core::UnitId engine, int16_t* params, const engines::PageDef* page, uint32_t seed) {
    const engines::EngineDesc* d = engines::find(engine);
    if (!d) return 0;
    int n = 0;
    if (!page) {   // what is off stays off: a new sound of the same kind
        for (int i = 0; i < d->nParams; ++i)
            if (moves(d->params[i]) && params[i]) move(d->params[i], params[i], kFar, kFarMost, core::nth(seed, (uint32_t)++n));
        return n;
    }
    uint8_t may[cap::kPageKnobs];
    int left = 0;
    for (const uint8_t k : page->knob)
        if (k < d->nParams && moves(d->params[k])) may[left++] = k;
    for (; n < kFew && left; ++n) {
        const int at = (int)core::below(core::nth(seed, (uint32_t)(2 * n + 1)), (uint32_t)left);
        const int k = may[at];
        may[at] = may[--left];
        move(d->params[k], params[k], kNear, kNearMost, core::nth(seed, (uint32_t)(2 * n + 2)));
    }
    return n;
}

}   // namespace app
