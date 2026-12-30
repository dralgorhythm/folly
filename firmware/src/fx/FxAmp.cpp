#include "fx/FxAmp.h"
#include "core/Cold.h"

#include <math.h>
#include <string.h>

namespace fx {

using nemesis::dsp::GampEffect;

static const float kRestMs = 500.0f;
constexpr int kMost = 64;
// unheard samples: a new model starts empty in mid-wave, which LEAD turns into a crack
static const int kSettle = 256;
// one sample's energy at -140 dBFS: the amp's gain (60 dB at most) lifts anything louder toward hearing
static const float kSilent = 1e-14f;

DBOY_COLD void FxAmp::prepare(float sr) {
    lite_.prepare(sr);
    amp_.prepare(sr);   // every model at 1x: its soft clips band-limit themselves (ADAA)
    rest_ = (int)(kRestMs * 0.001f * sr);
    quiet_ = 0;
    fade_.setTime(1.5f, sr);   // down in 10 ms: an amp the governor sheds costs in full till then
    fade_.snap(0.0f);
    primed_ = false;
}

DBOY_COLD void FxAmp::apply() {
    static const int kModel[5] = {0, (int)GampEffect::Model::Clean, (int)GampEffect::Model::Crunch,
                                  (int)GampEffect::Model::Lead, (int)GampEffect::Model::Bass};
    static const int kCab[4] = {(int)GampEffect::Cabinet::Direct, (int)GampEffect::Cabinet::Single12,
                                (int)GampEffect::Cabinet::Dual12, (int)GampEffect::Cabinet::Quad12};
    const AmpSettings& s = want_;
    if (s.model <= 0) return;
    const int cab = kCab[s.cab < 0 ? 0 : s.cab > 3 ? 3 : s.cab];
    if (s.lite) {
        if (!primed_ || !have_.lite || s.model != have_.model) lite_.reset();
        lite_.set(s.model, s.drive, s.bassDb, s.midDb, s.trebleDb, cab, s.levelDb);
        have_ = s;
        primed_ = true;
        return;
    }
    // One refresh for all the knobs: each setter of the class re-resolves the whole amp, a tenth of a block.
    amp_.setVoicing(kModel[s.model > 4 ? 4 : s.model], s.drive * 36.0f, 50.0f + s.bassDb / 12.0f * 50.0f,
                    50.0f + s.midDb / 12.0f * 50.0f, 50.0f + s.trebleDb / 12.0f * 50.0f, s.presence * 100.0f, cab,
                    s.levelDb);
    have_ = s;
    primed_ = true;
}

void FxAmp::set(const AmpSettings& s) { want_ = s; }

bool FxAmp::running() const { return want_.model > 0 || fade_.cur > 1e-3f; }

void FxAmp::process(float* l, float* r, int n) {
    float in;
    if (running() && process(l, r, l, r, n, in)) memcpy(r, l, sizeof(float) * (size_t)n);
}

bool FxAmp::process(const float* l, const float* r, float* ol, float* or_, int n, float& in) {
    if (n > kMost) n = kMost;
    if (want_.model <= 0) {
        fade_.tgt = 0.0f;
    } else if (primed_ && have_.model == want_.model && have_.lite == want_.lite) {
        fade_.tgt = 1.0f;
        if (!(have_ == want_)) {
            apply();
            quiet_ = 0;
        }   // the class glides only while it runs, so it wakes to finish
    } else if (fade_.cur > 0.02f) {
        fade_.tgt = 0.0f;
    } else {
        settle_ = primed_ ? kSettle : 0;
        apply();
        quiet_ = 0;
        fade_.tgt = 1.0f;
    }
    const bool all = primed_ && fade_.tgt == 1.0f && fade_.settled();
    float dry[kMost], e = 0.0f;
    float* const a = all ? ol : dry;
    for (int i = 0; i < n; ++i) {
        const float x = l[i], y = r[i];
        e += x * x + y * y;
        a[i] = 0.5f * (x + y);
    }
    in = e;
    if (e > kSilent) quiet_ = 0;
    else if (quiet_ >= rest_) {
        fade_.snap(fade_.tgt);
        if (!all)
            for (int i = 0; i < n; ++i) {
                ol[i] = l[i];
                or_[i] = r[i];
            }
        return all;
    } else quiet_ += n;
    if (primed_) {
        if (have_.lite) lite_.process(a, n);
        else amp_.process(a, n);
    }
    if (all) {
        fade_.snap(1.0f);
        return true;
    }
    for (int i = 0; i < n; ++i) {
        float f = settle_ > 0 ? (--settle_, fade_.cur) : primed_ ? fade_.next() : 0.0f;
        f *= f * (3.0f - 2.0f * f);   // flat at both ends; the switch at the bottom is 58 dB down
        ol[i] = l[i] * (1.0f - f) + a[i] * f;
        or_[i] = r[i] * (1.0f - f) + a[i] * f;
    }
    return false;
}

void FxAmp::run(bool on) {
    if (!on) song_ = ear;
    else if (song_.outE > 0.0f) {
        ear.inE = song_.inE;
        ear.outE = song_.outE;
        ear.back = true;
    }
}

void FxAmp::reset() {
    ear = song_ = Ear();
    quiet();
}

void FxAmp::quiet() {
    amp_.reset();
    lite_.reset();
    quiet_ = 0;
    fade_.snap(0.0f);
    settle_ = 0;
    primed_ = false;
}

DBOY_COLD void FxAmp::begin(const AmpSettings& s) {
    primed_ = false;
    set(s);
    apply();
    amp_.reset();
    quiet_ = 0;
    settle_ = 0;
    fade_.snap(1.0f);
}

}   // namespace fx
