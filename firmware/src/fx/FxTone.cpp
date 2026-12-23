#include "fx/FxTone.h"

namespace fx {

void FxTone::prepare(float sr) {
    kl_ = lpCoef(kLowHz, sr);
    kh_ = lpCoef(kHighHz, sr);
    for (Ramp* g : {&low_, &mid_, &high_}) { g->setTime(kGlideMs, sr, 1e-4f); g->snap(1.0f); }
    for (float& v : at_) v = 0.0f;
    reset();
}

// A part's level for a knob at `db`. The parts overlap, so what a neighbour still carries fills a cut up again: a cut goes deeper than it says, 20 dB
// for 12, and is heard as deep as it says.
static float levelOf(float db) { return db == 0.0f ? 1.0f : dbToLin(db < 0.0f ? db * (1.0f - db * (1.0f / 18.0f)) : db); }

void FxTone::set(float lowDb, float midDb, float highDb) {
    const float db[kKnobs] = {lowDb, midDb, highDb};
    Ramp* const g[kKnobs] = {&low_, &mid_, &high_};
    for (int k = 0; k < kKnobs; ++k) if (db[k] != at_[k]) { at_[k] = db[k]; g[k]->set(levelOf(db[k])); }
}

// x = high (x - q) + mid (q - p) + low p, with p under the low corner and q under the high one
void FxTone::process(float* l, float* r, int n) {
    if (!running()) return;
    low_.advance(n);
    mid_.advance(n);
    high_.advance(n);
    float h = high_.from, m = mid_.from - high_.from, w = low_.from - mid_.from;
    const float dh = high_.step, dm = mid_.step - high_.step, dw = low_.step - mid_.step, kl = kl_, kh = kh_;
    float p = p_[0], q = q_[0], p2 = p_[1], q2 = q_[1];
    for (int i = 0; i < n; ++i) {
        const float x = l[i], y = r[i];
        h += dh;
        m += dm;
        w += dw;
        p += kl * (x - p);
        q += kh * (x - q);
        p2 += kl * (y - p2);
        q2 += kh * (y - q2);
        l[i] = h * x + m * q + w * p;
        r[i] = h * y + m * q2 + w * p2;
    }
    const auto rest = [](float v) { return fabsf(v) < 1e-15f ? 0.0f : v; };   // (a tail lands on nothing)
    p_[0] = rest(p); q_[0] = rest(q); p_[1] = rest(p2); q_[1] = rest(q2);
}

void FxTone::reset() {
    for (int s = 0; s < kSides; ++s) p_[s] = q_[s] = 0.0f;
    for (Ramp* g : {&low_, &mid_, &high_}) g->snap(g->tgt);
}

}  // namespace fx
