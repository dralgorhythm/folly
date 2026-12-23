#include "fx/lane/LaneFx.h"

#include <string.h>

#include "core/Cold.h"
#include "lean/LeanDsp.h"

namespace fx {
namespace lane {

extern const EffectDesc kDelay, kRoom, kChorus, kCrush;

// The registry: append a row, in the order the choosing face lists them.
static const EffectDesc* const kEffects[] = {&kDelay, &kRoom, &kChorus, &kCrush};
int count() { return (int)(sizeof(kEffects) / sizeof(kEffects[0])); }
const EffectDesc* at(int i) { return kEffects[i]; }
const EffectDesc* find(UnitId id) {
    for (const EffectDesc* d : kEffects) if (d->id == id) return d;
    return nullptr;
}
void defaults(const EffectDesc& d, int16_t* v) {
    for (int i = 0; i < cap::kFxValues; ++i) v[i] = i < d.nParams ? d.params[i].def : 0;
}
float expo(int permille, float lo, float hi) { return lo * lean::fastExp2((float)permille * 0.001f * lean::fastLog2(hi / lo)); }
float corner(float hz, float sr) { return hz >= sr * 0.45f ? 1.0f : 1.0f - lean::fastExp2(-9.0647203f * hz / sr); }

namespace {
constexpr int kMost = 64;                 // samples in one process()
constexpr uint32_t kClearBytes = 2048;    // of one line a block: a whole one takes 64 blocks (46 ms)
constexpr float kWetMs = 6.0f, kLand = 1e-3f;
constexpr float kSilentIn = 1e-6f, kSilentOut = 1e-5f, kRunaway = 16.0f;
constexpr int kFadeIn = 512;              // samples
constexpr float kDrySec = 2.0f;           // at WET 0 for this long an effect gives its unit back: a hand that comes back sooner finds the echoes still there

struct Gains { float dry, wet; };
Gains gains(Mix m, float w) {
    if (w <= 0.0f) return {1.0f, 0.0f};
    if (w >= 1.0f) return {0.0f, 1.0f};
    if (m == Mix::Blend) return {1.0f - w, w};
    return {lean::fastSinCycles(0.25f - 0.25f * w), lean::fastSinCycles(0.25f * w)};
}
float peakOf(const float* l, const float* r, int n) {
    float p = 0.0f;
    for (int i = 0; i < n; ++i) p = fmaxf(p, fmaxf(fabsf(l[i]), fabsf(r[i])));
    return p;
}
}  // namespace

void LaneFxPool::init(float sr, int lines) {
    sr_ = sr;
    if (units_) return;
    lines_ = lines;
    units_ = new Unit[lines_];
    for (int i = 0; i < lines_; ++i) units_[i].line = new uint32_t[cap::kFxLineBytes / sizeof(uint32_t)]();
}
LaneFxPool::~LaneFxPool() {
    for (int i = 0; i < lines_; ++i) delete[] static_cast<uint32_t*>(units_[i].line);
    delete[] units_;
}

// The cleanest line first: an effect that finds an old one waits until it is cleared.
Unit* LaneFxPool::take(const EffectDesc* d) {
    Unit* best = nullptr;
    for (int i = 0; i < lines_; ++i) {
        Unit& u = units_[i];
        if (!u.d && (!best || u.dirty < best->dirty)) best = &u;
    }
    if (best) { best->d = d; best->ready = false; }
    return best;
}

void LaneFxPool::step() {
    Unit* pick = nullptr;
    for (int i = 0; i < lines_; ++i) {
        Unit& u = units_[i];
        if (u.dirty && !u.ready && (!pick || (u.d && !pick->d))) pick = &u;   // one that is waited for goes first
    }
    if (!pick) return;
    const uint32_t n = pick->dirty < kClearBytes ? pick->dirty : kClearBytes;
    pick->dirty -= n;
    memset((unsigned char*)pick->line + pick->dirty, 0, n);
}

int LaneFxPool::inUse() const {
    int n = 0;
    for (int i = 0; i < lines_; ++i) n += units_[i].d != nullptr;
    return n;
}

void LaneChain::init(LaneFxPool* pool) {
    pool_ = pool;
    for (Slot& s : slot_) {
        if (s.u) pool_->give(s.u);
        s = Slot();
        s.wet.setTime(kWetMs, pool->sampleRate(), kLand);
        s.wet.snap(0.0f);
    }
}

DBOY_COLD void LaneChain::set(const Settings& want, float bpm) {
    for (int k = 0; k < cap::kLaneFx; ++k) {
        if (bpm != bpm_ || memcmp(&want.rec[k], &want_.rec[k], sizeof(Record)) != 0) slot_[k].stale = true;
        if (want.rec[k].effect != want_.rec[k].effect) d_[k] = find(want.rec[k].effect);
    }
    want_ = want;
    bpm_ = bpm;
}

void LaneChain::move(int record, int k, float offset) {
    Slot& s = slot_[record];
    if (s.offset[k] == offset) return;
    s.offset[k] = offset;
    s.stale = true;
}

float LaneChain::wetTarget(int k) const {
    if (!d_[k] || ((shed_ >> k) & 1u)) return 0.0f;
    return lean::fclamp((float)want_.rec[k].v[WET] * 0.001f + slot_[k].offset[0], 0.0f, 1.0f);
}

void LaneChain::handOver(int k) {
    Slot& s = slot_[k];
    s.stale = false;
    const EffectDesc& d = *s.u->d;
    int16_t v[cap::kFxValues] = {};
    const auto held = [&](int i, float x) { v[i] = (int16_t)lean::fclamp(x, d.params[i].lo, d.params[i].hi); };
    for (int i = 0; i < d.nParams; ++i) held(i, want_.rec[k].v[i]);
    for (int p = 0; p < cap::kFxPoints; ++p)
        if (d.points[p].value != kNoValue) held(d.points[p].value, (float)v[d.points[p].value] + s.offset[1 + p] * (float)d.points[p].by);
    d.set(s.u->state, v, bpm_);
}

// Before a block: which effect each record has a unit for, and where its WET is going.
void LaneChain::settle() {
    const bool reorder = memcmp(order_, want_.order, sizeof(order_)) != 0;
    bool still = true;
    for (int k = 0; k < cap::kLaneFx; ++k) {
        Slot& s = slot_[k];
        const float to = wetTarget(k);
        if (s.u && s.u->d != d_[k] && (s.wet.cur == 0.0f || !s.u->ready)) { pool_->give(s.u); s.u = nullptr; }   // another effect, and this one has faded out
        if (!s.u && d_[k] && to > 0.0f) {
            s.u = pool_->take(d_[k]);   // (none free: the lane plays on without it, and asks again)
            s.wet.snap(0.0f);
        }
        if (!s.u) continue;
        if (!s.u->ready) {
            if (s.u->dirty) continue;
            memset(s.u->state, 0, sizeof(s.u->state));
            s.u->d->start(s.u->state, s.u->line, pool_->sampleRate());
            s.u->ready = true;
            s.stale = s.asleep = s.late = true;
            s.fadeIn = 0;
            s.quiet = 0;
        }
        const bool mine = s.u->d == d_[k];
        if (s.stale && mine) handOver(k);
        s.wet.set(reorder || !mine ? 0.0f : to);
        still = still && s.wet.cur == 0.0f;
    }
    if (reorder && still) memcpy(order_, want_.order, sizeof(order_));
}

bool LaneChain::idle() const {
    for (int k = 0; k < cap::kLaneFx; ++k) if (slot_[k].u || wetTarget(k) > 0.0f) return false;
    return memcmp(order_, want_.order, sizeof(order_)) == 0;
}

bool LaneChain::ringing() const {
    for (const Slot& s : slot_) if (s.u && !s.asleep) return true;
    return false;
}

float LaneChain::cost() const {
    float c = 0.0f;
    for (int k = 0; k < cap::kLaneFx; ++k) if (slot_[k].u && !slot_[k].asleep && slot_[k].u->d == d_[k]) c += d_[k]->cost(want_.rec[k].v);
    return c;
}

void LaneChain::process(float* l, float* r, int n, bool sounding) {
    settle();
    bool known = !sounding, some = false;   // is there sound in the buffers: looked at only when an answer hangs on it
    const auto fed = [&] { if (!known) { some = peakOf(l, r, n) > kSilentIn; known = true; } return some; };
    for (const uint8_t k : order_) {
        Slot& s = slot_[k];
        if (!s.u || !s.u->ready) continue;
        if (((shed_ >> k) & 1u) && s.wet.cur == 0.0f) continue;   // the governor's: its line stays as it is
        if (s.asleep) {
            if (!fed()) { s.late = false; s.wet.snap(s.wet.tgt); continue; }   // nothing goes through it: nothing to glide
            s.asleep = false;
            s.quiet = 0;
            if (s.late) s.fadeIn = kFadeIn;   // it starts under a sound: what it hears of it comes up, or the edge would echo as a click
        }
        s.late = false;
        const EffectDesc& d = *s.u->d;
        float wl[kMost], wr[kMost];
        const float *il = l, *ir = r;
        if (s.fadeIn > 0) {
            constexpr float k = 1.0f / (float)kFadeIn;
            for (int i = 0; i < n; ++i) {
                const float g = (float)(kFadeIn - s.fadeIn) * k;
                wl[i] = l[i] * g;
                wr[i] = r[i] * g;
                if (s.fadeIn > 0) --s.fadeIn;
            }
            il = wl;
            ir = wr;
        }
        s.u->dirty = d.lineBytes;
        const float pk = d.process(s.u->state, s.u->line, il, ir, wl, wr, n);
        if (!(pk < kRunaway)) {   // not a number, or running away: the lane goes on without it, and it starts again on a clean line
            pool_->give(s.u);
            s.u = nullptr;
            continue;
        }
        const bool off = s.wet.cur == 0.0f && s.wet.tgt == 0.0f;
        s.quiet = off || (pk < kSilentOut && !fed()) ? s.quiet + n : 0;
        if (!off) {
            s.wet.advance(n);
            const Gains a = gains(d.mix, s.wet.from), b = gains(d.mix, s.wet.cur);
            const float inv = 1.0f / (float)n, dd = (b.dry - a.dry) * inv, dw = (b.wet - a.wet) * inv;
            float gd = a.dry, gw = a.wet;
            for (int i = 0; i < n; ++i) {
                gd += dd;
                gw += dw;
                l[i] = gd * l[i] + gw * wl[i];
                r[i] = gd * r[i] + gw * wr[i];
            }
            known = false;
        }
        if ((float)s.quiet > pool_->sampleRate() * (off ? kDrySec : d.tailSec)) {
            s.quiet = 0;
            if (off) { pool_->give(s.u); s.u = nullptr; }
            else s.asleep = true;
        }
    }
}

void LaneChain::clear() {
    for (Slot& s : slot_) {
        if (s.u) pool_->give(s.u);
        s.u = nullptr;
        s.wet.snap(0.0f);
    }
}

}  // namespace lane
}  // namespace fx
