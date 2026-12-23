#include "fx/FxAmp.h"
#include "core/Cold.h"

#include <math.h>
#include <string.h>

namespace fx {

using nemesis::dsp::GampEffect;

static const float kRestMs = 500.0f;     // the power amp's sag and the DC blockers have settled: what is left is small on the next note
static const float kSilent = 1e-7f;      // -140 dBFS: the amp's own gain, near 60 dB at the most, lifts anything louder toward hearing

DBOY_COLD void FxAmp::prepare(float sr) {
    lite_.prepare(sr);
    amp_.prepare(sr, 32, 1);   // every model at 1x: half the cost of 2x, and its soft clips already band-limit themselves (ADAA)
    rest_ = (int)(kRestMs * 0.001f * sr);
    quiet_ = 0;
    amp_.setMono(true);
    amp_.setMixPercent(100.0f);
    amp_.setMic(0);            // dynamic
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
    if (!running()) return;
    if (n > 64) n = 64;
    if (want_.model <= 0) {
        fade_.tgt = 0.0f;                                  // switched off: out through the dry signal
    } else if (primed_ && have_.model == want_.model && have_.lite == want_.lite) {
        fade_.tgt = 1.0f;
        if (!(have_ == want_)) { apply(); quiet_ = 0; }    // every other knob glides inside the class (only while it runs, so it wakes to finish)
    } else if (fade_.cur > 0.02f) {
        fade_.tgt = 0.0f;                                  // a new model (or LITE in or out): fade out first
    } else {
        apply();                                           // switch at the bottom, then fade in
        quiet_ = 0;
        fade_.tgt = 1.0f;
    }
    float pk = 0.0f;
    for (int i = 0; i < n; ++i) {
        const float a = fabsf(l[i]), b = fabsf(r[i]);
        if (a > pk) pk = a;
        if (b > pk) pk = b;
    }
    if (pk > kSilent) quiet_ = 0;
    else if (quiet_ >= rest_) { fade_.snap(fade_.tgt); return; }   // silence in, silence out: the buffers stay as they are, and the amp picks up where it stopped
    else quiet_ += n;
    float dl[64], dr[64];
    memcpy(dl, l, sizeof(float) * (size_t)n);
    memcpy(dr, r, sizeof(float) * (size_t)n);
    for (int i = 0; i < n; ++i) a_[0][i] = a_[1][i] = 0.5f * (l[i] + r[i]);
    if (primed_) {
        if (have_.lite) lite_.process(a_[0], n);
        else amp_.process(a_[0], a_[1], n);
    }
    for (int i = 0; i < n; ++i) {
        const float f = primed_ ? fade_.next() : 0.0f;
        l[i] = dl[i] * (1.0f - f) + a_[0][i] * f;
        r[i] = dr[i] * (1.0f - f) + a_[0][i] * f;
    }
}

void FxAmp::reset() {
    amp_.reset();
    lite_.reset();
    quiet_ = 0;
    fade_.snap(0.0f);
    primed_ = false;
}

DBOY_COLD void FxAmp::begin(const AmpSettings& s) {
    primed_ = false;
    set(s);
    apply();
    amp_.reset();   // (its knobs land)
    quiet_ = 0;
    fade_.snap(1.0f);
}

}  // namespace fx
