#include "app/Knock.h"

#if DBOY_KNOCK
namespace app {
namespace {
constexpr int kFlam = 90;       // ms: closer than this, two hits are one gesture
constexpr int kOnePulse = 300;  // what a single hit is counted in, ms
constexpr uint32_t kLongest = 8000;   // ms: a rhythm that goes on for longer is over
bool reached(uint32_t now, uint32_t at) { return (int32_t)(now - at) >= 0; }
}  // namespace

void Rhythm::add(uint32_t at, uint8_t lane, uint8_t vel, bool added) {
    if (n == kMax) {   // the oldest goes
        const uint16_t off = hit[1].at;
        for (int i = 1; i < kMax; ++i) { hit[i - 1] = hit[i]; hit[i - 1].at = (uint16_t)(hit[i - 1].at - off); }
        --n;
        at -= off;
    }
    hit[n] = {(uint16_t)(n ? at : 0), lane, vel, added};
    ++n;
}

int Rhythm::pulse() const {
    int p = 0;
    for (int i = 0; i + 1 < n; ++i) if (gap(i) >= kFlam && (!p || gap(i) < p)) p = gap(i);
    return p ? p : kOnePulse;
}

Rhythm answerTo(const Rhythm& r) {
    Rhythm a;
    if (!r.n) return a;
    const int gaps = r.n - 1, p = r.pulse();
    // which ending: from the gaps in pulses, so that a hand that plays it again, a little unevenly, is answered the same
    uint32_t say = 0;
    for (int i = 0; i < gaps; ++i) say = say * 7u + (uint32_t)((r.gap(i) + p / 2) / p);
    enum { More, Two, Between };
    int end = (int)(say % 3u);
    if (end == Between && (!gaps || r.gap(gaps - 1) < 2 * kFlam)) end = More;
    const int extra = end == Two ? 2 : 1, from = r.n + extra > Rhythm::kMax ? r.n + extra - Rhythm::kMax : 0;
    const Rhythm::Hit last = r.hit[r.n - 1];
    const uint32_t start = r.hit[from].at, at = last.at - start;
    for (int i = from; i < r.n; ++i) {   // your rhythm ...
        if (end == Between && i == r.n - 1) a.add(at - (uint32_t)r.gap(gaps - 1) / 2, r.hit[i - 1].lane, r.hit[i - 1].vel, true);
        a.add(r.hit[i].at - start, r.hit[i].lane, r.hit[i].vel);
    }
    if (end == More) a.add(at + (uint32_t)p, last.lane, last.vel, true);   // ... and an ending of its own
    if (end == Two) { const uint32_t q = (uint32_t)(p >= 2 * kFlam ? p / 2 : p); a.add(at + (uint32_t)p, last.lane, last.vel, true); a.add(at + (uint32_t)p + q, last.lane, last.vel, true); }
    return a;
}

void Knock::open(uint32_t now, const Rhythm& first) {
    first_ = far_ = first;
    yours_ = Rhythm{};
    left_ = kKnocks;
    who_ = Who::Nobody;
    open_ = true;
    play(now);
}

void Knock::hit(uint32_t now, uint8_t lane, uint8_t vel) {
    if (!open_) return;
    if (who_ != Who::You || now - yoursFrom_ > kLongest) { yours_ = Rhythm{}; yoursFrom_ = now; }
    who_ = Who::You;
    left_ = 0;
    const bool full = yours_.n == Rhythm::kMax;
    const uint32_t second = yours_.hit[1].at;
    yours_.add(now - yoursFrom_, lane, vel);
    if (full) yoursFrom_ += second;
    last_ = now;
    // its turn: once you have clearly stopped, on a pulse of yours
    uint32_t wait = 0;
    for (int i = 0; i + 1 < yours_.n; ++i) if ((uint32_t)yours_.gap(i) > wait) wait = (uint32_t)yours_.gap(i);
    wait += wait / 2;
    wait = wait < kShortestWait ? kShortestWait : wait > kLongestWait ? kLongestWait : wait;
    const uint32_t p = (uint32_t)yours_.pulse();
    far_ = answerTo(yours_);
    play(last_ + (wait + p - 1) / p * p);
}

const Rhythm::Hit* Knock::tick(uint32_t now) {
    if (!open_ || !far_.n) return nullptr;
    if (next_ < far_.n) {
        if (!reached(now, from_ + far_.hit[next_].at)) return nullptr;
        who_ = Who::Far;
        return &far_.hit[next_++];
    }
    if (who_ == Who::Far) {
        who_ = Who::Nobody;
        if (left_ && --left_) play(from_ + kAgain);
    }
    return nullptr;
}

}  // namespace app
#endif
