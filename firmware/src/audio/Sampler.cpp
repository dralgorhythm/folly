#include "core/capacity/Voices.h"
#include "audio/Sampler.h"

#include "lean/LeanDsp.h"

#include <math.h>

#include "app/Looper.h"
#include "core/Cold.h"
#include "engines/EngineDsp.h"

namespace audio {

using namespace app;

static inline float u01(int v) { return (float)v / 127.0f; }
// log2 and 2^x, near enough for a converter's steps: these run in the audio interrupt, per sample
static inline float fastLog2(float x) {
    union { float f; uint32_t i; } u = {x};
    const int e = (int)((u.i >> 23) & 255) - 127;
    u.i = (u.i & 0x007FFFFFu) | 0x3F800000u;
    const float m = u.f;
    return (float)e + (-1.7417939f + (2.8212026f + (-1.4699568f + (0.44717955f - 0.056570851f * m) * m) * m) * m);
}
static inline float fastExp2(float x) {
    const float fl = floorf(x), f = x - fl;
    union { uint32_t i; float f; } u;
    u.i = (uint32_t)((int)fl + 127) << 23;
    return u.f * (1.0f + f * (0.69606564f + f * (0.22449433f + f * 0.079440236f)));
}
static inline float triWave(float p) { return p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p; }

static inline float softClip(float x) {   // tanh-like, cheap: x (27 + x^2) / (27 + 9 x^2), held at +-1
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

// sin(x pi / 2) for x in 0..1, near enough for a gain: a sine law leaves the ends of a fade smoothly, where a square root turns a corner
static inline float quarterSine(float x) {
    const float z = x * x;
    return x * (1.5707963f + z * (-0.6459641f + z * (0.0796926f - z * 0.0046f)));
}

// Which parts a hit uses, fixed at its start
enum : uint8_t { kGrit = 1, kFine = 2, kMove = 4 };   // the converter or clip; read twice a sample; MOD/GRIT moving it
// A hit that steps over more frames than this for each sample is read twice a sample and low-passed. Read once, what the sample holds above the
// new top of the band folds back as false tones (heard on the packs' hats, cymbals and foley from 5 semitones up; none heard up to an octave this
// way, half as many samples at two). Under it, a 48 kHz sample at its own pitch included, what folds is little and over 16 kHz.
constexpr double kFineFrom = 1.2;
static uint8_t kindOf(const SampleHit& h, float levels, bool moving) {
    return (uint8_t)((levels > 0.0f || h.srHz > 0.0f || h.clip > 0.0f ? kGrit : 0) | (h.step > kFineFrom ? kFine : 0) | (moving ? kMove : 0));
}

// The loop as it plays, once its points are known. What fades in is what comes before the point the end goes back to, so the lap stays end - start. With too little
// sample before START for the fade the turn moves in, and the lap is that much shorter.
static void settleLoop(SampleHit& h) {
    const double span = h.end - h.start;
    if (h.loopPct > 0.0) h.loopFade = h.loopPct * span;
    if (h.loopFade > span * 0.5) h.loopFade = span * 0.5;
    if (h.reverse) {
        const double top = (double)h.length - 1.0 - h.loopFade;
        h.loopTurn = h.end < top ? h.end : top;
        h.loopLen = h.loopTurn - h.start;
    } else {
        h.loopTurn = h.start > h.loopFade ? h.start : h.loopFade;
        h.loopLen = h.end - h.loopTurn;
    }
}

float fileGain(const SampleItem& it) { return it.level ? exp2f(it.level * (0.5f / 6.0206f)) : 1.0f; }

bool makeHit(const sounds::Pages* smp, const Lock* locks, int nLocks, int semis, float vel, const SampleLib& lib, double sr,
             SampleHit& h, int key) {
    // the pages as the hit hears them: the lane's own, and a copy of each page a p-lock changes (a sample lock, SMP:0, is the sample per step)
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
    const int other = picked.standIn;   // a sample just picked is read from the card in pieces: the lane keeps the one it had until then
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
    h.loopFade = region.fade;
    h.loopCurve = (uint8_t)(lp[LP_CURVE] < 0 ? 0 : lp[LP_CURVE] > CURVE_MATCH ? (int)CURVE_MATCH : lp[LP_CURVE]);
    h.wantS = sm[1];
    h.wantE = sm[2];
    h.loopPct = mode == 2 && lp[LP_UNIT] == LOOP_PCT ? lp[LP_XFADE] / 127.0 * 0.5 : 0.0;
    h.autoLoop = (uint8_t)(mode == 2 ? lp[LP_AUTO] : 0);
    h.search = (uint8_t)lp[LP_SEARCH];
    h.fadeKey = loopFadeKey(lp);
    h.step = semitones(sm[4] + semis) * (sm[5] == 0 ? 1.0 : (double)exp2f(sm[5] / 1200.0f)) * it.rate / sr;   // FINE in float: a pitch within 1e-7 keeps double libm out of the link (W19)
    h.mode = (uint8_t)(sm[3] < 0 ? 0 : sm[3] > 2 ? 2 : sm[3]);
    h.reverse = sm[6] == 1;
    // the envelope, in the mockup's units (2 ms .. 2.5 s); decay and release are time constants (setTargetAtTime: tau = time / 3)
    h.attack = (float)(envMs(am[0]) / 1000.0);
    h.decayTau = (float)(envMs(am[1]) / 1000.0 / 3.0 + 0.001);
    h.sustain = u01(am[2]);
    h.releaseTau = (float)(envMs(am[3]) / 1000.0 / 3.0 + 0.005);
    // the level: the engines' velocity curve, more of it with VEL SENS, the sample's LEVEL, the AMP LEVEL (as the mockup's playSample)
    const float vs = u01(am[4]), v = vel / 127.0f;
    h.level = engines::dsp::velGain(vel) * (1.0f - vs * 0.6f + v * vs * 0.6f) * u01(sm[7]) * u01(am[5]) * 0.9f * fileGain(it);
    h.pan = (am[6] - 64) / 64.0f;
    if (h.pan < -1) h.pan = -1;
    if (h.pan > 1) h.pan = 1;
    h.choke = (uint8_t)am[7];
    h.model = (uint8_t)(fl[0] < 0 ? 0 : fl[0] > 2 ? 2 : fl[0]);
    const float cut = (float)cutHz(fl[1]);
    h.cutoff = cut < 40 ? 40 : cut > 18000 ? 18000 : cut;
    const float peak = h.cutoff * (1.0f + (u01(fl[4]) + u01(md[5])) * 6.0f);
    h.lfoHz = 0.2f + u01(md[0]) * 12.0f;
    h.lfoDepth = (md[2] & 3) == 3 ? 0.0f : u01(md[1]);   // (the panel stops at AMP on a sampler lane: there is no phase distortion here)
    h.lfoDest = (uint8_t)(md[2] & 3);
    h.lfoShape = (uint8_t)(md[3] & 3);
    h.wheelAmt = u01(md[6]) * 0.5f;
    h.pressAmt = u01(md[7]) * 0.5f;
    h.peak = peak > 18000 ? 18000 : peak;
    h.q = 0.5f + u01(fl[2]) * 14.0f;
    h.drive = u01(fl[3]);
    h.hpf = fl[5] > 0 ? (float)cutHz(fl[5]) / 8.0f : 0.0f;
    // GRIT: bits, the converter's rate, the mix (the rest of the page is CATHODE's)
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

bool applySlice(SampleHit& h, const sounds::Pages* smp, const SliceMap& m, int slice, int how, int bpm, int laneIndex, int from) {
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
    h.sliceTail = h.mode == 2 ? 0.0 : 0.006 * h.smp->rate;           // (a slice that loops never reaches its end)
    h.start = h.reverse ? (s.start > h.sliceTail ? s.start - h.sliceTail : 0.0) : s.start;
    h.end = h.reverse ? end : (end + h.sliceTail < h.length - 1 ? end + h.sliceTail : h.length - 1);
#if DBOY_RIDE
    if (from) {   // part-way in: what is left of it, from there. (One that goes against its loop is as far from its other end)
        constexpr float kEdge = 0.002f;
        const double at = (double)m.frames * from / kLoopParts;
        (h.reverse ? h.end : h.start) = h.reverse == ((how & HIT_LOOP_BACK) != 0) ? at : s.start + end - at;
        if (h.attack < kEdge) h.attack = kEdge;   // (no zero crossing there)
    }
#endif
    h.cutLane = (uint8_t)(laneIndex + 1);
    if (sounds::smp(smp, PG_SLC, SLC_FIT) == FIT_PITCH && h.smp->rate && bpm > 0) {   // the whole loop lasts its beats: faster or slower, like a record
        const int b = sounds::smp(smp, PG_SLC, SLC_BEATS);
        h.step *= ((double)m.frames / h.smp->rate) / (kSliceBeats[b < 0 ? 0 : b >= kSliceBeatChoices ? kSliceBeatChoices - 1 : b] * 60.0 / bpm);
    }
    settleLoop(h);
    return true;
}

bool applyLoopFit(SampleHit& h, const Project& pj, int sample) {
    if (!h.autoLoop || h.mode != 2) return false;
    const LoopFit* f = findLoopFit(pj, sample, h.wantS, h.wantE, h.autoLoop, h.search, h.fadeKey);
    if (!f || f->frames != h.length || f->end <= f->start || f->end >= h.length) return false;
    h.start = f->start;
    h.end = f->end;
    h.loopCorr = f->corr / 100.0f;
    settleLoop(h);
    return true;
}

void joinLoop(SampleHit& h, double sr) {
    constexpr double kJoinSecs = 0.005;
    const double join = kJoinSecs * sr * h.step;   // (as it is heard, whatever its pitch)
    if (h.mode != 2 || h.loopFade >= join) return;
    h.loopPct = 0.0;
    h.loopFade = join;
    settleLoop(h);
}

DBOY_COLD void SamplerPool::init(int voices) {
    n_ = voices < 1 ? 1 : (voices > cap::kSamplerVoices ? cap::kSamplerVoices : voices);
    for (int i = 0; i < cap::kSamplerVoices; ++i) { v_[i] = Voice(); own_[i] = Owner(); }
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
            own_[i].s = s; own_[i].slot = (int8_t)slot;
            const int u = inUse();
            if (u > peak_) peak_ = u;
            return &v_[i];
        }
    return nullptr;
}

void SamplerPool::give(Voice* v, Sampler* s, int slot) {
    const int i = index(v);
    if (i >= 0) { own_[i].s = s; own_[i].slot = (int8_t)slot; }
}

void SamplerPool::release(Voice* v) {
    const int i = index(v);
    if (i >= 0) own_[i] = Owner();
}

SamplerPool::Voice* SamplerPool::victim(const Sampler* asking, int& ownSlot) {
    int pick = -1;
    for (int i = 0; i < n_; ++i) {
        if (!own_[i].s) continue;
        const Voice& v = v_[i], *b = pick >= 0 ? &v_[pick] : nullptr;
        const bool fading = v.stage == 4;
        if (!b) { pick = i; continue; }
        const bool bFading = b->stage == 4;
        if (fading != bFading ? fading : (fading ? v.env < b->env : v.age < b->age)) pick = i;   // (age: the pool's samplers count apart, so it
    }                                                                                              // orders the asking sampler's own hits best)
    if (pick < 0) return nullptr;
    ++steals_;
    ownSlot = own_[pick].s == asking ? own_[pick].slot : -1;
    if (ownSlot < 0) {   // the other sampler's hit ends here, through a short fade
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
    k_.oneShotK = 1.0f - expf(-(1.0f / (float)sr_) / 0.005f);   // a one-shot's own 5 ms release
    if (!pool) { pool = new SamplerPool(); pool->init(kVoices); }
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
    for (Voice* v : v_) if (v && v->stage != 4 && v->h.cutLane == cutLane) fade(*v, 0.004f);
}

void Sampler::stopAll() {
    for (Voice* v : v_) if (v) fade(*v, 0.006f);
}

void Sampler::turnOld(float by) {
    for (Voice* v : v_) if (v && v->age < ageWas_[1]) { v->gl *= by; v->gr *= by; }
}

void Sampler::stopReading(const int16_t* lo, const int16_t* hi) {
    for (Voice* v : v_) if (v && v->h.data < hi && v->h.data + v->h.length > lo) fade(*v, 0.006f);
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

int32_t Sampler::start(const SampleHit& h, int maxVoices, int offset) {
    if (maxVoices < 1) maxVoices = 1;
    if (maxVoices > kVoices) maxVoices = kVoices;
    // a choke group: the new hit cuts the old ones in its group
    if (h.choke > 0)
        for (Voice* v : v_)
            if (v && v->stage != 4 && v->h.choke == h.choke) fade(*v, 0.006f);
    if (h.cutLane > 0)   // the slice before it ends where this one starts. Not a hit starting at the same moment: that is a chord
        for (Voice* v : v_)
            if (v && v->stage != 4 && v->h.cutLane == h.cutLane && v->startIn < offset && v->cutIn < 0) {
                v->cutIn = offset;
                v->cutSecs = h.attack < 0.002f ? 0.002f : h.attack > 0.02f ? 0.02f : h.attack;
            }
    // out of voices: the oldest still sounding fades out (it keeps its slot for those 6 ms)
    trim(maxVoices - 1, 0.006f);
    int slot = -1;
    for (int i = 0; i < kVoices && slot < 0; ++i) if (!v_[i]) slot = i;
    if (slot >= 0) {   // a free slot: a voice from the pool, or (none left) the one the pool gives up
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
    } else {   // every slot busy (some still fading): take the quietest fading one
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
    // the per-sample loop's constants, once per hit: libm's, kept from the lane's last hit while what they come from holds (a lane's hits mostly share them)
    const float sr = (float)sr_, dt = 1.0f / sr;
    if (h.pan != k_.pan) { k_.pan = h.pan; const float th = (h.pan + 1.0f) * 0.785398163f; k_.gl = cosf(th); k_.gr = sinf(th); }   // equal-power pan (the Web
    v.gl = k_.gl;                                                                                                                   // Audio StereoPanner law)
    v.gr = k_.gr;
    if (h.hpf != k_.hpf) { k_.hpf = h.hpf; k_.hpA = h.hpf > 0 ? expf(-6.2831853f * h.hpf / sr) : 0.0f; }
    v.hpA = k_.hpA;
    v.attackStep = h.attack > 0.0005f ? dt / h.attack : 1.0f;
    if (h.decayTau != k_.decayTau) { k_.decayTau = h.decayTau; k_.decayK = 1.0f - expf(-dt / h.decayTau); }
    v.decayK = k_.decayK;
    if (h.releaseTau != k_.releaseTau) { k_.releaseTau = h.releaseTau; k_.releaseK = 1.0f - expf(-dt / h.releaseTau); }
    v.releaseK = k_.releaseK;
    v.oneShotK = k_.oneShotK;
    if (h.bits != k_.bits) { k_.bits = h.bits; k_.levels = h.bits >= 16 ? 0.0f : powf(2.0f, h.bits - 1.0f); }
    v.levels = k_.levels;
    v.moving = h.lfoDepth > 0.0f || h.drift > 0.0f || h.wow > 0.0f;   // (the wheel and pressure move it only while they are away from 0: renderVoice)
    v.kind = kindOf(h, v.levels, v.moving);
    v.sweepOct = h.peak > h.cutoff ? fastLog2(h.peak / h.cutoff) : 0.0f;
    v.mu = 255.0f * h.compand;
    v.lmuInv = v.mu > 0.0f ? 1.0f / fastLog2(1.0f + v.mu) : 0.0f;
    v.holdInc = h.srHz > 0 ? h.srHz / sr : 1.0f;
    const double tail0 = 0.012 * sr_ * h.step, region = h.end - h.start;   // the one-shot's 12 ms tail, at most half its region
    v.tail = tail0 < region * 0.5 ? tail0 : region * 0.5;
    v.cutShort = h.mode != 2 && !h.cutLane && (h.reverse ? h.start > 0.0 : h.end < (double)h.length - 1.0);
    return (int32_t)(((v.gen & 0xFFFFFu) << 3) | (uint32_t)slot);
}

void Sampler::release(int32_t handle, int offset) {
    if (handle < 0) return;
    Voice* p = v_[handle & 7];
    if (!p) return;
    Voice& v = *p;
    if (!v.on || ((v.gen & 0xFFFFFu) != ((uint32_t)handle >> 3))) return;   // a later hit has the slot now
    if (v.h.mode == 0) return;                                                 // a one-shot plays its region
    v.releaseIn = offset < 0 ? 0 : offset;
}

void Sampler::updateFilter(Voice& v) {
    // the cutoff sweeps from the envelope peak down to the cutoff over 120 ms (exponentially, as the mockup's ramp)
    float fc = v.h.cutoff * v.cutMul;
    // (W20: 2^x and tan by polynomials, as the voice's other control-rate maths: libm's powf and tanf were ~200 instructions a call, twice a block)
    if (v.sweepT < 0.12f && v.h.peak > v.h.cutoff) fc *= fastExp2(v.sweepOct * (1.0f - v.sweepT / 0.12f));
    else v.swept = true;
    const float nyq = (float)sr_ * 0.45f;
    if (fc > nyq) fc = nyq;
    v.g = lean::fastTanPi(fc / (float)sr_);
    v.k = 1.0f / v.h.q;
    v.a1 = 1.0f / (1.0f + v.g * (v.g + v.k));
    v.a2 = v.g * v.a1;
    v.a3 = v.g * v.a2;
}

// What moves a hit while it plays: worked out every kModEvery samples
static constexpr int kModEvery = 32, kCoefEvery = 16;   // (and the filter's coefficients, while its cutoff sweeps)
void Sampler::modulate(Voice& v) {
    const SampleHit& h = v.h;
    const float sec = kModEvery / (float)sr_;
    float semis = 12.0f * bendOf(v), cut = cutOf(v), amp = 1.0f;
    if (h.lfoDepth > 0.0f) {
        v.lfoPhase += h.lfoHz * sec;
        if (v.lfoPhase >= 1.0f) v.lfoPhase -= 1.0f;
        const float p = v.lfoPhase;
        const float w = h.lfoShape == 0 ? lean::fastSinCycles(p) : h.lfoShape == 1 ? triWave(p) : h.lfoShape == 2 ? 2.0f * p - 1.0f : (p < 0.5f ? 1.0f : -1.0f);
        if (h.lfoDest == 0) cut += 0.25f * h.lfoDepth * w;
        else if (h.lfoDest == 1) semis += h.lfoDepth * w;
        else amp = 1.0f + 0.5f * h.lfoDepth * w;
    }
    if (h.drift > 0.0f || h.wow > 0.0f) {
        v.wanderT += sec;
        const float t = v.wanderT;
        const auto wave = [](float hz, float at) { float c = hz * at; c -= floorf(c); return lean::fastSinCycles(c); };
        semis += 0.8f * h.wow * wave(0.7f, t) + 0.15f * h.drift * (wave(1.3f, t) + 0.5f * wave(6.1f, t));
    }
    v.stepMul = semis != 0.0f ? (double)fastExp2(semis / 12.0f) : 1.0;
    v.ampMod = amp < 0.0f ? 0.0f : amp;
    const float m = cut != 0.0f ? fastExp2(4.0f * cut) : 1.0f;
    if (m != v.cutMul) { v.cutMul = m; v.swept = false; }
}

// -1..1, the same run for each hit, so a render is the same each time
float Sampler::jitter(Voice& v) {
    v.rng ^= v.rng << 13;
    v.rng ^= v.rng >> 17;
    v.rng ^= v.rng << 5;
    return (float)(int32_t)v.rng / 2147483648.0f;
}

// ---- the voice loop. What changes while a hit sounds changes at known samples: its start, its gate's end, a cut, the end of its attack, its tail, a loop's
// turn, MOD (every 32nd sample) and the filter's sweep (every 16th). renderVoice works out how many samples are left to the next of them and runs so many in
// passes, each a short loop that asks nothing: read, drive, filter, GRIT, envelope and gains. (Until #1668 four loops asked at every sample.)

// The sample at a position: 4-point Hermite (W20; a straight line between two frames aliased pitched up), Catmull-Rom in de Soras' factoring: 9 adds and multiplies
static inline float between(float x0, float x1, float x2, float x3, float f) {
    const float c = (x2 - x0) * 0.5f, v = x1 - x2, w = c + v, a = w + v + (x3 - x1) * 0.5f, b = w + a;
    return (((a * f - b) * f + c) * f + x1) * (1.0f / 32768.0f);
}
static inline float inside(const int16_t* d, double at) {   // its four frames all lie in the sample
    const uint32_t i = (uint32_t)at;
    const int16_t* const q = d + i - 1;
    return between(q[0], q[1], q[2], q[3], (float)(at - i));
}
static float anywhere(const int16_t* d, uint32_t n, double at) {   // the first and last frames: the edge frame stands in for the ones past it
    const uint32_t i = (uint32_t)at, last = n - 1, i1 = i < n ? i : last;
    return between(d[i1 > 0 ? i1 - 1 : 0], d[i1], d[i + 1 < n ? i + 1 : last], d[i + 2 < n ? i + 2 : last], (float)(at - i));
}

// A half-band low-pass over the last seven reads (its other taps are 0): `w` holds the last five of before, oldest first
static inline float halfBand(float* w, float before, float now) {
    const float x = 0.5f * w[3] + (9.0f / 32.0f) * (w[2] + w[4]) - (1.0f / 32.0f) * (w[0] + now);
    w[0] = w[2]; w[1] = w[3]; w[2] = w[4]; w[3] = before; w[4] = now;
    return x;
}

// One read with everything that can happen at it: the fade into a loop's turn, the turn itself, the region's end (which ends the hit).
float Sampler::readOne(Voice& v, double hop) {
    const SampleHit& h = v.h;
    const bool loops = h.mode == 2;
    float x = anywhere(h.data, h.length, v.pos);
    const double left = h.reverse ? v.pos - h.start : h.end - v.pos;
    if (loops && left < h.loopFade) {   // nearing the turn: the end fades out as what leads up to the turn fades in, so the jump lands between two of the same sample
        const float t = 1.0f - (float)(left / h.loopFade);
        const float y = anywhere(h.data, h.length, h.reverse ? v.pos + h.loopLen : v.pos - h.loopLen);
        float a = 1.0f - t, b = t;                                                    // LINEAR, for sounds in step: the level stays
        if (h.loopCurve == CURVE_POWER) { a = quarterSine(a); b = quarterSine(b); }   // for sounds out of step: the power stays
        else if (h.loopCurve == CURVE_LOG) { a = 1.0f - t * t; b = t * (2.0f - t); }  // the new sound arrives early, the old leaves late
        else if (h.loopCurve == CURVE_MATCH) {                                        // the power stays, however alike the two are
            const float over = sqrtf(a * a + b * b + 2.0f * h.loopCorr * a * b);
            a /= over;
            b /= over;
        }
        x = x * a + y * b;
    }
    v.pos += h.reverse ? -hop : hop;
    const double past = h.reverse ? h.start - v.pos : v.pos - h.end;
    if (past > 0.0) {
        if (loops && h.loopLen > 0) {   // back by a lap (LOOP ERROR: by a little more, a different little each time)
            const double into = fmod(past, h.loopLen) + (h.loopErr > 0.0f && h.loopLen > 64.0 ? 0.02 * h.loopErr * h.loopLen * (0.5 + 0.5 * jitter(v)) : 0.0);
            v.pos = h.reverse ? fmax(0.0, h.loopTurn - into) : h.loopTurn + into;
        } else v.on = false;
    }
    return x;
}

// Up to `m` samples into `x`; returns how many. Up to where something can happen it reads straight on, and from there read by read.
int Sampler::read(Voice& v, float* x, int m) {
    const SampleHit& h = v.h;
    const bool fine = (v.kind & kFine) != 0;
    const double stride = h.step * v.stepMul, hop = fine ? stride * 0.5 : stride;
    const double lo = 1.0, hi = (double)h.length - 3.0, fade = h.mode == 2 ? h.loopFade : 0.0;   // (the four frames round a place, and one to spare)
    const auto clearFor = [&]() -> double {   // frames until the region's end, a loop's fade or the end of the sample
        if (h.reverse ? v.pos > hi : v.pos < lo) return 0.0;
        return h.reverse ? fmin(v.pos - h.start - fade, v.pos - lo) : fmin(h.end - fade - v.pos, hi - v.pos);
    };
    double clear = clearFor();
    if (clear < stride) {
        int i = 0;
        do {
            float before = 0.0f, now = readOne(v, hop);
            if (fine && v.on) { before = now; now = readOne(v, hop); }
            x[i] = fine ? halfBand(v.half, before, now) : now;
        } while (++i < m && v.on && clearFor() < stride);
        return i;
    }
    if (clear < stride * m) m = (int)(clear / stride);
    const int16_t* const d = h.data;
    const double by = h.reverse ? -hop : hop;
    double pos = v.pos;
    if (fine) {
        float w0 = v.half[0], w1 = v.half[1], w2 = v.half[2], w3 = v.half[3], w4 = v.half[4];
        for (int i = 0; i < m; ++i) {
            const float before = inside(d, pos);
            pos += by;
            const float now = inside(d, pos);
            pos += by;
            x[i] = 0.5f * w3 + (9.0f / 32.0f) * (w2 + w4) - (1.0f / 32.0f) * (w0 + now);
            w0 = w2; w1 = w3; w2 = w4; w3 = before; w4 = now;
        }
        v.half[0] = w0; v.half[1] = w1; v.half[2] = w2; v.half[3] = w3; v.half[4] = w4;
    } else {
        for (int i = 0; i < m; ++i) { x[i] = inside(d, pos); pos += by; }
    }
    v.pos = pos;
    return m;
}

// (multiplies and adds kept apart: the M7 waits for a fused chain, 701 cycles against 524 for 16 samples of PRISM's same low-pass on card K12)
__attribute__((optimize("fp-contract=off"))) void Sampler::filter(Voice& v, float* x, int m) {
    const float k = v.k, a1 = v.a1, a2 = v.a2, a3 = v.a3;
    float ic1 = v.ic1, ic2 = v.ic2;
    const int model = v.h.model;
    const auto pass = [&](auto out) {
        for (int i = 0; i < m; ++i) {
            const float in = x[i], v3 = in - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1;
            ic2 = 2.0f * v2 - ic2;
            x[i] = out(in, v1, v2);
        }
    };
    if (model == 0) pass([](float, float, float v2) { return v2; });
    else pass([model, k](float in, float v1, float v2) { return model == 1 ? v1 : in - k * v1 - v2; });
    v.ic1 = ic1;
    v.ic2 = ic2;
    if (v.h.hpf <= 0.0f) return;
    const float hpA = v.hpA;
    float hpX = v.hpX, hpY = v.hpY;
    for (int i = 0; i < m; ++i) { const float y = x[i], hp = hpA * (hpY + y - hpX); hpX = y; hpY = hp; x[i] = hp; }
    v.hpX = hpX;
    v.hpY = hpY;
}

// GRIT: the converter (bits and rate) and the clip, mixed with the clean signal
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
        if (h.srHz > 0.0f) {   // (the steps only change at a capture)
            v.holdPhase += v.holdInc;
            if (v.holdPhase >= 1.0f) { v.holdPhase -= 1.0f; v.holdVal = quantise(y); }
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
    const bool moves = (v.kind & kMove) || wheelOn_, oneShot = h.mode == 0 && !h.cutLane, slice = h.cutLane && h.mode != 2;
    while (frames > 0 && v.on) {
        int m = frames < kSpan ? frames : kSpan;
        const auto until = [&m](int n) { if (n < m) m = n; };   // something happens at the sample `n` from here
        if (v.cutIn == 0) { fade(v, v.cutSecs); v.cutIn = -1; }
        if (v.cutIn > 0) until(v.cutIn);
        if (v.stage == 0 && v.startIn > 0) {
            until(v.startIn);
            v.startIn -= m;
            if (v.cutIn > 0) v.cutIn -= m;
            if (v.releaseIn > 0) v.releaseIn = v.releaseIn > m ? v.releaseIn - m : 0;
            left += m; right += m; frames -= m;
            continue;
        }
        if (v.stage == 0) v.stage = 1;
        if (v.releaseIn == 0) { if (v.stage < 3) v.stage = 3; v.releaseIn = -1; }
        if (v.releaseIn > 0) until(v.releaseIn);

        // the envelope a sample: a straight line (`add`), or `by` of the way `to` a level. At or under `over` the hit has ended
        const double stride = h.step * v.stepMul, last = h.reverse ? v.pos - h.start : h.end - v.pos;
        const auto untilLeft = [&](double tail) { const double n = (last - tail) / stride; if (n < m) m = n > 1.0 ? (int)n : 1; };
        float add = 0.0f, by = 0.0f, to = 0.0f, over = -1.0f;
        if (v.stage == 1) {
            if (v.env + v.attackStep >= 1.0f) { v.env = 1.0f; v.stage = 2; m = 1; }   // (this sample is at 1, and it falls from the next)
            else { add = v.attackStep; const float n = (1.0f - v.env) / add; if (n < (float)m + 1.0f) m = n > 2.0f ? (int)n - 1 : 1; }
        } else if (v.stage == 2) { by = v.decayK; to = h.sustain; }
        bool sliceFades = false;
        if (slice && v.stage < 4) {   // a slice fades to nothing in its tail
            if (last <= h.sliceTail) { sliceFades = true; m = 1; } else untilLeft(h.sliceTail);
        } else if (oneShot && v.stage < 3) {   // the one-shot's own release, after its attack
            if (last > v.tail) untilLeft(v.tail);
            else if (v.stage == 2) { v.env += (to - v.env) * by; v.stage = 5; }
        }
        if (v.stage == 3 || v.stage == 5) { by = v.stage == 3 ? v.releaseK : v.oneShotK; to = 0.0f; over = 1e-4f; }
        if (v.stage == 4) { add = -v.fadeStep; over = 1e-7f; }   // (not 0: a tiny env has a step too small to reach it)

        if (v.modIn <= 1) {   // (counted on every hit, so a wheel that moves mid-hit lands on the same samples)
            if (moves) modulate(v);
            v.modIn = kModEvery + 1;
        }
        if (moves) until(v.modIn - 1);
        if (!v.swept) {
            if (v.coefIn <= 1) { updateFilter(v); v.coefIn = v.swept ? kCoefEvery : kCoefEvery + 1; }
            if (!v.swept) until(v.coefIn - 1);
        }

        m = read(v, x, m);
        if (h.drive > 0.0f) for (int i = 0; i < m; ++i) x[i] = softClip(x[i] * (1.0f + 4.0f * h.drive));
        filter(v, x, m);
        if (v.kind & kGrit) grit(v, x, m);
        float env = v.env;
        const float level = h.level, amp = v.ampMod, gl = v.gl, gr = v.gr;
        for (int i = 0; i < m; ++i) {
            env += add + (to - env) * by;
            if (env <= over) { v.on = false; break; }
            const float out = x[i] * env * level * amp;
            left[i] += out * gl;
            right[i] += out * gr;
        }
        v.env = env;
        if (sliceFades) fade(v, (float)(last / stride / sr_));

        v.modIn -= m;
        if (v.modIn < 1) v.modIn += kModEvery;
        if (!v.swept) { v.coefIn -= m; for (int i = 0; i < m; ++i) v.sweepT += dt; }
        if (v.releaseIn > 0) v.releaseIn -= m;
        if (v.cutIn > 0) v.cutIn -= m;
        left += m; right += m; frames -= m;
    }
}

// A slice whose end comes in this block with no next one there to cut it: past the end is that one's attack, so the voice turns back and fades over what it has
// just played. How many frames it rendered on the way there (0: nothing to do, render them all).
__attribute__((noinline)) int Sampler::sliceEnd(Voice& v, float* left, float* right, int frames) {
    if (v.h.mode == 2 || v.h.reverse || v.cutIn >= 0 || v.h.end >= (double)v.h.length - 1.0) return 0;   // (the last slice has nothing after it)
    const double stride = v.h.step * v.stepMul, left_ = (v.h.end - v.h.sliceTail - v.pos) / stride;
    if (left_ >= (double)frames) return 0;
    const int done = left_ > 0.0 ? (int)left_ : 0;
    renderSpans(v, left, right, done);
    v.h.reverse = true;
    v.h.start = 0.0;
    v.pos = fmax(0.0, v.pos - 2.0 * stride);   // (the frame before the last one played)
    fade(v, (float)(v.h.sliceTail / stride / sr_));
    return done;
}

void Sampler::renderVoice(Voice& v, float* left, float* right, int frames) {
    // The bend, a mover on CUTOFF, MOD WHL and AFTERT: with all at 0 (and the pitch and the cutoff back where they left them) modulate changes nothing, so there is nothing to ask of it
    const bool wheel = cutOf(v) != 0.0f || v.cutMul != 1.0f || bendOf(v) != 0.0f || v.stepMul != 1.0;
    wheelOn_ = wheel;
    if (v.cutShort && (v.stage == 1 || (v.h.mode == 1 && v.stage > 0 && v.stage < 4)) && (v.h.reverse ? v.pos - v.h.start : v.h.end - v.pos) <= v.tail) v.stage = 5;   // (to the block: the voice loop asks for a one-shot alone)
    const int done = v.h.cutLane && v.stage > 0 && v.stage < 4 ? sliceEnd(v, left, right, frames) : 0;
    renderSpans(v, left + done, right + done, frames - done);
}

void Sampler::render(float* left, float* right, int frames) {
    ageWas_[1] = ageWas_[0];
    ageWas_[0] = age_;
    pool_->fades_.play(this, left, right, frames);   // a voice the pool took from here fades out first
    for (int slot = 0; slot < kVoices; ++slot) {
        if (!v_[slot]) continue;
        renderVoice(*v_[slot], left, right, frames);
        if (!v_[slot]->on) drop(slot);   // the hit has ended: its voice goes back to the pool
    }
}

void SamplerPool::fadeOut(Sampler* from, Voice& v) {
    float* r = nullptr;
    float* l = fades_.take(from, r);
    if (!l) return;   // every fade busy (several steals at once): this one stops dead
    Voice tmp = v;    // rendered on a copy: the voice itself starts the new hit
    from->renderVoice(tmp, l, r, StealFades<Sampler>::kFrames);
    fades_.ramp(l);
}

}  // namespace audio
