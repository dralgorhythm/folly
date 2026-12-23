#include "fx/FxAmp.h"
#include "core/Cold.h"

#include <math.h>
#include <string.h>

namespace fx {

using nemesis::dsp::GampEffect;

static const float kRestMs = 500.0f;     // the power amp's sag and the DC blockers have settled: what is left is small on the next note
constexpr int kMost = 64;                 // samples in one process()
static const int kSettle = 256;          // samples a new model runs before it is heard: it starts empty in the middle of a wave, and LEAD makes a crack of that
static const float kSilent = 1e-14f;     // the energy of one sample at -140 dBFS: the amp's own gain, near 60 dB at the most, lifts anything louder toward hearing

DBOY_COLD void FxAmp::prepare(float sr) {
    lite_.prepare(sr);
    amp_.prepare(sr);   // every model at 1x: half the cost of 2x, and its soft clips already band-limit themselves (ADAA)
    rest_ = (int)(kRestMs * 0.001f * sr);
    quiet_ = 0;
    fade_.setTime(1.5f, sr);    // down to nothing in 10 ms: what the governor takes off costs a whole amp till then
    fade_.snap(0.0f);
    primed_ = false;
}

DBOY_COLD void FxAmp::apply() {
    static const int kModel[5] = {0, (int)GampEffect::Model::Clean, (int)GampEffect::Model::Crunch, (int)GampEffect::Model::Lead, (int)GampEffect::Model::Bass};
    static const int kCab[4] = {(int)GampEffect::Cabinet::Direct, (int)GampEffect::Cabinet::Single12, (int)GampEffect::Cabinet::Dual12, (int)GampEffect::Cabinet::Quad12};
    const AmpSettings& s = want_;
    if (s.model <= 0) return;
    const int cab = kCab[s.cab < 0 ? 0 : s.cab > 3 ? 3 : s.cab];
    if (s.lite) {   // the LITE chain: its knobs are a few coefficients, so it takes them all each time; a fresh start on a new voicing
        if (!primed_ || !have_.lite || s.model != have_.model) lite_.reset();
        lite_.set(s.model, s.drive, s.bassDb, s.midDb, s.trebleDb, cab, s.levelDb);
        have_ = s;
        primed_ = true;
        return;
    }
    // one refresh however many knobs moved (FIREFORK B16): each of the class's own setters re-resolves the whole amp, a tenth of a block, and a sound
    // that brings its amp moves them all at once (K9: SOUNDS scrolled over the demo ran a block to 114%). What did not move does not glide.
    amp_.setVoicing(kModel[s.model > 4 ? 4 : s.model], s.drive * 36.0f, 50.0f + s.bassDb / 12.0f * 50.0f, 50.0f + s.midDb / 12.0f * 50.0f,
                    50.0f + s.trebleDb / 12.0f * 50.0f, s.presence * 100.0f, cab, s.levelDb);
    have_ = s;
    primed_ = true;
}

void FxAmp::set(const AmpSettings& s) {
    want_ = s;
    if (liteProbe_) want_.lite = true;   // (out of the ITCM'd apply: the probe costs the ledger nothing)
}

bool FxAmp::running() const { return want_.model > 0 || fade_.cur > 1e-3f; }

void FxAmp::process(float* l, float* r, int n) {
    float in;
    if (running() && process(l, r, l, r, n, in)) memcpy(r, l, sizeof(float) * (size_t)n);
}

bool FxAmp::process(const float* l, const float* r, float* ol, float* or_, int n, float& in) {
    if (n > kMost) n = kMost;
    if (want_.model <= 0) {
        fade_.tgt = 0.0f;                                  // switched off: out through the dry signal
    } else if (primed_ && have_.model == want_.model && have_.lite == want_.lite) {
        fade_.tgt = 1.0f;
        if (!(have_ == want_)) { apply(); quiet_ = 0; }    // every other knob glides inside the class (only while it runs, so it wakes to finish)
    } else if (fade_.cur > 0.02f) {
        fade_.tgt = 0.0f;                                  // a new model (or LITE in or out): fade out first
    } else {
        settle_ = primed_ ? kSettle : 0;                   // (the first of all starts with its note)
        apply();                                           // switch at the bottom, then fade in
        quiet_ = 0;
        fade_.tgt = 1.0f;
    }
    const bool all = primed_ && fade_.tgt == 1.0f && fade_.settled();   // all in, as it nearly always is: nothing of the dry signal is wanted after this pass
    float dry[kMost], e = 0.0f;
    float* const a = all ? ol : dry;
    for (int i = 0; i < n; ++i) {
        const float x = l[i], y = r[i];
        e += x * x + y * y;
        a[i] = 0.5f * (x + y);
    }
    in = e;
    if (e > kSilent) quiet_ = 0;
    else if (quiet_ >= rest_) {   // silence in, silence out: the amp picks up where it stopped
        fade_.snap(fade_.tgt);
        if (!all) for (int i = 0; i < n; ++i) { ol[i] = l[i]; or_[i] = r[i]; }
        return all;
    }
    else quiet_ += n;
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
        f *= f * (3.0f - 2.0f * f);   // flat at both ends: no corner where it starts, and the switch at the bottom is 58 dB down
        ol[i] = l[i] * (1.0f - f) + a[i] * f;
        or_[i] = r[i] * (1.0f - f) + a[i] * f;
    }
    return false;
}

void FxAmp::reset() {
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
    amp_.reset();   // (its knobs land)
    quiet_ = 0;
    settle_ = 0;
    fade_.snap(1.0f);
}

}  // namespace fx
