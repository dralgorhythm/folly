#include "core/capacity/Voices.h"
#include "audio/Sampler.h"

#include "lean/LeanDsp.h"

#include <math.h>

#include "app/Looper.h"
#include "core/Cold.h"
#include "core/Scaled.h"
#include "engines/EngineDsp.h"

namespace audio {

using namespace app;

static inline float u01(int v) { return (float)v / 127.0f; }
// Rough log2 and 2^x: these run in the audio interrupt, per sample
static inline float fastLog2(float x) {
    union {
        float f;
        uint32_t i;
    } u = {x};
    const int e = (int)((u.i >> 23) & 255) - 127;
    u.i = (u.i & 0x007FFFFFu) | 0x3F800000u;
    const float m = u.f;
    return (float)e + (-1.7417939f + (2.8212026f + (-1.4699568f + (0.44717955f - 0.056570851f * m) * m) * m) * m);
}
static inline float fastExp2(float x) {
    const float fl = floorf(x), f = x - fl;
    union {
        uint32_t i;
        float f;
    } u;
    u.i = (uint32_t)((int)fl + 127) << 23;
    return u.f * (1.0f + f * (0.69606564f + f * (0.22449433f + f * 0.079440236f)));
}

static inline float softClip(float x) {   // tanh-like: x (27 + x^2) / (27 + 9 x^2), held at +-1
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

// sin(x pi / 2) for x in 0..1, near enough for a gain. A square root would turn a corner at a fade's ends
static inline float quarterSine(float x) {
    const float z = x * x;
    return x * (1.5707963f + z * (-0.6459641f + z * (0.0796926f - z * 0.0046f)));
}

enum : uint8_t { kGrit = 1, kFine = 2, kMove = 4 };   // the converter or clip; read twice a sample; MOD/GRIT moving it
// Above this many frames a sample a hit is read twice and low-passed, or it folds back as false tones (heard from 5
// semitones up). Under it, a 48 kHz sample at its own pitch included, little folds and only over 16 kHz.
constexpr double kFineFrom = 1.2;
static uint8_t kindOf(const SampleHit& h, float levels, bool moving) {
    return (uint8_t)((levels > 0.0f || h.srHz > 0.0f || h.clip > 0.0f ? kGrit : 0) | (h.step > kFineFrom ? kFine : 0) |
                     (moving ? kMove : 0));
}

// The loop as it plays. What fades in comes from before the point the end goes back to, so the lap stays end - start
// (from LOOP IN, if any). With too little sample before START for the fade, the turn moves in and the lap is that much
// shorter.
static void settleLoop(SampleHit& h) {
    const double once = h.loopIn * (h.end - h.start), span = h.end - h.start - once;
    if (h.loopPct > 0.0) h.loopFade = h.loopPct * span;
    if (h.loopFade > span * 0.5) h.loopFade = span * 0.5;
    if (h.reverse) {
        const double top = (double)h.length - 1.0 - h.loopFade, at = h.end - once;
        h.loopTurn = at < top ? at : top;
        h.loopLen = h.loopTurn - h.start;
    } else {
        const double at = h.start + once;
        h.loopTurn = at > h.loopFade ? at : h.loopFade;
        h.loopLen = h.end - h.loopTurn;
    }
}

float fileGain(const SampleItem& it) { return it.level ? exp2f(it.level * (0.5f / 6.0206f)) : 1.0f; }

bool makeHit(const sounds::Pages* smp, const Lock* locks, int nLocks, int semis, float vel, const SampleLib& lib,
             double sr, SampleHit& h, int key) {
    // the lane's pages, and a copy of each page a p-lock changes
    const int16_t* pg[kLanePages];
    for (int g = 0; g < kLanePages; ++g) pg[g] = smp[g];
    int16_t locked[kLanePages][kParamsPerPage];
    for (int i = 0; i < nLocks; ++i) {
        const int li = lanePageIndex(lockPage(locks[i].key));
        if (li < 0) continue;
        if (pg[li] != locked[li]) {
            for (int k = 0; k < kParamsPerPage; ++k) locked[li][k] = smp[li][k];
            pg[li] = locked[li];
        }
        locked[li][lockParam(locks[i].key)] = locks[i].value;
    }
    const int16_t* sm = pg[0];
    const int16_t* fl = pg[1];
    const int16_t* am = pg[2];
    const int16_t* gr = pg[4];
    const int16_t* md = pg[3];
    if (lib.count <= 0) return false;
    const SampleItem& picked = lib.items[sm[0] < 0 ? 0 : sm[0] >= lib.count ? lib.count - 1 : sm[0]];
    // a sample just picked is read from the card in pieces: the lane keeps the one it had until then
    const int other = picked.standIn;
    const SampleItem& it = !picked.data && other > 0 && other <= lib.count ? lib.items[other - 1] : picked;
    if (it.length < 2 || !it.data) return false;
    h.smp = &it;
    if (key >= 0) semis += lib.keyShift((int)(&it - lib.items), key);
    h.data = it.data;
    h.length = it.length;
    const int mode = sm[3] < 0 ? 0 : sm[3] > 2 ? 2 : sm[3];
    const int16_t* lp = pg[lanePageIndex(PG_LOOP)];
    LoopRegion region;
    loopRegion(sm, mode == 2 ? lp : nullptr, it.length, it.rate, region);
    h.start = region.start;
    h.end = region.end;
    h.loopIn = region.in;
    h.loopFade = region.fade;
    h.loopCurve = (uint8_t)(lp[LP_CURVE] < 0 ? 0 : lp[LP_CURVE] > CURVE_MATCH ? (int)CURVE_MATCH : lp[LP_CURVE]);
    h.wantS = sm[1];
    h.wantE = sm[2];
    h.wantIn = loopInKey(sm, lp);
    h.loopPct = mode == 2 && lp[LP_UNIT] == LOOP_PCT ? lp[LP_XFADE] / 127.0 * 0.5 : 0.0;
    h.autoLoop = (uint8_t)(mode == 2 ? lp[LP_AUTO] : 0);
    h.search = (uint8_t)lp[LP_SEARCH];
    h.fadeKey = loopFadeKey(lp);
    // FINE in float: a pitch within 1e-7 keeps double libm out of the link
    h.step = semitones(sm[4] + semis) * (sm[5] == 0 ? 1.0 : (double)exp2f(sm[5] / 1200.0f)) * it.rate / sr;
    h.mode = (uint8_t)(sm[3] < 0 ? 0 : sm[3] > 2 ? 2 : sm[3]);
    h.reverse = sm[6] == 1;
    // decay and release are time constants (time / 3)
    h.attack = (float)(envMs(am[0]) / 1000.0);
    h.decayTau = (float)(envMs(am[1]) / 1000.0 / 3.0 + 0.001);
    h.sustain = u01(am[2]);
    h.releaseTau = (float)(envMs(am[3]) / 1000.0 / 3.0 + 0.005);
    // VEL SENS bends the engines' velocity curve
    const float vs = u01(am[4]), v = vel / 127.0f;
    h.level =
        engines::dsp::velGain(vel) * (1.0f - vs * 0.6f + v * vs * 0.6f) * u01(sm[7]) * u01(am[5]) * 0.9f * fileGain(it);
    h.pan = (am[6] - 64) / 64.0f;
    if (h.pan < -1) h.pan = -1;
    if (h.pan > 1) h.pan = 1;
    h.choke = (uint8_t)am[7];
    h.model = (uint8_t)(fl[0] < 0 ? 0 : fl[0] > 2 ? 2 : fl[0]);
    const float cut = (float)cutHz(fl[1]);
    h.cutoff = cut < 40 ? 40 : cut > 18000 ? 18000 : cut;
    const float peak = h.cutoff * (1.0f + (u01(fl[4]) + u01(md[5])) * 6.0f);
    h.wheelAmt = u01(md[6]) * 0.5f;
    h.peak = peak > 18000 ? 18000 : peak;
    h.q = 0.5f + u01(fl[2]) * 14.0f;
    h.drive = u01(fl[3]);
    h.hpf = fl[5] > 0 ? (float)cutHz(fl[5]) / 8.0f : 0.0f;
    h.bits = gr[0] < 1 ? 1 : gr[0];
    h.srHz = gr[2] < 127 ? (1.0f + u01(gr[2]) * 43.1f) * 1000.0f : 0.0f;
    h.gritMix = u01(gr[7]);
    h.compand = u01(gr[1]);
    h.drift = u01(gr[3]) * h.gritMix;
    h.loopErr = u01(gr[4]) * h.gritMix;
    h.wow = u01(gr[5]) * h.gritMix;
    h.clip = u01(gr[6]);
    settleLoop(h);
    return true;
}

bool applySlice(SampleHit& h, const sounds::Pages* smp, const SliceMap& m, int slice, int how, int bpm, int laneIndex,
                int from) {
    if (slice < 0 || slice >= m.count || m.frames != h.length || !h.smp || h.length < 2) return false;
    const Slice& s = m.s[slice];
    double end = slice + 1 < m.count ? m.s[slice + 1].start : m.frames - 1;
    if (end > h.length - 1) end = h.length - 1;
    if (s.start >= end) return false;
    h.step *= semitones(s.pitch);
    h.level *= s.level / 127.0f;
    h.reverse = h.reverse != ((s.flags & SLICE_REVERSE) != 0);
    if (how & HIT_FLIPPED) h.reverse = !h.reverse;
    if (sounds::smp(smp, PG_SLC, SLC_MODE) == SLICE_SYNC) h.mode = 0;   // the next slice ends it, not a gate
    h.sliceTail = h.mode == 2 ? 0.0 : 0.006 * h.smp->rate;   // a slice that loops never reaches its end
    h.start = h.reverse ? (s.start > h.sliceTail ? s.start - h.sliceTail : 0.0) : s.start;
    h.end = h.reverse ? end : (end + h.sliceTail < h.length - 1 ? end + h.sliceTail : h.length - 1);
    if (from) {   // part-way in: what is left from there. One that goes against its loop is as far from its other end
        constexpr float kEdge = 0.002f;
        const double at = (double)m.frames * from / kLoopParts;
        (h.reverse ? h.end : h.start) = h.reverse == ((how & HIT_LOOP_BACK) != 0) ? at : s.start + end - at;
        if (h.attack < kEdge) h.attack = kEdge;   // no zero crossing there
    }
    h.cutLane = (uint8_t)(laneIndex + 1);
    // the whole loop lasts its beats, like a record
    if (sounds::smp(smp, PG_SLC, SLC_FIT) == FIT_PITCH && h.smp->rate && bpm > 0) {
        const int b = sounds::smp(smp, PG_SLC, SLC_BEATS);
        h.step *= ((double)m.frames / h.smp->rate) /
            (kSliceBeats[b < 0                        ? 0
                             : b >= kSliceBeatChoices ? kSliceBeatChoices - 1
                                                      : b] *
             60.0 / bpm);
    }
    settleLoop(h);
    return true;
}

bool applyLoopFit(SampleHit& h, const Project& pj, int sample) {
    if (!h.autoLoop || h.mode != 2) return false;
    const LoopFit* f = findLoopFit(pj, sample, h.wantS, h.wantE, h.autoLoop, h.search, h.fadeKey, h.wantIn);
    if (!f || f->frames != h.length || f->end <= f->start || f->end >= h.length) return false;
    const double from = h.start, to = h.end;
    h.start = h.wantIn > 0 ? fmin(from, f->start) : f->start;   // the end that is played once stays where its knob says
    h.end = h.wantIn < 0 ? fmax(to, f->end) : f->end;
    h.loopIn = 1.0 - ((double)f->end - f->start) / (h.end - h.start);
    h.loopCorr = f->corr / 100.0f;
    settleLoop(h);
    return true;
}

void joinLoop(SampleHit& h, double sr) {
    constexpr double kJoinSecs = 0.005;
    const double join = kJoinSecs * sr * h.step;   // as heard, whatever its pitch
    if (h.mode != 2 || h.loopFade >= join) return;
    h.loopPct = 0.0;
    h.loopFade = join;
    settleLoop(h);
}

DBOY_COLD void SamplerPool::init(int voices) {
    n_ = voices < 1 ? 1 : (voices > cap::kSamplerVoices ? cap::kSamplerVoices : voices);
    for (int i = 0; i < cap::kSamplerVoices; ++i) {
        v_[i] = Voice();
        own_[i] = Owner();
    }
    peak_ = 0;
    steals_ = 0;
    fades_.clear();
}

int SamplerPool::inUse() const {
    int k = 0;
    for (int i = 0; i < n_; ++i) k += own_[i].s != nullptr;
    return k;
}

int SamplerPool::index(const Voice* v) const {
    const int i = (int)(v - v_);
    return i >= 0 && i < n_ ? i : -1;
}

SamplerPool::Voice* SamplerPool::acquire(Sampler* s, int slot) {
    for (int i = 0; i < n_; ++i)
        if (!own_[i].s) {
            own_[i].s = s;
            own_[i].slot = (int8_t)slot;
            const int u = inUse();
            if (u > peak_) peak_ = u;
            return &v_[i];
        }
    return nullptr;
}

void SamplerPool::give(Voice* v, Sampler* s, int slot) {
    const int i = index(v);
    if (i >= 0) {
        own_[i].s = s;
        own_[i].slot = (int8_t)slot;
    }
}

void SamplerPool::release(Voice* v) {
    const int i = index(v);
    if (i >= 0) own_[i] = Owner();
}

SamplerPool::Voice* SamplerPool::victim(const Sampler* asking, int& ownSlot) {
    int pick = -1;
    for (int i = 0; i < n_; ++i) {
        if (!own_[i].s) continue;
        const Voice &v = v_[i], *b = pick >= 0 ? &v_[pick] : nullptr;
        const bool fading = v.stage == 4;
        if (!b) {
            pick = i;
            continue;
        }
        const bool bFading = b->stage == 4;
        // each sampler counts age for itself: it orders the asking one's own hits best
        if (fading != bFading ? fading : (fading ? v.env < b->env : v.age < b->age)) pick = i;
    }
    if (pick < 0) return nullptr;
    ++steals_;
    ownSlot = own_[pick].s == asking ? own_[pick].slot : -1;
    if (ownSlot < 0) {   // the other sampler's hit ends through a short fade
        Sampler* o = own_[pick].s;
        fadeOut(o, v_[pick]);
        o->v_[own_[pick].slot] = nullptr;
        --o->held_;
    }
    return &v_[pick];
}

DBOY_COLD void Sampler::init(double sampleRate, SamplerPool* pool) {
    sr_ = sampleRate;
    k_ = Consts();
    k_.oneShotK = 1.0f - expf(-(1.0f / (float)sr_) / 0.005f);
    if (!pool) {
        pool = new SamplerPool();
        pool->init(kVoices);
    }
    pool_ = pool;
    for (Voice*& v : v_) v = nullptr;
    held_ = 0;
}

void Sampler::drop(int slot) {
    Voice* v = v_[slot];
    if (!v) return;
    v->on = false;
    v_[slot] = nullptr;
    --held_;
    pool_->release(v);
}

bool Sampler::busy() const { return active() > 0 || pool_->fades_.playing(this) > 0; }

void Sampler::fade(Voice& v, float seconds) {
    if (!v.on) return;
    v.stage = 4;
    const float n = seconds * (float)sr_;
    v.fadeStep = v.env / (n > 1 ? n : 1);
}

void Sampler::cut(int cutLane) {
    for (Voice* v : v_)
        if (v && v->stage != 4 && v->h.cutLane == cutLane) fade(*v, 0.004f);
}

void Sampler::stopAll() {
    for (Voice* v : v_)
        if (v) fade(*v, 0.006f);
}

void Sampler::turnOld(float by) {
    for (Voice* v : v_)
        if (v && v->age < ageWas_[1]) {
            v->gl *= by;
            v->gr *= by;
        }
}

void Sampler::stopReading(const int16_t* lo, const int16_t* hi) {
    for (Voice* v : v_)
        if (v && v->h.data < hi && v->h.data + v->h.length > lo) fade(*v, 0.006f);
}

void Sampler::trim(int most, float seconds) {
    for (;;) {
        int sounding = 0;
        Voice* oldest = nullptr;
        for (Voice* v : v_)
            if (v && v->stage != 4) {
                ++sounding;
                if (!oldest || v->age < oldest->age) oldest = v;
            }
        if (sounding <= most || !oldest) return;
        fade(*oldest, seconds);
    }
}

DBOY_COLD int32_t Sampler::start(const SampleHit& h, int maxVoices, int offset) {
    if (maxVoices < 1) maxVoices = 1;
    if (maxVoices > kVoices) maxVoices = kVoices;
    if (h.choke > 0)
        for (Voice* v : v_)
            if (v && v->stage != 4 && v->h.choke == h.choke) fade(*v, 0.006f);
    if (h.cutLane > 0)   // the slice before it ends where this one starts; one starting at the same moment is a chord
        for (Voice* v : v_)
            if (v && v->stage != 4 && v->h.cutLane == h.cutLane && v->startIn < offset && v->cutIn < 0) {
                v->cutIn = offset;
                v->cutSecs = h.attack < 0.002f ? 0.002f : h.attack > 0.02f ? 0.02f : h.attack;
            }
    // out of voices: the oldest fades out and keeps its slot for those 6 ms
    trim(maxVoices - 1, 0.006f);
    int slot = -1;
    for (int i = 0; i < kVoices && slot < 0; ++i)
        if (!v_[i]) slot = i;
    if (slot >= 0) {   // from the pool, or the one the pool gives up
        Voice* got = pool_->acquire(this, slot);
        if (!got) {
            int own = -1;
            got = pool_->victim(this, own);
            if (!got) return -1;
            if (own >= 0) slot = own;
            else pool_->give(got, this, slot);
        }
        held_ += !v_[slot];
        v_[slot] = got;
    } else {   // all busy: take the quietest fading one
        for (int i = 0; i < kVoices; ++i)
            if (v_[i]->stage == 4 && (slot < 0 || v_[i]->env < v_[slot]->env)) slot = i;
        if (slot < 0) slot = 0;
    }
    Voice& v = *v_[slot];
    static_cast<Run&>(v) = Run();
    v.h = h;
    v.on = true;
    v.gen = gen_++;
    v.age = age_++;
    v.startIn = offset < 0 ? 0 : offset;
    v.pos = h.reverse ? h.end : h.start;
    // the constants, once per hit: libm's are kept from the lane's last hit while their inputs hold
    const float sr = (float)sr_, dt = 1.0f / sr;
    // equal-power pan (the Web Audio StereoPanner law)
    if (h.pan != k_.pan) {
        k_.pan = h.pan;
        const float th = (h.pan + 1.0f) * 0.785398163f;
        k_.gl = cosf(th);
        k_.gr = sinf(th);
    }
    v.gl = k_.gl;
    v.gr = k_.gr;
    if (h.hpf != k_.hpf) {
        k_.hpf = h.hpf;
        k_.hpA = h.hpf > 0 ? expf(-6.2831853f * h.hpf / sr) : 0.0f;
    }
    v.hpA = k_.hpA;
    v.attackStep = h.attack > 0.0005f ? dt / h.attack : 1.0f;
    if (h.decayTau != k_.decayTau) {
        k_.decayTau = h.decayTau;
        k_.decayK = 1.0f - expf(-dt / h.decayTau);
    }
    v.decayK = k_.decayK;
    if (h.releaseTau != k_.releaseTau) {
        k_.releaseTau = h.releaseTau;
        k_.releaseK = 1.0f - expf(-dt / h.releaseTau);
    }
    v.releaseK = k_.releaseK;
    v.oneShotK = k_.oneShotK;
    if (h.bits != k_.bits) {
        k_.bits = h.bits;
        k_.levels = h.bits >= 16 ? 0.0f : powf(2.0f, h.bits - 1.0f);
    }
    v.levels = k_.levels;
    v.moving = h.drift > 0.0f || h.wow > 0.0f;   // the wheel moves it only while away from 0: renderVoice
    v.kind = kindOf(h, v.levels, v.moving);
    v.sweepOct = h.peak > h.cutoff ? fastLog2(h.peak / h.cutoff) : 0.0f;
    v.mu = 255.0f * h.compand;
    v.lmuInv = v.mu > 0.0f ? 1.0f / fastLog2(1.0f + v.mu) : 0.0f;
    v.holdInc = h.srHz > 0 ? h.srHz / sr : 1.0f;
    // the one-shot's 12 ms tail, at most half its region
    const double tail0 = 0.012 * sr_ * h.step, region = h.end - h.start;
    v.tail = tail0 < region * 0.5 ? tail0 : region * 0.5;
    v.cutShort = h.mode != 2 && !h.cutLane && (h.reverse ? h.start > 0.0 : h.end < (double)h.length - 1.0);
    return (int32_t)(((v.gen & 0xFFFFFu) << 3) | (uint32_t)slot);
}

void Sampler::release(int32_t handle, int offset) {
    if (handle < 0) return;
    Voice* p = v_[handle & 7];
    if (!p) return;
    Voice& v = *p;
    if (!v.on || ((v.gen & 0xFFFFFu) != ((uint32_t)handle >> 3))) return;   // a later hit has the slot
    if (v.h.mode == 0) return;
    v.releaseIn = offset < 0 ? 0 : offset;
}

void Sampler::updateFilter(Voice& v) {
    // exponentially from the peak down to the cutoff over 120 ms
    float fc = v.h.cutoff * v.cutMul;
    // polynomials: libm's powf and tanf are ~200 instructions a call, twice a block
    if (v.sweepT < 0.12f && v.h.peak > v.h.cutoff) fc *= fastExp2(v.sweepOct * (1.0f - v.sweepT / 0.12f));
    else v.swept = true;
    const float nyq = (float)sr_ * 0.45f;
    if (fc > nyq) fc = nyq;
    const float g = lean::fastTanPi(fc / (float)sr_), k = 1.0f / v.h.q, a1 = 1.0f / (1.0f + g * (g + k));
    v.coef = {a1, g * a1, g * g * a1, k};
}

// samples between updates of what moves a hit, and of the filter while its cutoff sweeps
static constexpr int kModEvery = 32, kCoefEvery = 16;
DBOY_COLD void Sampler::modulate(Voice& v) {
    const SampleHit& h = v.h;
    const float sec = kModEvery / (float)sr_;
    float semis = 12.0f * bendOf(v), cut = cutOf(v);
    if (h.drift > 0.0f || h.wow > 0.0f) {
        v.wanderT += sec;
        const float t = v.wanderT;
        const auto wave = [](float hz, float at) {
            float c = hz * at;
            c -= floorf(c);
            return lean::fastSinCycles(c);
        };
        semis += 0.8f * h.wow * wave(0.7f, t) + 0.15f * h.drift * (wave(1.3f, t) + 0.5f * wave(6.1f, t));
    }
    v.stepMul = semis != 0.0f ? (double)fastExp2(semis / 12.0f) : 1.0;
    const float m = cut != 0.0f ? fastExp2(4.0f * cut) : 1.0f;
    if (m != v.cutMul) {
        v.cutMul = m;
        v.swept = false;
    }
}

// -1..1, the same run for each hit, so a render is repeatable
float Sampler::jitter(Voice& v) {
    v.rng ^= v.rng << 13;
    v.rng ^= v.rng >> 17;
    v.rng ^= v.rng << 5;
    return (float)(int32_t)v.rng / 2147483648.0f;
}

// The voice loop. A hit changes only at known samples (its start, its gate's end, a cut, a loop's turn, MOD every 32nd,
// the filter's sweep every 16th): renderSpans runs up to the next of them in passes that don't ask about them.

// The sample at a position: 4-point Hermite (Catmull-Rom in de Soras' factoring, 9 adds and multiplies)
static inline float between(float x0, float x1, float x2, float x3, float f) {
    const float c = (x2 - x0) * 0.5f, v = x1 - x2, w = c + v, a = w + v + (x3 - x1) * 0.5f, b = w + a;
    return ((a * f - b) * f + c) * f + x1;
}
static inline float frame(int16_t s) { return core::scaled<15>((int32_t)s); }
static float anywhere(const int16_t* d, uint32_t n, double at) {   // the edge frame stands in for the ones past it
    const uint32_t i = (uint32_t)at, last = n - 1, i1 = i < n ? i : last;
    return between(frame(d[i1 > 0 ? i1 - 1 : 0]), frame(d[i1]), frame(d[i + 1 < n ? i + 1 : last]),
                   frame(d[i + 2 < n ? i + 2 : last]), (float)(at - i));
}

// A half-band low-pass over the last seven reads (its other taps are 0). `w`: the last five of before, oldest first
static inline float halfBand(float* w, float before, float now) {
    const float x = 0.5f * w[3] + (9.0f / 32.0f) * (w[2] + w[4]) - (1.0f / 32.0f) * (w[0] + now);
    w[0] = w[2];
    w[1] = w[3];
    w[2] = w[4];
    w[3] = before;
    w[4] = now;
    return x;
}

// One read with all that can happen at it: a loop's fade and turn, the region's end.
float Sampler::readOne(Voice& v, double hop) {
    const SampleHit& h = v.h;
    const bool loops = h.mode == 2;
    float x = anywhere(h.data, h.length, v.pos);
    const double left = h.reverse ? v.pos - h.start : h.end - v.pos;
    if (loops && left < h.loopFade) {   // the end fades out as what leads up to the turn fades in
        const float t = 1.0f - (float)(left / h.loopFade);
        const float y = anywhere(h.data, h.length, h.reverse ? v.pos + h.loopLen : v.pos - h.loopLen);
        // LINEAR, for sounds in step: the level stays
        float a = 1.0f - t, b = t;
        // for sounds out of step: the power stays
        if (h.loopCurve == CURVE_POWER) {
            a = quarterSine(a);
            b = quarterSine(b);
        }
        // the new sound arrives early, the old leaves late
        else if (h.loopCurve == CURVE_LOG) {
            a = 1.0f - t * t;
            b = t * (2.0f - t);
        }
        // the power stays, however alike the two are
        else if (h.loopCurve == CURVE_MATCH) {
            const float over = sqrtf(a * a + b * b + 2.0f * h.loopCorr * a * b);
            a /= over;
            b /= over;
        }
        x = x * a + y * b;
    }
    v.pos += h.reverse ? -hop : hop;
    const double past = h.reverse ? h.start - v.pos : v.pos - h.end;
    if (past > 0.0) {
        if (loops && h.loopLen > 0) {   // LOOP ERROR: a little further, different each time
            const double into = fmod(past, h.loopLen) +
                (h.loopErr > 0.0f && h.loopLen > 64.0 ? 0.02 * h.loopErr * h.loopLen * (0.5 + 0.5 * jitter(v)) : 0.0);
            v.pos = h.reverse ? fmax(0.0, h.loopTurn - into) : h.loopTurn + into;
        } else v.on = false;
    }
    return x;
}

// A place in a sample as whole frames and 2^-32ths, for a run of reads: a carry instead of double arithmetic at each.
static inline uint64_t placeOf(double frames) {
    const uint32_t whole = (uint32_t)frames;
    return (uint64_t)whole << 32 | (uint32_t)((frames - whole) * 4294967296.0);
}
constexpr int kRunFrames = 80;   // the most a run of reads spans: 32 samples of a 48 kHz file, an octave up

// Up to `m` samples into `x`; returns how many. Straight reads while nothing can happen, else read by read.
int Sampler::read(Voice& v, float* x, int m) {
    const SampleHit& h = v.h;
    const bool fine = (v.kind & kFine) != 0;
    const double stride = h.step * v.stepMul, hop = fine ? stride * 0.5 : stride;
    // the four frames round a place, and the three more a run may turn
    const double lo = 1.0, hi = (double)h.length - 6.0, fade = h.mode == 2 ? h.loopFade : 0.0;
    const auto clearFor = [&]() -> double {   // frames until something can happen
        if (h.reverse ? v.pos > hi : v.pos < lo) return 0.0;
        return h.reverse ? fmin(v.pos - h.start - fade, v.pos - lo) : fmin(h.end - fade - v.pos, hi - v.pos);
    };
    constexpr double kRoom = kRunFrames - 5;
    const double clear = fmin(clearFor(), kRoom);
    if (clear < stride) {
        int i = 0;
        do {
            float before = 0.0f, now = readOne(v, hop);
            if (fine && v.on) {
                before = now;
                now = readOne(v, hop);
            }
            x[i] = fine ? halfBand(v.half, before, now) : now;
        } while (++i < m && v.on && clearFor() < stride);
        return i;
    }
    if (clear < stride * m) m = (int)(clear / stride);

    // the frames the run spans, each turned into a float once
    const double end = h.reverse ? v.pos - stride * m : v.pos + stride * m;
    const uint32_t first = (uint32_t)(h.reverse ? end : v.pos), last = (uint32_t)(h.reverse ? v.pos : end);
    float near[kRunFrames];
    const int16_t* const d = h.data + first - 1;
    for (int i = 0, n = (int)(last - first) + 4; i < n; i += 4) {   // four a pass: up to three more than are read
        near[i] = frame(d[i]);
        near[i + 1] = frame(d[i + 1]);
        near[i + 2] = frame(d[i + 2]);
        near[i + 3] = frame(d[i + 3]);
    }

    uint64_t at = placeOf(v.pos - first);
    const uint64_t by = h.reverse ? 0 - placeOf(hop) : placeOf(hop);
    const auto next = [&]() {
        const float* const q = near + (uint32_t)(at >> 32);
        const float f = core::scaled<32>((uint32_t)at);
        at += by;
        return between(q[0], q[1], q[2], q[3], f);
    };
    if (fine) {
        float w0 = v.half[0], w1 = v.half[1], w2 = v.half[2], w3 = v.half[3], w4 = v.half[4];
        for (int i = 0; i < m; ++i) {
            const float before = next(), now = next();
            x[i] = 0.5f * w3 + (9.0f / 32.0f) * (w2 + w4) - (1.0f / 32.0f) * (w0 + now);
            w0 = w2;
            w1 = w3;
            w2 = w4;
            w3 = before;
            w4 = now;
        }
        v.half[0] = w0;
        v.half[1] = w1;
        v.half[2] = w2;
        v.half[3] = w3;
        v.half[4] = w4;
    } else {
        for (int i = 0; i < m; ++i) x[i] = next();
    }
    v.pos = end;
    return m;
}

DBOY_UNFUSED void Sampler::filter(Voice& v, float* x, int m) {
    lean::SvfRun f(v.filter, v.coef);
    const int model = v.h.model;
    if (model == 0)
        for (int i = 0; i < m; ++i) x[i] = f.tick(x[i], 0);
    else
        for (int i = 0; i < m; ++i) x[i] = f.tick(x[i], model);
    f.keep(v.filter);
    if (v.h.hpf <= 0.0f) return;
    const float hpA = v.hpA;
    float hpX = v.hpX, hpY = v.hpY;
    for (int i = 0; i < m; ++i) {
        const float y = x[i];
        hpY = hpA * (hpY + (y - hpX));
        hpX = y;
        x[i] = hpY;
    }
    v.hpX = hpX;
    v.hpY = hpY;
}

void Sampler::grit(Voice& v, float* x, int m) {
    const SampleHit& h = v.h;
    const float levels = v.levels, mu = v.mu, lmuInv = v.lmuInv;
    const auto quantise = [&](float in) {
        if (levels <= 0.0f) return in;
        if (mu <= 0.0f) return floorf(in * levels + 0.5f) / levels;
        const float a = fabsf(in) > 1.0f ? 1.0f : fabsf(in);   // mu-law: the steps are fine where the sound is quiet
        const float c = floorf(fastLog2(1.0f + mu * a) * lmuInv * levels + 0.5f) / levels;
        return copysignf((fastExp2(c / lmuInv) - 1.0f) / mu, in);
    };
    for (int i = 0; i < m; ++i) {
        float y = x[i];
        if (h.srHz > 0.0f) {   // the steps only change at a capture
            v.holdPhase += v.holdInc;
            if (v.holdPhase >= 1.0f) {
                v.holdPhase -= 1.0f;
                v.holdVal = quantise(y);
            }
            y = y + (v.holdVal - y) * h.gritMix;
        } else if (levels > 0.0f) y = y + (quantise(y) - y) * h.gritMix;
        if (h.clip > 0.0f) y = y + (softClip(y * (1.0f + 4.0f * h.clip)) - y) * h.gritMix;
        x[i] = y;
    }
}

void Sampler::renderSpans(Voice& v, float* left, float* right, int frames) {
    const SampleHit& h = v.h;
    constexpr int kSpan = 32;
    float x[kSpan];
    const float dt = 1.0f / (float)sr_;
    const bool moves = (v.kind & kMove) || wheelOn_, oneShot = h.mode == 0 && !h.cutLane,
               slice = h.cutLane && h.mode != 2;
    while (frames > 0 && v.on) {
        int m = frames < kSpan ? frames : kSpan;
        const auto until = [&m](int n) {
            if (n < m) m = n;
        };   // something happens `n` samples from here
        if (v.cutIn == 0) {
            fade(v, v.cutSecs);
            v.cutIn = -1;
        }
        if (v.cutIn > 0) until(v.cutIn);
        if (v.stage == 0 && v.startIn > 0) {
            until(v.startIn);
            v.startIn -= m;
            if (v.cutIn > 0) v.cutIn -= m;
            if (v.releaseIn > 0) v.releaseIn = v.releaseIn > m ? v.releaseIn - m : 0;
            left += m;
            right += m;
            frames -= m;
            continue;
        }
        if (v.stage == 0) v.stage = 1;
        if (v.releaseIn == 0) {
            if (v.stage < 3) v.stage = 3;
            v.releaseIn = -1;
        }
        if (v.releaseIn > 0) until(v.releaseIn);

        // the envelope a sample: a straight line (`add`), or `by` of the way `to` a level. At or under `over` the hit
        // has ended
        const double stride = h.step * v.stepMul, last = h.reverse ? v.pos - h.start : h.end - v.pos;
        const auto untilLeft = [&](double tail) {
            const double n = (last - tail) / stride;
            if (n < m) m = n > 1.0 ? (int)n : 1;
        };
        float add = 0.0f, by = 0.0f, to = 0.0f, over = -1.0f;
        if (v.stage == 1) {
            // this sample is at 1, and it falls from the next
            if (v.env + v.attackStep >= 1.0f) {
                v.env = 1.0f;
                v.stage = 2;
                m = 1;
            } else {
                add = v.attackStep;
                const float n = (1.0f - v.env) / add;
                if (n < (float)m + 1.0f) m = n > 2.0f ? (int)n - 1 : 1;
            }
        } else if (v.stage == 2) {
            by = v.decayK;
            to = h.sustain;
        }
        bool sliceFades = false;
        if (slice && v.stage < 4) {
            if (last <= h.sliceTail) {
                sliceFades = true;
                m = 1;
            } else untilLeft(h.sliceTail);
        } else if (oneShot && v.stage < 3) {   // the one-shot's own release, after its attack
            if (last > v.tail) untilLeft(v.tail);
            else if (v.stage == 2) {
                v.env += (to - v.env) * by;
                v.stage = 5;
            }
        }
        if (v.stage == 3 || v.stage == 5) {
            by = v.stage == 3 ? v.releaseK : v.oneShotK;
            to = 0.0f;
            over = 1e-4f;
        }
        if (v.stage == 4) {
            add = -v.fadeStep;
            over = 1e-7f;
        }   // not 0: a tiny env has a step too small to reach it

        if (v.modIn <= 1) {   // counted on every hit, so a wheel that moves mid-hit lands on the same samples
            if (moves) modulate(v);
            v.modIn = kModEvery + 1;
        }
        if (moves) until(v.modIn - 1);
        if (!v.swept) {
            if (v.coefIn <= 1) {
                updateFilter(v);
                v.coefIn = v.swept ? kCoefEvery : kCoefEvery + 1;
            }
            if (!v.swept) until(v.coefIn - 1);
        }

        m = read(v, x, m);
        if (h.drive > 0.0f)
            for (int i = 0; i < m; ++i) x[i] = softClip(x[i] * (1.0f + 4.0f * h.drive));
        filter(v, x, m);
        if (v.kind & kGrit) grit(v, x, m);
        float env = v.env;
        const float level = h.level, gl = v.gl, gr = v.gr;
        for (int i = 0; i < m; ++i) {
            env += add + (to - env) * by;
            if (env <= over) {
                v.on = false;
                break;
            }
            const float out = x[i] * env * level;
            left[i] += out * gl;
            right[i] += out * gr;
        }
        v.env = env;
        if (sliceFades) fade(v, (float)(last / stride / sr_));

        v.modIn -= m;
        if (v.modIn < 1) v.modIn += kModEvery;
        if (!v.swept) {
            v.coefIn -= m;
            v.sweepT += dt * (float)m;
        }
        if (v.releaseIn > 0) v.releaseIn -= m;
        if (v.cutIn > 0) v.cutIn -= m;
        left += m;
        right += m;
        frames -= m;
    }
}

// A slice whose end comes in this block with no next one to cut it: past its end is the next one's attack, so the voice
// turns back and fades over what it has just played. Returns the frames rendered on the way (0: render them all).
__attribute__((noinline)) int Sampler::sliceEnd(Voice& v, float* left, float* right, int frames) {
    // the last slice has nothing after it
    if (v.h.mode == 2 || v.h.reverse || v.cutIn >= 0 || v.h.end >= (double)v.h.length - 1.0) return 0;
    const double stride = v.h.step * v.stepMul, left_ = (v.h.end - v.h.sliceTail - v.pos) / stride;
    if (left_ >= (double)frames) return 0;
    const int done = left_ > 0.0 ? (int)left_ : 0;
    renderSpans(v, left, right, done);
    v.h.reverse = true;
    v.h.start = 0.0;
    v.pos = fmax(0.0, v.pos - 2.0 * stride);
    fade(v, (float)(v.h.sliceTail / stride / sr_));
    return done;
}

void Sampler::renderVoice(Voice& v, float* left, float* right, int frames) {
    // with all of these at rest modulate would change nothing
    const bool wheel = cutOf(v) != 0.0f || v.cutMul != 1.0f || bendOf(v) != 0.0f || v.stepMul != 1.0;
    wheelOn_ = wheel;
    // to the block: the voice loop asks for a one-shot alone
    if (v.cutShort && (v.stage == 1 || (v.h.mode == 1 && v.stage > 0 && v.stage < 4)) &&
        (v.h.reverse ? v.pos - v.h.start : v.h.end - v.pos) <= v.tail)
        v.stage = 5;
    const int done = v.h.cutLane && v.stage > 0 && v.stage < 4 ? sliceEnd(v, left, right, frames) : 0;
    renderSpans(v, left + done, right + done, frames - done);
}

void Sampler::render(float* left, float* right, int frames) {
    ageWas_[1] = ageWas_[0];
    ageWas_[0] = age_;
    pool_->fades_.play(this, left, right, frames);
    for (int slot = 0; slot < kVoices; ++slot) {
        if (!v_[slot]) continue;
        renderVoice(*v_[slot], left, right, frames);
        if (!v_[slot]->on) drop(slot);
    }
}

void SamplerPool::fadeOut(Sampler* from, Voice& v) {
    float* r = nullptr;
    float* l = fades_.take(from, r);
    if (!l) return;   // every fade busy: this one stops dead
    Voice tmp = v;   // a copy: the voice itself starts the new hit
    from->renderVoice(tmp, l, r, StealFades<Sampler>::kFrames);
    fades_.ramp(l);
}

}   // namespace audio
