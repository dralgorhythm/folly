#include "fx/FxRepeat.h"
#include "core/Cold.h"

#include <math.h>

namespace fx {

namespace {
constexpr int kBpmLo = 40, kBpmHi = 240;   // lim::kBpm (app/Model.h; fx does not include app)
}  // namespace

DBOY_COLD void FxRepeat::prepare(float sampleRate) {
    sr_ = sampleRate;
    size_ = (int)(sr_ * kMaxSec) + 2 * kFade + 1;   // a whole slice plus its lead-in, never written over while it plays
    ring_.assign((size_t)size_ * 2, 0);
    cum_.assign(kBuckets, 0);
    reset();
}

void FxRepeat::reset() {
    for (auto& v : ring_) v = 0;
    for (auto& v : cum_) v = 0;
    acc_ = run_ = from_ = 0;
    forget();
    nPosted_ = 0;
    w_ = 0;
    stop_ = OFF;
    xf_ = 0;
    p_ = 0;
    len_ = 0;
}

bool FxRepeat::tripletOf(int amount) { return amount < -kDead; }

void FxRepeat::set(int amount, int bpm) {
    want_ = stopOf(amount);
    wantT_ = tripletOf(amount);
    bpm_ = bpm < kBpmLo ? kBpmLo : bpm > kBpmHi ? kBpmHi : bpm;
}

int FxRepeat::sliceFor(int stop, bool triplet) const {
    const float quarter = sr_ * 60.0f / (float)bpm_ * (triplet ? 2.0f / 3.0f : 1.0f);
    const int len = (int)(quarter / (float)(1 << (stop - QUARTER)));
    const int most = longest();
    return len > most ? most : len < 2 * kFade ? 2 * kFade : len;
}

void FxRepeat::hit(int offset) {
    if (nPosted_ < kPosted) posted_[nPosted_++] = (int16_t)offset;
}

__attribute__((optimize("O2"))) void FxRepeat::record(const float* l, const float* r, int n) {
    for (int k = 0; k < nPosted_; ++k) {
        const uint32_t t = rec_ + (uint32_t)posted_[k];
        if (!nMarks_ || t - mark_[(nMarks_ - 1) % kMarks] >= (uint32_t)kApart) mark_[nMarks_++ % kMarks] = t;
    }
    uint32_t acc = acc_;
    for (int i = (int)(-rec_ & (kEvery - 1)); i < n; i += kEvery) {
        const uint32_t t = rec_ + (uint32_t)i;
        if ((t & ((1u << kBucketBits) - 1)) == 0) cum_[(t >> kBucketBits) % kBuckets] = acc;
        const int32_t m = (store16(l[i]) + store16(r[i])) >> kSumShift;
        acc += (uint32_t)(m * m);
    }
    if (acc != acc_) {
        if (rec_ - sound_ > (uint32_t)longest()) began_ = rec_;
        sound_ = rec_;
    }
    acc_ = acc;
    for (int i = 0; i < n; ++i) {
        ring_[(size_t)w_ * 2] = store16(l[i]);
        ring_[(size_t)w_ * 2 + 1] = store16(r[i]);
        if (++w_ == size_) w_ = 0;
    }
    rec_ += (uint32_t)n;
}

float FxRepeat::level(uint32_t from, int len) const {
    const uint32_t a = from >> kBucketBits, last = (rec_ - 1) >> kBucketBits;
    uint32_t b = (from + (uint32_t)len) >> kBucketBits;
    if ((int32_t)(b - last) > 0) b = last;
    if ((int32_t)(b - a) <= 0) return 0.0f;
    return (float)(cum_[b % kBuckets] - cum_[a % kBuckets]) / (float)(b - a);
}

bool FxRepeat::ready() const {
    return rec_ - sound_ <= (uint32_t)longest() && rec_ - began_ >= (uint32_t)(sliceFor(QUARTER, false) + kFade);
}

void FxRepeat::pick(int len, bool keep) {
    const uint32_t most = (uint32_t)longest(), held = rec_ < most ? rec_ : most;   // frames there are to loop
    const int beat = sliceFor(QUARTER, false);
    const float mix = level(rec_ - ((uint32_t)beat < held ? (uint32_t)beat : held), beat), enough = mix * kUnder * kUnder;
    uint32_t best = rec_ - (uint32_t)len;
    float loud = -1.0f;
    if (keep && rec_ - from_ >= (uint32_t)len) { best = from_; loud = level(from_, len); }
    const int marks = nMarks_ < (uint32_t)kMarks ? (int)nMarks_ : kMarks;
    for (int k = 1; k <= marks && loud < enough; ++k) {
        const uint32_t m = mark_[(nMarks_ - (uint32_t)k) % kMarks], ago = rec_ - m;
        if (ago > held) break;
        if (ago < (uint32_t)len) continue;
        const float v = level(m, len);
        if (v > loud) { loud = v; best = m; }
    }
    if (loud < 0.0f) loud = level(best, len);
    from_ = best;
    len_ = len;
    g_ = at(w_ - (int)(rec_ - best));
    p_ = (int)((rec_ - best + run_) % (uint32_t)len);   // in time: what plays is what played a whole number of slices ago
    if (p_ >= len - 2 * kFade) p_ -= len;               // (too near the seam for a fade of its own: from the lead-in)
    if (p_ < -kFade) p_ = -kFade;
    const float over = mix * kOver * kOver;
    gain_ = loud <= 0.0f || mix <= 0.0f ? 1.0f : loud > over ? sqrtf(over / loud) : loud < enough ? sqrtf(enough / loud) : 1.0f;
    if (gain_ > kMostLift) gain_ = kMostLift;
}

void FxRepeat::process(float* l, float* r, int n) {
    // block rate: the knob's stop and the tempo (a seam starts a crossfade from wherever the sound is now)
    const auto seam = [&] { oldPos_ = at(g_ + p_); oldGain_ = gain_; xf_ = kFade; oldDry_ = false; };
    // turned (or chosen) before it has heard enough: the mix plays on, and the loop starts when there is something to loop
    const int want = stop_ == OFF && want_ != OFF && !ready() ? (int)OFF : want_;
    if (stop_ == OFF && want != OFF) {   // grab a slice of what just played
        run_ = 0;
        pick(sliceFor(want_, wantT_), false);
        xf_ = kFade;
        oldDry_ = true;
    } else if (stop_ != OFF && want == OFF) {   // let go: the loop out, the mix back
        seam();
    } else if (stop_ != OFF) {
        const int len = sliceFor(want_, wantT_);
        if (len != len_ && rec_ >= (uint32_t)(len + kFade)) {   // (a tempo turned down asks for more than it may hold)
            seam();
            pick(len, true);
        }
    }
    stop_ = want;
    if (stop_ == OFF) record(l, r, n);   // not looping, or letting go: the mix as it came
    nPosted_ = 0;
    if (stop_ == OFF && xf_ == 0) return;   // the mix passes untouched
    if (stop_ != OFF) run_ += (uint32_t)n;
    for (int i = 0; i < n; ++i) {
        float nl = l[i], nr = r[i];
        if (stop_ != OFF) {
            if (p_ >= len_ - kFade && xf_ == 0) {   // the wrap: the old head runs on to the slice's end while the new one leads back in
                seam();
                p_ = -kFade;
            }
            const size_t k = (size_t)at(g_ + p_) * 2;
            nl = load16(ring_[k]) * gain_;
            nr = load16(ring_[k + 1]) * gain_;
            ++p_;
        }
        if (xf_ > 0) {
            float ol = l[i], or_ = r[i];
            if (!oldDry_) {
                const size_t k = (size_t)oldPos_ * 2;
                ol = load16(ring_[k]) * oldGain_;
                or_ = load16(ring_[k + 1]) * oldGain_;
                oldPos_ = at(oldPos_ + 1);
            }
            const float x = (float)xf_ * (1.0f / (float)kFade);   // the old source's weight
            nl += (ol - nl) * x;
            nr += (or_ - nr) * x;
            --xf_;
        }
        l[i] = nl;
        r[i] = nr;
    }
}

}  // namespace fx
