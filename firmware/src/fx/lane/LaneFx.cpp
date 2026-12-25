#include "fx/lane/LaneFx.h"

#include <string.h>

#include "core/Cold.h"
#include "fx/FxAmp.h"
#include "lean/LeanDsp.h"

#ifdef __FAST_MATH__
#error "an effect that breaks shows it by returning what is not a number, and fast math compiles that away"
#endif

namespace fx {
namespace lane {

extern const EffectDesc kDelay, kRoom, kChorus, kCrush, kAmp, kPhaser, kStutter, kResonator, kBadLine, kIce, kLamp, kSinger, kCrease;

// Not switched on yet (#1612, docs/board_checks/lamp.md, singer.md, crease.md)
#ifndef DBOY_LAMP
#define DBOY_LAMP 0
#endif
#ifndef DBOY_SINGER
#define DBOY_SINGER 0
#endif
#ifndef DBOY_CREASE
#define DBOY_CREASE 0
#endif

// The registry: append a row, in the order the choosing face lists them.
static const EffectDesc* const kEffects[] = {&kDelay, &kRoom, &kChorus, &kCrush, &kAmp, &kPhaser, &kStutter, &kResonator, &kBadLine, &kIce,
#if DBOY_LAMP
    &kLamp,
#endif
#if DBOY_SINGER
    &kSinger,
#endif
#if DBOY_CREASE
    &kCrease,
#endif
};
int count() { return (int)(sizeof(kEffects) / sizeof(kEffects[0])); }
const EffectDesc* at(int i) { return kEffects[i]; }
const EffectDesc* find(UnitId id) {
    for (const EffectDesc* d : kEffects) if (d->id == id) return d;
    return nullptr;
}
void defaults(const EffectDesc& d, int16_t* v) {
    for (int i = 0; i < cap::kFxValues; ++i) v[i] = i < d.nParams ? d.params[i].def : 0;
}
DBOY_COLD Units unitsOf(const Settings& s, uint8_t opened) {
    Units u;
    for (int k = 0; k < cap::kLaneFx; ++k) {
        const EffectDesc* d = s.rec[k].v[WET] > 0 || ((opened >> k) & 1u) ? find(s.rec[k].effect) : nullptr;
        u.full[k] = d ? d->cost(s.rec[k].v) : 0.0f;
        u.lite[k] = d && d->liteCost ? d->liteCost(s.rec[k].v) : u.full[k];
        if (d && d->usesAmp) u.last |= (uint8_t)(1u << k);
    }
    return u;
}
DBOY_COLD float expo(int permille, float lo, float hi) { return lo * lean::fastExp2((float)permille * 0.001f * lean::fastLog2(hi / lo)); }
DBOY_COLD float corner(float hz, float sr) { return hz >= sr * 0.45f ? 1.0f : 1.0f - lean::fastExp2(-9.0647203f * hz / sr); }

namespace {
constexpr int kMost = 64;                 // samples in one process()
constexpr uint32_t kClearBytes = 2048;    // of one line a block: a whole one takes 64 blocks (46 ms)
constexpr float kWetMs = 6.0f, kLand = 1e-3f;
constexpr float kSilentIn = 1e-6f, kSilentOut = 1e-5f, kRunaway = 16.0f;
constexpr float kMostOut = 2.0f;           // an effect that comes out louder than this is turned down to it: resonances and echoes in a row would multiply, and the mix's limiter duck the song for one lane
constexpr float kFall = 1.0f / (0.3f * 44100.0f);
constexpr int kFadeIn = 128;              // samples: short, or a WET opened on a hit loses the hit's attack
constexpr float kDrySec = 0.5f;           // at WET 0 for this long an effect stops and its line is cleared: a hand that comes back sooner finds the echoes still there

float peakOf(const float* l, const float* r, int n) {
    float p = 0.0f;
    for (int i = 0; i < n; ++i) p = fmaxf(p, fmaxf(fabsf(l[i]), fabsf(r[i])));
    return p;
}
}  // namespace

DBOY_COLD float LaneChain::level(int record, int k) const {
    const Unit* const u = slot_[record].u;   // (once, as in sweep())
    const EffectDesc* const d = u ? u->d : nullptr;
    const float at = d && d->level && !slot_[record].asleep ? d->level(u->state, k) : 0.0f;
    return at >= 0.0f ? fminf(at, 1.0f) : 0.0f;
}

DBOY_COLD float LaneChain::sweep(int record) const {
    const Unit* const u = slot_[record].u;   // (once: the interrupt may give it back meanwhile, and the units themselves stay where they are)
    const EffectDesc* const d = u ? u->d : nullptr;
    const float at = d && d->sweep ? d->sweep(u->state) : 0.5f;
    return at >= 0.0f && at <= 1.0f ? at : 0.5f;
}

DBOY_COLD LaneChain::Gains LaneChain::gains(Mix m, float w) {
    if (w <= 0.0f) return {1.0f, 0.0f};
    if (w >= 1.0f) return {0.0f, 1.0f};
    if (m == Mix::Blend) return {1.0f - w, w};
    return {lean::fastSinCycles(0.25f - 0.25f * w), lean::fastSinCycles(0.25f * w)};
}

DBOY_COLD void LaneFxPool::init(float sr, uint32_t* lines, int n) {
    sr_ = sr;
    lines_ = lines ? (n < cap::kLaneFxRunning ? n : cap::kLaneFxRunning) : 0;
    if (lines_) memset(lines, 0, (size_t)lines_ * cap::kFxLineBytes);
    for (int i = 0; i < lines_; ++i) { units_[i] = Unit(); units_[i].line = lines + (size_t)i * (cap::kFxLineBytes / sizeof(uint32_t)); }
}

// The cleanest line first: an effect that finds an old one waits until it is cleared.
DBOY_COLD Unit* LaneFxPool::take(const EffectDesc* d) {
    int amp = 0;
    if (d->usesAmp) {
        while (amp < nAmps_ && holder_[amp] != kFreeAmp) ++amp;
        if (amp == nAmps_) return nullptr;
    }
    Unit* best = nullptr;
    for (int i = 0; i < lines_; ++i) {
        Unit& u = units_[i];
        if (!u.d && (!best || u.dirty - u.clean < best->dirty - best->clean)) best = &u;
    }
    if (best) {
        best->d = d;
        best->ready = false;
        if (d->usesAmp) { best->amp = &amps_[amp]; holder_[amp] = kLentAmp; }
    }
    return best;
}

DBOY_COLD void LaneFxPool::give(Unit* u) {
    if (u->amp) {   // (back as it came: whoever has it next must not hear this lane in it)
        u->amp->reset();
        holder_[u->amp - amps_] = kFreeAmp;
        u->amp = nullptr;
    }
    u->d = nullptr;
    u->ready = false;
}

DBOY_COLD void LaneFxPool::step() {
    Unit* pick = nullptr;
    for (int i = 0; i < lines_; ++i) {
        Unit& u = units_[i];
        if (u.dirty && !u.ready && (!pick || (u.d && !pick->d))) pick = &u;   // one that is waited for goes first
    }
    clearing_ = pick != nullptr;
    if (!pick) return;
    const uint32_t left = pick->dirty - pick->clean, n = left < kClearBytes ? left : kClearBytes;
    memset((unsigned char*)pick->line + pick->clean, 0, n);
    pick->clean += n;
    if (pick->clean == pick->dirty) pick->dirty = pick->clean = 0;
}

DBOY_COLD void LaneFxPool::wipe() {
    for (int i = 0; i < lines_; ++i) {
        Unit& u = units_[i];
        if (u.ready || !u.dirty) continue;
        memset((unsigned char*)u.line + u.clean, 0, u.dirty - u.clean);
        u.dirty = u.clean = 0;
    }
    clearing_ = false;
}

int LaneFxPool::inUse() const {
    int n = 0;
    for (int i = 0; i < lines_; ++i) n += units_[i].d != nullptr;
    return n;
}

DBOY_COLD void LaneChain::init(LaneFxPool* pool) {
    pool_ = pool;
    for (Slot& s : slot_) {
        if (s.u) pool_->give(s.u);
        s = Slot();
        s.wet.setTime(kWetMs, pool->sampleRate(), kLand);
        s.wet.snap(0.0f);
    }
}

DBOY_COLD void LaneChain::set(const Settings& want, const Song& song) {
    for (int k = 0; k < cap::kLaneFx; ++k) {
        if (!(song == song_) || memcmp(&want.rec[k], &want_.rec[k], sizeof(Record)) != 0) slot_[k].stale = true;
        if (want.rec[k].effect != want_.rec[k].effect) d_[k] = find(want.rec[k].effect);
    }
    want_ = want;
    song_ = song;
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

DBOY_COLD void LaneChain::handOver(int k) {
    Slot& s = slot_[k];
    s.stale = false;
    const EffectDesc& d = *s.u->d;
    int16_t v[cap::kFxValues] = {};
    const auto held = [&](int i, float x) { v[i] = (int16_t)lean::fclamp(x, d.params[i].lo, d.params[i].hi); };
    for (int i = 0; i < d.nParams; ++i) held(i, want_.rec[k].v[i]);
    for (int p = 0; p < cap::kFxPoints; ++p)
        if (d.points[p].value != kNoValue) held(d.points[p].value, (float)v[d.points[p].value] + s.offset[1 + p] * (float)d.points[p].by);
    d.set(s.u->state, v, song_);
    if (d.lite) d.lite(s.u->state, (lite_ >> k) & 1u);
}

// Before a block: which effect each record has a unit for, and where its WET is going.
void LaneChain::settle() {
    const bool reorder = memcmp(order_, want_.places(), sizeof(order_)) != 0;
    bool still = true;
    for (int k = 0; k < cap::kLaneFx; ++k) {
        Slot& s = slot_[k];
        const float to = wetTarget(k);
        if (s.u && s.u->d != d_[k] && (s.wet.cur == 0.0f || !s.u->ready)) { pool_->give(s.u); s.u = nullptr; s.asleep = true; }   // another effect, and this one has faded out
        if (!s.u && d_[k]) {
            s.u = pool_->take(d_[k]);   // (kLaneFxRunning says why there is one; if not, the lane plays on without it, and asks again)
            s.wet.snap(0.0f);
        }
        if (!s.u) continue;
        if (!s.u->ready) {
            if (s.u->clean < s.u->dirty && s.u->clean < s.u->d->lineBytes) continue;
            memset(s.u->state, 0, sizeof(s.u->state));
            s.u->d->start(s.u->state, s.u->amp ? (void*)s.u->amp : s.u->line, pool_->sampleRate());
            s.u->ready = true;
            s.stale = s.asleep = true;
            s.fadeIn = 0;
            s.loud = 0.0f;
            s.held = 1.0f;
            s.quiet = 0;
        }
        const bool mine = s.u->d == d_[k];
        if (s.stale && mine) handOver(k);
        s.wet.set(reorder || !mine ? 0.0f : to);
        still = still && s.wet.cur == 0.0f;
    }
    if (reorder && still) memcpy(order_, want_.places(), sizeof(order_));
}

bool LaneChain::idle() const {
    for (int k = 0; k < cap::kLaneFx; ++k) {
        const Slot& s = slot_[k];
        if (wetTarget(k) > 0.0f) return false;
        if (s.u && (s.u->d != d_[k] || (s.u->ready && !s.asleep))) return false;   // (at WET 0 and asleep it keeps its unit, and nothing runs)
    }
    return memcmp(order_, want_.places(), sizeof(order_)) == 0;
}

bool LaneChain::ringing() const {
    for (const Slot& s : slot_) if (s.u && !s.asleep) return true;
    return false;
}

float LaneChain::fullCost() const {
    float c = 0.0f;
    for (int k = 0; k < cap::kLaneFx; ++k) if (d_[k]) c += d_[k]->cost(want_.rec[k].v);
    return c;
}

float LaneChain::cost() const {
    float c = 0.0f;
    for (int k = 0; k < cap::kLaneFx; ++k) if (slot_[k].u && !slot_[k].asleep && slot_[k].u->d == d_[k]) c += d_[k]->cost(want_.rec[k].v);
    return c;
}

float LaneChain::asleepCost() const {
    float c = 0.0f;
    for (int k = 0; k < cap::kLaneFx; ++k) if (d_[k] && wetTarget(k) > 0.0f && (!slot_[k].u || slot_[k].asleep)) c += d_[k]->cost(want_.rec[k].v);
    return c;
}

void LaneChain::process(float* l, float* r, int n, bool sounding, bool before) {
    settle();
    bool in = sounding;   // in: what the next effect is handed holds something
    bool known = !sounding, some = false;   // is there sound in the buffers: looked at only when an answer hangs on it
    const auto fed = [&] { if (!known) { some = peakOf(l, r, n) > kSilentIn; known = true; } return some; };
    for (const uint8_t k : order_) {
        Slot& s = slot_[k];
        const bool heard = still_ ? before : s.heard;
        s.heard = in;
        if (!s.u || !s.u->ready) continue;
        const bool off = s.wet.cur == 0.0f && s.wet.tgt == 0.0f;
        if (off && ((shed_ >> k) & 1u)) { rest(s); continue; }   // the governor's
        if (s.asleep) {
            if (off) continue;
            if (!fed()) { s.wet.snap(s.wet.tgt); continue; }   // nothing goes through it: nothing to glide
            s.asleep = false;
            s.quiet = 0;
            if (!heard) s.wet.snap(s.wet.tgt);   // (the sound starts here: a WET that comes up under it would let its start through dry)
            s.fadeIn = heard && s.wet.cur == 0.0f ? kFadeIn : 0;   // WET opens under a sound: what the effect hears of it comes up, or the edge would echo as a click. One that slept with its WET up slept in silence: there is no edge
        }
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
        if (d.lineBytes) { s.u->dirty = s.u->dirty > d.lineBytes ? s.u->dirty : d.lineBytes; s.u->clean = 0; }
        if (d.place) d.place(s.u->state, pool_->place);
        const float pk = d.process(s.u->state, s.u->line, il, ir, wl, wr, n);
        if (!(pk < kRunaway)) {   // not a number, or running away: the lane goes on without it, and it starts again on a clean line
            pool_->give(s.u);
            s.u = nullptr;
            s.asleep = true;
            continue;
        }
        s.quiet = off || (pk < kSilentOut && !fed()) ? s.quiet + n : 0;
        s.loud = fmaxf(pk, s.loud * (1.0f - (float)n * kFall));
        const float held0 = s.held;
        s.held = s.loud > kMostOut ? kMostOut / s.loud : 1.0f;
        if (!off) {
            s.wet.advance(n);
            if (s.wet.cur != s.gainsAt || d.mix != s.gainsFor) { s.gains = gains(d.mix, s.wet.cur); s.gainsAt = s.wet.cur; s.gainsFor = d.mix; }
            const Gains b = s.gains;
            if (d.turn && (b.dry > 0.0f || s.wet.from != s.wet.cur)) d.turn(s.u->state, l, r, n, s.wet.cur);
            float gd = b.dry, gw = b.wet * s.held;
            const bool still = s.wet.from == s.wet.cur && held0 == s.held;   // WET stands still, as it nearly always does
            if (still && gd == 0.0f && gw == 1.0f) {   // ... and all the way up
                memcpy(l, wl, sizeof(float) * (size_t)n);
                memcpy(r, wr, sizeof(float) * (size_t)n);
            } else if (still) {
                for (int i = 0; i < n; ++i) {
                    l[i] = gd * l[i] + gw * wl[i];
                    r[i] = gd * r[i] + gw * wr[i];
                }
            } else {
                const Gains a = gains(d.mix, s.wet.from);
                const float inv = 1.0f / (float)n, dd = (b.dry - a.dry) * inv, dw = (gw - a.wet * held0) * inv;
                gd = a.dry;
                gw = a.wet * held0;
                for (int i = 0; i < n; ++i) {
                    gd += dd;
                    gw += dw;
                    l[i] = gd * l[i] + gw * wl[i];
                    r[i] = gd * r[i] + gw * wr[i];
                }
            }
            known = false;
            in = pk > kSilentOut || (in && b.dry > 0.0f);
        }
        if ((float)s.quiet > pool_->sampleRate() * (off ? kDrySec : d.tailSec)) {
            s.quiet = 0;
            if (off) rest(s);   // (its line may hold sound from now: it must not come back with it)
            else s.asleep = true;
        }
    }
    still_ = !ringing();
}

DBOY_COLD void LaneChain::clear() {
    for (Slot& s : slot_) {
        if (s.u) pool_->give(s.u);
        s.u = nullptr;
        s.asleep = true;
        s.heard = false;
        s.wet.snap(0.0f);
    }
    still_ = true;
}

}  // namespace lane
}  // namespace fx
