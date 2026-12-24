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

// The voice loop, built again without the parts most hits leave out (perf audit W10, as COLOUR's run<P>): a plain or looped hit pays no test per
// sample for the rest. GRIT hits share one, and hits read twice a sample another (each loop is 3 to 4 KB of flash). Which loop a hit plays is fixed at its start (kindOf): the parts are the hit's and don't change while it sounds (renderAs).
enum : uint8_t { kLoop = 1, kGrit = 2, kFine = 4, kMove = 8 };   // LOOP mode (the fade into the turn, the wrap); the converter or clip; read twice a sample; MOD/GRIT moving it
// A hit that steps over more frames than this for each sample is read twice a sample and low-passed. Read once, what the sample holds above the
// new top of the band folds back as false tones (heard on the packs' hats, cymbals and foley from 5 semitones up; none heard up to an octave this
// way, half as many samples at two). Under it, a 48 kHz sample at its own pitch included, what folds is little and over 16 kHz.
constexpr double kFineFrom = 1.2;
static uint8_t kindOf(const SampleHit& h, float levels, bool moving) {
    return (uint8_t)((h.mode == 2 ? kLoop : 0) | (levels > 0.0f || h.srHz > 0.0f || h.clip > 0.0f ? kGrit : 0) | (h.step > kFineFrom ? kFine : 0) | (moving ? kMove : 0));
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
    h.loopCurve = (uint8_t)(lp[LP_CURVE] < 0 ? 0 : lp[LP_CURVE] > CURVE_MATCH ? CURVE_MATCH : lp[LP_CURVE]);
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

bool applySlice(SampleHit& h, const sounds::Pages* smp, const SliceMap& m, int slice, bool flip, int bpm, int laneIndex) {
    if (slice < 0 || slice >= m.count || m.frames != h.length || !h.smp || h.length < 2) return false;
    const Slice& s = m.s[slice];
    double end = slice + 1 < m.count ? m.s[slice + 1].start : m.frames - 1;
    if (end > h.length - 1) end = h.length - 1;
    if (s.start >= end) return false;
    h.step *= semitones(s.pitch);
    h.level *= s.level / 127.0f;
    h.reverse = h.reverse != ((s.flags & SLICE_REVERSE) != 0);
    if (flip) h.reverse = !h.reverse;
    if (sounds::smp(smp, PG_SLC, SLC_MODE) == SLICE_SYNC) h.mode = 0;   // the next slice ends it, not a gate
    h.sliceTail = h.mode == 2 ? 0.0 : 0.006 * h.smp->rate;           // (a slice that loops never reaches its end)
    h.start = h.reverse ? (s.start > h.sliceTail ? s.start - h.sliceTail : 0.0) : s.start;
    h.end = h.reverse ? end : (end + h.sliceTail < h.length - 1 ? end + h.sliceTail : h.length - 1);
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
}

void Sampler::drop(int slot) {
    Voice* v = v_[slot];
    if (!v) return;
    v->on = false;
    v_[slot] = nullptr;
    pool_->release(v);
}

bool Sampler::busy() const { return active() > 0 || pool_->fades_.playing(this) > 0; }

int Sampler::active() const {
    int n = 0;
    for (const Voice* v : v_) n += v != nullptr;
    return n;
}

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
static constexpr int kModEvery = 32;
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

template <int F>
void Sampler::renderAs(Voice& v, float* left, float* right, int frames) {
    const float dt = 1.0f / (float)sr_;
    const SampleHit& h = v.h;
    const float attackStep = v.attackStep, decayK = v.decayK, releaseK = v.releaseK, oneShotK = v.oneShotK, levels = v.levels, holdInc = v.holdInc;
    const double tail = v.tail;   // a one-shot ends by itself: its release starts this far before the end of the region
    const float mu = v.mu, lmuInv = v.lmuInv, gl = v.gl, gr = v.gr, hpA = v.hpA;
    const int16_t* const d = h.data;
    const uint32_t n = h.length;
    // what changes sample by sample lives in registers for the block (W10): the voice is read here and written back at the end. The few calls
    // that read or write it (the filter's coefficients, MOD) get it handed over around them
    bool on = v.on, swept = v.swept;
    int stage = v.stage, startIn = v.startIn, releaseIn = v.releaseIn, cutIn = v.cutIn, coefIn = v.coefIn, modIn = v.modIn;
    float env = v.env, fadeStep = v.fadeStep, sweepT = v.sweepT, ampMod = v.ampMod;
    float k = v.k, a1 = v.a1, a2 = v.a2, a3 = v.a3, ic1 = v.ic1, ic2 = v.ic2, hpX = v.hpX, hpY = v.hpY, holdVal = v.holdVal, holdPhase = v.holdPhase;
    constexpr bool fine = (F & kFine) != 0;
    const bool loops = (F & kLoop) && (F == kLoop || h.mode == 2);   // (the loops that several kinds share ask)
    float w0 = v.half[0], w1 = v.half[1], w2 = v.half[2], w3 = v.half[3], w4 = v.half[4];
    double pos = v.pos, stride = h.step * v.stepMul;   // in double: a float has too few bits for a place in a long sample
    double hop = fine ? stride * 0.5 : stride;         // from one read to the next
    const auto fade = [&](float seconds) {   // Sampler::fade on the registers
        if (!on) return;
        stage = 4;
        const float m = seconds * (float)sr_;
        fadeStep = env / (m > 1 ? m : 1);
    };
    const auto sampleAt = [&](double at) {   // the sample at a position: 4-point Hermite (W20; a straight line between two frames aliased pitched up)
        const uint32_t i = (uint32_t)at;
        const float f = (float)(at - i);
        float x0, x1, x2, x3;
        if (i >= 1 && i + 2 < n) { const int16_t* q = d + i - 1; x0 = q[0]; x1 = q[1]; x2 = q[2]; x3 = q[3]; }
        else {   // the first and last frames: the edge frame stands in for the ones past it
            const uint32_t last = n - 1, i1 = i < n ? i : last;
            x0 = d[i1 > 0 ? i1 - 1 : 0]; x1 = d[i1]; x2 = d[i + 1 < n ? i + 1 : last]; x3 = d[i + 2 < n ? i + 2 : last];
        }
        // (Catmull-Rom in de Soras' factoring: 9 adds and multiplies)
        const float c = (x2 - x0) * 0.5f, v = x1 - x2, w = c + v, a = w + v + (x3 - x1) * 0.5f, b = w + a;
        return (((a * f - b) * f + c) * f + x1) * (1.0f / 32768.0f);
    };
    for (int i = 0; i < frames && on; ++i) {
        if (cutIn >= 0 && cutIn-- == 0) fade(v.cutSecs);
        if (stage == 0) {
            if (startIn > 0) { --startIn; if (releaseIn > 0) --releaseIn; continue; }
            stage = 1;
        }
        if (releaseIn == 0 && stage < 3) stage = 3;
        if (releaseIn >= 0) --releaseIn;
        // the envelope
        switch (stage) {
            case 1: env += attackStep; if (env >= 1.0f) { env = 1.0f; stage = 2; } break;
            case 2: env += (h.sustain - env) * decayK; break;
            case 3: env -= env * releaseK; if (env < 1e-4f) on = false; break;
            case 4: env -= fadeStep; if (env <= 1e-7f) { env = 0; on = false; } break;   // (not 0: a tiny env has a step too small to reach it)
        }
        if (!on) break;
        if (h.cutLane && h.mode != 2 && stage < 4) {   // a slice fades to nothing in its tail
            const double left_ = h.reverse ? pos - h.start : h.end - pos;
            if (left_ <= h.sliceTail) fade((float)(left_ / stride / sr_));
        }
        else if (h.mode == 0 && stage < 3) {
            const double left_ = h.reverse ? pos - h.start : h.end - pos;
            if (left_ <= tail && stage == 2) stage = 5;   // the one-shot's own release (after its attack)
        }
        if (stage == 5) { env -= env * oneShotK; if (env < 1e-4f) { on = false; break; } }
        if (--modIn <= 0) {   // (counted on every hit, so a wheel that moves mid-hit lands on the same samples)
            if (v.kind & kMove || wheelOn_) {
                modulate(v);
                stride = h.step * v.stepMul;
                hop = fine ? stride * 0.5 : stride;
                ampMod = v.ampMod;
                swept = v.swept;
            }
            modIn = kModEvery;
        }
        // the sample: one read, or two for a hit pitched up
        float x = 0.0f, before = 0.0f;
        int reads = fine ? 2 : 1;   // count-ok: the half-band below takes two
        do {
            before = x;
            x = sampleAt(pos);
            const double fadeLen = loops ? h.loopFade : 0.0;
            if (loops && fadeLen > 0.0) {   // nearing the turn: the end fades out as what leads up to the turn fades in, so the jump lands between two of the same sample
                const double left_ = h.reverse ? pos - h.start : h.end - pos;
                if (left_ < fadeLen) {
                    const float t = 1.0f - (float)(left_ / fadeLen);
                    const float y = sampleAt(h.reverse ? pos + h.loopLen : pos - h.loopLen);
                    float a_ = 1.0f - t, b_ = t;                                                     // LINEAR, for sounds in step: the level stays
                    if (h.loopCurve == CURVE_POWER) { a_ = quarterSine(a_); b_ = quarterSine(b_); }  // for sounds out of step: the power stays
                    else if (h.loopCurve == CURVE_LOG) { a_ = 1.0f - t * t; b_ = t * (2.0f - t); }   // the new sound arrives early, the old leaves late
                    else if (h.loopCurve == CURVE_MATCH) {                                           // the power stays, however alike the two are
                        const float over = sqrtf(a_ * a_ + b_ * b_ + 2.0f * h.loopCorr * a_ * b_);
                        a_ /= over;
                        b_ /= over;
                    }
                    x = x * a_ + y * b_;
                }
            }
            pos += h.reverse ? -hop : hop;
            const double past = h.reverse ? h.start - pos : pos - h.end;
            if (past > 0.0) {
                if (loops && h.loopLen > 0) {   // back by a lap (LOOP ERROR: by a little more, a different little each time)
                    const double into = fmod(past, h.loopLen) + (h.loopErr > 0.0f && h.loopLen > 64.0 ? 0.02 * h.loopErr * h.loopLen * (0.5 + 0.5 * jitter(v)) : 0.0);
                    pos = h.reverse ? fmax(0.0, h.loopTurn - into) : h.loopTurn + into;
                } else on = false;
            }
        } while (--reads > 0 && on);
        if (fine) {   // a half-band low-pass over the last seven reads (its other taps are 0)
            const float now = x;
            x = 0.5f * w3 + (9.0f / 32.0f) * (w2 + w4) - (1.0f / 32.0f) * (w0 + now);
            w0 = w2; w1 = w3; w2 = w4; w3 = before; w4 = now;
        }
        // drive, filter, high-pass
        if (h.drive > 0.0f) x = softClip(x * (1.0f + 4.0f * h.drive));
        if (!swept && --coefIn <= 0) {
            v.sweepT = sweepT;
            updateFilter(v);
            coefIn = 16;
            k = v.k; a1 = v.a1; a2 = v.a2; a3 = v.a3;
            swept = v.swept;
        }
        sweepT += dt;
        const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        float y = h.model == 0 ? v2 : h.model == 1 ? v1 : x - k * v1 - v2;
        if (h.hpf > 0.0f) { const float hp = hpA * (hpY + y - hpX); hpX = y; hpY = hp; y = hp; }
        // the converter: bits and rate, mixed with the clean signal
        if ((F & kGrit) && (levels > 0.0f || h.srHz > 0.0f)) {
            float z = y;
            const auto quantise = [&](float in) {
                if (levels <= 0.0f) return in;
                if (mu <= 0.0f) return floorf(in * levels + 0.5f) / levels;
                const float a = fabsf(in) > 1.0f ? 1.0f : fabsf(in);   // mu-law: the steps are fine where the sound is quiet
                const float c = floorf(fastLog2(1.0f + mu * a) * lmuInv * levels + 0.5f) / levels;
                return copysignf((fastExp2(c / lmuInv) - 1.0f) / mu, in);
            };
            if (h.srHz > 0.0f) {   // (the steps only change at a capture)
                holdPhase += holdInc;
                if (holdPhase >= 1.0f) { holdPhase -= 1.0f; holdVal = quantise(y); }
                z = holdVal;
            } else z = quantise(y);
            y = y + (z - y) * h.gritMix;
        }
        if ((F & kGrit) && h.clip > 0.0f) y = y + (softClip(y * (1.0f + 4.0f * h.clip)) - y) * h.gritMix;
        const float out = y * env * h.level * ampMod;
        left[i] += out * gl;
        right[i] += out * gr;
    }
    v.on = on; v.swept = swept;
    v.stage = stage; v.startIn = startIn; v.releaseIn = releaseIn; v.cutIn = cutIn; v.coefIn = coefIn; v.modIn = modIn;
    v.env = env; v.fadeStep = fadeStep; v.sweepT = sweepT; v.ampMod = ampMod;
    v.k = k; v.a1 = a1; v.a2 = a2; v.a3 = a3; v.ic1 = ic1; v.ic2 = ic2; v.hpX = hpX; v.hpY = hpY; v.holdVal = holdVal; v.holdPhase = holdPhase;
    v.pos = pos;
    if (fine) { v.half[0] = w0; v.half[1] = w1; v.half[2] = w2; v.half[3] = w3; v.half[4] = w4; }
}

// (picked in renderVoice: plain, LOOP, GRIT, read twice)
const Sampler::RenderFn Sampler::kRender[] = {
    &Sampler::renderAs<0>, &Sampler::renderAs<kLoop>, &Sampler::renderAs<kLoop | kGrit>, &Sampler::renderAs<kLoop | kGrit | kFine>,
};

// A slice whose end comes in this block with no next one there to cut it: past the end is that one's attack, so the voice turns back and fades over what it has
// just played. How many frames it rendered on the way there (0: nothing to do, render them all).
__attribute__((noinline)) int Sampler::sliceEnd(Voice& v, float* left, float* right, int frames, RenderFn render) {
    if (v.h.mode == 2 || v.h.reverse || v.cutIn >= 0 || v.h.end >= (double)v.h.length - 1.0) return 0;   // (the last slice has nothing after it)
    const double stride = v.h.step * v.stepMul, left_ = (v.h.end - v.h.sliceTail - v.pos) / stride;
    if (left_ >= (double)frames) return 0;
    const int done = left_ > 0.0 ? (int)left_ : 0;
    (this->*render)(v, left, right, done);
    v.h.reverse = true;
    v.h.start = 0.0;
    v.pos = fmax(0.0, v.pos - 2.0 * stride);   // (the frame before the last one played)
    fade(v, (float)(v.h.sliceTail / stride / sr_));
    return done;
}

void Sampler::renderVoice(Voice& v, float* left, float* right, int frames) {
    // The bend, a mover on CUTOFF, MOD WHL and AFTERT: with all at 0 (and the pitch and the cutoff back where they left them) modulate changes nothing, so the hit plays the still loop
    const bool wheel = cutOf(v) != 0.0f || v.cutMul != 1.0f || bendOf(v) != 0.0f || v.stepMul != 1.0;
    wheelOn_ = wheel;
    if (v.cutShort && (v.stage == 1 || (v.h.mode == 1 && v.stage > 0 && v.stage < 4)) && (v.h.reverse ? v.pos - v.h.start : v.h.end - v.pos) <= v.tail) v.stage = 5;   // (to the block: the voice loop asks for a one-shot alone)
    const int loop = v.kind & kFine ? 3 : v.kind & kGrit ? 2 : v.kind & kLoop;   // (its place in kRender; not inside the call: gcc's sanitizer misreads that)
    const int done = v.h.cutLane && v.stage > 0 && v.stage < 4 ? sliceEnd(v, left, right, frames, kRender[loop]) : 0;
    (this->*kRender[loop])(v, left + done, right + done, frames - done);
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
