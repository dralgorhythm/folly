#include "fx/lane/LaneStrip.h"
#include "core/Cold.h"

#include <string.h>

#include "fx/FxTone.h"
#include "lean/LeanDsp.h"

namespace fx {
namespace lane {

static constexpr float kMostDb = 12.0f;      // LOW, MID and HIGH either way
static constexpr float kUnderDb = 18.0f, kKneeDb = 8.0f;
static constexpr float kSlope = 0.7f;        // at the top of COMP: 3.3:1
static constexpr float kAttackMs = 3.0f, kReleaseMs = 110.0f, kPeakMs = 12.0f, kGlideMs = 20.0f;
static constexpr float kTopMs = 4000.0f, kLearnMs = 700.0f;   // of sound: a silent lane forgets nothing
static constexpr float kDbToOct = 0.16609640f, kOctToDb = 6.0205999f;
static constexpr float kThere = 1e-4f;       // this near a knob's place is there
static constexpr float kRestDb = 1e-3f;      // this near no reduction is none

DBOY_COLD void LaneStrip::Law::prepare(float sr) {
    const auto by = [&](float ms) { return 1.0f - expf(-(float)kStretch / (ms * 0.001f * sr)); };
    kl = lpCoef(FxTone::kLowHz, sr);
    kh = lpCoef(FxTone::kHighHz, sr);
    glide = by(kGlideMs);
    attack = by(kAttackMs);
    release = by(kReleaseMs);
    fall = 1.0f - by(kPeakMs);
    forget = 1.0f - by(kTopMs);
    learn = by(kLearnMs);
}

void LaneStrip::set(const int16_t v[kKnobs]) {
    if (!memcmp(v, seen_, sizeof seen_)) return;
    memcpy(seen_, v, sizeof seen_);
    aim();
}

void LaneStrip::move(const float by[kKnobs]) {
    if (!memcmp(by, moved_, sizeof moved_)) return;
    memcpy(moved_, by, sizeof moved_);
    aim();
}

DBOY_COLD void LaneStrip::aim() {
    for (int k = LOW; k <= HIGH; ++k) {
        const float db = lean::fclamp(0.1f * (float)seen_[k] + kMostDb * moved_[k], -kMostDb, kMostDb);
        tgt_[k] = db == 0.0f ? 1.0f : lean::fastExp2(FxTone::partDb(db) * kDbToOct);
    }
    tgt_[COMP] = lean::fclamp(0.001f * (float)seen_[COMP] + moved_[COMP], 0.0f, 1.0f);
    for (int k = 0; k < kKnobs; ++k) on_ = on_ || tgt_[k] != cur_[k];
}

bool LaneStrip::neutral() const {
    for (int k = LOW; k <= HIGH; ++k) if (cur_[k] != 1.0f || tgt_[k] != 1.0f) return false;
    return cur_[COMP] == 0.0f && tgt_[COMP] == 0.0f && down_ == 0.0f && gain_ == 1.0f;
}

DBOY_COLD void LaneStrip::wake() {
    for (int k = 0; k < kKnobs; ++k) cur_[k] = tgt_[k];
    p_[0] = p_[1] = q_[0] = q_[1] = peak_ = env_ = down_ = 0.0f;
    gain_ = lean::fastExp2(cur_[COMP] * given_ * kDbToOct);
    if (cur_[COMP] == 0.0f) gain_ = 1.0f;
    on_ = !neutral();
}

// The gain a stretch on, from the peak of the last one. Nothing of COMP left: 1, and no sums
float LaneStrip::hear(const Law& w, float peak) {
    if (cur_[COMP] == 0.0f && down_ == 0.0f) { env_ = 0.0f; return 1.0f; }
    env_ = fmaxf(peak, env_ * w.fall);
    top_ = fmaxf(env_, top_ * w.forget);
    const float amount = cur_[COMP], share = env_ / (top_ + 1e-9f);
    const float in = kOctToDb * lean::fastLog2(share + 1e-9f) + kUnderDb + 0.5f * kKneeDb;
    const float held = in <= 0.0f ? 0.0f : in < kKneeDb ? kSlope * in * in * (0.5f / kKneeDb) : kSlope * (in - 0.5f * kKneeDb), want = -amount * held;
    down_ += (want < down_ ? w.attack : w.release) * (want - down_);
    if (down_ > -kRestDb && amount == 0.0f) down_ = 0.0f;
    if (amount > 0.01f) given_ += w.learn * share * share * (lean::fclamp(-down_ / amount, 0.0f, kSlope * kUnderDb) - given_);   // (the loud parts are what is heard)
    return lean::fastExp2((down_ + amount * given_) * kDbToOct);
}

// As FxTone::process, x = high (x - q) + mid (q - p) + low p, with COMP's gain in the three
void LaneStrip::process(const Law& w, float* l, float* r, int n) {
    if (!on_) return;
    const float kl = w.kl, kh = w.kh;
    float p = p_[0], q = q_[0], p2 = p_[1], q2 = q_[1];
    for (int left = n; left > 0;) {
        const int run = left < kStretch ? left : kStretch;
        left -= run;
        float at[3], to[3];   // count-ok: parts()
        parts(gain_, at);
        for (int k = 0; k < kKnobs; ++k)
            if (cur_[k] != tgt_[k]) { cur_[k] += w.glide * (tgt_[k] - cur_[k]); if (fabsf(tgt_[k] - cur_[k]) < kThere) cur_[k] = tgt_[k]; }
        const float was = gain_, next = hear(w, peak_);
        parts(next, to);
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

}  // namespace lane
}  // namespace fx
