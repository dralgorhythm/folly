#include "fx/lane/LaneStrip.h"
#include "core/Cold.h"

#include <string.h>

#include "fx/FxTone.h"
#include "lean/LeanDsp.h"

namespace fx {
namespace lane {

static constexpr float kMostDb = 12.0f;      // LOW, MID and HIGH either way
static constexpr float kMostTilt = 6.0f;     // and TILT: LOW as far down as HIGH goes up
static constexpr float kCutOct = 5.6438562f, kMostCut = 1000.0f;   // LOW CUT's whole way: from 20 Hz to here
static constexpr float kUnderDb = 18.0f, kKneeDb = 8.0f;
static constexpr float kSlope = 0.7f;        // at the top of COMP: 3.3:1
static constexpr float kAttackMs = 3.0f, kReleaseMs = 110.0f, kPeakMs = 12.0f, kGlideMs = 20.0f;
static constexpr float kStartDb = 1.0f;       // over the sound itself, at most, once a hit is heard
static constexpr float kLifted = 1.2f;       // the gain from which a stretch is looked at before it is played
static constexpr float kTopMs = 4000.0f, kLearnMs = 700.0f;   // of sound: a silent lane forgets nothing
static constexpr float kDbToOct = 0.16609640f, kOctToDb = 6.0205999f;
static constexpr float kThere = 1e-4f;       // this near a knob's place is there
static constexpr float kRestDb = 1e-3f;      // this near no reduction is none

DBOY_COLD void LaneStrip::Law::prepare(float rate) {
    sr = rate;
    const auto by = [&](float ms) { return 1.0f - expf(-(float)kStretch / (ms * 0.001f * sr)); };
    glide = by(kGlideMs);
    attack = by(kAttackMs);
    release = by(kReleaseMs);
    fall = 1.0f - by(kPeakMs);
    forget = 1.0f - by(kTopMs);
    learn = by(kLearnMs);
    turn = LowCut::perSample(sr);
}

void LaneStrip::set(const int16_t v[kKnobs]) {
    if (!memcmp(v, seen_, sizeof seen_)) return;
    memcpy(seen_, v, sizeof seen_);
    aim();
}

DBOY_COLD void LaneStrip::corners(const Law& w, int lowHz, int highHz) {
    if (lowHz != lowHz_) toKl_ = lpCoef((float)(lowHz_ = (int16_t)lowHz), w.sr);
    if (highHz != highHz_) toKh_ = lpCoef((float)(highHz_ = (int16_t)highHz), w.sr);
    if (!on_) { kl_ = toKl_; kh_ = toKh_; }   // (at rest nothing is heard of them)
}

void LaneStrip::move(const float by[kKnobs]) {
    if (!memcmp(by, moved_, sizeof moved_)) return;
    memcpy(moved_, by, sizeof moved_);
    aim();
}

DBOY_COLD void LaneStrip::aim() {
    for (int k = LOW; k <= HIGH; ++k) {
        const float lean = k == LOW ? -tilt_ : k == HIGH ? tilt_ : 0.0f, db = flat_ ? 0.0f : lean::fclamp(0.1f * (float)seen_[k] + kMostDb * moved_[k], -kMostDb, kMostDb) + lean;
        tgt_[k] = db == 0.0f ? 1.0f : lean::fastExp2(FxTone::partDb(db) * kDbToOct);
    }
    tgt_[COMP] = lean::fclamp(0.001f * (float)seen_[COMP] + moved_[COMP], 0.0f, 1.0f);
    for (int k = 0; k < kKnobs; ++k) on_ = on_ || tgt_[k] != cur_[k];
}

DBOY_COLD void LaneStrip::reshape(const Law& w) {
    const float hz = (float)shape_[LOW_CUT], up = turned_[LOW_CUT];
    cut_.set(flat_ ? 0.0f : up == 0.0f ? hz : lean::fclamp(hz * lean::fastExp2(kCutOct * up), LowCut::kOffHz, kMostCut), w.sr);
    toWide_ = flat_ ? 1.0f : lean::fclamp(0.01f * (float)shape_[WIDTH] + turned_[WIDTH], 0.0f, 2.0f);   // count-ok: twice as wide
    const float tilt = lean::fclamp(0.1f * (float)shape_[TILT] + kMostTilt * turned_[TILT], -kMostTilt, kMostTilt);
    if (tilt != tilt_) { tilt_ = tilt; aim(); }
}

bool LaneStrip::neutral() const {
    for (int k = LOW; k <= HIGH; ++k) if (cur_[k] != 1.0f || tgt_[k] != 1.0f) return false;
    return cur_[COMP] == 0.0f && tgt_[COMP] == 0.0f && down_ == 0.0f && gain_ == 1.0f;
}

DBOY_COLD void LaneStrip::wake() {
    for (int k = 0; k < kKnobs; ++k) cur_[k] = tgt_[k];
    kl_ = toKl_;
    kh_ = toKh_;
    p_[0] = p_[1] = q_[0] = q_[1] = peak_ = env_ = 0.0f;
    down_ = -cur_[COMP] * given_;   // held by what is given back: a hit starts as it was played, and a soft one comes up from there
    gain_ = 1.0f;
    on_ = !neutral();
    cut_.rest();
    wide_ = toWide_;
}

// The gain a stretch on, from the peak of the last one. Nothing of COMP left: 1, and no sums
float LaneStrip::hear(const Law& w, float peak) {
    if (cur_[COMP] == 0.0f && down_ == 0.0f) { env_ = 0.0f; return 1.0f; }
    env_ = fmaxf(peak, env_ * w.fall);
    top_ = fmaxf(env_, top_ * w.forget);
    const float amount = cur_[COMP], share = env_ / (top_ + 1e-9f);
    const float in = kOctToDb * lean::fastLog2(share + 1e-9f) + kUnderDb + 0.5f * kKneeDb;
    const float held = in <= 0.0f ? 0.0f : in < kKneeDb ? kSlope * in * in * (0.5f / kKneeDb) : kSlope * (in - 0.5f * kKneeDb), want = -amount * held;
    down_ = fminf(down_, fmaxf(want, kStartDb - amount * given_));   // a loud start: most of what lifted the hush before it goes at once
    down_ += (want < down_ ? w.attack : w.release) * (want - down_);
    if (down_ > -kRestDb && amount == 0.0f) down_ = 0.0f;
    if (amount > 0.01f) given_ += w.learn * share * share * (lean::fclamp(fmaxf(held, -down_ / amount), 0.0f, kSlope * kUnderDb) - given_);   // (the loud parts are what is heard)
    return lean::fastExp2((down_ + amount * given_) * kDbToOct);
}

// As FxTone::process, x = high (x - q) + mid (q - p) + low p, with COMP's gain in the three
void LaneStrip::tone(const Law& w, float* l, float* r, int n) {
    float p = p_[0], q = q_[0], p2 = p_[1], q2 = q_[1];
    for (int left = n; left > 0;) {
        const int run = left < kStretch ? left : kStretch;
        left -= run;
        float at[3], to[3];   // count-ok: parts()
        const float from[kKnobs] = {cur_[LOW], cur_[MID], cur_[HIGH]};
        for (int k = 0; k < kKnobs; ++k)
            if (cur_[k] != tgt_[k]) { cur_[k] += w.glide * (tgt_[k] - cur_[k]); if (fabsf(tgt_[k] - cur_[k]) < kThere) cur_[k] = tgt_[k]; }
        if (kl_ != toKl_) kl_ = FxTone::nearer(kl_, toKl_, w.glide);
        if (kh_ != toKh_) kh_ = FxTone::nearer(kh_, toKh_, w.glide);
        const float kl = kl_, kh = kh_;
        float was = gain_, soon = peak_;
        if (was > kLifted) for (int i = 0; i < run; ++i) soon = fmaxf(soon, fmaxf(fabsf(l[i]), fabsf(r[i])));   // a hush is lifted: a hit is met as it starts, not a stretch late
        const float next = hear(w, soon);
        if (soon > peak_ && next < was) {   // a hit over a hush: what comes out rises as the hit does, in a line from the old gain to the new, so at once under a hard one
            const float over = was / next, line = (soon - over * peak_) / (soon - peak_), from0 = (over - line) * peak_;
            float top = peak_ + 1e-20f;
            for (int i = 0; i < run; ++i) {
                top = fmaxf(top, fmaxf(fabsf(l[i]), fabsf(r[i])));
                const float g = line + from0 / top;
                l[i] *= g;
                r[i] *= g;
            }
            p *= over; q *= over; p2 *= over; q2 *= over;   // (what the tone holds was heard at the old gain)
            was = next;
        }
        parts(was, at, from);
        parts(next, to, cur_);
        const float each = run == kStretch ? 1.0f / (float)kStretch : 1.0f / (float)run;
        float h = at[0], m = at[1], v = at[2], peak = 0.0f;
        const float dh = (to[0] - h) * each, dm = (to[1] - m) * each, dv = (to[2] - v) * each;
        for (int i = 0; i < run; ++i) {
            const float x = l[i], y = r[i];
            h += dh;
            m += dm;
            v += dv;
            p += kl * (x - p);
            q += kh * (x - q);
            p2 += kl * (y - p2);
            q2 += kh * (y - q2);
            const float a = h * x + m * q + v * p, b = h * y + m * q2 + v * p2;
            peak = fmaxf(peak, fmaxf(fabsf(a), fabsf(b)));
            l[i] = a;
            r[i] = b;
        }
        l += run;
        r += run;
        peak_ = peak / (0.5f * (was + next));   // (as it was before COMP)
        gain_ = next;
    }
    const auto rest = [](float s) { return fabsf(s) < 1e-15f ? 0.0f : s; };   // (a tail lands on nothing; what is no number is dropped at the fader)
    p_[0] = rest(p); q_[0] = rest(q); p_[1] = rest(p2); q_[1] = rest(q2);
    on_ = !neutral();
}

// WIDTH: what left and right do not share, more of it or less. A lane that is the same on both has none, and stays as it is
__attribute__((noinline)) void LaneStrip::spread(const Law& w, float* l, float* r, int n) {
    const float by = 2.0f * fminf((float)n * w.turn, 1.0f), was = wide_;   // (its whole way in one glide)
    wide_ = toWide_ > was ? fminf(was + by, toWide_) : fmaxf(was - by, toWide_);
    float k = 0.5f * (was - 1.0f);
    const float step = 0.5f * (wide_ - was) / (float)n;
    for (int i = 0; i < n; ++i) {
        k += step;
        const float s = k * (l[i] - r[i]);
        l[i] += s;
        r[i] -= s;
    }
}

void LaneStrip::process(const Law& w, float* l, float* r, int n) {
    if (cut_.running()) cut_.both(l, r, n, w.turn);
    if (on_) tone(w, l, r, n);
    if (wide_ != 1.0f || toWide_ != 1.0f) spread(w, l, r, n);
}

}  // namespace lane
}  // namespace fx
