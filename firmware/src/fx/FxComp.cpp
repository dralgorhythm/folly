#include "fx/FxComp.h"

#include "lean/LeanDsp.h"
#include "core/Cold.h"

namespace fx {

static constexpr float kPeakMs = 5.0f;    // the detector's fall: long enough to ride over a bass note's cycles, short beside a hit
static constexpr float kKneeDb = 7.5f;
static constexpr float kRestDb = 1e-6f;   // this near no reduction is none
static constexpr float kHpfOff = 20.0f;
static constexpr float kSilent = 1e-12f;
static constexpr float kGlideMs = 10.0f;
static constexpr float kSongDb = -12.5f;  // what the detector reads of a whole song (measured on the Starters: -12 to -14)

DBOY_COLD void FxComp::prepare(float sr) {
    sr_ = sr;
    fall_ = expf(-1.0f / (kPeakMs * 0.001f * sr));
    th_ = 1e9f;
    ra_ = at_ = re_ = hp_ = 0.0f;
    for (Ramp* g : {&on_, &makeup_, &mix_}) g->setTime(kGlideMs, sr);
    makeup_.snap(1.0f);
    mix_.snap(1.0f);
    reset();
}

void FxComp::set(bool active, float threshDb, float ratio, float attackMs, float releaseMs, float makeupDb, float mix01, float scHpfHz, float mostDb) {
    const auto stepOf = [&](float ms) { return 1.0f - expf(-(float)kStep / (ms * 0.001f * sr_)); };
    th_ = threshDb;
    most_ = mostDb;
    if (ratio != ra_) { ra_ = ratio; slope_ = 1.0f - 1.0f / ratio; }
    if (attackMs != at_) { at_ = attackMs; attack_ = stepOf(attackMs); }
    if (releaseMs != re_) { re_ = releaseMs; release_ = stepOf(releaseMs); }
    if (scHpfHz != hp_) {   // second order, no peak; at the knob's foot there is none, and the detector hears everything
        hp_ = scHpfHz;
        const bool off = scHpfHz <= kHpfOff;
        const float g = off ? 0.0f : tanf(3.1415927f * scHpfHz / sr_), d = 1.0f / (1.0f + 1.4142136f * g + g * g);
        b0_ = d;
        b1_ = off ? 0.0f : -2.0f * d;
        b2_ = off ? 0.0f : d;
        a1_ = off ? 0.0f : 2.0f * (g * g - 1.0f) * d;
        a2_ = off ? 0.0f : (1.0f - 1.4142136f * g + g * g) * d;
    }
    on_.set(active ? 1.0f : 0.0f);
    makeup_.set(dbToLin(makeupDb - fmaxf(0.0f, slope_ * (kSongDb - threshDb) - mostDb)));   // MAKEUP gives way by what MOST leaves in, so MOST isn't a volume knob
    mix_.set(mix01);
}

float FxComp::next(float peak) {
    const float over = 6.0205999f * lean::fastLog2(peak + 1e-9f) - th_;
    float want = 0.0f;
    if (over > 0.5f * kKneeDb) want = -slope_ * over;
    else if (over > -0.5f * kKneeDb) want = -slope_ * (over + 0.5f * kKneeDb) * (over + 0.5f * kKneeDb) * (0.5f / kKneeDb);
    want = fmaxf(want, -most_);
    down_ += (want < down_ ? attack_ : release_) * (want - down_);
    if (down_ > -kRestDb) down_ = 0.0f;
    gain_ = lean::fastExp2(down_ * 0.16609640f);
    const float m = mix_.advance(kStep) * on_.advance(kStep);
    return 1.0f - m + gain_ * makeup_.advance(kStep) * m;
}

void FxComp::process(float* l, float* r, int n) {
    if (!running()) return;
    const float b0 = b0_, b1 = b1_, b2 = b2_, a1 = a1_, a2 = a2_, fall = fall_;
    float z0 = z_[0][0], z1 = z_[0][1], y0 = z_[1][0], y1 = z_[1][1], env = env_, now = now_, step = step_;
    int left = left_;
    for (int i = 0; i < n; ++i) {
        const float x = l[i], y = r[i];
        const float hx = b0 * x + z0, hy = b0 * y + y0;
        z0 = z1 + b1 * x - a1 * hx;
        z1 = b2 * x - a2 * hx;
        y0 = y1 + b1 * y - a1 * hy;
        y1 = b2 * y - a2 * hy;
        const float a = fmaxf(fabsf(hx), fabsf(hy));
        env = a > env ? a : a + fall * (env - a);
        if (left == 0) {
            if (env < kSilent) env = z0 = z1 = y0 = y1 = 0.0f;   // (a tail lands on nothing, rather than creep through numbers too small to be quick)
            const float to = next(env);
            step = (to - now) * (1.0f / (float)kStep);
            left = kStep;
        }
        --left;
        now += step;
        l[i] = x * now;
        r[i] = y * now;
    }
    z_[0][0] = z0; z_[0][1] = z1; z_[1][0] = y0; z_[1][1] = y1;
    env_ = env;
    now_ = now;
    step_ = step;
    left_ = left;
}

void FxComp::reset() {
    for (auto& z : z_) z[0] = z[1] = 0.0f;
    env_ = down_ = step_ = 0.0f;
    gain_ = now_ = 1.0f;
    left_ = 0;
    on_.snap(0.0f);
}

}  // namespace fx
