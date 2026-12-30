// The sound side on the host: the sampler, the patch map and the instrument.
#include <memory>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include <functional>
#include <string>
#include <vector>

#include "core/capacity/Voices.h"
#include "HostServices.h"
#include "PresetHost.h"
#include "app/PresetSound.h"
#include "app/KitSwap.h"
#include "app/SlotKitSamples.h"
#include "app/Model.h"
#include "app/Roles.h"
#include "app/SampleLib.h"
#include "audio/Instrument.h"
#include "app/ProjectFile.h"
#include "audio/Sampler.h"
#include "audio/Sounds.h"
#include "core/Capacity.h"
#include "audio/Recorder.h"
#include "audio/SongExport.h"
#include "fx/FxSection.h"
#include "midi/ControlMap.h"
#include "midi/MidiOutRing.h"

#include "LaneEd.h"
#include "engines/Amp.h"
#include "engines/Fm.h"
#include "engines/Modal.h"
#include "engines/Prism.h"
#include "engines/Registry.h"
#include "engines/String.h"
#include "app/Toasts.h"
#include "app/Deck.h"
#include "app/FxParams.h"

using namespace app;
using namespace laneed;
using audio::SampleHit;
using audio::makeHit;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) {
        ++fails;
        printf("FAIL %s\n", m.c_str());
    }
}
static bool near(double a, double b, double tol) { return fabs(a - b) <= tol; }

static double rms(const std::vector<float>& x, size_t a, size_t b) {
    double s = 0;
    for (size_t i = a; i < b && i < x.size(); ++i) s += x[i] * x[i];
    return sqrt(s / (double)(b > a ? b - a : 1));
}

// at their defaults, as makeHit reads them
struct SamplerPages {
    int16_t smp[kLanePages][kParamsPerPage];
    SamplerPages() { defaultLanePages(smp); }
    int16_t& smpParam(int page, int i) { return smp[lanePageIndex(page)][i]; }
};

static void testHits(const SampleLib& lib) {
    SamplerPages ln;
    ln.smpParam(PG_SMP, 0) = 0;
    SampleHit h;
    const double dur = lib.items[0].length;
    ok(makeHit(ln.smp, nullptr, 0, 0, 100, lib, 44100.0, h), "a hit from the lane's pages");
    ok(near(h.start, 0, 1e-9) && near(h.end, dur - 1, 1) && h.mode == 0, "one-shot plays the whole sample");
    {   // the file's own level (TAGS.TXT) is on every hit
        std::unique_ptr<SampleLib> some(new SampleLib(lib));
        SampleHit up;
        some->items[0].level = -12;
        ok(makeHit(ln.smp, nullptr, 0, 0, 100, *some, 44100.0, up) && near(up.level / h.level, 0.5012, 1e-3),
           "-12 half dBs halve a hit");
    }
    {   // a sample just picked, still being read from the card: the one the lane had, until the new one is whole
        std::unique_ptr<SampleLib> some(new SampleLib(lib));
        SampleItem& picked = some->items[0];
        const int16_t* data = picked.data;
        picked.data = nullptr;
        ok(!makeHit(ln.smp, nullptr, 0, 0, 100, *some, 44100.0, h),
           "a sample with no audio and none to stand in is silent");
        picked.standIn = 2;
        ok(makeHit(ln.smp, nullptr, 0, 0, 100, *some, 44100.0, h) && h.data == lib.items[1].data &&
               h.length == lib.items[1].length,
           "the lane keeps the sample it had");
        some->items[1].data = nullptr;
        ok(!makeHit(ln.smp, nullptr, 0, 0, 100, *some, 44100.0, h), "which may be gone as well");
        picked.data = data;
        ok(makeHit(ln.smp, nullptr, 0, 0, 100, *some, 44100.0, h) && h.data == data,
           "and the new one plays once it is whole");
    }
    {   // dsp::velGain, the engines' own curve
        const int16_t sens = ln.smpParam(PG_SAMP, 4);
        ln.smpParam(PG_SAMP, 4) = 0;
        SampleHit ghost, accent;
        ok(makeHit(ln.smp, nullptr, 0, 0, 100, lib, 44100.0, h) &&
               makeHit(ln.smp, nullptr, 0, 0, 56, lib, 44100.0, ghost) &&
               makeHit(ln.smp, nullptr, 0, 0, 124, lib, 44100.0, accent),
           "three hits");
        ok(near(accent.level / h.level, 1.5376, 1e-3) && near(ghost.level / h.level, 0.3136, 1e-3),
           "an accent is 3.7 dB over a normal hit, a ghost note 10 dB under");
        ln.smpParam(PG_SAMP, 4) = sens;
    }
    ln.smpParam(PG_SMP, 1) = 64;
    makeHit(ln.smp, nullptr, 0, 0, 100, lib, 44100.0, h);
    ok(near(h.start, 64 / 127.0 * dur, 1e-6), "START offsets playback");
    Lock lk{lockKey(PG_SMP, 1), 0, 100};
    makeHit(ln.smp, &lk, 1, 0, 100, lib, 44100.0, h);
    ok(near(h.start, 100 / 127.0 * dur, 1e-6), "a p-lock replaces START for that hit only");
    makeHit(ln.smp, nullptr, 0, 0, 100, lib, 44100.0, h);
    ok(near(h.start, 64 / 127.0 * dur, 1e-6), "the next hit uses the lane's own START again");
    ln.smpParam(PG_SMP, 1) = 0;
    makeHit(ln.smp, nullptr, 0, 12, 100, lib, 44100.0, h);
    ok(near(h.step, 2.0, 1e-9), "+12 semitones doubles the rate");
    Lock lp{lockKey(PG_SMP, 4), 0, -12};
    makeHit(ln.smp, &lp, 1, 0, 100, lib, 44100.0, h);
    ok(near(h.step, 0.5, 1e-9), "a pitch lock of -12 halves it");
    ln.smpParam(PG_SMP, 6) = 1;
    ln.smpParam(PG_SMP, 2) = 100;
    makeHit(ln.smp, nullptr, 0, 0, 100, lib, 44100.0, h);
    ok(h.reverse && near(h.end, 100 / 127.0 * dur, 1e-6), "reverse plays END to START");
    ln.smpParam(PG_SMP, 6) = 0;
    ln.smpParam(PG_SMP, 3) = 2;
    ln.smpParam(PG_SMP, 1) = 20;
    ln.smpParam(PG_SMP, 2) = 80;
    makeHit(ln.smp, nullptr, 0, 0, 100, lib, 44100.0, h);
    ok(h.mode == 2 && near(h.start, 20 / 127.0 * dur, 1e-6) && near(h.end, 80 / 127.0 * dur, 1e-6),
       "loop mode loops START..END");
    Lock ls{lockKey(PG_SMP, 0), 0, 2};
    makeHit(ln.smp, &ls, 1, 0, 100, lib, 44100.0, h);
    ok(h.smp == &lib.items[2], "a sample lock (SMP:0) plays that step's own sample");
    Lock bad{lockKey(PG_SMP, 0), 0, 999};
    makeHit(ln.smp, &bad, 1, 0, 100, lib, 44100.0, h);
    ok(h.smp == &lib.items[lib.count - 1],
       "a sample number past the library is held to the last sample (a project from another card)");
}

// What a pitched-up sample holds above the new top of the band must not fold back as a false tone.
static void testSamplerPitchedUp() {
    constexpr int kFrames = 44100;
    static int16_t tone[2][kFrames];
    for (int i = 0; i < kFrames; ++i) {
        tone[0][i] = (int16_t)(16000 * sin(2 * M_PI * 3000.0 / 44100.0 * i));   // 6 kHz an octave up
        tone[1][i] = (int16_t)(16000 * sin(2 * M_PI * 18000.0 / 44100.0 * i));   // 36 kHz: folds to 8.1 kHz
    }
    const auto loud = [&](const int16_t* data, double step, bool reverse, int mode) {
        SampleHit h;
        h.data = data;
        h.length = kFrames;
        h.start = 0;
        h.end = kFrames - 1;
        h.step = step;
        h.reverse = reverse;
        h.mode = (uint8_t)mode;
        h.loopTurn = 0;
        h.loopLen = h.end;
        h.attack = 0.001f;
        h.decayTau = 1.0f;
        h.sustain = 1.0f;
        h.releaseTau = 0.05f;
        h.level = 1.0f;
        h.cutoff = h.peak = 18000;
        h.q = 0.7f;
        h.bits = 16;
        audio::Sampler s;
        s.init(44100.0);
        s.start(h, 1, 0);
        double sum = 0;
        for (int b = 0; b < 200; ++b) {
            float l[32] = {}, r[32] = {};
            s.render(l, r, 32);
            if (b >= 50)
                for (const float x : l) sum += (double)x * x;
        }
        return sqrt(sum / (150 * 32));
    };
    for (const bool reverse : {false, true})
        for (const int mode : {0, 2}) {
            const double was = loud(tone[0], 1.0, reverse, mode), kept = loud(tone[0], 2.0, reverse, mode),
                         folded = loud(tone[1], 2.0, reverse, mode);
            ok(near(kept / was, 1.0, 0.06), "a tone an octave up keeps its level");
            ok(folded < kept * 0.05, "a tone pitched past the top of the band does not fold back");
        }
}

static void testSamplerBend() {
    constexpr int kFrames = 44100;
    static int16_t tone[kFrames];
    for (int i = 0; i < kFrames; ++i) tone[i] = (int16_t)(16000 * sin(2 * M_PI * 1000.0 / 44100.0 * i));
    SampleHit h;
    h.data = tone;
    h.length = kFrames;
    h.start = 0;
    h.end = kFrames - 1;
    h.step = 1.0;
    h.mode = 0;
    h.attack = 0.001f;
    h.decayTau = 10.0f;
    h.sustain = 1.0f;
    h.releaseTau = 0.05f;
    h.level = 1.0f;
    h.cutoff = h.peak = 18000;
    h.q = 0.7f;
    h.bits = 16;
    audio::Sampler s;
    s.init(44100.0);
    s.start(h, 1, 0);
    const auto hz = [&] {   // over 8,000 samples, by the rises through 0
        int rises = 0;
        float was = 0.0f;
        for (int b = 0; b < 250; ++b) {
            float l[32] = {}, r[32] = {};
            s.render(l, r, 32);
            for (const float x : l) {
                rises += was < 0.0f && x >= 0.0f;
                was = x;
            }
        }
        return rises * 44100.0 / (250 * 32);
    };
    const double still = hz();
    s.setBend(1.0f / 6.0f);
    const double up = hz();
    s.setBend(0.0f);
    const double back = hz();
    ok(near(up / still, 1.1225, 0.01) && near(back / still, 1.0, 0.01),
       "a bend of two semitones moves a playing sample, and 0 lets it go: " + std::to_string(up / still) + ", " +
           std::to_string(back / still));
}

static void testSamplerPool(const SampleLib& lib) {
    SamplerPages ln;
    SampleHit h;
    makeHit(ln.smp, nullptr, 0, 0, 120, lib, 44100.0, h);   // a one-shot kick, about a second
    audio::Sampler alone, a, b;
    alone.init(44100.0);
    audio::SamplerPool pool;
    pool.init(cap::kSamplerVoices);
    a.init(44100.0, &pool);
    b.init(44100.0, &pool);
    float l0[32], r0[32], l1[32], r1[32], lb[32], rb[32];
    bool same = true, counted = true;
    for (int blk = 0; blk < 6000; ++blk) {
        // B keeps taking and freeing voices, so A's hits land on voices B has played
        if (blk % 23 == 0) b.start(h, 6, blk % 32);
        if (blk % 97 == 3) {
            alone.start(h, 4, 7);
            a.start(h, 4, 7);
        }
        memset(l0, 0, sizeof l0);
        memset(r0, 0, sizeof r0);
        memset(l1, 0, sizeof l1);
        memset(r1, 0, sizeof r1);
        memset(lb, 0, sizeof lb);
        memset(rb, 0, sizeof rb);
        alone.render(l0, r0, 32);
        b.render(lb, rb, 32);
        a.render(l1, r1, 32);
        same = same && memcmp(l0, l1, sizeof l0) == 0 && memcmp(r0, r1, sizeof r0) == 0;
        counted = counted && pool.inUse() == a.active() + b.active();
    }
    ok(same, "a sampler sharing the pool sounds bit for bit as one with its own voices");
    ok(counted, "the pool's voices in use are the samplers' sounding hits");
    ok(pool.steals() == 0, "no steal while the pool has voices");
    audio::SamplerPool full;
    full.init(cap::kSamplerVoices);
    audio::Sampler s[3];
    for (auto& x : s) x.init(44100.0, &full);
    static_assert(3 * audio::Sampler::kVoices > cap::kSamplerVoices, "the test asks for more than the pool has");
    for (int k = 0; k < audio::Sampler::kVoices; ++k)
        for (auto& x : s) ok(x.start(h, audio::Sampler::kVoices, 0) >= 0, "a hit starts with the pool full");
    ok(full.inUse() == cap::kSamplerVoices && s[0].active() + s[1].active() + s[2].active() == cap::kSamplerVoices,
       "the pool hands out what it has, no more");
    ok(full.steals() > 0, "the hits past the pool took sounding voices");
    for (int k = 0; k < 10; ++k)
        for (auto& x : s) {
            memset(lb, 0, sizeof lb);
            x.render(lb, rb, 32);
        }
    s[1].stopAll();
    for (auto& x : s) {
        memset(lb, 0, sizeof lb);
        x.render(lb, rb, 32);
    }
    const int a1 = s[1].active(), a2 = s[2].active();
    ok(a1 > 0, "sampler 1's hits are still fading");
    s[0].start(h, audio::Sampler::kVoices, 0);
    ok(s[1].active() == a1 - 1 && s[2].active() == a2,
       "with no voice free a hit takes a fading voice, not a sounding one");
    for (int k = 0; k < 44100 * 3 / 32; ++k)
        for (auto& x : s) {
            memset(lb, 0, sizeof lb);
            memset(rb, 0, sizeof rb);
            x.render(lb, rb, 32);
        }
    ok(full.inUse() == 0, "the voices come back to the pool when their hits end");
    audio::SamplerPool one;
    one.init(1);
    audio::Sampler x, y;
    x.init(44100.0, &one);
    y.init(44100.0, &one);
    x.start(h, 4, 0);
    for (int k = 0; k < 20; ++k) {
        memset(l0, 0, sizeof l0);
        memset(r0, 0, sizeof r0);
        x.render(l0, r0, 32);
    }
    const float last = l0[31];
    ok(y.start(h, 4, 0) >= 0 && one.steals() == 1, "the second sampler's hit takes the only voice");
    ok(x.active() == 0 && x.busy(), "the sampler it left still plays the fade-out");
    double e0 = 0, e1 = 0;
    float first = 0;
    for (int k = 0; k < 4; ++k) {
        memset(l0, 0, sizeof l0);
        memset(r0, 0, sizeof r0);
        memset(lb, 0, sizeof lb);
        memset(rb, 0, sizeof rb);
        x.render(l0, r0, 32);
        y.render(lb, rb, 32);
        if (k == 0) first = l0[0];
        for (int i = 0; i < 32; ++i) (k < 2 ? e0 : e1) += (double)l0[i] * l0[i];
    }
    ok(e0 > 0 && e1 == 0 && !x.busy(), "the stolen hit fades out over 64 samples, then silence");
    ok(fabsf(first - last) < 0.5f * fabsf(last) + 0.05f, "the fade starts where the hit was");
}

static void testSampler(const SampleLib& lib) {
    SamplerPages ln;
    SampleHit h;
    makeHit(ln.smp, nullptr, 0, 0, 120, lib, 44100.0, h);   // Kick 808, one-shot
    audio::Sampler s;
    s.init(44100.0);
    std::vector<float> L(44100 * 2), R(44100 * 2);
    const int32_t a = s.start(h, 4, 10);
    ok(a >= 0, "a hit starts");
    s.release(a, 100);   // a one-shot ignores the gate
    for (size_t off = 0; off < L.size(); off += 32) s.render(&L[off], &R[off], 32);
    const size_t len = lib.items[0].length;
    ok(rms(L, 0, 10) == 0.0 && rms(L, 10, 2000) > 0.01, "the hit starts at its offset (10 samples in)");
    ok(rms(L, len / 2, len / 2 + 2000) > 0.001, "a one-shot plays on after its gate");
    ok(rms(L, len + 2000, len + 6000) < 1e-6 && s.active() == 0, "and stops at the end of the sample");
    std::fill(L.begin(), L.end(), 0.0f);
    std::fill(R.begin(), R.end(), 0.0f);
    ln.smpParam(PG_SMP, 3) = 1;
    ln.smpParam(PG_SAMP, 3) = 10;   // a short release
    makeHit(ln.smp, nullptr, 0, 0, 120, lib, 44100.0, h);
    const int32_t g = s.start(h, 4, 0);
    s.release(g, 2205);
    for (size_t off = 0; off < 44100; off += 32) s.render(&L[off], &R[off], 32);
    ok(rms(L, 1000, 2000) > 0.01 && rms(L, 8000, 9000) < 1e-3, "gated: the hit fades after its gate (50 ms)");
    {
        SamplerPages two;
        SampleHit x, y;
        makeHit(two.smp, nullptr, 0, 0, 120, lib, 44100.0, x);
        two.smpParam(PG_SMP, 0) = 1;
        makeHit(two.smp, nullptr, 0, 0, 120, lib, 44100.0, y);
        ok(x.data != y.data, "two hits on two samples");
        audio::Sampler m;
        m.init(44100.0);
        m.start(x, 4, 0);
        m.start(y, 4, 0);
        m.render(&L[0], &R[0], 32);
        m.stopReading(x.data + x.length, x.data + x.length);
        for (int k = 1; k < 12; ++k) m.render(&L[k * 32], &R[k * 32], 32);
        ok(m.active() == 2, "nothing reads in the range: both play on");
        m.stopReading(x.data, x.data + 1);
        for (int k = 12; k < 23; ++k) m.render(&L[k * 32], &R[k * 32], 32);
        ok(m.active() == 1,
           "the one that reads there is gone in 8 ms, the other plays on: " + std::to_string(m.active()));
    }
    ln.smpParam(PG_SMP, 3) = 0;
    ln.smpParam(PG_SAMP, 7) = 1;
    makeHit(ln.smp, nullptr, 0, 0, 120, lib, 44100.0, h);
    audio::Sampler c;
    c.init(44100.0);
    c.start(h, 4, 0);
    std::fill(L.begin(), L.end(), 0.0f);
    for (int k = 0; k < 10; ++k) c.render(&L[k * 32], &R[k * 32], 32);
    c.start(h, 4, 0);
    for (int k = 10; k < 30; ++k) c.render(&L[k * 32], &R[k * 32], 32);
    ok(c.active() == 1, "choke group: the first hit is cut when the second starts");
    ln.smpParam(PG_SAMP, 7) = 0;
    makeHit(ln.smp, nullptr, 0, 0, 120, lib, 44100.0, h);
    audio::Sampler n;
    n.init(44100.0);
    n.start(h, 4, 0);
    n.start(h, 4, 0);
    for (int k = 0; k < 30; ++k) n.render(&L[k * 32], &R[k * 32], 32);
    ok(n.active() == 2, "without a choke group both ring");
    audio::Sampler v;
    v.init(44100.0);
    for (int k = 0; k < 4; ++k) {
        v.start(h, 2, 0);
        v.render(&L[0], &R[0], 32);
    }
    for (int k = 0; k < 20; ++k) v.render(&L[0], &R[0], 32);
    ok(v.active() <= 2, "a sampler part never holds more voices than it has: " + std::to_string(v.active()));
    const int32_t stale = v.start(h, 2, 0);
    for (int k = 0; k < 4; ++k) v.start(h, 2, 0);
    for (int k = 0; k < 20; ++k) v.render(&L[0], &R[0], 32);
    v.release(stale, 0);
    ok(v.active() >= 1, "a stale handle does not release a later hit");
}

// audio/Resolver.h: eff follows base a block later; a note's locks must resolve over eff exactly as makePatch laid
// them.
static void testResolver() {
    Project* pj = new Project;
    makeDefaultProject(*pj);
    audio::Resolver res;
    res.bind(*pj);
    ok(res.recompose() == 0, "bound: eff is base, nothing moved");
    partEd(*pj, 2).pages[PG_FLT1][1] = 17;
    pj->sounds[5].voices = 3;   // a head word (COLOUR and the listen points are not watched: Resolver::kWatched)
    ok(audio::sounds::pagesOf(res.eff(2))[PG_FLT1][1] != 17, "eff waits for the block");
    const uint32_t g2 = res.generation(2), g0 = res.generation(0);
    const uint32_t moved = res.recompose();
    ok(moved == ((1u << 2) | (1u << 5)), "the two sounds that moved, and no other");
    ok(res.generation(2) == g2 + 1 && res.generation(0) == g0,
       "a generation moves with its sound's eff, and only then");
    ok(memcmp(&res.eff(2), &pj->sounds[2], 4 * audio::Resolver::kWatched) == 0 &&
           memcmp(&res.eff(5), &pj->sounds[5], 4 * audio::Resolver::kWatched) == 0,
       "eff is base again");
    const int w = (int)((offsetof(Sound, params) + (PG_FLT1 * kParamsPerPage + 1) * sizeof(int16_t)) / 4);
    const int wv = (int)(offsetof(Sound, voices) / 4);
    ok(res.dirty(2) == (1ull << w) && res.dirty(5) == (1ull << wv) && res.dirty(0) == 0,
       "dirty bits: the one word each that moved");
    ok(res.recompose() == 0 && res.dirty(2) == 0, "and the next block, none");
    {
        const auto turn = [&] {
            for (Sound& s : pj->sounds) {
                ++s.params[3];
                ++s.colour[engines::colour::REVERB];
            }
        };
        const uint32_t whole = (1u << kSounds) - 1;
        turn();
        uint32_t seen = 0;
        int blocks = 0, most = 0;
        for (; seen != whole && blocks < kSounds; ++blocks) {
            const uint32_t m = res.recompose(kSounds, res.inTurn());
            most = std::max(most, __builtin_popcount(m));
            seen |= m;
        }
        ok(blocks == (kSounds + audio::Resolver::kLooks - 1) / audio::Resolver::kLooks &&
               most == audio::Resolver::kLooks,
           "in turn: every sound is seen in one round");
        for (int s = 0; s < kSounds; ++s)
            ok(memcmp(&res.eff(s), &pj->sounds[s], 4 * audio::Resolver::kWatched) == 0, "... and plays as it was set");
        for (int s = 0; s < kSounds; ++s) {
            const uint8_t was = pj->sounds[s].voices;
            pj->sounds[s].voices = (uint8_t)(1 + pj->sounds[s].voices % 4);
            ok(res.recompose(kSounds, res.inTurn()) == 1u << s, "a sound's head never waits its turn");
            pj->sounds[s].voices = was;
            res.recompose();
        }
        (void)res.fx();
        pj->fx.reverb[0] ^= 1;
        blocks = 0;
        do res.recompose(kSounds, res.inTurn());
        while (++blocks < kSounds && res.fx().reverb[0] != pj->fx.reverb[0]);
        ok(blocks <= kSounds / audio::Resolver::kLooks, "the shared effects' knobs within the round too");
        turn();
        ok(res.recompose() == whole, "asked for all: all of them, at once");
        pj->fx.reverb[0] ^= 1;
        turn();
        res.lift(pj->fx);
        ok(res.recompose(kSounds, res.inTurn()) == whole && res.fx().reverb[0] == pj->fx.reverb[0],
           "a sound laid on or taken off: no turns in that block");
    }
    {
        const auto turn = [&](int by) {
            for (int s : {1, 4, 8}) pj->sounds[s].params[2] = (int16_t)(pj->sounds[s].params[2] + by);
        };
        turn(5);
        ok(res.recompose(0) == 0, "no room: every lane waits");
        ok(res.recompose(1) == 1u << 1 && res.recompose(1) == 1u << 4, "then one a block");
        turn(5);
        ok(res.recompose(1) == 1u << 8 && res.recompose(1) == 1u << 1, "a pedal that moves on starves no lane");
        pj->sounds[4].voices = 2;
        const uint32_t g = res.generation(6);
        pj->sounds[6].colour[engines::colour::FILTER] = 300;
        ok(res.recompose(0) == ((1u << 4) | (1u << 6)) && res.generation(6) == g,
           "VOICES and COLOUR follow at once, and COLOUR is no part of a patch");
        ok(res.dirtyColour(6) >> engines::colour::FILTER & 1, "the COLOUR knob that moved is named");
        res.recompose();
        ok(memcmp(&res.eff(8), &pj->sounds[8], 4 * audio::Resolver::kWatched) == 0, "and all are there in the end");
    }
    const Lock locks[3] = {{lockKey(PG_FLT1, 1), 0, 90}, {lockKey(PG_GLOB, 0), 0, 1}, {lockKey(PG_AMP, 3), 0, 40}};
    Sound locked;
    res.resolve(2, locks, 3, locked);
    ok(locked.params[lockKey(PG_FLT1, 1)] == 90 && locked.params[lockKey(PG_AMP, 3)] == 40 &&
           locked.params[lockKey(PG_GLOB, 0)] == 1,
       "a note's locks lay on eff: every engine parameter, 64 to 71 too (release review A18; only a sampler has a GLOBAL page there)");
    {
        bool all = true;
        for (int k = 0; k < cap::kSoundParams; ++k) {
            const Lock one{(uint8_t)k, 0, 77};
            Sound o;
            res.resolve(2, &one, 1, o);
            all = all && o.params[k] == 77;
        }
        ok(all, "a lock on any engine parameter index reaches the note's patch");
    }
    // the sends: each sound's DELAY and REVERB from its COLOUR, the chorus from its column
    auto plain = [&] {
        bool same = memcmp(res.fx().delay, pj->fx.delay, sizeof pj->fx.delay) == 0 &&
            memcmp(res.fx().amp, pj->fx.amp, sizeof pj->fx.amp) == 0;
        for (int p = 0; p < kSounds; ++p)
            for (int e = 0; e < kSendsUsed; ++e) same = same && res.fx().send[p][e] == sendOf(*pj, p, e);
        return same;
    };
    setSend(*pj, 4, 1, 33);
    res.recompose();
    ok(plain() && res.fx().send[4][1] == 33 && !res.fxHeld(),
       "no effects lock held: the project's effects, its sends from COLOUR");
    const Lock s1{lockKey(PG_FXSEND, 0), 0, 90}, s2{lockKey(PG_FXSEND, 0), 0, 20}, junk{lockKey(PG_FXSEND, 0), 0, 999};
    res.fxLock(3, 1, &s1, 1, 7);
    ok(res.fx().send[1][0] == 90 && res.fx().send[0][0] == sendOf(*pj, 0, 0), "a lane's set over its part's send");
    res.fxLock(4, 1, &s2, 1, 8);
    ok(res.fx().send[1][0] == 20, "a later set on the same knob wins");
    res.fxRelease(4, 99);
    ok(res.fx().send[1][0] == 20, "a release with another token lets go of nothing");
    res.fxRelease(4, 8);
    ok(res.fx().send[1][0] == 90, "its own token: the earlier set shows again");
    setSend(*pj, 2, 1, 55);
    res.recompose();   // a send is COLOUR: it reaches eff at the block's start
    ok(res.fx().send[2][1] == 55 && res.fx().send[1][0] == 90, "base moving under a held set");
    res.fxLock(3, 1, &junk, 1, 9);
    ok(res.fx().send[1][0] == 127, "a lock is held to its knob's range");
    res.fxReleaseAll();
    ok(plain(), "all let go: the project's effects again");
    {
        const uint8_t depth = (uint8_t)fxLockKey(FX_COMP, kFxDuckDepth);
        const Lock lo{depth, 0, 10}, hi{depth, 0, 100};
        ok(rtFxLock(depth), "(DUCK DEPTH has a run-time effect key)");
        for (int order = 0; order < 2; ++order) {
            if (order == 0) {
                res.fxLock(2, 0, &lo, 1, 21);
                res.fxLock(6, 5, &hi, 1, 22);
            } else {
                res.fxLock(6, 5, &hi, 1, 22);
                res.fxLock(2, 0, &lo, 1, 21);
            }
            ok(res.fx().comp[kFxDuckDepth] == 100,
               order == 0 ? "lane 7 over lane 3 (set last)" : "lane 7 over lane 3 (set first)");
            res.fxRelease(6, 22);
            ok(res.fx().comp[kFxDuckDepth] == 10, "lane 7 lets go: lane 3's lock is back");
            res.fxRelease(2, 21);
            ok(res.fx().comp[kFxDuckDepth] == pj->fx.comp[kFxDuckDepth], "both let go: the knob");
        }
        const uint8_t drive = (uint8_t)fxLockKey(FX_AMP, 1);
        const Lock d{drive, 0, 99};
        res.fxLock(0, 3, &d, 1, 23);
        ok(res.fx().amp[3][1] == 99 && res.fx().amp[0][1] == pj->fx.amp[0][1], "an amp row is the lock's own sound's");
        res.fxReleaseAll();
        res.restFx(1u << OFF_REVERB | 1u << OFF_DUCK | 1u << OFF_PUNCH);
        res.fxLock(6, 5, &hi, 1, 24);
        pj->fx.punch[kPunchAmount] = 127;
        ok(res.fx().comp[kFxDuckDepth] == 0 && punchAmount(res.fx().punch[kPunchAmount]) == 0,
           "DUCK and PUNCH off: no dip under a locked DEPTH, PUNCH at its centre");
        ok(res.fx().send[2][1] == 0 && res.fx().send[2][0] == sendOf(*pj, 2, 0),
           "the reverb off: nothing sent into it, the delay as it was");
        pj->fx.slots[0] = SLOT_REVERB;
        pj->fx.slots[1] = SLOT_DELAY;
        ok(res.fx().send[2][0] == 0 && res.fx().send[2][1] == sendOf(*pj, 2, 1), "... in whichever slot it sits");
        pj->fx.slots[0] = SLOT_DELAY;
        pj->fx.slots[1] = SLOT_REVERB;
        pj->fx.punch[kPunchAmount] = (int16_t)fxDefault(FX_PUNCH, kPunchAmount);
        res.fxReleaseAll();
        res.restFx(0);
        ok(plain(), "on again: the project's effects");
        pj->fx.comp[0] = 1;
        pj->fx.punch[kPunchLow] = 120;
        res.restFx(1u << OFF_COMP | 1u << OFF_EQ);
        ok(!res.fx().comp[0] && toneDb(res.fx().punch[kPunchLow]) == 0 &&
               res.fx().punch[kPunchWidth] == pj->fx.punch[kPunchWidth],
           "COMP and EQ off: the mix's tone flat, WIDTH as it was");
        res.restFx(0);
        ok(res.fx().comp[0] == 1 && res.fx().punch[kPunchLow] == 120, "and on again");
        pj->fx.comp[0] = 0;
        pj->fx.punch[kPunchLow] = (int16_t)fxDefault(FX_PUNCH, kPunchLow);
    }
    // a setup parameter (an effect's MODEL) is never laid on: no lock key reaches it
    const ParamId delayModel{unit::FxDelay, kFxModel}, reverbModel{unit::FxReverb, kFxModel};
    ok(paramIsSetup(delayModel) && paramIsSetup(reverbModel), "(both MODELs are setup)");
    int setupKeyed = 0;
    for (const ParamRow& r : kParamRows) {
        if (!paramIsSetup(r.id)) continue;
        const int k = paramKey(r);
        if (k >= 0) ++setupKeyed;
        if (k >= 0) {
            const Lock m{(uint8_t)k, 0, 1};
            const FxSettings before = res.fx();
            res.fxLock(0, 0, &m, 1, 42);
            ok(memcmp(&res.fx(), &before, sizeof(before)) == 0, std::string("a lock on ") + r.name + " is dropped");
            res.fxReleaseAll();
        }
    }
    ok(setupKeyed == 0, "no setup parameter has a lock key the effects overlay takes");
    delete pj;
}

// MIDI in and out on the lanes' channels (app/MidiMap.h).
struct Sent {
    uint8_t st, d1, d2;
    int block;
};
static int gBlock = 0;
static std::vector<Sent> gSent;
static bool recordOut(const uint8_t* b, int n) {
    for (int i = 0; i + 2 < n; i += 3) gSent.push_back({b[i], b[i + 1], b[i + 2], gBlock});
    return true;
}
static midi::SpscQueue<64> gIn;
static void midiIn(uint8_t type, int ch, int d1, int d2) {
    midi::Event e;
    e.type = (midi::Type)type;
    e.channel = (uint8_t)(ch - 1);
    e.data1 = (uint8_t)d1;
    e.data2 = (uint8_t)d2;
    gIn.push(e);
}
// one note-off after every note-on, on its channel and note; none without one
static bool balanced(std::string& why) {
    int on[16][128] = {};
    for (const Sent& m : gSent) {
        const int ch = m.st & 0x0F;
        if ((m.st & 0xF0) == 0x90 && m.d2 > 0) ++on[ch][m.d1];
        else if ((m.st & 0xF0) == 0x80 || (m.st & 0xF0) == 0x90) {
            if (on[ch][m.d1] <= 0) {
                why = "note-off without a note-on: ch " + std::to_string(ch + 1) + " note " + std::to_string(m.d1);
                return false;
            }
            // one note-off ends every start of that note (a retrigger sent its own off before the new on)
            on[ch][m.d1] = 0;
        }
    }
    for (int c = 0; c < 16; ++c)
        for (int n = 0; n < 128; ++n)
            if (on[c][n]) {
                why = "still on: ch " + std::to_string(c + 1) + " note " + std::to_string(n);
                return false;
            }
    return true;
}
static int countSent(uint8_t st, int d1 = -1) {
    int n = 0;
    for (const Sent& m : gSent) n += m.st == st && (d1 < 0 || m.d1 == d1);
    return n;
}

struct InstRig {
    Project* pj = new Project;
    Transport tp;
    SampleLib* lib;
    audio::Instrument* inst = new audio::Instrument;
    std::vector<float> L, R;
    InstRig(const InstRig&) = delete;
    ~InstRig() {
        delete inst;
        delete pj;
    }   // hundreds of rigs (one per preset): each Instrument holds its tables
    explicit InstRig(SampleLib* l) : lib(l) {
        makeDefaultProject(*pj);
        for (Sound& s_ : pj->sounds) s_.mute = 1;
        inst->init(44100.0, *pj, tp, *lib);
    }
    void run(int blocks) {
        float l[32], r[32];
        for (int b = 0; b < blocks; ++b) {
            ++gBlock;
            inst->beginBlock();
            inst->render(l, r, 32);
            L.insert(L.end(), l, l + 32);
            R.insert(R.end(), r, r + 32);
        }
    }
};

static void testScatterByHand(SampleLib* lib) {
    for (const core::UnitId unit : {core::unit::Modal, core::unit::String}) {
        const int scatter = unit == core::unit::Modal ? (int)engines::modal::SCATTER : (int)engines::string::SCATTER;
        const auto taps = [&](int wide, int drift = 0) {
            InstRig r(lib);
            Sound& so = r.pj->sounds[0];
            makeSound(so, unit, engines::paramsOf);
            so.params[scatter] = (int16_t)wide;
            so.colour[engines::colour::DRIFT] = (int16_t)drift;
            so.mute = 0;
            r.inst->setClockMs([] { return (uint32_t)(gBlock * 32 * 10 / 441); });   // the board's clock, in ms
            r.run(8);
            std::vector<float> was;
            int same = 0;
            for (int i = 0; i < 3; ++i) {
                r.L.clear();
                r.tp.live.push(LiveHit{0, 100, 0, 0, 0});
                r.run(400);
                if (!was.empty())
                    same += std::equal(was.begin(), was.begin() + 4096, r.L.begin(),
                                       [](float a, float b) { return fabsf(a - b) < 1e-4f; });
                was = r.L;
                r.run(6000);
            }
            return same;
        };
        ok(taps(0) == 2, "with no SCATTER every tap is the same");
        ok(taps(1000) == 0, "with SCATTER no two taps by hand, the song stopped, land on the same spot");
        ok(taps(0, 1000) == 0, "and with DRIFT up no two sound the same");
    }
}

static void testLaneHits(SampleLib* lib) {
    // thin: with a soft hit a beat later, how far that one goes
    const auto most = [&](int from, int to, bool muted, bool stem, int thin = -1) {
        InstRig r(lib);
        r.pj->sounds[from].mute = muted;
        r.pj->sounds[to].movers[0] = moverOn((uint8_t)(MSRC_LANE + from), MTGT_LEVEL, 1000);
        r.pj->sounds[to].movers[0].rate = core::kTicksPerBeat;
        laneEd(*r.pj, 0, from).st[1].ov = 1;
        if (thin >= 0) {
            auto soft = laneEd(*r.pj, 0, from).st[5];
            soft.ov = 1;
            soft.vel = 40;
            r.pj->grounds[0].lanes[from].rests = (uint8_t)thin;
        }
        if (stem) r.inst->setOnlyLane(to);
        r.tp.playing = 1;
        r.tp.playGen = 1;
        float top = 0;
        for (int i = 0; i < 44100 / 32; ++i) {
            r.run(1);
            if (thin < 0 || i > 44100 / 32 * 6 / 10) top = fmaxf(top, r.inst->moverNow(to, 0).out);
        }
        return top;
    };
    ok(most(0, 7, false, false) > 0.5f && most(7, 0, false, false) > 0.5f,
       "one lane's hits move another, before it in the order or after");
    ok(most(0, 7, true, false) == 0.0f, "a muted lane moves nothing");
    ok(most(0, 7, false, false, 0) > 0.2f && most(0, 7, false, false, 100) < 0.05f, "nor does a hit that THIN rests");
    ok(most(0, 7, false, true) > 0.5f, "the moved lane's stem still hears the hits it leaves out");
}

// LOUD: how loud one lane sounds moves another
static void testLaneLoudness(SampleLib* lib) {
    enum { Plain, Muted, FaderDown, Stem, Chased };
    struct Went {
        float top = 0.0f, end = 0.0f;
        std::vector<float> at;
    };
    const auto goes = [&](int how, int frames = 32, int from = 0, int to = 7, int by = 1000) {
        InstRig r(lib);
        Sound& guide = r.pj->sounds[from];
        guide.mute = how == Muted;
        if (how == FaderDown) guide.colour[engines::colour::LEVEL] = -600;
        Mover& m = r.pj->sounds[to].movers[0];
        m = moverOn((uint8_t)(MSRC_LOUD + from), MTGT_LEVEL, by);
        m.rate = core::kTicksPerBeat;
        laneEd(*r.pj, 0, from).st[1].ov = 1;
        if (how == Stem) r.inst->setOnlyLane(to);
        r.tp.playing = 1;
        r.tp.playGen = 1;
        Went w;
        float l[64], rr[64];
        for (int done = 0; done < 44100 * 2; done += frames) {
            r.inst->beginBlock();
            r.inst->render(l, rr, frames);
            const float v = r.inst->moverNow(to, 0).out;
            w.top = fmaxf(w.top, v);
            w.end = v;
            if (done % 64 == 64 - frames) w.at.push_back(v);
        }
        return w;
    };
    const Went plain = goes(Plain);
    ok(plain.top > 0.2f && goes(Plain, 32, 7, 0).top > 0.05f,
       "how loud one lane sounds moves another, either way round");
    ok(plain.end < 0.02f, "and it is gone when the lane has died away");
    ok(goes(Muted).top == 0.0f, "a muted lane is not loud");
    ok(fabsf(goes(FaderDown).top - plain.top) < 0.02f, "LEVEL down: it still counts");
    ok(fabsf(goes(Stem).top - plain.top) < 0.02f, "the moved lane's stem hears the lane it leaves out");
    const Went wide = goes(Plain, 64);
    float apart = 0.0f;
    for (size_t i = 0; i < wide.at.size() && i < plain.at.size(); ++i)
        apart = fmaxf(apart, fabsf(wide.at[i] - plain.at[i]));
    ok(apart < 0.1f && fabsf(wide.top - plain.top) < 0.02f, "a block of 64 goes as one of 32");
    ok(fabsf(goes(Plain, 32, 0, 0, -1000).top) == 0.0f && fabsf(goes(Plain, 32, 0, 0, 1000).top - plain.top) < 0.02f,
       "a lane's own LEVEL is not in what it hears");
}

static void testMixMovers(SampleLib* lib) {
    struct Heard {
        float all, apart, moved;
    };   // how loud, how far left and right differ, and what the mover gave out
    const auto plays = [&](uint8_t target, int depth, int model = 0, uint8_t off = 0,
                           uint8_t source = moverWave(audio::Wave::Square)) {
        InstRig r(lib);
        for (Sound& s : r.pj->sounds) s.mute = 0;
        r.pj->sounds[0].colour[engines::colour::PAN] = -600;
        r.pj->fx.punch[kPunchModel] = (int16_t)model;
        for (Ground& g : r.pj->grounds) g.fxOff = off;
        Mover& m = r.pj->mixMovers[0];
        m = moverOn(source, target, depth);
        m.rate = kSlowestTicks;
        laneEd(*r.pj, 0, 0).st[1].ov = 1;
        r.tp.playing = 1;
        r.tp.playGen = 1;
        r.run(44100 / 32);
        Heard h{0.0f, 0.0f, r.inst->moverNow(kMixLane, 0).out};
        for (size_t i = 4410; i < r.L.size(); ++i) {
            h.all += r.L[i] * r.L[i] + r.R[i] * r.R[i];
            h.apart = fmaxf(h.apart, fabsf(r.L[i] - r.R[i]));
        }
        return h;
    };
    enum Turned { Nothing, Knob, Tempo };
    const auto apart = [&](int depth, Turned turned) {
        InstRig r(lib);
        for (Sound& s : r.pj->sounds) s.mute = 0;
        r.pj->sounds[0].colour[engines::colour::PAN] = -600;
        Mover& m = r.pj->mixMovers[0];
        m = moverOn(moverWave(audio::Wave::Square), MIX_WIDTH, depth);
        m.rate = kSlowestTicks;
        laneEd(*r.pj, 0, 0).st[1].ov = 1;
        r.tp.playing = 1;
        r.tp.playGen = 1;
        for (int b = 0; b < 44100 / 32; ++b) {
            if (turned == Knob) {
                r.pj->fx.chorus[1] = (int16_t)(40 + (b & 1));
                r.tp.knobs.touched = ~0u;
            }
            if (turned == Tempo) r.pj->bpm = (uint16_t)(120 + (b & 1));
            r.run(1);
        }
        float a = 0.0f;
        for (size_t i = 4410; i < r.L.size(); ++i) a = fmaxf(a, fabsf(r.L[i] - r.R[i]));
        return a;
    };
    ok(apart(0, Nothing) > 0.01f && apart(-1000, Nothing) < 0.001f, "WIDTH held at nothing");
    ok(apart(-1000, Knob) < 0.001f, "stays there while an effect's knob moves");
    ok(apart(-1000, Tempo) < 0.001f, "and while the tempo does");
    const Heard still = plays(MIX_FILTER, 0);
    ok(still.all > 0.0f && still.apart > 0.01f, "the mix as the knobs have it");
    ok(plays(MIX_FILTER, 1000).all < still.all * 0.3f, "FILTER moved up takes the lows out of the whole mix");
    ok(plays(MIX_FILTER, -1000, 0, 1u << OFF_PUNCH).all == still.all, "not where the Ground has the filter off");
    ok(plays(MIX_FILTER, -1000, 1).moved == 0.0f, "nor when the filter's MODEL is another");
    ok(plays(MIX_WIDTH, -1000).apart < 0.001f, "WIDTH moved to nothing: both sides are one");
    ok(plays(MIX_LOW, 1000).all > still.all * 2.0f, "LOW moved lifts the kick");
    ok(plays(MIX_LOW, 1000, 0, 1u << OFF_EQ).all == still.all, "not where the Ground has the EQ off");
    ok(plays(MTGT_LEVEL, -1000).all == still.all && plays(MIX_FILTER, -1000, 0, 0, MSRC_VEL).all == still.all,
       "a lane's target and a lane's reading move nothing here");
    ok(plays(MIX_FILTER, -1000, 0, 0, MSRC_LANE).moved < -0.0001f, "a lane's hits do");
}

// Lanes the hand holds back or a BREAK don't change a song's loudness, its own mutes do.
static void testLoudWithAllLanes(SampleLib* lib) {
    const int second = 44100 / 32;
    constexpr uint32_t kFew = 7u << 7;   // the last three lanes alone play 1.3 dB quieter
    const auto start = [&](InstRig& r) {
        for (Sound& s : r.pj->sounds) s.mute = 0;
        r.pj->loud = 0;
        r.tp.playing = 1;
        r.tp.playGen = 1;
    };
    InstRig r(lib);
    start(r);
    r.run(12 * second);
    const int all = r.tp.song.loud;
    ok(all > 0, "a song that plays says how loud it is");
    const auto keeps = [&](const char* what) {
        r.run(32 * second);
        ok(abs(r.tp.song.loud - all) <= 1,
           std::string(what) + ": " + std::to_string(r.tp.song.loud) + ", was " + std::to_string(all));
    };
    for (int l = 0; l < kLanes; ++l) r.pj->sounds[l].mute = !(kFew >> l & 1);
    keeps("three lanes left on for half a minute are not the song");
    for (Sound& s : r.pj->sounds) s.mute = 0;
    r.tp.songMutes = r.tp.songMuted = (uint16_t)(0x3ff & ~kFew);
    r.run(40 * second);
    ok(r.tp.song.loud >= all + 4, "what the song's row mutes is: " + std::to_string(r.tp.song.loud));
    for (const int known : {0, 77}) {   // muted from the start
        InstRig t(lib);
        start(t);
        t.pj->loud = (uint8_t)known;
        for (int l = 0; l < kLanes; ++l) t.pj->sounds[l].mute = !(kFew >> l & 1);
        t.run(12 * second);
        ok(known ? t.tp.song.loud == 0 : t.tp.song.loud > all,
           "never heard whole, it is taken only for a song nobody has measured: " + std::to_string(t.tp.song.loud));
    }
}

// Instrument::watch names what the panel turned and the interrupt compares nothing: it must sound as if every block had
// looked at everything, which a TEMP on its way home makes it do.
static void testTold(SampleLib* lib) {
    const auto play = [&](bool told, int edits) {
        InstRig r(lib);
        makeDemo(*r.pj);
        r.tp.playing = 1;
        r.tp.playGen = 1;
        uint32_t seed = 7;
        const auto dice = [&](int n) {
            seed = seed * 1664525u + 1013904223u;
            return (int)((seed >> 8) % (uint32_t)n);
        };
        const auto draw = [&](const core::ParamDef& d) { return (int16_t)(d.lo + dice(d.hi - d.lo + 1)); };
        for (int b = 0; b < 4000; ++b) {
            if (edits && b % 23 == 5) {
                Sound& s = r.pj->sounds[dice(kSounds)];
                const engines::EngineDesc* e = engines::find(s.engine);
                switch (dice(7)) {
                    case 0:
                        if (e) {
                            const int k = dice(e->nParams);
                            s.params[k] = draw(e->params[k]);
                        }
                        break;
                    case 1: {
                        const int k = dice(engines::colour::LEVEL);
                        s.colour[k] = draw(engines::colour::kParamDefs[k]);
                        break;
                    }
                    case 2: s.trim = (int16_t)(dice(60) - 30); break;
                    case 3: s.voices = (uint8_t)(1 + dice(4)); break;
                    case 4:
                        s.movers[dice(cap::kMovers)] =
                            Mover{MSRC_WAVE, MTGT_FILTER, 0, 0, (int16_t)(dice(1000) - 500), 96, 0, 0, 0};
                        break;
                    case 5: s.movers[dice(cap::kMovers)] = Mover{}; break;
                    case 6: r.pj->fx.reverb[0] = (int16_t)dice(100); break;
                }
            }
            if (told) r.inst->watch();
            else r.tp.temp.gliding = 1;
            r.run(1);
        }
        return r.L;
    };
    const std::vector<float> all = play(false, 1), told = play(true, 1), still = play(true, 0);
    float peak = 0.0f;
    size_t first = 0;
    for (float v : all) peak = std::fmax(peak, std::fabs(v));
    while (first < all.size() && all[first] == told[first]) ++first;
    ok(all == told && peak > 0.05f,
       "told what moved, it sounds as if it had looked everywhere in every block (first other block: " +
           std::to_string(first / 32) + ")");
    ok(all != still, "(and the turns are heard)");
}

static void testColourTurned(SampleLib* lib) {
    const auto play = [&](bool patchToo) {
        InstRig r(lib);
        Sound& s = r.pj->sounds[0];
        makeSound(s, core::unit::Prism, engines::paramsOf);
        s.params[engines::prism::SUSTAIN] = 1000;
        r.run(4);
        NoteStart ns{};
        ns.pitch = 48;
        ns.vel01 = 0.8f;
        r.inst->noteOn(ns, 0);
        r.run(20);
        uint32_t seed = 1;
        for (int k = 0; k < 60; ++k) {
            seed = seed * 1664525u + 1013904223u;
            const int at = (int)((seed >> 8) % engines::colour::kParams);
            const core::ParamDef& d = engines::colour::kParamDefs[at];
            s.colour[at] = (int16_t)(d.lo + (int)((seed >> 14) % (uint32_t)(d.hi - d.lo + 1)));
            // past the engine's own, so nothing hears it, but it is not COLOUR's
            if (patchToo) s.params[cap::kSoundParams - 1] ^= 1;
            r.run(5);
        }
        return r.L;
    };
    const std::vector<float> a = play(false), b = play(true);
    float peak = 0.0f;
    for (float v : a) peak = std::fmax(peak, std::fabs(v));
    ok(a == b && peak > 0.01f, "COLOUR turned under a note sounds the same with its patch left alone");
}

static void testPedalParked(SampleLib* lib) {
    constexpr int kTurned = 4;
    const auto turn = [](InstRig& r, int v) {
        for (int i = 0; i < kTurned; ++i) r.pj->sounds[i].params[engines::prism::TIMBRE] = (int16_t)v;
    };
    const auto rig = [&](InstRig& r, bool parked) {
        for (int i = 0; i < kTurned; ++i) {
            makeSound(r.pj->sounds[i], core::unit::Prism, engines::paramsOf);
            r.pj->sounds[i].params[engines::prism::SUSTAIN] = 1000;
        }
        r.tp.temp.held = r.tp.temp.pedal = parked;
        r.run(4);
    };
    const auto play = [&](bool parked) {
        InstRig r(lib);
        rig(r, parked);
        for (int v : {900, 100, 600}) {
            turn(r, v);
            NoteStart ns{};
            ns.pitch = 48;
            ns.vel01 = 0.8f;
            for (int i = 0; i < kTurned; ++i) r.inst->noteOn(ns, i);
            r.run(40);
        }
        return r.L;
    };
    const std::vector<float> a = play(false), b = play(true);
    float peak = 0.0f;
    for (float v : a) peak = std::fmax(peak, std::fabs(v));
    ok(a == b && peak > 0.01f, "knobs that jump on four lanes sound the same over a parked pedal");
    InstRig r(lib);
    rig(r, true);
    turn(r, 900);
    r.tp.temp.spread = 1;
    r.tp.temp.held = r.tp.temp.pedal = 0;   // its rest is a move like any other
    int blocks = 0;
    while (r.tp.temp.spread && blocks < 100) {
        r.run(1);
        ++blocks;
    }
    ok(blocks == kTurned, "a pedal's move is followed a lane a block: " + std::to_string(blocks));
}

// The slot's first beat must sound as its others do.
static void testSlotDownbeat(SampleLib* lib) {
    // a pedal on the move all along, too
    for (const bool pedal : {false, true})
        for (const char* what : {"another engine", "the same engine", "a song's knob"}) {
            const bool knob = what[0] == 'a' && what[1] == ' ';
            InstRig r(lib);
            Project& pj = *r.pj;
            makeNewProject(pj);
            makeSound(pj.sounds[0], core::unit::Drum, engines::paramsOf);
            for (int l = 0; l < kLanes; ++l) pj.sounds[l].mute = l != 0;
            for (Ground& g : pj.grounds) g.bars = 1;
            pj.grounds[0].lanes[0].len = 16;
            for (int i = 0; i < 16; i += 4) {
                StepCore& c = stepAt(pj.grounds[0], 0, i);
                setStepOn(c, true);
                c.vel = 110;
            }
            const engines::EngineDesc* d = engines::find(core::unit::Drum);
            const auto turned = [&](int p) { return (int16_t)((d->params[p].hi + pj.sounds[0].params[p]) / 2); };
            const std::unique_ptr<Kit> staged(new Kit()), own(new Kit());
            staged->fx = pj.fx;
            staged->kit = 1;
            for (int l = 0; l < kLanes; ++l) staged->sounds[l] = pj.sounds[l];
            if (what[1] == 'n') makeSound(staged->sounds[0], core::unit::Fm, engines::paramsOf);
            else
                // (not ENVELOPE: a slow ATTACK leaves the last beat's sound in this one's first 100 ms)
                for (int p = 0; p < d->nParams - engines::amp::kKnobs; ++p) staged->sounds[0].params[p] = turned(p);
            pj.rowLen = 0;
            pj.nRowEvents = 0;
            pj.moves.n = 0;
            rowSlotInsert(pj, 0, 0);
            rowSlotInsert(pj, 1, 0);
            // more than one line sets at once
            if (knob)
                for (int p = 0; p < 8; ++p)
                    moveSet(pj.moves,
                            moveOf(1, 0, SongKnob{core::unit::Drum, MoveKind::Sound, (uint8_t)p, 0}, turned(p)));
            else pj.row[1].kit = 2;
            r.tp.kit.staged = staged.get();
            r.tp.songKit.home = own.get();
            r.tp.songKit.ready = 2;
            r.tp.startRow = 0;
            r.tp.songPlaying = 1;
            r.tp.playing = 1;
            r.tp.playGen = 1;
            const double beat = 60.0 / pj.bpm * 44100.0;
            r.tp.temp.held = r.tp.temp.pedal = pedal;
            int told = 0;
            for (int b = (int)(8 * beat / 32) - 4; b > 0; --b) {
                r.tp.temp.spread = pedal;
                r.run(1);
                told += (int)(r.inst->effects().lanes().struck() & 1u);
            }
            ok(told == 8,
               "a lane's effects are told of each note once, also where sounds land with it: " + std::to_string(told) +
                   " of 8");
            const auto level = [&](int b) {   // of beat b's first 100 ms
                double e = 0;
                for (size_t i = (size_t)(b * beat), end = i + 4410; i < end; ++i) e += r.L[i] * r.L[i];
                return std::sqrt(e / 4410);
            };
            ok(level(5) > 1e-3 && std::fabs(level(4) / level(5) - 1) < 0.01 &&
                   std::fabs(level(3) / level(5) - 1) > 0.04,
               std::string("the slot's downbeat plays ") + what + (pedal ? " under a pedal" : "") + ": " +
                   std::to_string(level(3)) + " | " + std::to_string(level(4)) + ", then " + std::to_string(level(5)));
        }
}

// At the kit's level from its first sample, over a lane that still rings: a move of 6 dB or more is taken at once when
// a hit lands with it, and that hit waits for the kit.
static void testKitLevelDownbeat(SampleLib* lib, core::UnitId engine) {
    InstRig r(lib);
    Project& pj = *r.pj;
    makeNewProject(pj);
    if (engine != core::unit::Sampler) makeSound(pj.sounds[0], engine, engines::paramsOf);
    else {
        pj.sounds[0] = pj.sounds[kLanes - 1];   // a new song's last lane is a sample's
        ok(pj.sounds[0].engine == core::unit::Sampler, "(a sample lane)");
    }
    for (int l = 0; l < kLanes; ++l) pj.sounds[l].mute = l != 0;
    for (Ground& g : pj.grounds) g.bars = 1;
    pj.grounds[0].lanes[0].len = 16;
    pj.grounds[0].lanes[0].gate = gateOf(8 * kGatePerStep);   // it rings into the next beat
    for (int i = 0; i < 16; i += 4) {
        StepCore& c = stepAt(pj.grounds[0], 0, i);
        setStepOn(c, true);
        c.vel = 110;
        c.gate = pj.grounds[0].lanes[0].gate;
    }
    const std::unique_ptr<Kit> staged(new Kit()), own(new Kit());
    staged->fx = pj.fx;
    staged->kit = 1;
    for (int l = 0; l < kLanes; ++l) staged->sounds[l] = pj.sounds[l];
    pj.sounds[0].colour[engines::colour::LEVEL] = -300;   // tenths of a dB: the kit is 30 dB louder
    pj.rowLen = 0;
    pj.nRowEvents = 0;
    pj.moves.n = 0;
    rowSlotInsert(pj, 0, 0);
    rowSlotInsert(pj, 1, 0);
    pj.row[1].kit = 2;
    r.tp.kit.staged = staged.get();
    r.tp.songKit.home = own.get();
    r.tp.songKit.ready = 2;
    r.tp.startRow = 0;
    r.tp.songPlaying = 1;
    r.tp.playing = 1;
    r.tp.playGen = 1;
    const double beat = 60.0 / pj.bpm * 44100.0;
    r.run((int)(8 * beat / 32) - 4);
    const auto level = [&](int b) {   // of beat b's first 10 ms
        double e = 0;
        for (size_t i = (size_t)(b * beat) + 64, end = i + 441; i < end; ++i) e += r.L[i] * r.L[i];
        return std::sqrt(e / 441);
    };
    ok(level(5) > 1e-3 && std::fabs(level(4) / level(5) - 1) < 0.05,
       "a louder kit's downbeat starts at the kit's level (" +
           std::string(engine == core::unit::Sampler ? "a sample" : "PRISM") + "): " + std::to_string(level(3)) +
           " | " + std::to_string(level(4)) + ", then " + std::to_string(level(5)));
}

// Returns how high the wave stood where the kit came, against its own peak (near 0, a cut makes no step anyway).
static double testKitCutsNoStep(SampleLib* lib, uint8_t fxOff, int root) {
    InstRig r(lib);
    Project& pj = *r.pj;
    makeNewProject(pj);
    makeSound(pj.sounds[0], core::unit::Prism, engines::paramsOf);
    for (int l = 0; l < kLanes; ++l) pj.sounds[l].mute = l != 0;
    for (Ground& g : pj.grounds) {
        g.bars = 1;
        g.fxOff = fxOff;
        g.lanes[0].root = (uint8_t)root;
    }
    StepCore& c = stepAt(pj.grounds[0], 0, 0);
    setStepOn(c, true);
    c.vel = 110;
    c.gate = gateOf(32 * kGatePerStep);
    const std::unique_ptr<Kit> staged(new Kit()), own(new Kit());
    staged->fx = pj.fx;
    staged->kit = 1;
    for (int l = 0; l < kLanes; ++l) staged->sounds[l] = pj.sounds[l];
    makeSound(staged->sounds[0], core::unit::Fm, engines::paramsOf);
    staged->sounds[0].colour[engines::colour::LEVEL] = -200;   // tenths of a dB: its fader is on at once
    pj.rowLen = 0;
    pj.nRowEvents = 0;
    pj.moves.n = 0;
    rowSlotInsert(pj, 0, 0);
    rowSlotInsert(pj, 1, 1);
    pj.row[1].kit = 2;
    r.tp.kit.staged = staged.get();
    r.tp.songKit.home = own.get();
    r.tp.songKit.ready = 2;
    r.tp.startRow = 0;
    r.tp.songPlaying = 1;
    r.tp.playing = 1;
    r.tp.playGen = 1;
    const size_t bar = (size_t)(4 * 60.0 / pj.bpm * 44100.0);
    r.run((int)(bar * 5 / 4 / 32));
    const auto bend = [&](size_t from, size_t to) {   // the sharpest corner: a note cut dead has one as high as itself
        double most = 0;
        for (size_t i = from; i < to; ++i)
            most = std::max(most, std::fabs((double)r.L[i] - 2.0 * r.L[i - 1] + r.L[i - 2]));
        return most;
    };
    const auto peak = [&](size_t from, size_t to) {
        double most = 0;
        for (size_t i = from; i < to; ++i) most = std::max(most, std::fabs((double)r.L[i]));
        return most;
    };
    const size_t near = 441;
    ok(pj.sounds[0].engine == core::unit::Fm && peak(bar - near, bar) > 0.05 &&
           peak(bar + near, bar + 2 * near) < 0.02 * peak(bar - near, bar),
       "(a held note, and the kit ends it)");
    ok(bend(bar - near, bar + near) <= 1.5 * bend(bar / 2, bar - near),
       std::string("a kit ends a held note without a step, effects ") + (fxOff ? "off" : "on") + ": " +
           std::to_string(bend(bar - near, bar + near)) + ", its own " + std::to_string(bend(bar / 2, bar - near)));
    return peak(bar - 2, bar) / peak(bar - near, bar);   // the old sound goes within a block of the line
}

static void testRingsOverAKit(SampleLib* lib, core::UnitId to, uint8_t fxOff) {
    constexpr int kFrames = 44100;
    static std::vector<int16_t> tone(kFrames * 8);
    for (size_t i = 0; i < tone.size(); ++i)
        tone[i] = (int16_t)(8000.0 * std::sin(6.283185307 * 110.0 * (double)i / 44100.0));
    const std::unique_ptr<SampleLib> own(new SampleLib(*lib));
    // whichever the lane plays
    for (int i = 0; i < own->count; ++i) {
        own->items[i].data = tone.data();
        own->items[i].length = (uint32_t)tone.size();
        own->items[i].rate = 44100;
    }
    InstRig r(own.get());
    Project& pj = *r.pj;
    makeNewProject(pj);
    pj.sounds[0] = pj.sounds[kLanes - 1];   // a new song's last lane is a sample's
    for (int l = 0; l < kLanes; ++l) pj.sounds[l].mute = l != 0;
    for (Ground& g : pj.grounds) {
        g.bars = 1;
        g.fxOff = fxOff;
    }
    setStepOn(stepAt(pj.grounds[0], 0, 0), true);
    const std::unique_ptr<Kit> staged(new Kit()), home(new Kit());
    staged->fx = pj.fx;
    staged->kit = 1;
    for (int l = 0; l < kLanes; ++l) staged->sounds[l] = pj.sounds[l];
    if (to != core::unit::Sampler) makeSound(staged->sounds[0], to, engines::paramsOf);
    staged->sounds[0].colour[engines::colour::LEVEL] = 60;   // tenths of a dB
    pj.sounds[0].colour[engines::colour::LEVEL] = -200;
    pj.rowLen = 0;
    pj.nRowEvents = 0;
    pj.moves.n = 0;
    rowSlotInsert(pj, 0, 0);
    rowSlotInsert(pj, 1, 1);
    pj.row[1].kit = 2;
    r.tp.kit.staged = staged.get();
    r.tp.songKit.home = home.get();
    r.tp.songKit.ready = 2;
    r.tp.startRow = 0;
    r.tp.songPlaying = 1;
    r.tp.playing = 1;
    r.tp.playGen = 1;
    const size_t bar = (size_t)(4 * 60.0 / pj.bpm * 44100.0), near = 2205;
    r.run((int)(bar * 5 / 4 / 32));
    const auto peak = [&](size_t from, size_t till) {
        double most = 0;
        for (size_t i = from; i < till; ++i) most = std::max(most, std::fabs((double)r.L[i]));
        return most;
    };
    const auto bend = [&](size_t from, size_t till) {
        double most = 0;
        for (size_t i = from; i < till; ++i)
            most = std::max(most, std::fabs((double)r.L[i] - 2.0 * r.L[i - 1] + r.L[i - 2]));
        return most;
    };
    const double was = peak(bar - near, bar), now = peak(bar, bar + near);
    const std::string where = std::string(to == core::unit::Sampler ? "sample to sample" : "sample to PRISM") +
        (fxOff ? ", effects off: " : ": ");
    ok(pj.sounds[0].colour[engines::colour::LEVEL] == 60 && was > 1e-3, "(a sample rings, and the kit lands)");
    ok(now < 1.05 * was, where + "it rings on no louder: " + std::to_string(now / was));
    if (to == core::unit::Sampler)
        ok(now > 0.95 * was && bend(bar - 64, bar + near) < 1.5 * bend(bar - near, bar - 64),
           where + "and without a step: " + std::to_string(bend(bar - 64, bar + near) / bend(bar - near, bar - 64)));
}

static void testFxOff(SampleLib* lib) {
    const auto render = [&](uint8_t off, bool dry, int ground) {
        std::unique_ptr<InstRig> r(new InstRig(lib));
        makeFactoryProject(0, *r->pj);
        r->pj->grounds[1] = r->pj->grounds[0];
        r->pj->grounds[0].fxOff = off;
        r->pj->fx.punch[kPunchAmount] = dry ? (int16_t)fxDefault(FX_PUNCH, kPunchAmount) : 30;
        if (dry) r->pj->fx.comp[kFxDuckDepth] = 0;
        for (int l = 0; l < kSounds; ++l)
            for (int s = 0; s < kSendsUsed; ++s) setSend(*r->pj, l, s, dry ? 0 : 90);
        r->tp.pat = (uint8_t)ground;
        r->tp.playing = 1;
        r->tp.playGen = r->tp.playGen + 1;
        r->run(2000);
        return r->L;
    };
    const std::vector<float> wet = render(0, false, 0), dry = render(0, true, 0), off = render(kFxOffAll, false, 0),
                             other = render(kFxOffAll, false, 1);
    ok(wet != dry, "(the effects are heard)");
    ok(off == dry, "all off in the Ground that plays: the mix without them, sample for sample");
    ok(other == wet, "off in Ground 1 only: Ground 2 plays them");
}

// an input stamped with the cycle counter
static uint32_t gCycles = 0;
static void testBlockClock(SampleLib* lib) {
    InstRig r(lib);
    uint16_t f = 9;
    ok(r.inst->blockAt(123, &f) == 0 && f == 0, "no block yet: block 0, frame 0");
    r.inst->setCycleCounter([] { return gCycles; });
    gCycles = 0xFFFFF000u;   // the counter wraps inside block 4
    float l[32], rr[32];
    // 1280 cycles a block: 40 a sample
    for (int b = 0; b < 6; ++b) {
        r.inst->beginBlock();
        r.inst->render(l, rr, 32);
        gCycles += 1280;
    }
    const uint32_t start6 = gCycles - 1280;   // block 6 began here
    ok(r.inst->blocks() == 6, "six blocks begun");
    ok(r.inst->blockAt(start6, &f) == 6 && f == 0, "the last block's first sample");
    ok(r.inst->blockAt(start6 + 40 * 31, &f) == 6 && f == 31, "its last sample");
    ok(r.inst->blockAt(start6 + 1280 + 80, &f) == 7 && f == 2, "a stamp after it: the block running now");
    ok(r.inst->blockAt(start6 - 1, &f) == 5 && f == 31, "the block before, its last sample");
    ok(r.inst->blockAt(start6 - 1280 * 3 + 400, &f) == 3 && f == 10, "three blocks back, across the wrap");
}

static void testTrial(SampleLib* lib) {
    const auto rig = [&](InstRig& r, int gate) {
        r.pj->sounds[0].params[engines::prism::SUSTAIN] = 1000;
        auto a = laneEd(*r.pj, 0, 0);
        a.mute = 0;
        a.eu = 0;
        a.n = 4;
        for (auto s : a.st) {
            s.ov = 1;
            s.gate = (uint8_t)gate;
        }
        setLock(r.pj->grounds[0], stepPos(0, 1), engines::prism::CUTOFF, 300);   // a knob of the lane's own engine
    };
    const auto play = [](InstRig& r) {
        r.tp.playing = 1;
        ++r.tp.playGen;
    };
    const auto load = [](InstRig& r, int id) {
        Sound so;
        FxSettings fx;
        ok(presetSound(*r.pj, 0, id, so, fx), "(the preset makes a sound)");
        // Panel::rootFollows
        for (Ground& g : r.pj->grounds)
            g.lanes[0].root = (uint8_t)rootWith(g.lanes[0], r.pj->sounds[0], so, engines::paramsOf);
        if (so.engine != r.pj->sounds[0].engine) setEngine(*r.pj, 0, so.engine, engines::paramsOf);
        r.pj->sounds[0] = so;
        r.pj->fx = fx;
    };
    const auto off = [](const std::vector<float>& x, const std::vector<float>& y, size_t from = 0) {
        float d = x.size() == y.size() ? 0.0f : 9.0f;
        for (size_t i = from; i < x.size() && i < y.size(); ++i) d = fmaxf(d, fabsf(x[i] - y[i]));
        return d;
    };
    int rows = 0, pick = -1;
    for (int e = 0; e < presetEngineCount(); ++e) {
        const UnitId unit = presetEngineAt(e);
        // GRAIN: its sample is the card's
        if (engines::find(unit) && (engines::find(unit)->flags & engines::kNeedsSamples)) continue;
        int id = -1;
        for (int k = 0; k < presetCount() && id < 0; ++k)
            if (presetEngine(presetIdAt(k)) == unit) id = presetIdAt(k);
        if (id < 0 || !presetLoad(id)) continue;
        ++rows;
        if (unit != core::unit::Prism && unit != core::unit::Live) pick = id;
        const std::string name = engineName(unit);
        InstRig t(lib), l(lib), p(lib);
        for (InstRig* r : {&t, &l, &p}) rig(*r, 20);
        // the first hit is a step away: time for the trial to begin
        for (InstRig* r : {&t, &l, &p}) {
            auto a = laneEd(*r->pj, 0, 0);
            a.st[0].ov = 0;
            play(*r);
        }
        const std::unique_ptr<Project> was(new Project(*t.pj));
        t.inst->previewPreset(0, id);
        load(l, id);
        for (InstRig* r : {&t, &l, &p}) r->run(900);
        ok(!memcmp(was->sounds, t.pj->sounds, sizeof was->sounds) && !memcmp(&was->fx, &t.pj->fx, sizeof was->fx) &&
               !memcmp(was->grounds, t.pj->grounds, sizeof was->grounds),
           "(" + name + ": the project is as it was)");
        ok(off(t.L, l.L) == 0.0f && off(t.R, l.R) == 0.0f,
           name + " on trial sounds as it will loaded: " + std::to_string(off(t.L, l.L)));
        ok(off(t.L, p.L) > 0.001f, "(" + name + ": which is not the lane's own sound)");
        const size_t at = t.L.size();
        load(t, id);   // OK: the project has it, and the trial ends
        t.inst->endTrial();
        t.run(900);
        l.run(900);
        ok(off(t.L, l.L, at) == 0.0f,
           name + " taken: it goes on without a break: " + std::to_string(off(t.L, l.L, at)));
    }
    ok(rows > 4, "(" + std::to_string(rows) + " engines)");
    {
        InstRig t(lib), p(lib);
        for (InstRig* r : {&t, &p}) rig(*r, 20);
        t.inst->previewPreset(0, pick);
        t.run(400);
        p.run(400);
        t.inst->endTrial();
        t.run(12000);
        p.run(12000);
        const size_t at = t.L.size();
        for (InstRig* r : {&t, &p}) {
            play(*r);
            r->run(900);
        }
        ok(off(t.L, p.L, at) < 1e-4f,
           "left: the lane plays its own sound as before: " + std::to_string(off(t.L, p.L, at)));
    }
    {
        InstRig t(lib), p(lib);
        for (InstRig* r : {&t, &p}) {
            rig(*r, 127);
            auto a = laneEd(*r->pj, 0, 0);
            a.n = 64;
            for (int i = 1; i < 64; ++i) a.st[i].ov = 0;
            play(*r);
            r->run(400);
        }
        const size_t at = t.L.size();
        t.inst->previewPreset(0, pick);
        t.run(60);
        p.run(60);
        ok(off(t.L, p.L, at) > 0.001f, "a held note changes over within 45 ms");
        float jump = 0, own = 0;
        for (size_t i = at; i < t.L.size(); ++i) jump = fmaxf(jump, fabsf(t.L[i] - t.L[i - 1]));
        for (size_t i = 1; i < p.L.size(); ++i) own = fmaxf(own, fabsf(p.L[i] - p.L[i - 1]));
        ok(jump < 0.2f, "without a click: " + std::to_string(jump) + " a sample, its own sound " + std::to_string(own));
        t.tp.playing = 0;
        t.inst->endTrial();
        t.run(20000);
        ok(t.inst->activeVoices(0) == 0, "and nothing is left on");
    }
    {   // the same sound a little changed (VARY): a held note goes on, where another sound starts it again
        using namespace engines::prism;
        const auto dips = [&](bool another) {
            InstRig t(lib);
            rig(t, 127);
            Sound& s = t.pj->sounds[0];
            s.params[ATTACK] = 150;
            auto a = laneEd(*t.pj, 0, 0);
            a.n = 64;
            for (int i = 1; i < 64; ++i) a.st[i].ov = 0;
            play(t);
            t.run(300);
            Sound v = s;
            v.params[CUTOFF] = (int16_t)(v.params[CUTOFF] - 100);
            if (another) v.preset = (int16_t)(v.preset + 1);
            const size_t at = t.L.size();
            t.inst->trySound(0, v, t.pj->fx);
            t.run(200);
            const auto loud = [&](size_t from) {
                float sum = 0;
                for (size_t i = from; i < from + 600; ++i) sum += t.L[i] * t.L[i];
                return sum;
            };
            return loud(at) < 0.25f * loud(at - 600);
        };
        ok(!dips(false) && dips(true), "a sound varied under a held note");
    }
    {
        const auto first = [&](bool playing, bool hits) {
            InstRig r(lib);
            rig(r, 20);
            auto a = laneEd(*r.pj, 0, 0);
            for (auto s : a.st) s.ov = hits;
            if (playing) play(r);
            r.run(8);
            const size_t at = r.L.size();
            r.inst->previewPreset(0, pick);
            r.run(1500);
            size_t i = at;
            while (i < r.L.size() && fabsf(r.L[i]) < 1e-4f) ++i;
            return (double)(i - at) / 44100.0 * r.pj->bpm / 60.0;   // beats
        };
        const double still = first(false, false), alone = first(true, false);
        ok(still < 0.1, "stopped, it is heard at once: " + std::to_string(still) + " beats");
        ok(alone > 0.95 && alone < 1.1, "playing, an empty lane is heard after a beat: " + std::to_string(alone));
    }
}

static void testInstrument(SampleLib* lib) {
    {
        InstRig r(lib);
        auto a = laneEd(*r.pj, 0, 0);
        a.mute = 0;
        a.eu = 0;
        a.n = 2;
        for (auto s : a.st) {
            s.ov = 1;
            s.gate = 127;
        }
        partEd(*r.pj, 0).voices = 2;
        r.pj->sounds[0].params[engines::prism::RELEASE] = 5;   // a short release, so only held notes sound
        r.pj->sounds[0].params[engines::prism::SUSTAIN] = 1000;
        r.tp.playing = 1;
        r.tp.playGen = 1;
        int most = 0;
        for (int k = 0; k < 400; ++k) {
            r.run(1);
            most = std::max(most, r.inst->activeVoices(0));
        }
        ok(rms(r.L, 2000, r.L.size()) > 0.005, "part A sounds");
        ok(most <= 3, "VOICES 2: no more than two held (plus a release tail): " + std::to_string(most));
    }
    for (int e = 0; e < engines::count(); ++e) {
        const engines::EngineDesc* d = engines::at(e);
        if (d->flags & engines::kReadsStrip) continue;   // it plays what comes in: tests/audio/test_live.cpp
        InstRig r(lib);
        auto a = laneEd(*r.pj, 0, 0);
        a.mute = 0;
        a.eu = 0;
        a.n = 4;
        for (auto s : a.st) {
            s.ov = 1;
            s.gate = 64;
        }
        app::makeSound(r.pj->sounds[0], d->id, engines::paramsOf);
        r.pj->sounds[0].mute = 0;
        r.pj->sounds[0].voices = 2;
        r.tp.playing = 1;
        r.tp.playGen = 1;
        int most = 0;
        for (int k = 0; k < 400; ++k) {
            r.run(1);
            most = std::max(most, r.inst->activeVoices(0));
        }
        ok(rms(r.L, 0, r.L.size()) > 0.001,
           std::string(d->name) + " sounds on lane A: " + std::to_string(rms(r.L, 0, r.L.size())));
        ok(most >= 1 && most <= 4,
           std::string(d->name) + " holds 1..2 voices (VOICES 2), and as many tails: " + std::to_string(most));
    }
    for (const bool prism : {true, false}) {
        const char* who = prism ? "PRISM" : "FM";
        struct Out {
            std::vector<float> L, R;
        };
        auto render = [&](int filter, int pan, int level, int at) {
            InstRig r(lib);
            auto a = laneEd(*r.pj, 0, 0);
            a.mute = 0;
            a.eu = 0;
            a.n = 4;
            for (auto s : a.st) {
                s.ov = 1;
                s.gate = 64;
            }
            Sound& so = r.pj->sounds[0];
            app::makeSound(so, prism ? core::unit::Prism : core::unit::Fm, engines::paramsOf);
            so.voices = 2;
            so.mute = 0;
            r.tp.playing = 1;
            r.tp.playGen = 1;
            for (int k = 0; k < 400; ++k) {
                if (k == at) {
                    so.colour[engines::colour::FILTER] = (int16_t)filter;
                    so.colour[engines::colour::PAN] = (int16_t)pan;
                    so.colour[engines::colour::LEVEL] = (int16_t)level;
                }
                r.run(1);
            }
            return Out{r.L, r.R};
        };
        const int at = 200, cut = at * 32;
        const Out dry = render(0, 0, 0, at), low = render(-1000, 0, 0, at), right = render(0, 1000, 0, at),
                  quiet = render(0, 0, -100, at);
        const size_t n = dry.L.size();
        ok(memcmp(dry.L.data(), low.L.data(), cut * sizeof(float)) == 0,
           std::string(who) + ": the same until FILTER turns");
        ok(rms(low.L, cut + 2000, n) < 0.7 * rms(dry.L, cut + 2000, n),
           std::string(who) + ": FILTER low pass, turned while playing, is heard: " +
               std::to_string(rms(low.L, cut + 2000, n)) + " vs " + std::to_string(rms(dry.L, cut + 2000, n)));
        ok(rms(right.L, cut + 2000, n) < 1e-6 && rms(right.R, cut + 2000, n) > 0.5 * rms(dry.R, cut + 2000, n),
           std::string(who) + ": PAN hard right empties the left: " + std::to_string(rms(right.L, cut + 2000, n)));
        const float ratio = rms(quiet.L, cut + 4000, n) / rms(dry.L, cut + 4000, n);
        ok(ratio > 0.25f && ratio < 0.4f,
           std::string(who) + ": LEVEL -10 dB is the sound's fader, applied once: " + std::to_string(ratio));
    }
    {
        struct Out {
            std::vector<float> L, R;
        };
        auto render = [&](int filter, int pan, int level, int at) {
            InstRig r(lib);
            auto k = laneEd(*r.pj, 0, 7);
            k.mute = 0;
            k.eu = 0;
            k.n = 4;
            for (auto s : k.st) s.ov = 1;
            Sound& so = r.pj->sounds[7];
            so.mute = 0;
            r.tp.playing = 1;
            r.tp.playGen = 1;
            for (int b = 0; b < 400; ++b) {
                if (b == at) {
                    so.colour[engines::colour::FILTER] = (int16_t)filter;
                    so.colour[engines::colour::PAN] = (int16_t)pan;
                    so.colour[engines::colour::LEVEL] = (int16_t)level;
                }
                r.run(1);
            }
            return Out{r.L, r.R};
        };
        const int at = 200, cut = at * 32;
        // a sample's LEVEL is taken at the hit
        const Out dry = render(0, 0, 0, at), high = render(1000, 0, 0, at), right = render(0, 1000, 0, at),
                  quiet = render(0, 0, -100, 0);
        const size_t n = dry.L.size();
        ok(rms(dry.L, cut, n) > 0.01,
           "SAMPLE: the kick lane sounds through its lane: " + std::to_string(rms(dry.L, cut, n)));
        ok(memcmp(dry.L.data(), high.L.data(), cut * sizeof(float)) == 0, "SAMPLE: the same until FILTER turns");
        ok(rms(high.L, cut + 2000, n) < 0.7 * rms(dry.L, cut + 2000, n),
           "SAMPLE: FILTER high pass, turned while playing, is heard: " + std::to_string(rms(high.L, cut + 2000, n)) +
               " vs " + std::to_string(rms(dry.L, cut + 2000, n)));
        ok(rms(right.L, cut + 2000, n) < 1e-6 && rms(right.R, cut + 2000, n) > 0.5 * rms(dry.R, cut + 2000, n),
           "SAMPLE: PAN hard right empties the left: " + std::to_string(rms(right.L, cut + 2000, n)));
        const float ratio = rms(quiet.L, 0, n) / rms(dry.L, 0, n);
        ok(ratio > 0.25f && ratio < 0.6f,
           "SAMPLE: LEVEL -10 dB is applied once, in the hit (before the sampler's own stages, so not exactly -10 dB: 0.46 before the lane ran COLOUR): " +
               std::to_string(ratio));
    }
    {   // locks by handle: NoteSink::reserveAhead
        const Lock synthLock{lockKey(PG_FLT1, 1), 0, 33}, smpLock{lockKey(PG_SMP, 4), 0, -12};
        auto render = [&](bool byHandle) {
            InstRig r(lib);
            NoteStart chord[3] = {}, hit = {};
            for (int k = 0; k < 3; ++k) {
                NoteStart& n = chord[k];
                n.part = 0;
                n.lane = 0;
                n.pitch = (int8_t)(60 + 4 * k);
                n.vel01 = 0.8f;
                n.slice = -1;
                if (byHandle) n.ahead = r.inst->reserveAhead(0, &synthLock, 1);
            }
            hit.part = 7;
            hit.lane = 7;
            hit.sampler = 1;
            hit.vel01 = 0.8f;
            hit.slice = -1;
            if (byHandle) hit.ahead = r.inst->reserveAhead(7, &smpLock, 1);
            if (byHandle)
                ok(chord[0].ahead == chord[1].ahead && chord[1].ahead == chord[2].ahead &&
                       hit.ahead != chord[0].ahead && r.inst->aheadHeld() == 2,
                   "a chord's notes share one held set, another lane's is its own");
            r.run(1);
            for (const NoteStart& n : chord) r.inst->noteOn(n, 5);
            r.inst->noteOn(hit, 9);
            if (byHandle) ok(r.inst->aheadHeld() == 0, "noteOn lets go of every handle it was given");
            r.run(300);
            return r.L;
        };
        const std::vector<float> bare = render(false), named = render(true);
        ok(rms(named, 0, named.size()) > 0.001 && bare != named, "locks by handle reach the notes they name");
        InstRig r(lib);
        int got = 0;
        for (int k = 0; k < 64; ++k) {
            const Lock l{lockKey(PG_FLT1, 1), 0, (int16_t)k};
            if (r.inst->reserveAhead(k % 10, &l, 1) != NoteStart::kNoAhead) ++got;
        }
        ok(got == 20 && r.inst->aheadHeld() == 20,
           "the ring holds two steps a lane, then answers kNoAhead: " + std::to_string(got));
        r.inst->releaseAhead(3);
        r.inst->releaseAhead(3);
        ok(r.inst->aheadHeld() == 19 && r.inst->reserveAhead(0, &synthLock, 0) == NoteStart::kNoAhead,
           "a release twice lets go once; no locks, no handle");
    }
    {
        InstRig r(lib);
        auto k = laneEd(*r.pj, 0, 7);
        k.mute = 0;
        r.tp.playing = 1;
        r.tp.playGen = 1;
        r.run(400);
        ok(rms(r.L, 0, r.L.size()) > 0.01, "the kick lane sounds");
    }
    {
        InstRig r(lib);
        int pad = -1;   // the library's first PRISM pad
        for (int k = 0; k < presetCount() && pad < 0; ++k)
            if (presetEngine(presetIdAt(k)) == core::unit::Prism && presetRole(presetIdAt(k)) == (int)Role::Pad)
                pad = presetIdAt(k);
        const Sound before = r.pj->sounds[0];
        ok(pad >= 0 && presetLoad(pad), "(the library has a PRISM pad)");
        r.inst->previewPreset(0, pad);
        r.run(1200);
        ok(rms(r.L, 0, r.L.size()) > 0.0003 && memcmp(&before, &r.pj->sounds[0], sizeof(before)) == 0,
           "a preset preview sounds, the sound is unchanged");
        InstRig q(lib);   // at the preset's own loudness, not under the trim of the sound it may replace
        q.pj->sounds[0].trim = -450;
        q.inst->previewPreset(0, pad);
        q.run(1200);
        const double is = rms(q.L, 0, q.L.size()) / rms(r.L, 0, r.L.size());
        ok(is > 0.99 && is < 1.01, "a preview is as loud on a lane with a trim: x " + std::to_string(is));
        InstRig t(lib);   // with the song running it has a lane of its own, so the lane's notes keep their trim
        t.pj->sounds[0].trim = -450;
        t.tp.playing = 1;
        t.inst->previewPreset(0, pad);
        const int beat = (int)(60.0 / t.pj->bpm * 44100.0 / 32.0) + 2;
        t.run(beat + 1200);   // nothing on the lane: it is heard after a beat
        InstRig u(lib);   // its oscillators run on while it is silent: the same wait
        u.pj->sounds[0].trim = -450;
        u.run(beat);
        u.inst->previewPreset(0, pad);
        u.run(1200);
        const double with = rms(t.L, (size_t)beat * 32, t.L.size()) / rms(u.L, (size_t)beat * 32, u.L.size());
        ok(with > 0.95 && with < 1.05, "and while the song plays: x " + std::to_string(with));
        int16_t v[cap::kSoundParams] = {}, colour[cap::kColourParams] = {};
        ok(applyPresetSound(core::unit::Prism, v, colour, pad), "(the pad's values)");
        // its own release: whichever pad comes first may ring for seconds
        r.run(200 + (int)((float)v[engines::prism::RELEASE] * 0.001f * 44100.0f / 32.0f));
        ok(r.inst->activeVoices(0) == 0, "and stops");
    }
    testTrial(lib);
    {
        auto render = [&](int cutoff, int reso) {
            InstRig r(lib);
            auto a = laneEd(*r.pj, 0, 0);
            a.mute = 0;
            a.eu = 0;
            a.n = 2;
            for (auto s : a.st) {
                s.ov = 1;
                s.gate = 127;
            }
            int16_t* v = r.pj->sounds[0].params;
            v[engines::prism::SUSTAIN] = 1000;
            v[engines::prism::FTYPE] = engines::prism::kBp;
            v[engines::prism::CUTOFF] = (int16_t)cutoff;
            v[engines::prism::RESO] = (int16_t)reso;
            v[engines::prism::FENV] = 0;
            v[engines::prism::KEYTRK] = 0;
            r.tp.playing = 1;
            r.tp.playGen = 1;
            r.run(300);
            return r.L;
        };
        auto diff = [](const std::vector<float>& x, const std::vector<float>& y) {
            double d = 0, e = 0;
            for (size_t i = 4000; i < x.size() && i < y.size(); ++i) {
                d += (x[i] - y[i]) * (x[i] - y[i]);
                e += x[i] * x[i];
            }
            return e > 0 ? sqrt(d / e) : 0.0;
        };
        const std::vector<float> lo = render(400, 300), hi = render(800, 300), res = render(400, 900);
        ok(rms(lo, 4000, lo.size()) > 1e-4, "a band-pass still lets the note through");
        ok(diff(lo, hi) > 0.2, "CUTOFF changes the sound: " + std::to_string(diff(lo, hi)));
        ok(diff(lo, res) > 0.2, "RESO changes the sound: " + std::to_string(diff(lo, res)));
    }
    {
        InstRig r(lib);
        r.inst->auditionSample(0);
        r.run(300);
        ok(rms(r.L, 0, r.L.size()) > 0.01, "auditioning a sample sounds");
    }
    {
        InstRig r(lib);
        auto a = laneEd(*r.pj, 0, 3);
        a.mute = 0;
        a.eu = 0;
        a.n = 1;
        a.st[0].ov = 1;
        a.st[0].gate = 127;
        r.pj->sounds[1].params[engines::prism::SUSTAIN] = 1000;
        r.tp.playing = 1;
        r.tp.playGen = 1;
        r.run(200);
        r.tp.playing = 0;
        r.inst->stopAllSound();
        r.run(2000);
        ok(rms(r.L, r.L.size() - 4000, r.L.size()) < 1e-4, "STOP + stop all: silence");
    }
}

static void testReviewFindings(SampleLib* lib) {
    {
        InstRig r(lib);
        r.pj->sounds[0].params[engines::prism::RELEASE] = 5;
        r.inst->previewPreset(0, 2);
        r.run(100);
        r.inst->previewPreset(0, 2);
        r.run(100);
        r.inst->previewPreset(0, 1);
        r.run(12000);   // Dimension Bloom releases over 1.5 s
        ok(r.inst->activeVoices(0) == 0,
           "repeated previews all end: " + std::to_string(r.inst->activeVoices(0)) + " voices left");
    }
    {
        InstRig r(lib);
        r.pj->sounds[0].params[engines::prism::RELEASE] = 5;
        r.pj->sounds[0].params[engines::prism::SUSTAIN] = 1000;
        auto a = laneEd(*r.pj, 0, 0);
        a.mute = 0;
        a.eu = 0;
        a.n = 4;
        for (auto st : a.st) {
            st.ov = 0;
            st.gate = 8;
        }
        a.st[0].ov = 1;
        r.tp.playing = 1;
        r.tp.playGen = 1;
        r.inst->setMidi(&gIn, nullptr);
        for (int k = 0; k < 50; ++k) {
            midiIn(2, 1, 60 + k % 5, 100);
            midiIn(1, 1, 60 + k % 5, 0);
            r.run(7);
        }
        r.tp.playing = 0;
        r.run(3000);
        ok(r.inst->activeVoices(0) == 0,
           "live notes mixed with sequenced ones all end: " + std::to_string(r.inst->activeVoices(0)));
    }
    {
        InstRig r(lib);
        r.pj->sounds[1].params[engines::prism::SUSTAIN] = 1000;
        auto a = laneEd(*r.pj, 0, 3);
        a.mute = 0;
        a.eu = 0;
        a.n = 1;
        a.st[0].ov = 1;
        a.st[0].gate = 127;
        r.tp.playing = 1;
        r.tp.playGen = 1;
        r.run(100);
        r.tp.playing = 0;
        partEd(*r.pj, 1).type = PT_SAMPLER;
        r.run(4000);
        partEd(*r.pj, 1).type = PT_CATHODE;
        r.run(50);
        ok(r.inst->activeVoices(1) == 0 && rms(r.L, r.L.size() - 1000, r.L.size()) < 1e-4,
           "after a type change and back: silence (no ghost notes)");
    }
    {
        SamplerPages ln;
        ln.smpParam(PG_SMP, 1) = 127;
        ln.smpParam(PG_SMP, 2) = 0;
        ln.smpParam(PG_SMP, 3) = 2;
        SampleHit h;
        ok(makeHit(ln.smp, nullptr, 0, 24, 120, *lib, 44100.0, h) && h.end > h.start,
           "START past END: a region of at least 4 ms at the end");
        for (int rev = 0; rev < 2; ++rev) {
            ln.smpParam(PG_SMP, 6) = (int16_t)rev;
            makeHit(ln.smp, nullptr, 0, 24, 120, *lib, 44100.0, h);
            audio::Sampler s;
            s.init(44100.0);
            const int32_t hd = s.start(h, 4, 0);
            std::vector<float> L(8832), R(8832);   // whole 32-frame blocks
            for (size_t off = 0; off < L.size(); off += 32) s.render(&L[off], &R[off], 32);
            s.release(hd, 0);
            bool fin = true;
            for (float x : L) fin = fin && std::isfinite(x);
            ok(fin && rms(L, 0, L.size()) > 1e-4,
               std::string("a tiny looped region plays, finite") + (rev ? " (reversed)" : ""));
        }
        ln.smpParam(PG_SMP, 3) = 0;
        ln.smpParam(PG_SMP, 6) = 0;
        ln.smpParam(PG_SMP, 1) = 0;
        ln.smpParam(PG_SMP, 2) = 1;
        makeHit(ln.smp, nullptr, 0, 0, 120, *lib, 44100.0, h);
        audio::Sampler s;
        s.init(44100.0);
        s.start(h, 4, 0);
        std::vector<float> L(4416), R(4416);   // whole 32-frame blocks
        for (size_t off = 0; off < L.size(); off += 32) s.render(&L[off], &R[off], 32);
        ok(rms(L, 0, 400) > 1e-3, "a very short one-shot is heard");
    }
}

static void testMidi(SampleLib* lib) {
    midi::SpscQueue<64>& in = gIn;
    auto send = midiIn;
    const uint8_t On = (uint8_t)midi::Type::NoteOn, Off = (uint8_t)midi::Type::NoteOff,
                  CC = (uint8_t)midi::Type::ControlChange;
    {
        InstRig r(lib);
        r.inst->setMidi(&in, recordOut);
        r.pj->sounds[0].params[engines::prism::RELEASE] = 5;
        r.pj->sounds[0].params[engines::prism::SUSTAIN] = 1000;
        send(On, 1, 60, 100);
        r.run(200);
        ok(rms(r.L, 0, r.L.size()) > 0.005 && r.inst->activeVoices(0) == 1, "MIDI ch 1: lane 1's part plays");
        send(Off, 1, 60, 0);
        r.run(2000);
        ok(r.inst->activeVoices(0) == 0, "and its note-off ends it");
        r.pj->sounds[7].midiCh = 12;
        r.tp.wires.set(Wire::KeysPlay, 1);   // by channel
        const auto movedBy = [&](int lane, int vel) {
            r.pj->sounds[lane].movers[0] = moverOn(MSRC_VEL, MTGT_LEVEL, 1000, MFOL_PER_HIT);
            const int ch = lane ? 12 : 1;
            send(On, ch, 60, vel);
            r.run(200);
            const float v = r.inst->moverNow(lane, 0).out;
            send(Off, ch, 60, 0);
            r.run(2000);
            r.pj->sounds[lane].movers[0] = Mover{};
            r.run(2000);
            return v;
        };
        for (const int lane : {0, 7}) {
            const float soft = movedBy(lane, 30), hard = movedBy(lane, 120);
            ok(fabsf(soft - 30 / 127.0f) < 0.02f && fabsf(hard - 120 / 127.0f) < 0.02f,
               "a key's VEL reaches its mover on lane " + std::to_string(lane + 1) + ": " + std::to_string(soft) +
                   ", " + std::to_string(hard));
        }
        send(On, 1, 62, 100);
        send(On, 1, 64, 0);
        r.run(100);
        send(CC, 1, 123, 0);
        r.run(2000);
        ok(r.inst->activeVoices(0) == 0, "all notes off ends what the channel holds");
    }
    {
        InstRig r(lib);
        r.inst->setMidi(&in, recordOut);
        Sound& so = r.pj->sounds[0];
        app::makeSound(so, core::unit::Fm, engines::paramsOf);
        so.params[engines::fm::INDEX] = 0;   // a sine, so its rises through 0 are its pitch
        so.params[engines::fm::SUSTAIN] = 1000;
        r.run(1);
        send(On, 1, 60, 100);
        r.run(50);
        const auto rises = [&] {
            const size_t from = r.L.size();
            r.run(1000);
            int n = 0;
            for (size_t i = from + 1; i < r.L.size(); ++i) n += r.L[i - 1] < 0 && r.L[i] >= 0;
            return n;
        };
        const int still = rises();
        send((uint8_t)midi::Type::PitchBend, 1, 0x7F, 0x7F);
        r.run(2);
        const int up = rises();
        send((uint8_t)midi::Type::PitchBend, 1, 0, 0x40);
        r.run(2);
        const int back = rises();
        ok(still > 50 && near((double)up / still, 1.1225, 0.02) && near((double)back / still, 1.0, 0.02),
           "the pitch wheel bends a sounding note two semitones and lets it go: " + std::to_string(still) + ", " +
               std::to_string(up) + ", " + std::to_string(back));
        for (const bool wheel : {true, false}) {   // a mover from WHEEL or TOUCH to PITCH, all the way: an octave
            so.movers[0] = app::moverOn(wheel ? app::MSRC_WHEEL : app::MSRC_TOUCH, app::MTGT_PITCH, 1000);
            r.run(500);
            const int low = rises();
            if (wheel) send((uint8_t)midi::Type::ControlChange, 1, 1, 127);
            else send((uint8_t)midi::Type::ChannelPressure, 1, 127, 0);
            r.run(500);
            const int high = rises();
            ok(near((double)low / still, 1.0, 0.02) && near((double)high / still, 2.0, 0.03),
               std::string(wheel ? "the mod wheel" : "pressure") +
                   " moves PITCH through a mover: " + std::to_string(low) + ", " + std::to_string(high));
            if (wheel) send((uint8_t)midi::Type::ControlChange, 1, 1, 0);
            else send((uint8_t)midi::Type::ChannelPressure, 1, 0, 0);
            so.movers[0] = app::Mover{};
        }
        send(Off, 1, 60, 0);
        r.run(400);
    }
    for (const core::UnitId engine : {core::unit::Prism, core::unit::Fm}) {
        const bool prism = engine == core::unit::Prism;
        const char* who = prism ? "PRISM" : "FM";
        InstRig r(lib);
        r.inst->setMidi(&in, recordOut);
        Sound& so = r.pj->sounds[0];
        app::makeSound(so, engine, engines::paramsOf);
        so.voices = 1;
        int16_t* v = so.params;
        if (prism) {
            v[engines::prism::DECAY] = 50;
            v[engines::prism::SUSTAIN] = 800;
            v[engines::prism::RELEASE] = 50;
        } else {
            v[engines::fm::DECAY] = 50;
            v[engines::fm::SUSTAIN] = 800;
            v[engines::fm::RELEASE] = 50;
        }
        r.run(1);
        send(On, 1, 60, 100);
        r.run(1400);   // a second: twenty times DECAY
        const size_t n = r.L.size();
        ok(r.inst->activeVoices(0) == 1 && rms(r.L, n - 2000, n) > 1e-3,
           std::string(who) + ": a held key holds at SUSTAIN: " + std::to_string(rms(r.L, n - 2000, n)));
        send(Off, 1, 60, 0);
        r.run(400);
        ok(r.inst->activeVoices(0) == 0 && rms(r.L, r.L.size() - 2000, r.L.size()) < 1e-4,
           std::string(who) + ": and its note-off lets it go");
    }
    {
        InstRig r(lib);
        r.inst->setMidi(&in, recordOut);
        send(On, 10, 40, 100);
        r.run(300);
        ok(rms(r.L, 0, r.L.size()) < 1e-6, "ch 10 note 40: no lane, silence");
        send(On, 10, 36, 100);
        send(Off, 10, 36, 0);
        r.run(300);
        ok(rms(r.L, 0, r.L.size()) > 0.01, "ch 10 note 36: lane 8 (kick) sounds");
    }
    {
        InstRig r(lib);
        r.inst->setMidi(&in, recordOut);
        r.inst->setLivePart(1);
        r.pj->sounds[1].params[engines::prism::SUSTAIN] = 1000;
        send(On, 12, 60, 100);
        r.run(200);
        ok(r.inst->activeVoices(1) == 1 && r.inst->activeVoices(0) == 0, "ch 12 (no lane): the part on screen plays");
        r.inst->setLivePart(0);   // the screen moves on while the note is held: its note-off still ends it
        send(Off, 12, 60, 0);
        r.run(3000);
        ok(r.inst->activeVoices(1) == 0, "ch 12's note-off ends it on the part it started on");
    }
    {
        InstRig r(lib);
        midi::SpscQueue<64> ctl;
        uint32_t down[4];
        midi::Event e;
        r.inst->setMidi(&in, recordOut);
        r.inst->setControlOut(&ctl);
        r.pj->sounds[0].params[engines::prism::SUSTAIN] = 1000;
        r.pj->sounds[0].params[engines::prism::RELEASE] = 5;
        send(On, 16, 60, 100);
        r.run(50);
        r.inst->chordKeys(down);
        ok(ctl.pop(e) && e.type == midi::Type::NoteOn && e.data1 == 60 && down[1] == 1u << 28 &&
               r.inst->activeVoices(0) == 0,
           "ch 16: a chord key, and no lane plays");
        send(Off, 16, 60, 0);
        r.run(1);
        r.inst->chordKeys(down);
        ok(!down[1] && !ctl.pop(e), "let go");
        send(On, 1, 64, 100);
        r.run(20);
        ok(r.inst->activeVoices(0) == 1 && !ctl.pop(e), "ch 1 still plays lane 1");
        for (int cc : {1, 64, 74, 121}) in.push(midi::Event{midi::Type::ControlChange, 0, (uint8_t)cc, 0});
        r.run(1);
        ok(ctl.pop(e) && e.data1 == 74 && !ctl.pop(e),
           "a CC no lane answers goes to the main loop (a learned knob), the wheel and the pedal do not");
        r.inst->setChordKeys(true);
        send(On, 1, 67, 100);
        r.run(20);
        r.inst->chordKeys(down);
        ok(r.inst->activeVoices(0) == 1 && ctl.pop(e) && e.data1 == 67 && down[2] == 1u << 3,
           "HARMONY held: ch 1's keys are chords too");
        send(Off, 1, 64, 0);
        r.run(3000);
        ok(r.inst->activeVoices(0) == 0, "a lane's note struck before the hold still gets its note-off");
        r.inst->setChordKeys(false);
        send(Off, 1, 67, 0);
        r.run(1);
        r.inst->chordKeys(down);
        ok(!(down[0] | down[1] | down[2] | down[3]), "a chord key let go after HARMONY is let go");
        r.pj->sounds[1].midiCh = 16;
        r.tp.wires.set(Wire::KeysPlay, 1);   // by channel
        r.pj->sounds[1].params[engines::prism::SUSTAIN] = 1000;
        send(On, 16, 60, 100);
        r.run(50);
        ok(r.inst->activeVoices(1) == 1 && !ctl.pop(e), "a lane on ch 16 has it");
        for (int k = 0; k < 70; ++k) {
            send(On, 1, k, 0);
            r.run(1);
        }   // note-offs for notes never on
        r.inst->setRendering(true);
        send(On, 16, 60, 100);
        r.run(1);
        ok(!ctl.pop(e), "a render hears no keyboard");
    }
    {
        InstRig r(lib);
        gSent.clear();
        r.inst->setMidi(&in, recordOut);
        auto a = laneEd(*r.pj, 0, 0);
        // a note on every step, half its length (32 = one step)
        a.mute = 0;
        a.eu = 0;
        a.n = 4;
        for (auto st : a.st) {
            st.ov = 1;
            st.gate = 16;
        }
        r.pj->swing = 0;   // every step as long as the next
        laneEd(*r.pj, 0, 7).mute = 0;   // the kick, on 10
        laneEd(*r.pj, 0, 3).mute = 0;
        r.pj->sounds[3].midiCh = 0;
        r.tp.playing = 1;
        r.tp.playGen = 1;
        r.run(3000);
        // stop while lane 1's note is held: 10 blocks after one starts
        for (int k = 0; k < 2000; ++k) {
            const size_t n = gSent.size();
            r.run(1);
            bool on = false;
            for (size_t i = n; i < gSent.size(); ++i) on = on || gSent[i].st == 0x90;
            if (on) break;
        }
        r.run(10);
        const int synthOn = countSent(0x90), kickOn = countSent(0x99, 36);
        ok(synthOn > 0 && kickOn > 0,
           "lane 1 sends on ch 1, the kick sends note 36 on ch 10: " + std::to_string(synthOn) + " " +
               std::to_string(kickOn));
        ok(countSent(0x99) == kickOn, "the kick sends only its trigger note");
        int ch4 = 0;
        for (const Sent& m : gSent) ch4 += (m.st & 0x0F) == 3;
        ok(ch4 == 0, "a lane with MIDI off sends nothing");
        r.tp.playing = 0;
        r.inst->stopAllSound();
        r.run(2);
        std::string why;
        ok(balanced(why), "every note-on has its note-off after STOP: " + why);
        // the old note's end is still due, and must not end the new note
        const size_t mark = gSent.size();
        r.tp.playGen = 2;
        r.tp.playing = 1;
        r.run(4);   // the first new step starts at once
        const int newOn = countSent(0x90);
        r.run(2000);
        r.tp.playing = 0;
        r.inst->stopAllSound();
        r.run(2000);
        ok(balanced(why), "PLAY again inside the old gates, then STOP: still balanced: " + why);
        auto gateOf = [](size_t from) {
            for (size_t i = from; i < gSent.size(); ++i)
                if (gSent[i].st == 0x90)
                    for (size_t j = i + 1; j < gSent.size(); ++j)
                        if (gSent[j].st == 0x80 && gSent[j].d1 == gSent[i].d1) return gSent[j].block - gSent[i].block;
            return -1;
        };
        const int gate = gateOf(0), again = gateOf(mark);
        ok(newOn > 0 && gate > 50 && again >= gate - 2,
           "a note started after STOP keeps its gate: " + std::to_string(again) + " of " + std::to_string(gate) +
               " blocks");
        r.run(500);
        ok(balanced(why), "and nothing more afterwards: " + why);
        bool velOk = true;
        for (const Sent& m : gSent)
            if ((m.st & 0xF0) == 0x90 && (m.d2 < 1 || m.d2 > 127)) velOk = false;
        ok(velOk, "note-on velocities 1..127");
    }
    {
        InstRig r(lib);
        gSent.clear();
        r.inst->setMidi(&in, recordOut);
        makeSound(r.pj->sounds[8], core::unit::Prism, engines::paramsOf);
        r.pj->sounds[8].role = (uint8_t)Role::Lead;
        r.pj->sounds[8].midiCh = kDrumChannel;
        r.pj->sounds[8].midiNote = 38;
        r.pj->sounds[7].role = (uint8_t)Role::Kick;
        for (const int l : {7, 8}) {
            auto e = laneEd(*r.pj, 0, l);
            e.mute = 0;
            e.eu = 0;
            e.root = 60;
            r.pj->grounds[0].lanes[l].pitch = (uint8_t)Follow::Free;
            for (auto st : e.st) st.ov = 0;
            for (const int s : {0, 4, 8}) {
                e.st[s].ov = 1;
                e.st[s].note = (int8_t)s;
            }
        }
        r.tp.playing = 1;
        r.tp.playGen = 1;
        r.run(3000);
        r.tp.playing = 0;
        r.inst->stopAllSound();
        r.run(3000);
        std::string why;
        ok(countSent(0x98, 60) && countSent(0x98, 64) && countSent(0x98, 68) && balanced(why),
           "a lead on lane 9 sends its three notes on 9: " + std::to_string(countSent(0x98)) + " " + why);
        ok(countSent(0x99) > 0 && countSent(0x99) == countSent(0x99, 36),
           "and the kick beside it only its trigger note on 10");
    }
    {
        static SampleLib none;   // no hit starts
        InstRig r(&none);
        gSent.clear();
        r.inst->setMidi(&in, recordOut);
        laneEd(*r.pj, 0, 7).mute = 0;
        r.tp.playing = 1;
        r.tp.playGen = 1;
        r.run(3000);
        r.tp.playing = 0;
        r.inst->stopAllSound();
        r.run(50);
        ok(countSent(0x99) > 0 && countSent(0x89) == countSent(0x99), "an unsounding lane still sends, on and off");
    }
    {
        InstRig r(lib);
        gSent.clear();
        r.inst->setMidi(&in, recordOut);
        r.pj->sounds[0].midiCh = 10;
        r.pj->sounds[0].midiNote = 50;   // lane 1 joins the drums on 10
        auto a = laneEd(*r.pj, 0, 0);
        a.mute = 0;
        a.eu = 0;
        a.n = 4;
        for (auto st : a.st) {
            st.ov = 0;
            st.gate = 100;
        }
        a.st[0].ov = 1;
        a.st[0].chord = 2;
        r.tp.playing = 1;
        r.tp.playGen = 1;
        r.run(3000);
        r.tp.playing = 0;
        r.inst->stopAllSound();
        r.run(3000);
        std::string why;
        ok(countSent(0x99, 50) > 0 && balanced(why), "chords on a trigger note: balanced: " + why);
        int maxOn = 0, on = 0;
        for (const Sent& m : gSent)
            if (m.d1 == 50) {
                on += m.st == 0x99 ? 1 : -1;
                maxOn = std::max(maxOn, on);
            }
        ok(maxOn == 1, "never two starts of the trigger note without an end between: " + std::to_string(maxOn));
    }
    {
        InstRig r(lib);
        gSent.clear();
        static int budget = 0;
        r.inst->setMidi(&in, [](const uint8_t* b, int n) {
            bool on = false;
            for (int i = 0; i + 2 < n; i += 3) on = on || (b[i] & 0xF0) == 0x90;
            if (on && budget-- <= 0) return false;
            return recordOut(b, n);
        });
        budget = 3;
        laneEd(*r.pj, 0, 7).mute = 0;
        r.tp.playing = 1;
        r.tp.playGen = 1;
        r.run(3000);
        r.tp.playing = 0;
        r.inst->stopAllSound();
        r.run(500);
        std::string why;
        ok(countSent(0x99) == 3 && balanced(why), "dropped note-ons send no note-offs: " + why);
    }
    {
        midi::OutRing<64> ring(3 * 8);
        int ons = 0;
        while (ring.put(0x90, 60, 100)) ++ons;
        ok(ons == (64 - 24) / 3, "note-ons stop at the reserve: " + std::to_string(ons));
        int offs = 0;
        while (ring.put(0x80, 60, 0)) ++offs;
        ok(offs >= 8, "note-offs still fit: " + std::to_string(offs));
        uint8_t b;
        int n = 0;
        while (ring.take(b)) ++n;
        ok(n == 3 * (ons + offs) && ring.empty() && ring.dropped() == 2, "the ring hands back every byte");
        // the end must not eat the room kept for ends
        while (ring.put(0x90, 60, 100)) {}
        const uint32_t before = ring.size();
        const uint8_t pair[6] = {0x80, 60, 0, 0x90, 60, 100};
        ok(!ring.put(pair, 6) && ring.size() == before, "a retrigger over the reserve: nothing queued");
        const uint8_t press[2] = {0xD0, 9}, patch[2] = {0xC0, 9}, clock = 0xF8;
        ok(!ring.put(0xE0, 3, 65) && !ring.put(0xB0, 1, 9) && !ring.put(0xA0, 60, 9) && !ring.put(press, 2) &&
               ring.size() == before,
           "nor a bend, a wheel or pressure");
        ok(ring.put(0xE0, 0, 64) && ring.put(0xB0, 64, 0) && ring.put(patch, 2) && ring.put(&clock, 1),
           "a bend and a pedal back at rest, a patch and the clock are taken");
        ok(ring.put(0xB0, 0, 1) && ring.put(0xB0, 32, 5) && ring.put(0xB0, 123, 1),
           "a patch's bank goes with it, and ALL NOTES OFF whatever its value");
    }
    {
        InstRig r(lib);
        r.inst->setMidi(&in, recordOut);
        for (int i = 8; i < 10; ++i) r.pj->sounds[i].midiCh = 0;   // the kick alone on 10
        send(On, 10, 36, 100);
        r.run(400);
        const double base = rms(r.L, 0, r.L.size());
        ok(base > 0.01, "ch 10 note 36 (the base note) plays the kick");
        send(On, 10, 127, 100);   // far above: clamped to +48, still plays
        r.run(50);
        bool finite = true;
        for (float v : r.L) finite = finite && std::isfinite(v);
        ok(finite, "a far transposition stays finite");
        send(CC, 10, 123, 0);
        r.run(10);
    }
}

// The effects (fx/FxSection.h): through the section, then through the instrument.

struct FxRig {
    fx::FxSection s;
    FxSettings f;
    int bpm = 120;
    float gain[fx::FxSection::kSounds] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};   // the parts' faders
    std::vector<float> L, R;
    bool allSounding = false;   // tell the section every part has sound (silent parts then go the long way round)
    FxRig() {
        s.init(44100.0f);
        defaultFx(f);
    }
    // `src(part, i)` gives each part's input sample at absolute index
    template <class F>
    void run(int blocks, F src) {
        for (int b = 0; b < blocks; ++b) {
            s.apply(f, bpm);
            constexpr int P = fx::FxSection::kSounds;
            float pl[P][32], pr[P][32], ol[32] = {}, orr[32] = {};
            float* PL[P];
            float* PR[P];
            float unity[P];
            uint32_t sounding = 0;
            const size_t base = L.size();
            for (int p = 0; p < P; ++p) {
                PL[p] = pl[p];
                PR[p] = pr[p];
                unity[p] = gain[p];
                for (int i = 0; i < 32; ++i) {
                    pl[p][i] = src(p, base + i);
                    pr[p][i] = pl[p][i];
                    if (pl[p][i] != 0.0f) sounding |= 1u << p;
                }
            }
            s.process(PL, PR, unity, allSounding ? 0x7Fu : sounding, ol, orr, 32);
            L.insert(L.end(), ol, ol + 32);
            R.insert(R.end(), orr, orr + 32);
        }
    }
    // `eff`: 0 delay, 1 reverb, 2 chorus. The send is the column of the slot holding it: the chorus takes slot A, the
    // delay leaves
    void send(int part, int eff, int pct) {
        if (eff == 2) {
            f.slots[0] = SLOT_CHORUS;
            s.setSlot(0, fx::FxSection::CHORUS);
        }
        const int col = eff == 2 ? 0 : eff;
        f.send[part][col] = (int16_t)(pct * 127 / 100);
    }
};
static double maxAbs(const std::vector<float>& v, size_t a, size_t b) {
    double m = 0;
    for (size_t i = a; i < b && i < v.size(); ++i) m = std::max(m, (double)fabsf(v[i]));
    return m;
}
static double maxStep(const std::vector<float>& v, size_t a, size_t b) {
    double m = 0;
    for (size_t i = a + 1; i < b && i < v.size(); ++i) m = std::max(m, (double)fabsf(v[i] - v[i - 1]));
    return m;
}

static void testFxSection() {
    // the send ramps in over a few ms
    auto impulse = [](int p, size_t i) { return p == 0 && i == 8000 ? 0.5f : 0.0f; };
    const size_t I0 = 8000;
    auto sine = [](int p, size_t i) { return p == 0 ? 0.3f * sinf(6.2831853f * 220.0f * (float)i / 44100.0f) : 0.0f; };
    {
        FxRig r;
        r.s.apply(r.f, r.bpm);
        ok(!r.s.active(), "defaults: the effects section has nothing to do");
        r.f.comp[0] = 1;
        r.s.apply(r.f, r.bpm);
        ok(r.s.active(), "the compressor on: active");
    }
    {
        FxRig r;
        r.f.delay[0] = 0;   // FREE
        r.f.delay[1] = (int16_t)fxDefault(FX_DELAY, 1);   // 300 ms
        r.send(0, 0, 100);
        r.run(1200, impulse);   // ~0.87 s
        const double want = delayMs(0, r.f.delay[1], 120) * 0.001 * 44100.0;
        size_t at = 0;
        double best = 0;
        for (size_t i = I0 + (size_t)want - 400; i < I0 + (size_t)want + 400; ++i)
            if (fabsf(r.L[i]) > best) {
                best = fabsf(r.L[i]);
                at = i;
            }
        ok(best > 0.05 && fabs((double)(at - I0) - want) < 250,
           "delay: the echo is at the set time (" + std::to_string(at - I0) + " vs " + std::to_string((int)want) +
               ", level " + std::to_string(best) + ")");
        double second = maxAbs(r.L, I0 + (size_t)(2 * want) - 400, I0 + (size_t)(2 * want) + 400);
        ok(second > 0.08 * best && second < 0.6 * best,
           "delay: a second echo, quieter than the first (the loop filters take their share): " +
               std::to_string(second / best));
        FxRig nf;
        nf.f.delay[0] = 0;
        nf.f.delay[2] = 0;
        nf.send(0, 0, 100);   // FEEDBACK 0
        nf.run(1200, impulse);
        ok(maxAbs(nf.L, I0 + (size_t)(2 * want) - 400, I0 + (size_t)(2 * want) + 400) < 0.02 * best,
           "delay: no feedback, no second echo");
        ok(maxAbs(r.L, I0 + 100, I0 + (size_t)want - 400) < 0.01, "delay: nothing between the dry hit and the echo");
        r.f.delay[7] = 0;   // RETURN 0
        r.run(2, impulse);
    }
    {
        FxRig r;
        r.f.reverb[1] = (int16_t)fxDefault(FX_REVERB, 1);   // 2.5 s
        r.send(0, 1, 100);
        r.run(4800, impulse);   // 3.5 s
        double early = 0, late = 0;
        for (size_t i = I0 + 2000; i < I0 + 12000; ++i) early += (double)r.L[i] * r.L[i];
        for (size_t i = I0 + 100000; i < I0 + 110000 && i < r.L.size(); ++i) late += (double)r.L[i] * r.L[i];
        const double db = 10.0 * log10(late / early);
        ok(early > 1e-6 && db < -30 && db > -90,
           "reverb: the tail decays: " + std::to_string(db) + " dB between 0.05-0.27 s and 2.3-2.5 s");
        ok(maxAbs(r.L, I0 + 1, I0 + 3) < 0.5 && maxAbs(r.L, I0 + 2000, I0 + 8000) > 1e-3,
           "reverb: the tail builds up after the dry hit");
        // 0% = mono
        r.f.reverb[4] = 0;
        FxRig m;
        m.f.reverb[4] = 0;
        m.send(0, 1, 100);
        m.run(1500, impulse);
        double d = 0;
        for (size_t i = I0 + 5000; i < I0 + 40000; ++i) d = std::max(d, (double)fabsf(m.L[i] - m.R[i]));
        ok(d < 1e-6, "reverb: WIDTH 0 is mono: " + std::to_string(d));
    }
    {   // the wet alone (the dry part is subtracted)
        auto noise = [](int p, size_t i) {   // a pure function of the sample index
            uint32_t x = (uint32_t)i * 2654435761u + 12345u;
            x ^= x >> 15;
            x *= 2246822519u;
            x ^= x >> 13;
            x *= 3266489917u;
            x ^= x >> 16;
            return p == 0 ? 0.2f * ((int)(x >> 8) / (float)(1 << 23) - 1.0f) : 0.0f;
        };
        for (int e = 0; e < 3; ++e) {
            FxRig r;
            r.send(0, e, 100);
            r.run(3000, noise);
            std::vector<float> src(r.L.size());
            for (size_t i = 0; i < src.size(); ++i) src[i] = noise(0, i);
            double in = 0, out = 0;
            for (size_t i = 60000; i < 90000; ++i) {
                const double w = r.L[i] - src[i];
                out += w * w;
                in += (double)src[i] * src[i];
            }
            const double gain = sqrt(out / in);
            printf("fx level: the wet of a full send of noise through %s is x%.2f of the noise\n",
                   e == 0       ? "DELAY"
                       : e == 1 ? "REVERB"
                                : "CHORUS",
                   gain);
            ok(gain > 0.3 && gain < 2.0,
               std::string("a full send through ") +
                   (e == 0       ? "DELAY"
                        : e == 1 ? "REVERB"
                                 : "CHORUS") +
                   " returns about the noise's level: x" + std::to_string(gain));
        }
    }
    {
        auto st = [](int p, size_t i) { return p == 0 ? 0.3f * sinf((float)i * 0.0313f) : 0.0f; };
        FxRig a, m, w;
        for (FxRig* r : {&a, &m, &w}) r->send(0, 1, 100);   // the reverb's return is stereo
        m.f.punch[kPunchWidth] = 0;
        w.f.punch[kPunchWidth] = 127;
        a.run(400, st);
        m.run(400, st);
        w.run(400, st);
        ok(mixWidth(fxDefault(FX_PUNCH, kPunchWidth)) == 1.0f && mixWidth(63) == 1.0f && mixWidth(64) == 1.0f &&
               mixWidth(62) < 1.0f,
           "WIDTH's two centre stops are exactly 1");
        double mono = 0, sideA = 0, sideW = 0;
        for (size_t i = 8000; i < a.L.size(); ++i) {
            mono = std::max(mono, (double)fabsf(m.L[i] - m.R[i]));
            sideA = std::max(sideA, (double)fabsf(a.L[i] - a.R[i]));
            sideW = std::max(sideW, (double)fabsf(w.L[i] - w.R[i]));
        }
        ok(mono < 1e-4, "WIDTH 0: mono (the glide home leaves a trace), " + std::to_string(mono));
        ok(sideA > 1e-3 && sideW > 1.5 * sideA,
           "WIDTH 200%: the side grows: " + std::to_string(sideA) + " -> " + std::to_string(sideW));
    }
    {
        auto st = [](int p, size_t i) { return p == 0 ? 0.3f * sinf((float)i * 0.0071f) : 0.0f; };   // 50 Hz
        FxRig a, b;
        ok(!a.s.active(), "a dry song leaves the effects section alone");
        b.f.punch[kPunchLow] = 0;
        a.run(400, st);
        b.run(400, st);
        double was = 0, is = 0;
        for (size_t i = 6000; i < a.L.size(); ++i) {
            was += (double)a.L[i] * a.L[i];
            is += (double)b.L[i] * b.L[i];
        }
        ok(b.s.active() && is < 0.1 * was,
           "LOW at its foot takes the lows out of a song with no other effect: x" + std::to_string(sqrt(is / was)));
    }
    {
        FxRig r;
        r.f.chorus[4] = 127;
        r.send(0, 2, 100);
        r.run(1500, sine);
        bool fin = true;
        for (float v : r.L) fin = fin && std::isfinite(v);
        double diff = 0;
        for (size_t i = 20000; i < 40000; ++i) diff = std::max(diff, (double)fabsf(r.L[i] - r.R[i]));
        ok(fin && maxAbs(r.L, 20000, 40000) > 0.05 && diff > 0.02,
           "chorus: a wet stereo signal: " + std::to_string(maxAbs(r.L, 20000, 40000)) + " " + std::to_string(diff));
    }
    {
        FxRig r;
        r.f.comp[0] = 1;
        r.f.comp[1] = (int16_t)fxDefault(FX_COMP, 1);   // -18 dB
        r.f.comp[2] = 3;   // 4:1
        r.f.comp[5] = 0;   // no makeup
        auto loud = [](int p, size_t i) {
            return p == 0 ? 0.5f * sinf(6.2831853f * 220.0f * (float)i / 44100.0f) : 0.0f;
        };
        r.run(1500, loud);
        const double out = maxAbs(r.L, 40000, 47000), inp = 0.5;
        const double reduction = 20.0 * log10(inp / out);
        const double expect = (20.0 * log10(0.5) + 18.0) * (1.0 - 1.0 / 4.0);
        ok(fabs(reduction - expect) < 3.5,
           "comp: gain reduction " + std::to_string(reduction) + " dB, expected about " + std::to_string(expect));
        FxRig q;
        q.f.comp[0] = 1;
        q.f.comp[5] = 0;   // no makeup
        auto quiet = [](int p, size_t i) {
            return p == 0 ? 0.02f * sinf(6.2831853f * 220.0f * (float)i / 44100.0f) : 0.0f;
        };
        q.run(1500, quiet);
        ok(fabs(maxAbs(q.L, 40000, 47000) / 0.02 - 1.0) < 0.1,
           "comp: below the threshold the signal passes: x" + std::to_string(maxAbs(q.L, 40000, 47000) / 0.02));
        FxRig o;
        o.f.comp[0] = 0;
        o.f.amp[0][0] = 0;
        o.send(0, 0, 100);   // something must be active for the section to run
        o.run(100, loud);
        double dev = 0;
        for (size_t i = 2000; i < 3000; ++i) dev = std::max(dev, (double)fabsf(o.L[i] - loud(0, i)));
        ok(dev < 1e-6, "comp off: the dry bus carries the part unchanged: " + std::to_string(dev));
    }
    {
        FxRig r;
        r.f.amp[0][0] = 2;   // crunch
        r.f.amp[0][1] = 100;   // drive
        r.run(2000, sine);
        bool fin = true;
        for (float v : r.L) fin = fin && std::isfinite(v);
        // the third harmonic: a Goertzel at 660 Hz against the fundamental at 220
        auto gz = [&](double hz) {
            double c = 2 * cos(2 * M_PI * hz / 44100.0), s1 = 0, s2 = 0;
            for (size_t i = 30000; i < 62000; ++i) {
                const double x = r.L[i] + c * s1 - s2;
                s2 = s1;
                s1 = x;
            }
            return sqrt(s1 * s1 + s2 * s2 - c * s1 * s2);
        };
        ok(fin && maxAbs(r.L, 30000, 62000) > 0.02 && gz(660.0) > 0.05 * gz(220.0),
           "amp: crunch makes harmonics: 3rd/1st = " + std::to_string(gz(660.0) / gz(220.0)));
        FxRig off;
        off.f.amp[0][0] = 0;
        off.f.comp[0] = 1;
        off.f.comp[5] = 0;   // no makeup
        off.f.comp[6] = 0;   // only the dry bus remains
        off.run(300, sine);
        double dev = 0;
        // from 90 ms: MIX has glided home
        for (size_t i = 4000; i < 9000; ++i) dev = std::max(dev, (double)fabsf(off.L[i] - sine(0, i)));
        ok(dev < 1e-3, "amp OFF: the part passes through unchanged: " + std::to_string(dev));
    }
    {
        auto run = [&](auto move, const char* name, int eff) {
            FxRig r;
            r.send(0, eff, 100);
            r.run(800, sine);
            const size_t at = r.L.size();
            move(r);
            r.run(60, sine);
            const double before = maxStep(r.L, at - 6000, at), after = maxStep(r.L, at, at + 1800);
            ok(after < 3.0 * before + 0.01,
               std::string("no step when moving ") + name + ": " + std::to_string(after) + " vs " +
                   std::to_string(before));
        };
        run([](FxRig& r) { r.f.delay[7] = 20; }, "the delay return", 0);
        run([](FxRig& r) { r.send(0, 0, 10); }, "a delay send", 0);
        run([](FxRig& r) { r.f.reverb[7] = 30; }, "the reverb return", 1);
        run([](FxRig& r) { r.f.reverb[0] = 120; }, "the reverb size", 1);
        run([](FxRig& r) { r.f.chorus[7] = 30; }, "the chorus return", 2);
        run([](FxRig& r) { r.f.reverb[4] = 0; }, "the reverb width", 1);
        run([](FxRig& r) { r.f.delay[2] = 0; }, "the delay feedback", 0);
        run([](FxRig& r) { r.f.chorus[5] = 127; }, "the chorus tone", 2);
        run([](FxRig& r) { r.f.chorus[2] = 100; }, "the chorus delay", 2);
        run([](FxRig& r) { r.f.chorus[1] = 120; }, "the chorus depth", 2);
        run(
            [](FxRig& r) {
                r.f.comp[0] = 1;
                r.f.comp[5] = 100;
            },
            "the compressor makeup", 0);
        {   // the amp's character changes, so the steps are compared with its own steady sound
            FxRig r;
            r.f.amp[0][0] = 2;
            r.f.amp[0][1] = 90;
            r.send(0, 0, 0);
            r.run(800, sine);
            const size_t at = r.L.size();
            r.f.amp[0][0] = 3;
            r.run(60, sine);
            r.run(800, sine);
            const double steady = maxStep(r.L, at + 20000, at + 27000), around = maxStep(r.L, at, at + 3000);
            ok(around < 2.0 * steady + 0.01,
               "no step when switching the amp model: " + std::to_string(around) + " vs the steady " +
                   std::to_string(steady));
        }
    }
    {   // the effect may sleep only after the echo, though the send was dropped
        FxRig r;
        r.bpm = 40;
        r.f.delay[0] = 1;   // 1/4 at 40 BPM: 1500 ms
        r.f.delay[2] = 0;
        r.send(0, 0, 100);
        auto hit = [](int p, size_t i) { return p == 0 && i == 8000 ? 0.5f : 0.0f; };
        r.run(300, hit);
        r.send(0, 0, 0);
        r.run(2400, hit);   // 1.74 s: the echo is due at 8000 + 66150
        ok(maxAbs(r.L, 8000 + 66150 - 400, 8000 + 66150 + 400) > 0.03,
           "a 1.5 s echo arrives although the send was dropped: " +
               std::to_string(maxAbs(r.L, 8000 + 66150 - 400, 8000 + 66150 + 400)));
        ok(!r.s.asleep(0), "the delay is not asleep before its echo");
        r.run(4500, hit);
        ok(r.s.asleep(0), "and sleeps once the echo is long gone");
    }
    {
        FxRig r;
        r.f.delay[0] = 0;
        r.f.delay[1] = 10;
        r.f.delay[2] = 0;
        r.send(0, 0, 100);
        r.run(300, [](int, size_t) { return 0.0f; });
        r.send(0, 0, 0);
        // long enough to fall asleep (its longest time, 2 s, plus 1.5 s)
        r.run(5200, [](int, size_t) { return 0.0f; });
        ok(r.s.asleep(0), "the delay has fallen asleep");
        r.f.delay[1] = 127;   // 1000 ms while it sleeps
        r.send(0, 0, 100);
        const size_t at0 = r.L.size();
        r.run(1700, [at0](int p, size_t i) { return p == 0 && i == at0 + 6000 ? 0.5f : 0.0f; });
        const double want = 1000.0 * 44.1;
        ok(maxAbs(r.L, at0 + 6000 + (size_t)want - 600, at0 + 6000 + (size_t)want + 600) > 0.03 &&
               maxAbs(r.L, at0 + 6000 + 1000, at0 + 6000 + (size_t)want - 3000) < 0.01,
           "a sleeping delay wakes at the time set meanwhile: the echo at 1 s, nothing before it");
    }
    {
        FxRig r;
        r.send(0, 1, 100);
        auto hitAt = [](size_t at) {
            return [at](int p, size_t i) { return p == 0 && i >= at && i < at + 2000 ? 0.3f : 0.0f; };
        };
        r.run(10, hitAt(1000000));
        ok(r.s.asleep(1) && r.s.active(), "a send up with nothing coming in: asleep, and the section keeps listening");
        r.run(300, hitAt(4000));
        ok(!r.s.asleep(1), "the reverb is awake while it rings");
        // 8.7 s: about 4.2 s of tail to -100 dBFS and a second more
        r.run(12000, hitAt(4000));
        ok(r.s.asleep(1), "and sleeps when nothing comes in and the tail has gone, the send still up");
        ok(r.s.active(), "still listening");
        const size_t at = r.L.size() + 320;
        r.run(400, hitAt(at));
        ok(!r.s.asleep(1), "the first sound wakes it");
        ok(maxAbs(r.L, at + 8000, at + 11000) > 1e-3, "and it has a tail again");
    }
    {
        for (int e : {0, 2}) {
            FxRig r;
            r.f.delay[0] = 0;
            r.f.delay[1] = 40;
            r.f.delay[2] = 0;
            r.send(0, e, 100);
            r.run(10, [](int, size_t) { return 0.0f; });
            ok(r.s.asleep(e), "asleep with a send up and nothing coming in");
            const size_t at = r.L.size() + 320 + 7;
            r.run(300, [at](int p, size_t i) { return p == 0 && i == at ? 0.5f : 0.0f; });
            ok(!r.s.asleep(e), "a hit in the middle of a block wakes it");
            const size_t from = at + 30;
            ok(maxAbs(r.L, from, r.L.size()) > 1e-3, "and its echo comes out");
        }
    }
    {
        for (int e : {0, 2}) {
            FxRig r;
            r.f.delay[0] = 0;
            r.f.delay[1] = 5;
            r.f.delay[2] = 0;
            auto sine = [](int p, size_t i) { return p == 0 ? 0.3f * sinf((float)i * 0.0313f) : 0.0f; };
            r.run(30, sine);
            ok(r.s.asleep(e), "the effect is asleep with its send at 0");
            const size_t at = r.L.size();
            r.send(0, e, 100);
            r.run(400, sine);
            ok(!r.s.asleep(e), "the send on a playing part wakes it");
            double worst = 0;
            for (size_t i = at + 2; i < r.L.size(); ++i)
                worst = std::max(worst, (double)fabsf(r.L[i] - 2.0f * r.L[i - 1] + r.L[i - 2]));
            ok(worst < 0.03, "and no step when it comes in: " + std::to_string(worst));
        }
    }
    {
        FxRig r;
        r.send(0, 2, 100);
        r.run(10, [](int, size_t) { return 0.0f; });
        const uint16_t none[fx::FxSection::kSounds] = {};
        r.s.setDegrade(cost::bit(cost::Action::ChorusOff), none);
        const size_t at = r.L.size() + 320;
        r.run(100, [at](int p, size_t i) { return p == 0 && i >= at && i < at + 2000 ? 0.3f : 0.0f; });
        ok(r.s.asleep(2), "an effect the ladder took stays asleep through a hit");
    }
    {
        FxRig r;
        r.f.amp[0][0] = 2;   // CRUNCH
        // no cabinet: nothing but the amp to tell it from the input
        r.f.amp[0][6] = 0;
        auto hitAt = [](size_t at) {
            return [at](int p, size_t i) {
                return p == 0 && i >= at && i < at + 4000 ? 0.1f * sinf((float)i * 0.03f) : 0.0f;
            };
        };
        r.run(300, hitAt(4000));
        double changed = 0;
        for (size_t i = 6000; i < 8000; ++i)
            changed = std::max(changed, (double)fabsf(r.L[i] - 0.1f * sinf((float)i * 0.03f)));
        ok(changed > 0.02 && !r.s.ampResting(0),
           "the amp plays, and is no longer the input: " + std::to_string(changed));
        r.run(1000, hitAt(4000));
        ok(r.s.ampResting(0), "and rests after the input stopped");
        ok(maxAbs(r.L, 8000 + 22050 - 200, 8000 + 22050 + 200) < 1e-5,
           "with nothing of its tail left to cut off: " + std::to_string(maxAbs(r.L, 29850, 30250)));
        r.f.amp[0][1] = 90;   // DRIVE moved while it rests
        r.run(2, hitAt(10000000));
        ok(!r.s.ampResting(0), "a knob moved at rest wakes it, so the change has landed before the next note");
        r.run(1000, hitAt(10000000));
        ok(r.s.ampResting(0), "and it rests again");
        const size_t at = r.L.size() + 320 + 11;
        r.run(200, hitAt(at));
        double moved = 0;
        for (size_t i = at + 2000; i < at + 3000; ++i)
            moved = std::max(moved, (double)fabsf(r.L[i] - 0.1f * sinf((float)i * 0.03f)));
        ok(!r.s.ampResting(0) && moved > 0.02,
           "the next sound goes straight through it, a hit part-way through a block included");
    }
    {
        static_assert(cap::kAmpSlots < fx::FxSection::kSounds - 1,
                      "the test turns on one amp more than the slots, plus one");
        auto tone = [](int p, size_t i) { return 0.1f * sinf((float)i * (0.02f + 0.005f * (float)p)); };
        FxRig over, fits;
        for (int p = 0; p <= cap::kAmpSlots; ++p) {
            over.f.amp[p][0] = 2;
            if (p < cap::kAmpSlots) fits.f.amp[p][0] = 2;
        }
        over.run(200, tone);
        fits.run(200, tone);
        ok(over.L == fits.L && over.R == fits.R,
           "a part with its amp on and no slot free plays dry: bit for bit the render with its amp off");
        ok(over.s.ampSlot(cap::kAmpSlots) < 0 && over.s.ampSlot(0) == 0 &&
               over.s.ampSlot(cap::kAmpSlots - 1) == cap::kAmpSlots - 1,
           "the lowest parts take the slots");
        uint16_t deg[fx::FxSection::kSounds] = {};
        deg[0] = cost::bit(cost::Action::AmpOff);
        over.s.setDegrade(0, deg);
        over.run(2000, tone);
        ok(over.s.ampSlot(0) == 0 && over.s.ampSlot(cap::kAmpSlots) < 0, "an amp the ladder bypassed keeps its slot");
        deg[0] = 0;
        over.s.setDegrade(0, deg);
        over.f.amp[0][0] = 0;
        over.run(2000, tone);
        ok(over.s.ampSlot(0) < 0 && over.s.ampSlot(cap::kAmpSlots) == 0,
           "a slot freed by an amp turned off goes to the part waiting for one");
        FxRig dry;
        for (int p = 1; p < cap::kAmpSlots; ++p) dry.f.amp[p][0] = 2;
        dry.run(4200, tone);
        const std::vector<float> a(over.L.end() - 1000, over.L.end()), b(dry.L.end() - 1000, dry.L.end());
        ok(over.L.size() == dry.L.size() && a != b, "and plays through it (not dry)");
    }
    {   // the return is at 0, but its network still has a tail
        FxRig r;
        // 11.6 s (127, the top stop, is FREEZE: no input), return 0
        r.f.reverb[1] = 126;
        r.f.reverb[7] = 0;
        r.send(0, 1, 100);
        r.run(300, [](int p, size_t i) { return p == 0 && i < 2000 ? 0.3f : 0.0f; });
        r.send(0, 1, 0);
        r.run(3000, [](int, size_t) { return 0.0f; });   // 2.2 s later
        ok(!r.s.asleep(1), "the reverb still holds its tail (return 0): not asleep");
    }
    {
        FxRig r;
        r.send(0, 0, 100);
        r.send(0, 1, 100);
        r.send(0, 2, 100);
        auto bad = [](int p, size_t i) {
            return p == 0 ? (i == 9000 ? NAN : i == 9100 ? INFINITY : i == 9200 ? 1e9f : 0.1f) : 0.0f;
        };
        r.run(600, bad);
        bool fin = true;
        for (float v : r.L) fin = fin && std::isfinite(v);
        ok(fin, "NaN, Inf and a 1e9 sample do not get through the effects");
        ok(!r.s.fault(), "and nothing was left holding garbage");
    }
    {
        FxRig a, b;
        for (FxRig* r : {&a, &b}) {
            r->f.amp[0][0] = 2;
            r->f.amp[0][1] = 100;
        }
        b.gain[0] = 0.25f;
        a.run(1500, sine);
        b.run(1500, sine);
        const double pa = maxAbs(a.L, 30000, 45000), pb = maxAbs(b.L, 30000, 45000);
        ok(fabs(pb / pa - 0.25) < 0.03,
           "the fader after the amp: the level drops to a quarter, the shape stays: " + std::to_string(pb / pa));
    }
    {   // the degrade ladder takes effects away and gives them back
        auto noise = [](int p, size_t i) {
            uint32_t x = (uint32_t)i * 2654435761u + 777u;
            x ^= x >> 15;
            x *= 2246822519u;
            x ^= x >> 13;
            x *= 3266489917u;
            x ^= x >> 16;
            return p == 0 ? 0.2f * ((int)(x >> 8) / (float)(1 << 23) - 1.0f) : 0.0f;
        };
        FxRig r;
        r.send(0, 1, 100);
        r.run(1500, noise);
        auto wetEnergy = [&](size_t a, size_t b) {
            double e = 0;
            for (size_t i = a; i < b; ++i) {
                const double w = r.L[i] - noise(0, i);
                e += w * w;
            }
            return e;
        };
        const double before = wetEnergy(40000, 47000);
        const uint16_t none[fx::FxSection::kSounds] = {};
        r.s.setDegrade(cost::bit(cost::Action::ReverbOff), none);
        r.run(1500, noise);
        const double off = wetEnergy(r.L.size() - 7000, r.L.size());
        r.s.setDegrade(0, none);
        r.run(1500, noise);
        const double back = wetEnergy(r.L.size() - 7000, r.L.size());
        ok(before > 1e-3 && off < 1e-6 * before && back > 0.2 * before,
           "reverb off by the ladder: " + std::to_string(before) + " -> " + std::to_string(off) + " -> " +
               std::to_string(back));
        FxRig a2, a3;
        for (FxRig* q : {&a2, &a3}) {
            q->f.amp[0][0] = 2;
            q->f.amp[0][1] = 100;
            q->run(300, noise);
        }
        const uint16_t ampOff[fx::FxSection::kSounds] = {cost::bit(cost::Action::AmpOff)},
                       ampLite[fx::FxSection::kSounds] = {cost::bit(cost::Action::AmpLite)};
        a2.s.setDegrade(0, ampOff);
        a2.run(800, noise);
        double dev = 0;
        for (size_t i = a2.L.size() - 3000; i < a2.L.size(); ++i)
            dev = std::max(dev, (double)fabsf(a2.L[i] - noise(0, i)));
        ok(dev < 1e-4, "amp off by the ladder: the part passes through: " + std::to_string(dev));
        a3.s.setDegrade(0, ampLite);
        a3.run(800, noise);
        FxRig ref;
        ref.f.amp[0][0] = 2;
        ref.f.amp[0][1] = 100;
        ref.run(1100, noise);
        double diff = 0, eL = 0, eR = 0;
        for (size_t i = a3.L.size() - 2000; i < a3.L.size(); ++i) {
            diff = std::max(diff, (double)fabsf(a3.L[i] - ref.L[i]));
            eL += (double)a3.L[i] * a3.L[i];
            eR += (double)ref.L[i] * ref.L[i];
        }
        const double db = 10.0 * std::log10((eL + 1e-30) / (eR + 1e-30));
        ok(diff > 1e-3 && fabs(db) < 3.0,
           "amp to LITE by the ladder: another chain, the same level: " + std::to_string(db) + " dB");
    }
    {
        FxRig r;
        r.f.reverb[1] = 0;   // the shortest decay
        r.send(0, 1, 100);
        r.run(300, sine);
        r.send(0, 1, 0);
        r.run(2500, sine);
        r.send(0, 1, 0);
        ok(r.s.active() || r.s.asleep(1), "reverb: ringing or asleep (never in between)");
        r.run(3200, impulse);   // silence from here on (the impulse is long gone)
        ok(r.s.asleep(1) && !r.s.active(), "reverb: with the send off and the tail gone the effect sleeps");
        FxRig g;
        g.send(0, 0, 100);
        g.run(600, impulse);
        g.s.clear();
        g.L.clear();
        g.R.clear();
        g.run(1200, [](int, size_t) { return 0.0f; });
        ok(maxAbs(g.L, 0, g.L.size()) < 1e-6,
           "clear: the delay holds nothing of the old sound: " + std::to_string(maxAbs(g.L, 0, g.L.size())));
    }
}

// What the ladder takes from a lane's voices must reach the voices that sound, tails included, and a chord wider than
// what is left must not start the notes it cannot keep.
struct VoicesRig : InstRig {
    static float load;
    explicit VoicesRig(SampleLib* lib, void (*scene)(Project&), int levelTenthDb = 0, float at = 0.2f) : InstRig(lib) {
        load = at;
        scene(*pj);
        for (int i = 0; i < 6; ++i) pj->sounds[i].colour[engines::colour::LEVEL] = (int16_t)levelTenthDb;
        delete inst;
        inst = new audio::Instrument;
        inst->init(44100.0, *pj, tp, *lib);
        inst->setLoadSource([]() { return load; });
        tp.playing = 1;
        tp.playGen = 1;
        run(600);
    }
};
float VoicesRig::load;

static void testVoiceAdmission(SampleLib* lib) {
    {
        VoicesRig r(lib, makeVoiceStressProject);
        const audio::VoicePool& pool = r.inst->voicePool();
        ok(pool.inUse() == pool.size() && r.inst->degradeLevel() == 0,
           "the voice stress fills the pool: " + std::to_string(pool.inUse()));
        VoicesRig::load = 1.5f;   // every block over: the ladder goes to its bottom, one voice a part
        r.run(300);
        int most = 0;
        // four steps, their chords and tails with them
        for (int b = 0; b < 600; ++b) {
            r.run(1);
            most = std::max(most, pool.inUse());
        }
        ok(most <= 6, "at the bottom of the ladder the six synth lanes sound one voice each: " + std::to_string(most));
    }
    {   // lanes wait for room to be worked out again; the voices behind them on the ladder must not
        VoicesRig r(lib, [](Project& pj) {
            makeVoiceStressProject(pj);
            // detail to give up first
            for (Sound& so : pj.sounds)
                if (so.engine == core::unit::Prism)
                    so.params[engines::prism::HI_CUT] = engines::prism::kDesc.params[engines::prism::HI_CUT].hi;
        });
        const int before = r.inst->voicePool().inUse();
        VoicesRig::load = 1.5f;
        r.run(30);
        ok(r.inst->voicePool().inUse() <= before - 8,
           "30 blocks into an overload voices have gone: " + std::to_string(before) + " to " +
               std::to_string(r.inst->voicePool().inUse()));
    }
    // the voices a panic takes end one a block: still ringing when the next panic is judged, they would be counted
    // twice, and one spike would take too much
    {
        VoicesRig r(
            lib,
            [](Project& pj) {
                makeVoiceStressProject(pj);
                // four lanes: every voice taken is one that sounds
                for (int i = 4; i < 6; ++i) {
                    pj.sounds[i].voices = 1;
                    pj.sounds[i].mute = 1;
                }
            },
            0, 0.7f);   // over kTailPeak: no lane is lent a voice for its tails, which no rung prices
        const audio::VoicePool& pool = r.inst->voicePool();
        // what one voice of these lanes costs, on the mean: the load moves by what the ladder counts on
        float units = 0.0f;
        for (int i = 0; i < 4; ++i) {
            const engines::EngineDesc& d = *engines::find(r.pj->sounds[i].engine);
            alignas(16) unsigned char patch[cap::kPatchBytes];
            d.compile(r.pj->sounds[i].params, engines::HitCtx{44100.0f, lib}, patch);
            units += d.cost(patch) / 4.0f;
        }
        const float share = 0.0225f * units;   // a voice unit's share of a block
        auto loadOf = [share](int voices) { return 0.85f + share * (float)(voices - 5); };   // 5 fit under peakExit
        ok(pool.inUse() == 16, "four lanes of four sound: " + std::to_string(pool.inUse()));
        int first = 0;
        for (int b = 0; b < 40; ++b) {   // inside one step: nothing starts
            VoicesRig::load = loadOf(pool.inUse());
            r.run(1);
            if (first == 0) first = r.inst->degradeLevel();
        }
        ok(first > 1, "a panic takes what the overshoot needs at once: " + std::to_string(first) + " rungs");
        ok(loadOf(pool.inUse()) < 0.93f && pool.inUse() >= 5,
           "and leaves every voice that fits: " + std::to_string(pool.inUse()));
    }
    {   // the tail rung's wiring; the pool's side is in tests/audio/test_engine_lanes.cpp
        // short gates, every synth under -40 dB: a tail as soon as its note ends
        VoicesRig r(lib, makeStressProject, -550);
        ok(r.inst->voicePool().tailsEnded() == 0, "under the line no tail is ended");
        VoicesRig::load = 0.9f;
        r.run(300);
        ok(r.inst->voicePool().tailsEnded() > 0,
           "a block over the line ends quiet tails: " + std::to_string(r.inst->voicePool().tailsEnded()));
    }
}

static void testLaneSlots(SampleLib* lib) {
    constexpr int kBeat = 44100 / 32 / 2;   // blocks, at 120 BPM
    const fx::lane::Record crush{core::unit::LaneCrush, {1000, 0, 900, 900}};
    const auto begin = [](InstRig& r) {
        r.pj->sounds[0].mute = 0;
        r.tp.playing = 1;
        r.tp.playGen = 1;
    };
    // how far x is from y there, of y
    const auto apart = [&](const InstRig& x, const InstRig& y, int beat, int beats) {
        double d = 0, e = 0;
        for (size_t i = (size_t)beat * kBeat * 32, n = i + (size_t)beats * kBeat * 32; i < n; ++i) {
            d += (x.L[i] - y.L[i]) * (x.L[i] - y.L[i]);
            e += y.L[i] * y.L[i];
        }
        return e > 0 ? sqrt(d / e) : -1.0;
    };
    InstRig dry(lib), held(lib), turned(lib);
    held.pj->sounds[0].slots.rec[1] = crush;
    held.inst->init(44100.0, *held.pj, held.tp, *lib);
    for (InstRig* r : {&dry, &held, &turned}) {
        begin(*r);
        r->run(4 * kBeat);
    }
    turned.pj->sounds[0].slots.rec[1] = crush;
    held.pj->sounds[0].slots = {};
    for (InstRig* r : {&dry, &held, &turned}) r->run(8 * kBeat);
    ok(apart(held, dry, 0, 4) > 0.02,
       "a song's effects are on from its first note: " + std::to_string(apart(held, dry, 0, 4)));
    ok(apart(turned, dry, 0, 4) == 0.0, "a lane without any plays as it always did");
    ok(apart(turned, dry, 8, 4) > 0.02,
       "one put in while it plays is heard: " + std::to_string(apart(turned, dry, 8, 4)));
    turned.pj->grounds[0].laneFxOff = laneFxBit(0, 1);
    for (InstRig* r : {&dry, &turned}) r->run(4 * kBeat);
    ok(apart(turned, dry, 13, 3) < 1e-4, "off in this Ground: the lane plays without it");
    turned.tp.songKit.on = 1;   // as songKitLand leaves it: the player's own kit has another effect there
    turned.tp.songKit.lanes = (LockLoss)laneFxBit(0, 1) << 16;
    for (InstRig* r : {&dry, &turned}) r->run(4 * kBeat);
    ok(apart(turned, dry, 17, 3) > 0.02, "while the song's kit has another effect there the mark rests");
    turned.tp.songKit.on = 0;
    turned.tp.songKit.lanes = 0;
    for (InstRig* r : {&dry, &turned}) r->run(4 * kBeat);
    ok(apart(turned, dry, 21, 3) < 1e-4, "and it is back with the player's own");
    turned.pj->grounds[0].laneFxOff = 0;
    for (InstRig* r : {&dry, &turned}) r->run(4 * kBeat);
    ok(apart(turned, dry, 25, 3) > 0.02, "and on again");
    ok(apart(held, dry, 8, 4) < 1e-4, "and gone when it is taken out: " + std::to_string(apart(held, dry, 8, 4)));
    turned.pj->sounds[0].slots.rec[1] = {core::unit::LaneAmp, {1000, 2, 900, 0, 0, 0, 400, 2, 0, 0}};
    turned.inst->insertOn(0, false);
    for (InstRig* r : {&dry, &turned}) r->run(8 * kBeat);
    ok(apart(turned, dry, 30, 3) < 1e-4, "MIDI's AMP switch at off: the AMP in a slot is out");
    turned.inst->insertOn(0, true);
    for (InstRig* r : {&dry, &turned}) r->run(4 * kBeat);
    ok(apart(turned, dry, 37, 3) > 0.02, "and in again");
}

// CC 102 to 111: a lane's AMP out and in, whichever of its three slots it is in, or where an older song keeps it
static void testAmpSwitch(SampleLib* lib) {
    constexpr int kBeat = 44100 / 32 / 2,
                  kInNote = kBeat * 28 /
        100;   // blocks, at 120 BPM; the lane's note begins 0.27 of the way through each of these beats
    const fx::lane::Record amp{core::unit::LaneAmp,
                               {1000, 2, 900, 0, 0, 0, 400, 2, 0,
                                1}};   // GAIN at OWN: at EVEN it learns its level afresh each time it comes in
    for (const int lane : {0, 9})
        for (int at = 0; at <= cap::kLaneFx; ++at) {
            InstRig dry(lib), wet(lib), sw(lib);
            const bool old = at == cap::kLaneFx;
            for (InstRig* r : {&dry, &wet, &sw}) {
                for (int l = 0; l < kSounds; ++l) r->pj->sounds[l].mute = l != lane;
                if (r != &dry && !old) r->pj->sounds[lane].slots.rec[at] = amp;
                if (r != &dry && old) r->pj->fx.amp[lane][0] = 3, r->pj->fx.amp[lane][1] = 90;
                r->tp.playing = 1;
                r->tp.playGen = 1;
            }
            const std::string who = "lane " + std::to_string(lane + 1) +
                (old ? ", an older song's AMP" : ", slot " + std::to_string(at + 1));
            const auto send = [&](InstRig& r, int l, uint8_t v) {
                midi::Control c;
                if (midi::ControlMap::map({midi::Type::ControlChange, 0, (uint8_t)(midi::ControlMap::kInsertCC + l), v},
                                          c))
                    r.inst->insertOn(c.index, c.value != 0);
            };
            const auto apart = [&](const InstRig& x, const InstRig& y, int beat, int beats) {
                double d = 0, e = 0;
                for (size_t i = (size_t)beat * kBeat * 32, n = i + (size_t)beats * kBeat * 32; i < n; ++i)
                    d += (x.L[i] - y.L[i]) * (x.L[i] - y.L[i]), e += y.L[i] * y.L[i];
                return e > 0 ? sqrt(d / e) : -1.0;
            };
            const auto steepest = [](const InstRig& r, size_t from, size_t n) {
                double most = 0;
                for (size_t i = from; i < from + n; ++i) most = std::max(most, (double)fabsf(r.L[i] - r.L[i - 1]));
                return most;
            };
            // over 40 ms from a switch thrown while the note sounds: no step the sound without it, or the sound with
            // it, doesn't take
            const auto clean = [&](size_t from, const char* what) {
                const double limit = 1.05 * std::max(steepest(wet, from, 1764), steepest(dry, from, 1764)),
                             got = steepest(sw, from, 1764);
                ok(limit > 1e-4 && got <= limit,
                   who + ": " + what + " without a click: " + std::to_string(got) + " a sample, " +
                       std::to_string(limit) + " beside it");
            };
            const auto all = [&](int beats) {
                for (InstRig* r : {&dry, &wet, &sw}) r->run(beats * kBeat);
            };
            all(4);
            ok(apart(wet, dry, 1, 3) > 0.02, "(" + who + " is heard: " + std::to_string(apart(wet, dry, 1, 3)) + ")");
            send(sw, lane ? 0 : 9, 0);
            all(4);
            ok(apart(sw, wet, 4, 4) == 0.0, who + ": another lane's switch leaves it");
            for (InstRig* r : {&dry, &wet, &sw}) r->run(kInNote);
            const size_t out = sw.L.size();
            send(sw, lane, 0);
            all(8);
            clean(out, "out");
            ok(apart(sw, dry, 12, 4) < 1e-3,
               who + ": off, the lane plays without it: " + std::to_string(apart(sw, dry, 12, 4)));
            const size_t in = sw.L.size();
            send(sw, lane, 127);
            all(8);
            clean(in, "in");
            ok(apart(sw, wet, 20, 4) < 0.01, who + ": on, as it was: " + std::to_string(apart(sw, wet, 20, 4)));
        }
}

// With GAIN at EVEN an AMP learns how loud its lane comes out. What it knows stays while it is out, by hand or because
// a Ground has it off, and over a STOP: its first hit back is as loud as it would have been.
static void testAmpLevel(SampleLib* lib) {
    constexpr int kBeat = 44100 / 32 / 2;   // blocks, at 120 BPM
    enum By { Switch, Ground, Stop };
    for (const int model : {1, 2})
        for (const By by : {Switch, Ground, Stop}) {
            InstRig stays(lib), goes(lib);
            for (InstRig* r : {&stays, &goes}) {
                r->pj->sounds[0].mute = 0;
                r->pj->sounds[0].slots.rec[0] = {core::unit::LaneAmp,
                                                 {1000, (int16_t)model, 900, 0, 0, 0, 400, 2, 0, 0}};
                r->tp.playing = 1;
                r->tp.playGen = 1;
                r->run(16 * kBeat);
            }
            const auto out = [&](bool o) {
                if (by == Switch) goes.inst->insertOn(0, !o);
                if (by == Ground) goes.pj->grounds[0].laneFxOff = o ? laneFxBit(0, 0) : 0;
                if (by == Stop) goes.tp.playing = !o, goes.tp.playGen += o ? 0 : 1;
            };
            out(true);
            for (InstRig* r : {&stays, &goes}) r->run(4 * kBeat);
            out(false);
            const size_t from = goes.L.size();
            for (InstRig* r : {&stays, &goes}) r->run(4 * kBeat);
            const auto peak = [&](const InstRig& r, size_t at) {
                float m = 0;
                for (size_t i = at; i < at + (size_t)kBeat * 32; ++i) m = std::max(m, fabsf(r.L[i]));
                return m;
            };
            const float settled = peak(stays, from), db = 20.0f * log10f(peak(goes, from) / settled);
            const char* const how[] = {"its switch", "a Ground that has it off", "a STOP"};
            ok(settled > 1e-3f && fabsf(db) < 1.0f,
               "an AMP (MODEL " + std::to_string(model) + ") comes back from " + how[by] +
                   " as loud as it was: " + std::to_string(db) + " dB");
        }
}

// The effect must hear the lane in the middle, and what comes out is panned, echoes and all.
static void testSlotPan(SampleLib* lib) {
    constexpr int kBeat = 44100 / 32 / 2;   // blocks, at 120 BPM
    InstRig mid(lib), hard(lib), plain(lib);
    for (InstRig* r : {&mid, &hard, &plain}) {
        r->pj->sounds[0].mute = 0;
        if (r != &plain) r->pj->sounds[0].slots.rec[0] = {core::unit::LaneCrush, {1000, 0, 900, 900}};
        r->tp.playing = 1;
        r->tp.playGen = 1;
    }
    for (InstRig* r : {&hard, &plain}) r->pj->sounds[0].colour[engines::colour::PAN] = 800;   // the left at a fifth
    for (InstRig* r : {&mid, &hard, &plain}) r->run(4 * kBeat);
    double off = 0, all = 0;
    for (size_t i = kBeat * 32; i < hard.L.size(); ++i) {
        off += fabs(hard.L[i] - 0.2 * mid.L[i]) + fabs(hard.R[i] - mid.R[i]);
        all += fabs(mid.R[i]);
    }
    ok(all > 0 && off / all < 0.01,
       "a crusher hears its lane before PAN: " + std::to_string(off / all) + " from the centred lane, panned");
    for (InstRig* r : {&hard, &plain}) r->pj->sounds[0].colour[engines::colour::PAN] = -500;
    hard.pj->sounds[0].slots = {};
    for (InstRig* r : {&hard, &plain}) r->run(8 * kBeat);
    off = all = 0;
    for (size_t i = (size_t)8 * kBeat * 32; i < hard.L.size(); ++i) {
        off += fabs(hard.L[i] - plain.L[i]) + fabs(hard.R[i] - plain.R[i]);
        all += fabs(plain.L[i]);
    }
    ok(all > 0 && off / all < 1e-6,
       "without it the lane is panned as one that never had it: " + std::to_string(off / all));
    const size_t from = hard.L.size();
    for (const int wet : {1, 0, 1, 0}) {
        hard.pj->sounds[0].slots.rec[0] = {core::unit::LaneCrush, {(int16_t)wet, 0, 0, 0}};
        for (InstRig* r : {&hard, &plain}) r->run(kBeat + 7);
    }
    double most = 0, top = 0;
    for (size_t i = from; i < hard.L.size(); ++i) {
        most = std::max(most, (double)std::max(fabsf(hard.L[i] - plain.L[i]), fabsf(hard.R[i] - plain.R[i])));
        top = std::max(top, (double)fabsf(plain.L[i]));
    }
    ok(top > 0.01 && most < 0.01 * top,
       "the pan changes hands without a step: " + std::to_string(most) + " of " + std::to_string(top));
}

static void testSlotMove(SampleLib* lib) {
    constexpr int kStep = 44100 * 60 / 120 / 4 / 32;   // blocks a step, at 120 BPM
    InstRig dry(lib), moved(lib);
    for (InstRig* r : {&dry, &moved}) {
        Project& pj = *r->pj;
        pj.grounds[0].bars = 1;
        setSource(pj.grounds[0].lanes[0], SRC_STEPS);
        for (int s = 0; s < 16; ++s) setStepOn(stepAt(pj.grounds[0], 0, s), !(s % 4));
        pj.sounds[0].slots.rec[2] = {core::unit::LaneCrush, {0, 0, 900, 900}};
        pj.sounds[0].mute = 0;
        rowSlotInsert(pj, 0, 0);
        if (r == &moved) {
            moveSet(pj.moves, moveOf(0, 7, SongKnob{core::unit::LaneCrush, MoveKind::Slot, 32, 0}, 0));
            moveSet(pj.moves, moveOf(0, 8, SongKnob{core::unit::LaneCrush, MoveKind::Slot, 32, 0}, 1000));
        }
        r->tp.startRow = 0;
        r->tp.songPlaying = 1;
        r->tp.playing = 1;
        r->tp.playGen = 1;
        r->run(16 * kStep);
    }
    const auto apart = [&](int from, int to) {
        double d = 0, e = 0;
        for (size_t i = (size_t)from * kStep * 32, n = (size_t)to * kStep * 32; i < n; ++i) {
            d += (moved.L[i] - dry.L[i]) * (moved.L[i] - dry.L[i]);
            e += dry.L[i] * dry.L[i];
        }
        return e > 0 ? sqrt(d / e) : -1.0;
    };
    ok(apart(0, 6) == 0.0, "before the song's turn of a slot's WET the lane is dry");
    ok(apart(8, 15) > 0.02, "and from it on its effect is heard: " + std::to_string(apart(8, 15)));
}

static void testSlotLock(SampleLib* lib) {
    InstRig dry(lib), locked(lib);
    constexpr int kStep = 44100 * 60 / 120 / 4 / 32;   // blocks a step, at 120 BPM
    for (InstRig* r : {&dry, &locked}) {
        setSource(r->pj->grounds[0].lanes[0], SRC_STEPS);
        for (int s = 0; s < cap::kMaxSteps; ++s) setStepOn(stepAt(r->pj->grounds[0], 0, s), !(s % 4));
        r->pj->sounds[0].slots.rec[2] = {core::unit::LaneCrush, {0, 0, 900, 900}};
        r->pj->sounds[0].mute = 0;
    }
    ok(setLock(locked.pj->grounds[0], stepPos(0, 4), slotLockKey(2, fx::lane::WET), 1000), "the lock fits");
    const auto apart = [&](int step, int steps) {
        double d = 0;
        for (size_t i = (size_t)step * kStep * 32, n = i + (size_t)steps * kStep * 32; i < n; ++i)
            d = std::max(d, (double)std::fabs(locked.L[i] - dry.L[i]));
        return d;
    };
    for (InstRig* r : {&dry, &locked}) {
        r->tp.playing = 1;
        r->tp.playGen = 1;
        r->run(14 * kStep);
    }
    ok(apart(0, 3) == 0.0 && apart(4, 1) > 0.02, "WET locked on a step opens on it: " + std::to_string(apart(4, 1)));
    ok(apart(9, 4) < 1e-3, "and the next hit is dry again: " + std::to_string(apart(9, 4)));
}

static void testSlotNotes(SampleLib* lib) {
    InstRig r(lib);
    Project& pj = *r.pj;
    makeNewProject(pj);
    makeSound(pj.sounds[0], core::unit::Fm, engines::paramsOf);
    pj.sounds[0].role = 0;
    pj.sounds[0].slots.rec[0].effect = core::unit::LaneStutter;   // any that asks for its place
    for (int s = 0; s < cap::kMaxSteps; ++s) setStepOn(stepAt(pj.grounds[0], 0, s), false);
    const uint8_t* n = r.inst->effects().lanes().notes(0);
    r.inst->setMidi(&gIn, nullptr);
    r.run(4);
    const auto play = [&](std::initializer_list<int> keys) {
        for (int k : keys) midiIn((uint8_t)midi::Type::NoteOn, 1, k, 100);
        r.run(8);
        for (int k : keys) midiIn((uint8_t)midi::Type::NoteOff, 1, k, 0);
        r.run(400);
        return std::to_string(n[0]) + " " + std::to_string(n[1]) + " " + std::to_string(n[2]) + " " +
            std::to_string(n[3]);
    };
    const std::string one = play({62}), chord = play({50, 53, 57}), again = play({64});
    ok(one == "62 0 0 0" && chord == "50 53 57 0" && again == "64 0 0 0",
       "a lane's effects hear its notes: " + one + " | " + chord + " | " + again);
    const std::string five = play({64, 60, 67, 71, 74});
    ok(five == "64 60 67 71", "in the order they came, and a fifth is left out: " + five);
    const auto now = [&] {
        return std::to_string(n[0]) + " " + std::to_string(n[1]) + " " + std::to_string(n[2]) + " " +
            std::to_string(n[3]);
    };
    for (const int k : {0, 1, 2}) {
        NoteStart ns = {};
        ns.pitch = (int8_t)(48 + 4 * k);
        ns.vel01 = 0.8f;
        ns.slice = -1;
        ns.tick = 960;
        r.inst->noteOn(ns, 0);
        r.run(83);
    }
    ok(now() == "48 52 56 0", "a strum is one chord however slow: " + now());
    pj.sounds[0].colour[engines::colour::SLIDE] = 400;
    pj.sounds[0].voices = 1;
    midiIn((uint8_t)midi::Type::NoteOn, 1, 50, 100);
    r.run(100);
    midiIn((uint8_t)midi::Type::NoteOn, 1, 57, 100);
    r.run(100);
    ok(now() == "57 0 0 0", "a slide to another note is told: " + now());
    for (const int k : {50, 57}) midiIn((uint8_t)midi::Type::NoteOff, 1, k, 0);
    r.tp.playing = 1;
    r.tp.playGen = r.tp.playGen + 1;
    r.run(2);
    ok(now() == "0 0 0 0", "PLAY forgets what was struck before it: " + now());
    r.tp.playing = 0;
    play({62});
    r.tp.kit.landed = r.tp.kit.landed + 1;
    r.run(2);
    ok(now() == "0 0 0 0", "and so does a kit that lands: " + now());
    play({62});
    makeSound(pj.sounds[0], core::unit::Drum, engines::paramsOf);
    r.run(4);
    ok(now() == "0 0 0 0", "and another engine: " + now());
    int lane = 0;
    while (lane < kLanes && !audio::sounds::sampler(pj, lane)) ++lane;
    Sound& smp = pj.sounds[lane];
    smp.midiCh = 12;
    r.tp.wires.set(Wire::KeysPlay, 1);   // by channel
    smp.slots.rec[0].effect = core::unit::LaneStutter;
    n = r.inst->effects().lanes().notes(lane);
    r.run(4);
    SampleItem& item = lib->items[audio::sounds::samplerPages(pj, 0, lane)[0][0]];
    const SampleItem was = item;
    const auto hit = [&](int root, int role, int key) {
        item.root = (uint8_t)root;
        smp.role = (uint8_t)role;
        midiIn((uint8_t)midi::Type::NoteOn, 12, key, 100);
        r.run(100);
        return (int)n[0];
    };
    int drum = 1;
    while (roleDesc(drum).autoFollow != Follow::Free) ++drum;
    uint8_t& pitch = pj.grounds[0].lanes[lane].pitch;
    const uint8_t wasPitch = pitch;
    pitch = (uint8_t)Follow::Key;
    pj.key = 2;
    const int inKey = hit(0, 0, 60), inKeyUp = hit(0, 0, 65);
    pitch = (uint8_t)Follow::Free;
    const int sung = hit(57, 0, 60), higher = hit(57, 0, 67), unknown = hit(0, 0, 60), kick = hit(57, drum, 60);
    item = was;
    pitch = wasPitch;
    ok(inKey % 12 == 2 && inKeyUp == inKey + 5,
       "a sample nobody knows the note of, on a lane that follows the key, is the key's own: " + std::to_string(inKey) +
           ", " + std::to_string(inKeyUp));
    ok(sung > 0 && higher == sung + 7 && !unknown && !kick,
       "and a sample's, where its note is known: " + std::to_string(sung) + ", a fifth up " + std::to_string(higher) +
           ", unknown " + std::to_string(unknown) + ", a drum " + std::to_string(kick));
}

// BoardServices afterLoad: the lines are emptied for the new song's effects, not for the last song's, which would take
// them back.
static void testSlotsOfALoadedSong(SampleLib* lib) {
    InstRig r(lib);
    for (int l = 0; l < cap::kLaneFxRunning / cap::kLaneFx; ++l)
        for (fx::lane::Record& e : r.pj->sounds[l].slots.rec) e = {core::unit::LaneDelay, {800}};
    const auto laid = [&] {
        bool same = true;
        for (int l = 0; l < cap::kLanes; ++l)
            same = same &&
                !memcmp(&r.inst->effects().lanes().settings(l), &r.pj->sounds[l].slots, sizeof(fx::lane::Settings));
        return same;
    };
    r.run(cap::kLanes);
    ok(laid(), "every lane's effects are looked at within a block a lane");
    for (Sound& so : r.pj->sounds) {
        so.slots = {};
        so.slots.rec[0] = {core::unit::LaneRoom, {500}};
    }
    r.inst->clearFx();
    ok(laid(), "a loaded song's effects are in before the lines are emptied");
}

static void testFxInstrument(SampleLib* lib) {
    {
        InstRig r(lib);
        static float load;
        load = 1.5f;
        r.inst->setLoadSource([]() { return load; });
        r.inst->setAutoDegrade(true);
        for (int p = 0; p < 3; ++p) setSend(*r.pj, p, 1, 100);
        auto k = laneEd(*r.pj, 0, 7);
        k.mute = 0;
        r.tp.playing = 1;
        r.tp.playGen = 1;
        r.run(2000);
        ok(r.inst->degradeLevel() > 0,
           "under load the governor degrades: level " + std::to_string(r.inst->degradeLevel()));
        load = 0.2f;
        r.inst->setAutoDegrade(false);   // back to no degrade: the reverb returns
        r.run(1500);
        ok(r.inst->degradeLevel() == 0, "and with auto degrade off nothing is given up");
    }
    {
        InstRig r(lib);
        static float load;
        load = 0.3f;
        r.inst->setLoadSource([]() { return load; });
        r.inst->setAutoDegrade(true);
        fx::lane::Settings s = {};
        const core::UnitId put[] = {core::unit::LaneCrush, core::unit::LaneRoom, core::unit::LaneDelay};
        for (int i = 0; i < cap::kLaneFx; ++i) {
            s.rec[i].effect = put[i];
            fx::lane::defaults(*fx::lane::find(put[i]), s.rec[i].v);
            s.rec[i].v[fx::lane::WET] = 500;
        }
        const fx::lane::Units cost = fx::lane::unitsOf(s);
        const float* const units = cost.full;
        ok(units[1] > units[2] && units[2] > units[0] && units[0] > 0.0f,
           "ROOM costs the most, then DELAY, then CRUSH");
        r.pj->sounds[0].mute = 0;
        r.pj->sounds[0].slots = s;
        r.tp.playing = 1;
        r.tp.playGen = 1;
        const fx::lane::LaneRack& rack = r.inst->effects().lanes();
        // an effect sleeps between hits
        const auto most = [&](int blocks) {
            float c = 0.0f;
            while (blocks-- > 0) {
                r.run(1);
                c = std::max(c, rack.cost(0));
            }
            return c;
        };
        const float held = most(1400);
        ok(r.inst->degradeLevel() == 0 && held > 0.9f * rack.fullCost(0),
           "with room to spare a lane has all its effects");
        load = 1.5f;
        r.run(3000);
        ok(most(1400) == 0.0f, "over the line they are given up");
        ok(r.inst->slotsResting(0) == 7 && r.inst->slotsResting(1) == 0, "and FX is told which rest");
        load = 0.2f;
        for (int k = 0; k < 400 && r.inst->degradeLevel() > 0; ++k) r.run(200);
        ok(r.inst->degradeLevel() == 0 && r.inst->slotsResting(0) == 0 && most(1400) == held,
           "and with room again they are back");
        // made one block ahead: no block is near late, but the sound leaves the screen too little
        static float steady;
        steady = 0.95f;
        r.inst->setAhead([]() { return steady; });
        r.run(12000);
        ok(most(1400) == 0.0f, "with the sound a block ahead they are given up for the screen");
        steady = 0.3f;
        for (int k = 0; k < 400 && r.inst->degradeLevel() > 0; ++k) r.run(200);
        ok(r.inst->degradeLevel() == 0 && most(1400) == held, "and come back when it has its share again");
    }
    {
        InstRig r(lib);
        static float load;
        load = 0.3f;
        r.inst->setLoadSource([]() { return load; });
        r.inst->setAutoDegrade(true);
        Sound& s = r.pj->sounds[0];
        makeSound(s, core::unit::Prism, engines::paramsOf);
        s.voices = 5;
        s.priority = 0;
        s.params[engines::prism::SUSTAIN] = 1000;
        r.run(10);
        r.inst->beginBlock();
        for (int k = 0; k < 5; ++k) {
            NoteStart ns{};
            ns.pitch = (int8_t)(48 + 3 * k);
            ns.vel01 = 0.8f;
            r.inst->noteOn(ns, 0);
        }
        float l[32], q[32];
        r.inst->render(l, q, 32);
        r.run(50);
        ok(r.inst->activeVoices(0) == 5 && r.inst->degradeLevel() == 0,
           "five notes held: " + std::to_string(r.inst->activeVoices(0)));
        load = 1.5f;
        r.run(900);
        ok(r.inst->activeVoices(0) >= 1 && r.inst->activeVoices(0) < 5,
           "under load a held chord gives up voices: " + std::to_string(r.inst->activeVoices(0)) + " left at level " +
               std::to_string(r.inst->degradeLevel()));
    }
    {
        static float load;
        for (const bool full : {false, true}) {
            InstRig r(lib);
            load = 0.3f;
            r.inst->setLoadSource([]() { return load; });
            Sound& s = r.pj->sounds[0];
            makeSound(s, core::unit::Prism, engines::paramsOf);
            s.voices = 5;
            s.params[engines::prism::SUSTAIN] = 1000;
            r.run(10);
            load = full ? 0.84f : 0.3f;   // under the governor's line: nothing is given up
            r.inst->beginBlock();
            int32_t h[5];
            for (int k = 0; k < 5; ++k) {
                NoteStart ns{};
                ns.pitch = (int8_t)(48 + 3 * k);
                ns.vel01 = 0.8f;
                h[k] = r.inst->noteOn(ns, 0);
            }
            float l[32], q[32];
            r.inst->render(l, q, 32);
            const int first = r.inst->activeVoices(0);
            r.run(5);
            const int all = r.inst->activeVoices(0);
            ok(full ? first < 5 : first == 5,
               std::string(full ? "a full" : "an easy") + " block starts " + std::to_string(first) +
                   " of a chord's five notes");
            ok(all == 5 && r.inst->degradeLevel() == 0, "and five blocks later all sound: " + std::to_string(all));
            for (int k = 0; k < 5; ++k) r.inst->noteOff(0, h[k], 0);
            load = 0.3f;
            r.run(4000);
            ok(r.inst->activeVoices(0) == 0,
               "each ends at its own note-off: " + std::to_string(r.inst->activeVoices(0)));
        }
    }
    {   // a tail that rings must not make the ladder climb on
        InstRig r(lib);
        static const audio::Instrument* inst;
        inst = &*r.inst;
        // one voice fewer is enough
        r.inst->setLoadSource([]() { return inst->voicePool().inUse() >= 5 ? 0.88f : 0.7f; });
        Sound& s = r.pj->sounds[0];
        makeSound(s, core::unit::Prism, engines::paramsOf);
        s.voices = 5;
        s.priority = 0;
        // no lane has detail to give up first
        for (Sound& so : r.pj->sounds)
            if (so.engine == core::unit::Prism)
                so.params[engines::prism::TIMBRE] = so.params[engines::prism::HI_CUT] = 0;
        s.params[engines::prism::SUSTAIN] = 1000;
        s.params[engines::prism::RELEASE] = 1000;
        r.run(10);
        r.inst->beginBlock();
        for (int k = 0; k < 5; ++k) {
            NoteStart ns{};
            ns.pitch = (int8_t)(48 + 3 * k);
            ns.vel01 = 0.8f;
            r.inst->noteOn(ns, 0);
        }
        float l[32], q[32];
        r.inst->render(l, q, 32);
        r.inst->setAutoDegrade(true);
        r.run(1400);
        ok(r.inst->activeVoices(0) == 4 && r.inst->degradeLevel() == 1,
           "one voice given up is enough: " + std::to_string(r.inst->activeVoices(0)) + " left at level " +
               std::to_string(r.inst->degradeLevel()));
    }
    {   // no note-off ends a sampler's hits
        InstRig r(lib);
        static const audio::Instrument* inst;
        inst = &*r.inst;
        // one voice fewer is enough
        r.inst->setLoadSource([]() { return inst->samplerPool().inUse() >= 5 ? 0.88f : 0.7f; });
        // no lane has detail to give up first
        for (Sound& so : r.pj->sounds)
            if (so.engine == core::unit::Prism)
                so.params[engines::prism::TIMBRE] = so.params[engines::prism::HI_CUT] = 0;
        Sound& s = r.pj->sounds[7];
        s.voices = 5;
        s.priority = 0;
        s.params[3] = 2;   // PLAY LOOP
        s.params[16] = 127;   // SUSTAIN
        r.run(10);
        r.inst->beginBlock();
        for (int k = 0; k < 5; ++k) {
            NoteStart hit{};
            hit.part = 7;
            hit.lane = 7;
            hit.sampler = 1;
            hit.vel01 = 0.8f;
            hit.slice = -1;
            r.inst->noteOn(hit, k);
        }
        float l[32], q[32];
        r.inst->render(l, q, 32);
        r.inst->setAutoDegrade(true);
        r.run(1400);
        ok(r.inst->activeVoices(7) == 4,
           "a sampler lane gives up one hit, not its next: " + std::to_string(r.inst->activeVoices(7)) +
               " left at level " + std::to_string(r.inst->degradeLevel()));
        ok(r.inst->degradeLevel() == 1, "and that is enough: level " + std::to_string(r.inst->degradeLevel()));
    }
    {   // set but idle: returns, tones, a compressor that is off, an amp model OFF, the spare send
        InstRig a(lib), b(lib);
        for (InstRig* r : {&a, &b}) {
            for (int l : {0, 3, 7}) laneEd(*r->pj, 0, l).mute = 0;
            r->tp.playing = 1;
            r->tp.playGen = 1;
        }
        b.pj->fx.delay[7] = 10;
        b.pj->fx.delay[3] = 99;
        b.pj->fx.reverb[1] = 100;
        b.pj->fx.reverb[7] = 3;
        b.pj->fx.chorus[2] = 90;
        b.pj->fx.comp[1] = 10;
        b.pj->fx.comp[5] = 120;
        b.pj->fx.amp[0][1] = 120;
        b.pj->fx.amp[1][4] = 5;
        b.pj->fx.send[0][3] = 77;
        a.run(900);
        b.run(900);
        ok(a.L == b.L && a.R == b.R && maxAbs(a.L, 0, a.L.size()) > 0.01 && !b.inst->effects().ampRunning(0),
           "effects idle but set: the output is identical, bit for bit");
        setSend(*b.pj, 7, 1, 60);
        b.run(900);
        a.run(900);
        double d = 0;
        for (size_t i = 900 * 32; i < a.L.size(); ++i) d = std::max(d, (double)fabsf(a.L[i] - b.L[i]));
        ok(d > 1e-4, "and with a send on it is not the plain sum");
    }
    {
        InstRig dry(lib), wet(lib);
        for (InstRig* r : {&dry, &wet}) {
            auto k = laneEd(*r->pj, 0, 7);
            k.mute = 0;
            k.eu = 0;
            k.n = 16;
            k.st[0].ov = 1;
            r->tp.playing = 1;
            r->tp.playGen = 1;
        }
        setSend(*wet.pj, 7, 1, 100);
        wet.pj->fx.reverb[1] = (int16_t)fxDefault(FX_REVERB, 1);
        dry.run(1500);
        wet.run(1500);
        double dd = 0, ww = 0, df = 0;
        for (size_t i = 24000; i < 48000; ++i) {
            dd += (double)dry.L[i] * dry.L[i];
            ww += (double)wet.L[i] * wet.L[i];
            const double x = wet.L[i] - dry.L[i];
            df += x * x;
        }
        ok(df > 0.1 * dd && df > 1e-4,
           "a reverb send adds a tail after the drum (the part itself is untouched): added energy " +
               std::to_string(df) + " vs " + std::to_string(dd));
        setSend(*wet.pj, 7, 1, 0);
        wet.tp.playing = 0;
        wet.inst->stopAllSound();
        wet.inst->clearFx();
        wet.L.clear();
        wet.R.clear();
        wet.run(4000);
        ok(maxAbs(wet.L, 0, wet.L.size()) < 1e-5,
           "clearFx: the old project's tail is gone: " + std::to_string(maxAbs(wet.L, 0, wet.L.size())));
    }
    {
        InstRig a(lib), b(lib);
        for (InstRig* r : {&a, &b}) {
            auto n = laneEd(*r->pj, 0, 0);
            n.mute = 0;
            n.eu = 0;
            n.n = 4;
            for (auto st : n.st) {
                st.ov = 1;
                st.gate = 100;
            }
            r->tp.playing = 1;
            r->tp.playGen = 1;
        }
        b.pj->fx.amp[0][0] = 2;
        b.pj->fx.amp[0][1] = 110;
        a.run(1500);
        b.run(1500);
        double diff = 0;
        for (size_t i = 10000; i < 40000; ++i) diff = std::max(diff, (double)fabsf(a.L[i] - b.L[i]));
        ok(diff > 0.01, "an amp insert changes the part's sound: " + std::to_string(diff));
    }
}

static void testSevenParts(SampleLib* lib) {
    static const int kSynths[6] = {0, 1, 3, 4, 5, 6};
    auto arm = [](InstRig& r, int lane, int part) {
        auto l = laneEd(*r.pj, 0, lane);
        l.part = (uint8_t)part;
        l.mute = 0;
        l.eu = 0;
        l.n = 16;
        l.arp.mode = 0;
        for (auto s : l.st) {
            s.ov = 0;
            s.chord = 0;
        }
        l.st[0].ov = 1;
        l.st[0].gate = 127;
    };
    auto rms = [](const std::vector<float>& v, size_t from, size_t to) {
        double e = 0;
        for (size_t i = from; i < to && i < v.size(); ++i) e += v[i] * v[i];
        return sqrt(e / (double)(to - from));
    };
    {
        InstRig r(lib);
        for (int i = 0; i < 6; ++i) arm(r, i, kSynths[i]);
        refreshIdle(*r.pj);
        r.tp.playing = 1;
        r.tp.gstep = -1;
        r.tp.pstep = 0;
        int most[kSounds] = {};
        for (int b = 0; b < 300; ++b) {
            r.run(1);
            for (int p = 0; p < kSounds; ++p) most[p] = std::max(most[p], r.inst->activeVoices(p));
        }
        bool all = true;
        for (int i = 0; i < 6; ++i) all = all && most[i] >= 1;   // lane i holds a copy of synth kSynths[i]
        ok(all, "six synths on six lanes all sound at once");
        ok(most[7] == 0 && most[8] == 0 && most[9] == 0, "and the sampler lanes stay out of it");
        ok(rms(r.L, 0, r.L.size()) > 1e-3, "and the output has them: " + std::to_string(rms(r.L, 0, r.L.size())));
    }
    for (int p : kSynths) {
        InstRig r(lib);
        arm(r, 0, p);
        refreshIdle(*r.pj);
        r.tp.playing = 1;
        r.tp.gstep = -1;
        r.tp.pstep = 0;
        r.run(300);
        const double on = rms(r.L, 0, r.L.size());
        InstRig q(lib);
        arm(q, 0, p);
        partEd(*q.pj, 0).level = 0;
        q.tp.playing = 1;
        q.tp.gstep = -1;
        q.tp.pstep = 0;
        q.run(300);
        ok(on > 1e-3 && rms(q.L, 0, q.L.size()) < on * 1e-3,
           std::string("part ") + kPartName[p] + " sounds, and its fader is its own");
    }
    {
        InstRig r(lib), q(lib);
        for (InstRig* x : {&r, &q}) {
            arm(*x, 0, 6);
            setSend(*x->pj, 0, 1, 127);   // lane 0 holds G's copy
            x->tp.playing = 1;
            x->tp.gstep = -1;
            x->tp.pstep = 0;
        }
        setSend(*q.pj, 0, 1, 0);
        r.run(1400);
        q.run(1400);
        ok(rms(r.L, 40000, 44000) > rms(q.L, 40000, 44000) * 3.0, "part G's send reaches the reverb");
    }
    {   // its fade step is too small to reach 0
        SamplerPages ln;
        ln.smpParam(PG_SMP, 3) = 2;
        ln.smpParam(PG_SAMP, 1) = 0;
        ln.smpParam(PG_SAMP, 2) = 0;
        SampleHit h;
        makeHit(ln.smp, nullptr, 0, 0, 120, *lib, 44100.0, h);
        audio::Sampler s;
        s.init(44100.0);
        s.start(h, 4, 0);
        float l[32], r[32];
        for (int i = 0; i < 6000; ++i) {
            memset(l, 0, sizeof(l));
            memset(r, 0, sizeof(r));
            s.render(l, r, 32);
        }
        s.stopAll();
        for (int i = 0; i < 2000; ++i) {
            memset(l, 0, sizeof(l));
            memset(r, 0, sizeof(r));
            s.render(l, r, 32);
        }
        ok(s.active() == 0, "a looped hit decayed to nothing ends when it is stopped");
    }
    auto tone = [](int p, size_t i) { return p == 0 ? 0.3f * (float)sin((double)i * 0.05) : 0.0f; };
    {
        FxRig a, b;
        b.allSounding = true;
        for (FxRig* r : {&a, &b}) {
            r->send(0, 1, 80);
            r->send(6, 0, 50);
            r->f.amp[0][0] = 2;
        }
        a.run(800, tone);
        b.run(800, tone);
        bool same = a.L.size() == b.L.size();
        for (size_t i = 0; same && i < a.L.size(); ++i) same = a.L[i] == b.L[i] && a.R[i] == b.R[i];
        ok(same, "the output is bit for bit the same with the silent parts skipped");
    }
    {
        FxRig a, b;
        b.allSounding = true;
        for (FxRig* r : {&a, &b}) r->f.amp[0][0] = 2;
        auto burst = [](int p, size_t i) { return p == 0 && i < 8000 ? 0.3f * (float)sin((double)i * 0.05) : 0.0f; };
        a.run(600, burst);
        b.run(600, burst);
        bool same = a.L.size() == b.L.size();
        for (size_t i = 0; same && i < a.L.size(); ++i) same = a.L[i] == b.L[i];
        ok(same, "and so is the tail of an amp whose part has stopped");
    }
}

static void testSliceAudio(SampleLib* lib) {
    // four tones, each a quarter of a second; the zero crossings do not matter here
    static std::vector<int16_t> loop(44100);
    const double hz[4] = {220, 440, 880, 1760};
    for (int i = 0; i < 44100; ++i) loop[i] = (int16_t)(20000.0 * sin(2.0 * M_PI * hz[i / 11025] * i / 44100.0));
    SampleItem& it = lib->items[0];
    const SampleItem keep = it;
    it.data = loop.data();
    it.length = 44100;
    it.rate = 44100;
    auto freq = [](const std::vector<float>& v, size_t from, size_t to) {   // by zero crossings
        int c = 0;
        for (size_t i = from + 1; i < to && i < v.size(); ++i) c += (v[i - 1] < 0) != (v[i] < 0);
        return c * 44100.0 / 2.0 / (double)(to - from);
    };
    auto peakOf = [](const std::vector<float>& v, size_t from, size_t to) {
        float p = 0;
        for (size_t i = from; i < to && i < v.size(); ++i) p = std::max(p, fabsf(v[i]));
        return p;
    };
    auto setup = [&](InstRig& r, int mode, int bpm) {
        auto l = laneEd(*r.pj, 0, 7);
        l.mute = 0;
        l.eu = 0;
        l.n = 16;
        l.arp.mode = 0;
        for (auto s : l.st) {
            s.ov = 0;
            s.chord = 0;
            s.nLocks = 0;
        }
        l.smpParam(PG_SMP, 0) = 0;
        l.smpParam(PG_SLC, SLC_MODE) = (int16_t)mode;
        l.smpParam(PG_SLC, SLC_BEATS) = 1;   // 2 beats
        SliceMap* m = sliceMapFor(*r.pj, 0);
        memset(m, 0, sizeof(*m));
        m->sample = 0;
        m->frames = 44100;
        m->count = 4;
        for (int i = 0; i < 4; ++i) {
            m->s[i].start = (uint32_t)i * 11025;
            m->s[i].level = 127;
        }
        r.pj->bpm = (uint16_t)bpm;
        r.pj->swing = 0;
        r.tp.playing = 1;
        r.tp.gstep = -1;
        r.tp.pstep = 0;
    };
    {
        InstRig r(lib);
        setup(r, SLICE_SYNC, 120);
        r.run(1800);
        for (int k = 0; k < 4; ++k) {
            const size_t a = (size_t)k * 11025 + 2500;
            const double f = freq(r.L, a, a + 6000);
            ok(fabs(f - hz[k]) < hz[k] * 0.03,
               "SYNC plays slice " + std::to_string(k + 1) + " in its place: " + std::to_string(f) + " Hz");
        }
        ok(fabs(freq(r.L, 44100 + 2500, 44100 + 8500) - hz[0]) < hz[0] * 0.03, "and comes round in time");
    }
    {   // noise forgives no hole where one slice takes over from the next
        static std::vector<int16_t> noise(44100);
        uint32_t x = 99;
        for (int i = 0; i < 44100; ++i) {
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            noise[i] = (int16_t)((int)(x >> 17) - 16384);
        }
        const int16_t* tones = it.data;
        it.data = noise.data();
        auto render = [&](int mode) {
            InstRig r(lib);
            setup(r, mode, 120);
            auto l = laneEd(*r.pj, 0, 7);
            l.smpParam(PG_SFLT, 1) = 127;
            if (mode == SLICE_OFF) { l.st[0].ov = 1; }
            SliceMap* m = sliceMapFor(*r.pj, 0);
            // cut a little before the beat, as at a zero crossing
            for (int i = 1; i < 4; ++i) m->s[i].start -= 37u * (uint32_t)i;
            r.run(1300);
            std::vector<float> out = r.L;
            return out;
        };
        const std::vector<float> whole = render(SLICE_OFF), cut = render(SLICE_SYNC);
        double err = 0, sig = 0;
        for (size_t i = 200; i < 40000; ++i) {
            const double d = whole[i] - cut[i];
            err += d * d;
            sig += whole[i] * whole[i];
        }
        const double db = 10.0 * log10((err + 1e-20) / (sig + 1e-20));
        ok(db < -40.0, "SYNC at the loop's tempo gives back the loop: residual " + std::to_string(db) + " dB");
        it.data = tones;
    }
    {
        InstRig r(lib);
        setup(r, SLICE_SYNC, 60);
        laneEd(*r.pj, 0, 7).smpParam(PG_SLC, SLC_FIT) = FIT_PITCH;
        r.run(2800);
        const double f = freq(r.L, 3000, 15000);
        ok(fabs(f - hz[0] / 2) < hz[0] * 0.03, "FIT PITCH at half tempo: an octave down: " + std::to_string(f));
        const double g = freq(r.L, 3000 + 22050, 15000 + 22050);
        ok(fabs(g - hz[1] / 2) < hz[1] * 0.03, "with no gap, each slice in its stretched place: " + std::to_string(g));
    }
    {
        InstRig r(lib);
        setup(r, SLICE_SYNC, 60);
        r.run(2800);
        ok(fabs(freq(r.L, 3000, 9000) - hz[0]) < hz[0] * 0.03, "FIT SLICES at half tempo keeps the pitch");
        ok(peakOf(r.L, 15000, 21000) < 0.005f, "and leaves a gap: " + std::to_string(peakOf(r.L, 15000, 21000)));
    }
    {   // a soft tone with a hard hit at the head of each slice: a slice must not end on the next one's attack
        static std::vector<int16_t> hits(44100);
        for (int i = 0; i < 44100; ++i)
            hits[(size_t)i] = (int16_t)((i % 11025 < 132 ? 28000.0 : 1500.0) *
                                        sin(2.0 * M_PI * 220.0 * i / 44100.0 + (i % 11025 < 132 ? 1.0 : 0.0)));
        const int16_t* tones = it.data;
        it.data = hits.data();
        InstRig r(lib);
        setup(r, SLICE_SYNC, 60);
        r.run(2800);
        const float soft = peakOf(r.L, 6000, 10000), end = peakOf(r.L, 10900, 11600);
        ok(soft > 0.0f && end < soft * 1.2f,
           "a slice ends as it was playing, with no tick: " + std::to_string(end) + " after " + std::to_string(soft));
        it.data = tones;
    }
    {
        InstRig r(lib);
        setup(r, SLICE_SYNC, 240);
        int most = 0;
        for (int b = 0; b < 1200; ++b) {
            r.run(1);
            most = std::max(most, r.inst->activeVoices(7));
        }
        ok(most <= 2, "a lane's slices cut each other (one fading): " + std::to_string(most));
        float jump = 0, top = 0;
        for (size_t i = 1; i < r.L.size(); ++i) {
            jump = std::max(jump, fabsf(r.L[i] - r.L[i - 1]));
            top = std::max(top, fabsf(r.L[i]));
        }
        ok(jump < top * 0.85f,
           "and the cuts do not click: jump " + std::to_string(jump) + " of " + std::to_string(top));
    }
    {
        InstRig r(lib);
        setup(r, SLICE_STEP, 120);
        auto l = laneEd(*r.pj, 0, 7);
        l.st[0].ov = 1;
        l.st[0].setLock(lockKey(PG_SLC, SLC_SLICE), 2);
        sliceMapFor(*r.pj, 0)->s[1].pitch = 12;
        r.run(200);
        const double f = freq(r.L, 1000, 4800);
        ok(fabs(f - hz[1] * 2) < hz[1] * 0.06, "a slice's PITCH: " + std::to_string(f));
    }
    {   // a slice number means nothing in another file
        InstRig r(lib);
        setup(r, SLICE_STEP, 120);
        auto l = laneEd(*r.pj, 0, 7);
        l.st[0].ov = 1;
        sliceMapFor(*r.pj, 0)->frames = 12345;
        r.run(200);
        ok(rms(r.L, 0, 6000) < 1e-6, "a map for another length plays nothing, not the whole sample");
    }
    {
        InstRig r(lib);
        setup(r, SLICE_SYNC, 120);
        auto l = laneEd(*r.pj, 0, 7);
        r.run(200);
        ok(r.inst->activeVoices(7) >= 1, "the loop is playing");
        r.tp.playing = 0;
        r.run(30);
        ok(r.inst->activeVoices(7) == 0, "STOP ends it");
        r.tp.playing = 1;
        r.tp.gstep = -1;
        r.tp.pstep = 0;
        r.tp.playGen = r.tp.playGen + 1;
        r.run(200);
        l.mute = 1;
        r.run(250);
        ok(r.inst->activeVoices(7) == 0, "and so does MUTE, at the next step");
    }
    {
        InstRig r(lib);
        setup(r, SLICE_STEP, 120);
        auto l = laneEd(*r.pj, 0, 7);
        l.st[0].ov = 1;
        l.st[0].chord = 1;
        int most = 0;
        for (int b = 0; b < 100; ++b) {
            r.run(1);
            most = std::max(most, r.inst->activeVoices(7));
        }
        ok(most >= 2, "a chord on a sliced lane plays all its notes: " + std::to_string(most));
    }
    it = keep;
}

static void testLoopAudio(SampleLib* lib) {
    static std::vector<int16_t> d(44100);
    SampleItem& it = lib->items[0];
    const SampleItem keep = it;
    it.data = d.data();
    it.length = 44100;
    it.rate = 44100;
    auto play = [&](int fadeVal, int curve, bool reverse, int blocks = 2000, int startKnob = 0) {
        SamplerPages ln;
        ln.smpParam(PG_SMP, 0) = 0;
        ln.smpParam(PG_SMP, 3) = 2;
        ln.smpParam(PG_SMP, 6) = reverse ? 1 : 0;
        ln.smpParam(PG_SMP, 1) = (int16_t)startKnob;
        ln.smpParam(PG_SFLT, 1) = 127;
        ln.smpParam(PG_SFLT, 2) = 0;
        ln.smpParam(PG_SAMP, 2) = 127;
        ln.smpParam(PG_LOOP, LP_UNIT) = LOOP_PCT;
        ln.smpParam(PG_LOOP, LP_XFADE) = (int16_t)fadeVal;
        ln.smpParam(PG_LOOP, LP_CURVE) = (int16_t)curve;
        SampleHit h;
        makeHit(ln.smp, nullptr, 0, 0, 120, *lib, 44100.0, h);
        audio::Sampler s;
        s.init(44100.0);
        s.start(h, 4, 0);
        std::vector<float> L((size_t)blocks * 32, 0.0f), R((size_t)blocks * 32, 0.0f);
        for (int b = 0; b < blocks; ++b) s.render(&L[(size_t)b * 32], &R[(size_t)b * 32], 32);
        return L;
    };
    auto worst = [](const std::vector<float>& v, size_t from) {
        float j = 0;
        for (size_t i = from + 1; i < v.size(); ++i) j = std::max(j, fabsf(v[i] - v[i - 1]));
        return j;
    };
    // the plain jump is the biggest step in it
    for (int i = 0; i < 44100; ++i) d[i] = (int16_t)(12000.0 * sin(i * 0.00731) + 8000.0 * sin(i * 0.0173));
    {
        const float plain = worst(play(0, CURVE_LINEAR, false), 3000);
        const float faded = worst(play(30, CURVE_LINEAR, false), 3000);
        ok(faded < plain,
           "a crossfade takes the jump out of the loop point: " + std::to_string(plain) + " -> " +
               std::to_string(faded));
    }
    // the two ends have nothing to do with each other: the fade's middle is the test
    uint32_t x = 5;
    for (int i = 0; i < 44100; ++i) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        d[i] = (int16_t)((int)(x >> 17) - 16384);
    }
    auto dip = [&](int curve) {
        const std::vector<float> v = play(127, curve, false, 3400);
        // the fade is half the loop, so a lap is half the sample and the middle of the fade comes round
        double mid = 0, side = 0;
        const size_t lap = 22050;
        int nm = 0, ns = 0;
        for (size_t k = 2; (k + 1) * lap < v.size(); ++k) {
            for (size_t i = 0; i < 2000; ++i) {
                const double a = v[k * lap + 11025 - 1000 + i];
                mid += a * a;
                ++nm;
            }
            for (size_t i = 0; i < 400; ++i) {
                const double a = v[k * lap + i];
                side += a * a;
                ++ns;
            }
        }
        return 10.0 * log10((mid / nm + 1e-12) / (side / ns + 1e-12));
    };
    const double linear = dip(CURVE_LINEAR), power = dip(CURVE_POWER), lg = dip(CURVE_LOG), match = dip(CURVE_MATCH);
    ok(fabs(match) < 1.0, "MATCH on sounds with nothing in common holds the power: " + std::to_string(match) + " dB");
    ok(linear < -2.0, "a linear fade between unrelated sounds dips: " + std::to_string(linear) + " dB");
    ok(fabs(power) < 1.0, "an equal-power fade does not: " + std::to_string(power) + " dB");
    ok(lg > linear + 1.0 && fabs(lg) < 1.0, "the log fade holds about the same: " + std::to_string(lg) + " dB");
    {   // the same tone at both ends
        for (int i = 0; i < 44100; ++i) d[i] = (int16_t)(16000.0 * sin(2 * M_PI * 100.0 * i / 44100.0));
        const std::vector<float> v = play(60, CURVE_LINEAR, false);
        float lo = 1e9f, hi = 0;
        for (size_t a = 44100; a + 882 < v.size(); a += 441) {
            float p = 0;
            for (size_t i = a; i < a + 882; ++i) p = std::max(p, fabsf(v[i]));
            lo = std::min(lo, p);
            hi = std::max(hi, p);
        }
        ok(lo > hi * 0.97f,
           "a linear fade in step holds its level: " + std::to_string(lo) + " .. " + std::to_string(hi));
    }
    {   // a click marks the lap; there is sample before START to fade from
        for (int i = 0; i < 44100; ++i) d[i] = 0;
        for (int i = 30000; i < 30010; ++i) d[i] = 20000;
        auto lapOf = [&](int fadeVal) {
            const std::vector<float> v = play(fadeVal, CURVE_LINEAR, false, 3000, 32);   // START about a quarter in
            std::vector<size_t> at;
            for (size_t i = 1; i < v.size(); ++i)
                if (fabsf(v[i]) > 0.1f && fabsf(v[i - 1]) <= 0.1f && (at.empty() || i > at.back() + 100))
                    at.push_back(i);
            return at.size() >= 2 ? at[at.size() - 1] - at[at.size() - 2] : (size_t)0;
        };
        const size_t plain = lapOf(0), faded = lapOf(10);
        ok(plain > 30000 && plain == faded,
           "XFADE leaves the lap as it is: " + std::to_string(plain) + " and " + std::to_string(faded));
        for (int i = 0; i < 44100; ++i) d[i] = (int16_t)(16000.0 * sin(2 * M_PI * 100.0 * i / 44100.0));
    }
    {
        SamplerPages ln;
        ln.smpParam(PG_SMP, 3) = 2;
        ln.smpParam(PG_SFLT, 1) = 127;
        ln.smpParam(PG_SAMP, 2) = 127;
        ln.smpParam(PG_LOOP, LP_UNIT) = LOOP_PCT;
        ln.smpParam(PG_LOOP, LP_XFADE) = 60;
        ln.smpParam(PG_LOOP, LP_CURVE) = CURVE_MATCH;
        auto range = [&](float corr) {
            SampleHit h;
            makeHit(ln.smp, nullptr, 0, 0, 120, *lib, 44100.0, h);
            // a lap of 51 periods of the 100 Hz tone
            h.start = 11025;
            h.end = 33516;
            h.loopFade = 5000;
            h.loopTurn = 11025;
            h.loopLen = 22491;
            h.loopPct = 0;
            h.loopCorr = corr;
            audio::Sampler s;
            s.init(44100.0);
            s.start(h, 4, 0);
            std::vector<float> v(200000, 0.0f), w(200000, 0.0f);
            for (size_t o = 0; o + 32 <= v.size(); o += 32) s.render(&v[o], &w[o], 32);
            float lo = 1e9f, hi = 0;
            for (size_t a = 22050; a + 882 < v.size(); a += 441) {
                float p = 0;
                for (size_t i = a; i < a + 882; ++i) p = std::max(p, fabsf(v[i]));
                lo = std::min(lo, p);
                hi = std::max(hi, p);
            }
            return 20.0 * log10(hi / lo);
        };
        const double alike = range(1.0f), assumed = range(0.0f);
        ok(alike < 0.3, "told the ends are alike, the level stays: " + std::to_string(alike) + " dB");
        ok(assumed > 2.0, "told they are not, it would swell: " + std::to_string(assumed) + " dB");
    }
    {
        SamplerPages ln;
        ln.smpParam(PG_SMP, 3) = 2;
        ln.smpParam(PG_LOOP, LP_UNIT) = LOOP_PCT;
        ln.smpParam(PG_LOOP, LP_XFADE) = 25;
        ln.smpParam(PG_LOOP, LP_AUTO) = AUTO_AMP;
        InstRig r(lib);
        LoopFit* f = loopFitFor(*r.pj);
        memset(f, 0, sizeof(*f));
        f->sample = 0;
        f->wantS = ln.smpParam(PG_SMP, 1);
        f->wantE = ln.smpParam(PG_SMP, 2);
        f->algo = AUTO_AMP;
        f->search = (uint8_t)ln.smpParam(PG_LOOP, LP_SEARCH);
        f->frames = 44100;
        f->start = 1000;
        f->end = 3000;
        SampleHit h;
        makeHit(ln.smp, nullptr, 0, 0, 120, *lib, 44100.0, h);
        applyLoopFit(h, *r.pj, 0);
        ok(fabs(h.loopFade - 2000.0 * 25 / 127 * 0.5) < 1.0,
           "XFADE in % follows the found loop: " + std::to_string(h.loopFade));
        ln.smpParam(PG_SLC, SLC_MODE) = SLICE_STEP;
        makeHit(ln.smp, nullptr, 0, 0, 120, *lib, 44100.0, h);
        SliceMap m;
        memset(&m, 0, sizeof(m));
        m.sample = 0;
        m.frames = 44100;
        m.count = 2;
        m.s[0].level = 127;
        m.s[1].start = 800;
        m.s[1].level = 127;
        ok(applySlice(h, ln.smp, m, 0, 0, 120, 7) && h.end == 800 && fabs(h.loopFade - 800.0 * 25 / 127 * 0.5) < 1.0,
           "and a looped slice");
    }
    {
        for (int i = 0; i < 44100; ++i) d[i] = (int16_t)(12000.0 * sin(i * 0.00731) + 8000.0 * sin(i * 0.0173));
        const std::vector<float> v = play(30, CURVE_POWER, true, 6000);
        ok(rms(v, 150000, 190000) > 0.01, "a reversed loop with a fade keeps playing");
        ok(worst(v, 3000) < worst(play(0, CURVE_POWER, true), 3000), "and melts as well");
    }
    {   // a click a tenth in and one at eight tenths tell what went round
        SamplerPages ln;
        ln.smpParam(PG_SMP, 3) = 2;
        ln.smpParam(PG_SFLT, 1) = 127;
        ln.smpParam(PG_SAMP, 2) = 127;
        ln.smpParam(PG_LOOP, LP_CURVE) = CURVE_LINEAR;
        const auto clicks = [&](int in, bool reverse, double a, double b, float(&heard)[2]) {
            for (int i = 0; i < 44100; ++i) d[i] = 0;
            for (int i = 0; i < 10; ++i) d[(int)(a * 44100) + i] = 20000, d[(int)(b * 44100) + i] = -20000;
            ln.smpParam(PG_LOOP, LP_IN) = (int16_t)in;
            ln.smpParam(PG_SMP, 6) = reverse;
            SampleHit h;
            makeHit(ln.smp, nullptr, 0, 0, 120, *lib, 44100.0, h);
            audio::Sampler s;
            s.init(44100.0);
            s.start(h, 4, 0);
            std::vector<float> v(44100 * 5 / 32 * 32, 0.0f), w = v;
            for (size_t o = 0; o + 32 <= v.size(); o += 32) s.render(&v[o], &w[o], 32);
            heard[0] = heard[1] = 0;
            for (size_t i = 1, last = 0; i < v.size(); ++i)
                if (fabsf(v[i]) > 0.1f && (!last || i > last + 100)) {
                    ++heard[v[i] < 0];
                    last = i;
                }
            return h.loopLen;
        };
        float n[2];
        const double whole = clicks(0, false, 0.1, 0.8, n);
        ok(n[0] >= 4 && n[1] >= 4, "at 0 all of it goes round");
        const double half = clicks(64, false, 0.1, 0.8, n);
        ok(n[0] == 1 && n[1] >= 9 && fabs(half - whole * 63 / 127) < 2.0,
           "LOOP IN half way: the front plays once, and the back half goes round: " + std::to_string(n[0]) + ", " +
               std::to_string(n[1]));
        clicks(64, true, 0.1, 0.8, n);
        ok(n[1] == 1 && n[0] >= 9, "backwards it is the end that plays once");
        ok(clicks(127, false, 0.1, 0.8, n) > 0.0039 * 44100, "at the top a lap of 4 ms is left");
        ln.smpParam(PG_SMP, 6) = 0;
        InstRig r(lib);
        LoopFit* f = loopFitFor(*r.pj);
        memset(f, 0, sizeof(*f));
        ln.smpParam(PG_LOOP, LP_IN) = 64;
        ln.smpParam(PG_LOOP, LP_AUTO) = AUTO_AMP;
        ln.smpParam(PG_SMP, 1) = 10;
        f->sample = 0;
        f->wantS = ln.smpParam(PG_SMP, 1);
        f->wantE = ln.smpParam(PG_SMP, 2);
        f->algo = AUTO_AMP;
        f->search = (uint8_t)ln.smpParam(PG_LOOP, LP_SEARCH);
        f->frames = 44100;
        f->start = 20000;
        f->end = 40000;
        SampleHit h;
        makeHit(ln.smp, nullptr, 0, 0, 120, *lib, 44100.0, h);
        ok(!applyLoopFit(h, *r.pj, 0), "points found for another LOOP IN are not this one's");
        f->wantIn = 64;
        ok(applyLoopFit(h, *r.pj, 0) && fabs(h.start - 10 / 127.0 * 44100) < 1.0 && fabs(h.loopTurn - 20000) < 1.0 &&
               fabs(h.loopLen - 20000) < 1.0,
           "AUTO moves the lap's two ends, and START stays");
        ln.smpParam(PG_SMP, 1) = 0;
        ln.smpParam(PG_SMP, 2) = 120;
        ln.smpParam(PG_SMP, 6) = 1;
        f->wantS = 0;
        f->wantE = 120;
        f->start = 1000;
        f->end = 20000;
        makeHit(ln.smp, nullptr, 0, 0, 120, *lib, 44100.0, h);
        const double end = h.end;
        ok(!applyLoopFit(h, *r.pj, 0), "forwards' points are not backwards' own");
        f->wantIn = -64;
        ok(applyLoopFit(h, *r.pj, 0) && end > 40000 && h.end == end && h.start == 1000 && fabs(h.loopLen - 19000) < 1.0,
           "and backwards it is END that stays");
    }
    {
        const std::vector<float> a = play(0, CURVE_LINEAR, false), b = play(0, CURVE_POWER, false);
        ok(a == b, "with no XFADE the curve does nothing");
    }
    {
        InstRig r(lib);
        auto l = laneEd(*r.pj, 0, 7);
        l.mute = 0;
        l.eu = 0;
        l.n = 16;
        l.arp.mode = 0;
        for (auto s : l.st) {
            s.ov = 0;
            s.chord = 0;
            s.nLocks = 0;
        }
        l.st[0].ov = 1;
        l.st[0].gate = 127;
        l.smpParam(PG_SMP, 0) = 0;
        l.smpParam(PG_SMP, 3) = 2;
        l.smpParam(PG_LOOP, LP_AUTO) = AUTO_AMP;
        LoopFit* f = loopFitFor(*r.pj);
        memset(f, 0, sizeof(*f));
        f->sample = 0;
        f->wantS = l.smpParam(PG_SMP, 1);
        f->wantE = l.smpParam(PG_SMP, 2);
        f->algo = AUTO_AMP;
        f->search = (uint8_t)l.smpParam(PG_LOOP, LP_SEARCH);
        f->frames = 44100;
        f->start = 1000;
        f->end = 3000;
        SampleHit h;
        makeHit(l.smp, nullptr, 0, 0, 120, *lib, 44100.0, h);
        applyLoopFit(h, *r.pj, 0);
        ok(h.start == 1000 && h.end == 3000, "a hit plays the points AUTO found");
        f->frames = 12345;
        makeHit(l.smp, nullptr, 0, 0, 120, *lib, 44100.0, h);
        applyLoopFit(h, *r.pj, 0);
        ok(h.end > 40000, "and the knobs' points if those were for another file");
    }
    it = keep;
}

static void testSampleFind() {
    static app::SampleLib lib;
    static const char* const names[] = {"Kick/a.wav", "Snare/b.wav", "Tom/c.wav"};
    for (const char* n : names) {
        lib.items[lib.count].path = n;
        ++lib.count;
    }
    lib.sortedEnd = lib.count;
    lib.items[lib.count].path = "REC/REC0001.wav";
    ++lib.count;
    ok(lib.find("REC/REC0001.wav") == 3, "a take is found behind the sorted run");
    ok(lib.find("Tom/c.wav") == 2, "and the last of the run still is");
    ok(lib.find("Nope/x.wav") == -1, "what is not there is not found");
}

// The codec's words `late` bits late, as they came on a board
static void testLineIn() {
    const auto word = [](float x, int late) { return ((uint32_t)(int32_t)(x * 8388607.0f) << 8) >> late; };
    uint32_t rx[64];
    int wrong = 0, loud = 0;
    for (int late = 0; late <= 8; ++late) {
        audio::LineIn line;
        line.want(audio::LineIn::Page, true);
        for (uint32_t& w : rx) w = 0xA5A5A5A5u;   // before the codec has settled
        line.block(rx, 32);
        line.opened();
        const auto sound = [](int t) { return t < 3000 ? 0.0004f * sinf(t * 0.9f) : 0.5f * sinf(t * 0.05f); };
        for (int t = 0; t < 12000; t += 32) {
            for (int i = 0; i < 32; ++i) rx[2 * i] = word(sound(t + i), late), rx[2 * i + 1] = word(-sound(t + i), 0);
            line.block(rx, 32);
            for (int i = 0; i < 32 && t >= 3000; ++i)   // the high-pass moves it by about 1 %
                wrong += fabsf(line.left()[i] - sound(t + i)) > 0.02f || fabsf(line.right()[i] + sound(t + i)) > 0.02f;
        }
        wrong += line.late(0) != late || line.late(1) != 0;
        line.want(audio::LineIn::Page, false);
        line.want(audio::LineIn::Page, true);
        wrong += line.late(0) != 0 || (int)(line.history() & 15) != late;
    }
    ok(!wrong, "words that come up to 8 bits late are put right, each side by itself: " + std::to_string(wrong));
    audio::LineIn line;
    line.want(audio::LineIn::Page, true);
    for (int t = 0; t < 4410; t += 32) {   // a note of 40 Hz that begins above 0
        for (int i = 0; i < 32; ++i) rx[2 * i] = rx[2 * i + 1] = word(0.1f * sinf((t + i) * 0.0057f), 0);
        line.block(rx, 32);
        for (int i = 0; i < 32; ++i) loud += fabsf(line.left()[i]) > 0.11f;
    }
    ok(!loud, "words in their place are never made louder: " + std::to_string(loud));
}

static void testRecorder() {
    const uint32_t rate = 44100;
    static std::vector<int16_t> mem(rate * 4);
    audio::LineIn line;
    line.want(audio::LineIn::Page, true);
    auto rxOf = [](const std::vector<float>& in, size_t at, int n, std::vector<uint32_t>& rx) {
        rx.resize((size_t)n * 2);
        for (int i = 0; i < n; ++i) {
            const float v = at + i < in.size() ? in[at + i] : 0.0f;
            rx[2 * i] = rx[2 * i + 1] = (uint32_t)(int32_t)(v * 2147483000.0f);
        }
    };
    auto run = [&](audio::Recorder& r, const std::vector<float>& in) {
        std::vector<uint32_t> rx;
        float l[32] = {}, q[32] = {};
        for (size_t at = 0; at + 32 <= in.size(); at += 32) {
            rxOf(in, at, 32, rx);
            line.block(rx.data(), 32);
            r.block(line, l, q, 32);
        }
    };
    auto tone = [&](double secs, float level, double from = 0.0) {
        std::vector<float> v((size_t)(secs * rate), 0.0f);
        for (size_t i = (size_t)(from * rate); i < v.size(); ++i)
            v[i] = level * (float)sin(2 * M_PI * 440.0 * i / rate);
        return v;
    };
    {
        audio::Recorder r;
        audio::Recorder::Config c;
        r.setListening(true);
        r.start(mem.data(), (uint32_t)mem.size(), c);
        ok(r.state() == audio::Recorder::Capturing, "by hand it starts at once");
        run(r, tone(0.5, 0.5f));
        const uint32_t n = r.frames();
        ok(n > rate * 0.49 && n <= rate / 2, "and takes what comes: " + std::to_string(n));
        r.stop();
        ok(r.state() == audio::Recorder::Done, "REC ends it");
        double top = 0;
        for (uint32_t i = 2000; i < n; ++i) top = std::max(top, fabs((double)mem[i]));
        ok(fabs(top / 32767.0 - 0.5) < 0.02, "at the level it came in: " + std::to_string(top / 32767.0));
        ok(r.peak() > 0.45f && r.peak() == 0.0f, "the meter shows the peak, and starts again from there");
    }
    {
        audio::Recorder r;
        audio::Recorder::Config c;
        c.autoCapture = true;
        c.threshold = 0.1f;
        r.setListening(true);
        r.start(mem.data(), (uint32_t)mem.size(), c);
        ok(r.state() == audio::Recorder::Armed, "AUTO waits");
        std::vector<float> quiet = tone(0.3, 0.02f);
        run(r, quiet);
        ok(r.state() == audio::Recorder::Armed && r.frames() == 0, "a sound under the threshold is not it");
        std::vector<float> tick(4410, 0.0f);
        tick[1000] = 0.9f;
        tick[1001] = -0.9f;
        run(r, tick);
        ok(r.state() == audio::Recorder::Armed, "and neither is a tick of noise");
        std::vector<float> in((size_t)rate, 0.0f);
        for (size_t i = 20000; i < in.size(); ++i) in[i] = 0.5f * (float)sin(2 * M_PI * 440.0 * i / rate);
        run(r, in);
        ok(r.state() == audio::Recorder::Capturing, "the sound starts it");
        uint32_t first = 0;
        for (uint32_t i = 0; i < r.frames(); ++i)
            if (abs(mem[i]) > 1000) {
                first = i;
                break;
            }
        ok(first > audio::Recorder::kPreRoll - 60 && first <= audio::Recorder::kPreRoll,
           "50 ms of what led up to it are in the take: " + std::to_string(first));
    }
    {
        audio::Recorder r;
        audio::Recorder::Config c;
        c.autoCapture = true;
        c.threshold = 0.1f;
        r.setListening(true);
        r.start(mem.data(), (uint32_t)mem.size(), c);
        run(r, tone(0.2, 0.5f, 0.01));
        uint32_t first = 0;
        for (uint32_t i = 0; i < r.frames(); ++i)
            if (abs(mem[i]) > 1000) {
                first = i;
                break;
            }
        ok(r.state() == audio::Recorder::Capturing && first < 500,
           "and a sound right at the start is taken with what came before it");
    }
    {
        audio::Recorder r;
        audio::Recorder::Config c;
        c.autoCapture = true;
        c.threshold = 0.1f;
        c.stopSeconds = 0.5f;
        r.setListening(true);
        r.start(mem.data(), (uint32_t)mem.size(), c);
        std::vector<float> in((size_t)(rate * 2), 0.0f);
        for (size_t i = 4410; i < (size_t)rate; ++i) in[i] = 0.5f * (float)sin(2 * M_PI * 440.0 * i / rate);
        run(r, in);
        ok(r.state() == audio::Recorder::Done, "AUTO STOP ends the take after the silence");
        const double secs = (double)r.frames() / rate;
        ok(secs > 0.9 && secs < 1.05, "and leaves that silence out: " + std::to_string(secs) + " s");
    }
    {
        static std::vector<int16_t> small(4410);
        audio::Recorder r;
        audio::Recorder::Config c;
        r.setListening(true);
        r.start(small.data(), (uint32_t)small.size(), c);
        run(r, tone(0.5, 1.2f));
        ok(r.state() == audio::Recorder::Done && r.frames() == small.size(), "a full memory ends the take");
        ok(r.clipped(), "and a take that hit the top says so");
        r.clear();
        ok(r.state() == audio::Recorder::Idle && r.frames() == 0, "clear empties it");
        r.stop();
        ok(r.state() == audio::Recorder::Idle, "stop on nothing is nothing");
    }
    {
        audio::Recorder r;
        audio::Recorder::Config c;
        r.setListening(true);
        r.start(mem.data(), (uint32_t)mem.size(), c);
        std::vector<float> dc((size_t)rate * 2, 0.2f);
        run(r, tone(0.01, 0.0f));
        run(r, dc);
        double mean = 0;
        for (uint32_t i = r.frames() - 4000; i < r.frames(); ++i) mean += mem[i];
        ok(fabs(mean / 4000.0 / 32767.0) < 0.002, "DC is taken out: " + std::to_string(mean / 4000.0 / 32767.0));
    }
    {
        audio::Recorder r;
        audio::Recorder::Config c;
        c.source = audio::Recorder::Output;
        c.channel = audio::Recorder::Right;
        r.setListening(true);
        r.start(mem.data(), (uint32_t)mem.size(), c);
        float L[32], R[32];
        for (int i = 0; i < 32; ++i) {
            L[i] = 0.9f;
            R[i] = 0.25f;
        }
        r.block(line, L, R, 32);
        ok(fabs(mem[10] / 32767.0 - 0.25) < 0.001 && L[0] == 0.9f,
           "OUTPUT takes what is going out, and leaves it as it was");
    }
    {
        audio::Recorder r;
        r.setListening(true);
        r.setMonitor(0.5f);
        float L[32] = {}, R[32] = {};
        std::vector<uint32_t> rx;
        const std::vector<float> in = tone(0.01, 0.8f);
        for (int b = 0; b < 8; ++b) {
            for (float& v : L) v = 0;
            for (float& v : R) v = 0;
            rxOf(in, (size_t)b * 32, 32, rx);
            line.block(rx.data(), 32);
            r.block(line, L, R, 32);
        }
        float top = 0;
        for (float v : L) top = std::max(top, fabsf(v));
        ok(top > 0.2f && top < 0.45f, "MONITOR passes the line input to the outputs: " + std::to_string(top));
        line.want(audio::LineIn::Page, false);
        for (float& v : L) v = 0;
        (void)r.peak();
        r.block(line, L, R, 32);
        top = 0;
        for (float v : L) top = std::max(top, fabsf(v));
        ok(!line.on() && top == 0.0f && r.peak() == 0.0f, "a line input nobody wants is silence, not its last block");
    }
}

// With memory for a card.
struct MemFiles : audio::ExportFiles {
    struct F {
        std::string path;
        std::vector<uint8_t> bytes;
    };
    std::vector<F> kept;
    F now;
    bool refuseOpen = false;
    long refuseAfter = -1;
    int removed = 0;
    bool open(const char* folder, const char* name) override {
        if (refuseOpen) return false;
        now = F{std::string(folder) + "/" + name, {}};
        return true;
    }
    bool write(const void* d, size_t n) override {
        if (refuseAfter >= 0 && (long)now.bytes.size() >= refuseAfter) return false;
        now.bytes.insert(now.bytes.end(), (const uint8_t*)d, (const uint8_t*)d + n);
        return true;
    }
    bool rewrite(uint32_t at, const void* d, size_t n) override {
        memcpy(&now.bytes[at], d, n);
        return true;
    }
    bool close(bool keep) override {
        if (keep) kept.push_back(now);
        else ++removed;
        return true;
    }
};
static uint32_t le32(const std::vector<uint8_t>& b, size_t at) {
    return (uint32_t)b[at] | (uint32_t)b[at + 1] << 8 | (uint32_t)b[at + 2] << 16 | (uint32_t)b[at + 3] << 24;
}
static double wavPeak(const std::vector<uint8_t>& b) {
    int most = 0;
    for (size_t i = 44; i + 1 < b.size(); i += 2) {
        int v = (int16_t)(b[i] | b[i + 1] << 8);
        v = v < 0 ? -v : v;
        most = v > most ? v : most;
    }
    return most / 32768.0;
}
// Where the sound of a WAV starts, in frames
static size_t wavStart(const std::vector<uint8_t>& b, int level = 300) {
    for (size_t i = 44; i + 1 < b.size(); i += 2) {
        int v = (int16_t)(b[i] | b[i + 1] << 8);
        if (v > level || v < -level) return (i - 44) / 4;
    }
    return (size_t)-1;
}

// A bit a lane: a Ground four times round (a sparse world has spoken by then), the row once through.
static uint32_t lanesHeard(const Project& from, bool row) {
    struct Count : NoteSink {
        uint32_t lanes = 0;
        int32_t noteOn(const NoteStart& n, int) override {
            lanes |= 1u << n.part;
            return 1;
        }
        void noteOff(int, int32_t, int) override {}
    } heard;
    static Project pj;
    pj = from;
    pj.rowLoop = 0;
    int steps = 0;
    if (row)
        for (int s = 0; s < pj.rowLen; ++s) steps += (int)app::rowSlotSteps(pj, s);
    else steps = pj.grounds[0].bars * cap::kStepsPerBar * 4;
    Transport tp;
    Sequencer q(pj, tp, heard);
    tp.startRow = 0;
    tp.songPlaying = row;
    tp.playGen = 1;
    tp.playing = 1;
    for (int b = 0; b < 4000000 && tp.playing && tp.gstep < steps; ++b) q.process(256, 0);
    return heard.lanes;
}
static void testStemsCoverTheSong() {
    static Project pj;
    const auto stems = [&](int song) {
        uint32_t m = 0;
        for (int l = 0; l < kLanes; ++l) m |= audio::SongExport::lanePlays(pj, song, l) ? 1u << l : 0u;
        return m;
    };
    for (int i = 0; i < kFactoryProjects; ++i)
        for (const bool row : {false, true}) {
            makeFactoryProject(i, pj);
            if (row && !pj.rowLen) continue;
            uint32_t left = lanesHeard(pj, row) & ~stems(row ? app::kRowSong : 0);
            // hits on a lane with no sound: a Starter's whose kit is on the card
            for (int l = 0; l < kLanes; ++l)
                if (pj.sounds[l].engine == core::kNoUnit) left &= ~(1u << l);
            ok(!left,
               std::string(factoryProjectName(i)) + (row ? " as a song" : ", Ground 1") +
                   ": every lane that sounds has a stem (left out, a bit a lane: " + std::to_string(left) + ")");
        }
    makeNewProject(pj);
    app::rowSlotInsert(pj, 0, 0);
    app::rowSlotInsert(pj, 1, 1);
    for (const int l : {7, 8}) laneEd(pj, 1, l).st[4].ov = 1;
    pj.sounds[7].mute = 1;
    ok(!(stems(app::kRowSong) & 1u << 7) && stems(app::kRowSong) & 1u << 8,
       "a muted lane has no stem, one that plays in the second slot has");
    app::rowEventAdd(pj, 1, 0, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 7, 0, 0});
    app::rowEventAdd(pj, 0, 0, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 8, 0, 1});
    ok(stems(app::kRowSong) & 1u << 7, "the song opens a muted lane: it has a stem");
    pj.sounds[8].mute = 1;
    ok(!(stems(app::kRowSong) & 1u << 8), "a lane closed all through the song has none");
}

// A slot plays a card's kit whose sample is not in memory yet. A render reads nothing midway, so whoever starts it must
// read those first (app::slotKitSamples, the board's exportStart).
static void testExportLateKit(SampleLib* lib) {
    static Project pj, scratch;
    static Transport tp;
    static audio::Instrument inst;
    static Kit staged, home, onCard[2];
    app::KitBank bank;
    bank.init(onCard, 2);
    makeNewProject(pj);
    pj.bpm = 120;
    const Sound sample = pj.sounds[kLanes - 1];   // a new song's last lane is a sample's
    const int s = sample.params[0];
    ok(sample.engine == core::unit::Sampler && s >= 0 && s < lib->count && lib->items[s].data,
       "(a sample lane, its sample in memory)");
    for (int l = 1; l < kLanes; ++l) pj.sounds[l].engine = core::kNoUnit;
    // the song's own lane is a synth: silence in the slot means the kit took its place
    makeSound(pj.sounds[0], core::unit::Prism, engines::paramsOf);
    app::kitOf(pj, "LATE", *bank.next());
    bank.next()->sounds[0] = sample;
    bank.add();
    for (int g = 0; g < 2; ++g) {
        pj.grounds[g].bars = 1;
        rowSlotInsert(pj, g, g);
    }
    for (const int i : {0, 4, 8, 12}) laneEd(pj, 1, 0).st[i].ov = 1;
    ok(rowKitSet(pj, 1, "LATE"), "(the second slot plays the card's kit)");
    inst.init(44100.0, pj, tp, *lib);
    tp.kit.staged = &staged;
    tp.songKit.home = &home;
    tp.songKit.bank = &bank;
    const auto render = [&](int missing, ExportStatus& st) {
        MemFiles f;
        audio::SongExport e(pj, tp, inst, *lib, scratch, f);
        e.setMissing(missing);
        if (!e.start(EXPORT_WAV, app::kRowSong)) return 0.0;
        int n = 0;
        while (e.step(st))
            if (++n > 100000) {
                ok(false, "an export that does not end");
                break;
            }
        return st.result == EXPORT_DONE && f.kept.size() == 1 ? wavPeak(f.kept[0].bytes) : 0.0;
    };
    const int16_t* const data = lib->items[s].data;
    ExportStatus st;

    lib->items[s].data = nullptr;   // the card has not read it yet
    int asked = 0;
    const int lost = app::slotKitSamples(pj, &bank, *lib, [&](int) {
        ++asked;
        return false;
    });
    ok(lost == 1 && asked == 1, "a sample that cannot be read is counted once");
    const double without = render(lost, st);
    ok(without < 0.001 && st.missing == 1,
       "without it the slot is silent, and the export says one is missing: peak " + std::to_string(without));

    asked = 0;
    const int none = app::slotKitSamples(pj, &bank, *lib, [&](int i) {
        ++asked;
        lib->items[i].data = data;
        return i == s;
    });
    ok(none == 0 && asked == 1 && lib->items[s].data == data, "read before the render starts, nothing is missing");
    const double with = render(none, st);
    ok(with > 0.02 && st.missing == 0, "and the kit's sample is in the file: peak " + std::to_string(with));
    ok(app::slotKitSamples(pj, &bank, *lib,
                           [&](int) {
                               ++asked;
                               return true;
                           }) == 0 &&
           asked == 1,
       "one that is in memory is not asked for again");
    ok(!tp.songKit.on && pj.sounds[0].engine == core::unit::Prism, "and the song's own sounds are back after");
}

static void testExportSlides(SampleLib* lib) {
    static Project pj, scratch;
    static Transport tp;
    static audio::Instrument inst;
    makeNewProject(pj);
    for (int l = 1; l < kLanes; ++l) pj.sounds[l].engine = core::kNoUnit;
    makeSound(pj.sounds[0], core::unit::Prism, engines::paramsOf);
    pj.grounds[0].bars = 1;
    auto line = laneEd(pj, 0, 0);
    for (int i = 0; i < 4; ++i) {
        line.st[4 * i].note = i % 2 ? 7 : 0;
        line.st[4 * i].ov = 1;
        stepAt(pj.grounds[0], 0, 4 * i).gate = gateOf(4 * kGatePerStep);
    }
    inst.init(44100.0, pj, tp, *lib);
    inst.setCycleCounter([] {
        static uint32_t t = 0;
        return ++t;
    });   // it counts the starts only with one
    std::vector<uint8_t> files[2];
    int starts[2];
    for (const int slides : {0, 1}) {
        pj.sounds[0].colour[engines::colour::SLIDE] = (int16_t)(slides * 80);
        MemFiles f;
        const int before = (int)inst.sectionCycles().starts;
        audio::SongExport e(pj, tp, inst, *lib, scratch, f);
        ExportStatus st;
        ok(e.start(EXPORT_WAV, 0), "a sliding line exports");
        for (int n = 0; e.step(st) && n < 100000; ++n) {}
        starts[slides] = (int)inst.sectionCycles().starts - before;
        if (f.kept.size() == 1) files[slides] = f.kept[0].bytes;
    }
    ok(starts[0] == 4 && starts[1] == 1,
       "four notes struck without SLIDE, one with it: " + std::to_string(starts[0]) + " and " +
           std::to_string(starts[1]));
    ok(!files[1].empty() && files[0] != files[1] && wavPeak(files[1]) > 0.02, "and the file has the glides");
}

// CHOKE cuts the other lanes of its group, not only its own hits.
static void testChokeLanes(SampleLib* lib) {
    static Project pj;
    static Transport tp;
    static audio::Instrument inst;
    makeNewProject(pj);
    inst.init(44100.0, pj, tp, *lib);
    int open = -1;
    for (int i = 0; i < lib->count; ++i)   // one that rings long enough to be cut
        if (lib->items[i].data && lib->items[i].length > 20000 && open < 0) open = i;
    ok(open >= 0, "(a long sample)");
    const Sound sample = pj.sounds[kLanes - 1];
    for (const int l : {7, 8, 9}) {
        pj.sounds[l] = sample;
        pj.sounds[l].params[0] = (int16_t)open;
        pj.sounds[l].params[lanePageIndex(PG_SAMP) * kParamsPerPage + 7] = l == 9 ? 2 : 1;
    }
    static float L[32], R[32];
    const auto play = [&](int blocks) {
        for (int b = 0; b < blocks; ++b) inst.render(L, R, 32);
    };
    const auto hit = [&](int l) {
        app::NoteStart n{};
        n.part = n.lane = (uint8_t)l;
        n.sampler = 1;
        n.vel01 = 0.8f;
        n.slice = -1;
        inst.noteOn(n, 0);
    };
    play(40);
    hit(7);
    hit(9);
    play(40);
    ok(inst.activeVoices(7) == 1 && inst.activeVoices(9) == 1,
       "both ring: " + std::to_string(inst.activeVoices(7)) + ", " + std::to_string(inst.activeVoices(9)));
    hit(8);
    play(40);
    ok(inst.activeVoices(8) == 1 && !inst.activeVoices(7), "lane 9's hit cuts lane 8, in its group");
    ok(inst.activeVoices(9) == 1, "and not lane 10, in another");
    hit(7);
    play(40);
    ok(inst.activeVoices(7) == 1 && !inst.activeVoices(8), "and the other way round");
    app::Lock own{app::lockKey(PG_SAMP, 7), 0, 2};
    app::NoteStart n{};
    n.part = n.lane = 8;
    n.sampler = 1;
    n.vel01 = 0.8f;
    n.slice = -1;
    n.ahead = inst.reserveAhead(8, &own, 1);
    inst.noteOn(n, 0);
    play(40);
    ok(inst.activeVoices(7) == 1 && !inst.activeVoices(9), "a step's own CHOKE names the group it cuts");
    inst.setOnlyLane(7);
    hit(8);
    play(40);
    ok(!inst.activeVoices(7), "lane 8's stem is cut by lane 9, as the mix is");
    inst.setOnlyLane(-1);
}

// The same for lanes an engine plays, against each other and against a sample.
static void testChokeEngines(SampleLib* lib) {
    static Project pj;
    static Transport tp;
    static audio::Instrument inst;
    makeNewProject(pj);
    inst.init(44100.0, pj, tp, *lib);
    enum { kClosed = 2, kOpen = 3, kBell = 4, kSample = 8 };
    const Sound sample = pj.sounds[kLanes - 1];
    pj.sounds[kSample] = sample;
    for (int i = 0; i < lib->count; ++i)
        if (lib->items[i].data && lib->items[i].length > 20000) pj.sounds[kSample].params[0] = (int16_t)i;
    for (const int l : {kClosed, kOpen, kBell}) {
        setEngine(pj, l, core::unit::Metal, engines::paramsOf);
        const int16_t choke = l == kBell ? 2 : 1;
        chokeOf(pj.sounds[l]) = choke;
    }
    // HI DECAY, LO DECAY: a hat that is still open when the next one comes
    int n = 0;
    const core::ParamDef* d = engines::paramsOf(core::unit::Metal, &n);
    for (int i = 0; i < n; ++i)
        for (const int l : {kClosed, kOpen, kBell})
            if (strstr(d[i].name, "DECAY")) pj.sounds[l].params[i] = d[i].hi;
    chokeOf(pj.sounds[kSample]) = 1;
    ok(pj.sounds[kSample].params[lanePageIndex(PG_SAMP) * kParamsPerPage + 7] == 1 && !pj.sounds[kSample].slots.choke,
       "a sample lane's group is its own knob on BODY");
    static float L[32], R[32];
    const auto play = [&](int blocks) {
        for (int b = 0; b < blocks; ++b) inst.render(L, R, 32);
    };
    const auto hit = [&](int l) {
        app::NoteStart ns{};
        ns.part = ns.lane = (uint8_t)l;
        ns.sampler = l == kSample;
        ns.vel01 = 0.8f;
        ns.slice = -1;
        ns.pitch = 60;
        return inst.noteOn(ns, 0);
    };
    const auto rings = [&](int l) { return inst.activeVoices(l) > 0; };
    play(40);
    const int32_t held = hit(kOpen);
    hit(kBell);
    play(40);
    ok(rings(kOpen) && rings(kBell), "an open hat and a bell ring");
    hit(kClosed);
    play(40);
    ok(rings(kClosed) && !rings(kOpen), "the closed hat cuts the open one");
    ok(rings(kBell), "and not the bell, in another group");
    inst.noteOff(kOpen, held, 0);   // the step's end comes after the cut
    hit(kOpen);
    play(40);
    ok(rings(kOpen) && !rings(kClosed), "and the open one cuts the closed");
    hit(kClosed);
    hit(kOpen);
    play(40);
    ok(rings(kOpen) && !rings(kClosed), "of two on one step, the later lane's sounds");
    hit(kSample);
    play(40);
    ok(rings(kSample) && !rings(kOpen), "a sample cuts an engine's hat");
    hit(kClosed);
    play(40);
    ok(rings(kClosed) && !rings(kSample), "and is cut by one");
    inst.setOnlyLane(kClosed);
    hit(kOpen);
    play(40);
    ok(!rings(kClosed), "a stem is cut as the mix is");
    inst.setOnlyLane(-1);

    // on a low, even tone, where a click would stand out
    static audio::Instrument free, cut;
    const auto dense = [&](audio::Instrument& in, int group) {
        for (const int l : {kClosed, kOpen}) {
            enginePreset(pj.sounds[l], core::unit::Drum, "TOM");
            chokeOf(pj.sounds[l]) = (int16_t)group;
        }
        in.init(44100.0, pj, tp, *lib);
        float jump = 0.0f, last = 0.0f;
        for (int i = 0; i < 64 * 60; ++i) {   // a hit about every 32nd at 170 BPM
            if (i % 60 == 0) {
                app::NoteStart ns{};
                ns.part = ns.lane = i / 60 & 1 ? kOpen : kClosed;
                ns.vel01 = 0.8f;
                ns.slice = -1;
                ns.pitch = 60;
                in.noteOn(ns, 0);
            }
            in.render(L, R, 32);
            for (const float x : L) {
                jump = fmaxf(jump, fabsf(x - last));
                last = x;
            }
        }
        return jump;
    };
    const float uncut = dense(free, 0), choked = dense(cut, 1);
    ok(choked < uncut * 1.1f,
       "a cut makes no click: jumps of " + std::to_string(choked) + ", uncut " + std::to_string(uncut));
}

// The file stays, so its first hit is as loud as the song's when the song was heard before: an AMP keeps the level it
// learned (testAmpLevel). A song just loaded has none to keep.
static void testExportAmp(SampleLib* lib) {
    static Project pj, scratch;
    static Transport tp;
    static audio::Instrument inst;
    constexpr int kBeat = 22050;   // samples, at 120 BPM
    makeNewProject(pj);
    pj.bpm = 120;
    pj.swing = 0;
    pj.grounds[0].bars = 1;
    for (int l = 0; l < kLanes; ++l) pj.sounds[l].mute = l != 7;
    for (const int i : {0, 4, 8, 12}) laneEd(pj, 0, 7).st[i].ov = 1;
    pj.sounds[7].slots.rec[1] = {core::unit::LaneAmp, {1000, 2, 900, 0, 0, 0, 400, 2, 0, 0}};
    inst.init(44100.0, pj, tp, *lib);
    // dB the file's first beat is over its third
    const auto over = [&] {
        MemFiles f;
        audio::SongExport e(pj, tp, inst, *lib, scratch, f);
        ExportStatus st;
        if (!e.start(EXPORT_WAV, 0)) return 99.0f;
        for (int n = 0; e.step(st) && n < 100000; ++n) {}
        if (f.kept.size() != 1 || f.kept[0].bytes.size() < 44 + 4 * 4 * (size_t)kBeat) return 99.0f;
        const auto peak = [&](int beat) {
            int m = 1;
            for (int i = beat * kBeat; i < (beat + 1) * kBeat; ++i) {
                int16_t v;
                memcpy(&v, &f.kept[0].bytes[44 + 4 * (size_t)i], 2);
                m = std::max(m, abs((int)v));
            }
            return m;
        };
        return 20.0f * log10f((float)peak(0) / (float)peak(2));
    };
    const auto play = [&] {
        tp.playing = 1;
        ++tp.playGen;
        float l[32], r[32];
        for (int b = 0; b < 16 * kBeat / 32; ++b) {
            inst.beginBlock();
            inst.render(l, r, 32);
        }
        tp.playing = 0;
    };
    const float unheard = over();
    inst.clearFx();
    play();
    const float heard = over(), again = over();
    inst.clearFx();   // as a load does
    const float loaded = over();
    ok(fabsf(heard) < 1.0f && fabsf(again) < 1.0f,
       "a song that was played exports with its AMP's first hit as loud as the rest: " + std::to_string(heard) +
           " dB, and again " + std::to_string(again));
    ok(unheard > 2.0f && loaded == unheard,
       "one just loaded starts from nothing, not from the last song's: " + std::to_string(unheard) + " and " +
           std::to_string(loaded));
}

static void testSongExport(SampleLib* lib) {
    static Project pj, scratch;
    static Transport tp;
    static audio::Instrument inst;
    makeNewProject(pj);
    pj.bpm = 120;
    pj.swing = 0;
    inst.init(44100.0, pj, tp, *lib);
    auto kick = laneEd(pj, 0, 7);
    auto hat = laneEd(pj, 0, 9);
    auto bass = laneEd(pj, 0, 0);
    for (const int i : {0, 8}) kick.st[i].ov = 1;
    for (const int i : {4, 12}) hat.st[i].ov = 1;
    hat.st[12].prob = 50;
    bass.st[2].ov = 1;
    pj.grounds[0].bars = 2;   // the export plays a Ground once through
    const auto run = [&](int kind, MemFiles& f, int stopAfter = -1, int song = 0) {
        audio::SongExport e(pj, tp, inst, *lib, scratch, f);
        if (!e.start(kind, song)) return (int)-1;
        ExportStatus st;
        int n = 0;
        while (e.step(st)) {
            if (++n == stopAfter) e.cancel();
            if (n > 100000) {
                ok(false, "an export that does not end");
                break;
            }
        }
        return (int)st.result;
    };

    MemFiles mix;
    ok(run(EXPORT_WAV, mix) == EXPORT_DONE && mix.kept.size() == 1, "a song makes one WAV");
    const std::vector<uint8_t>& w = mix.kept[0].bytes;
    ok(mix.kept[0].path == "Export/NEW PROJECT/Song 1.wav", "named for the project and the song: " + mix.kept[0].path);
    ok(!memcmp(&w[0], "RIFF", 4) && !memcmp(&w[8], "WAVEfmt ", 8) && le32(w, 24) == 44100 &&
           (w[22] | w[23] << 8) == 2 && (w[34] | w[35] << 8) == 16,
       "stereo, 16-bit, 44.1 kHz");
    ok(le32(w, 4) == w.size() - 8 && le32(w, 40) == w.size() - 44, "the header knows the length");
    const double seconds = (w.size() - 44) / 4 / 44100.0;
    ok(seconds >= 4.0 && seconds < 15.0, "two bars at 120 and a tail: " + std::to_string(seconds));
    ok(wavPeak(w) > 0.02 && wavPeak(w) <= 1.0, "it holds sound");
    {
        pj.grounds[0].bpm = 60;
        MemFiles slow;
        ok(run(EXPORT_WAV, slow) == EXPORT_DONE && slow.kept.size() == 1, "a Ground with its own tempo exports");
        if (slow.kept.size() == 1) {
            const double own = (slow.kept[0].bytes.size() - 44) / 4 / 44100.0;
            ok(own >= 8.0 && own < 12.0 && own > seconds + 3.0,
               "two bars at its own 60 are 8 s and a tail, not the project's 4 s: " + std::to_string(own) +
                   " against " + std::to_string(seconds));
        }
        pj.grounds[0].bpm = kFollowBpm;
    }
    {   // Ground 1 (two bars at 120, 4 s) twice, once through though the row loops
        MemFiles none, song;
        ok(run(EXPORT_WAV, none, -1, app::kRowSong) == -1 && none.kept.empty(),
           "no row: nothing to export as the song");
        app::rowSlotInsert(pj, 0, 0);
        pj.row[0].times = 2;
        pj.rowLoop = 1;
        pj.sounds[9].mute = 0;   // a mute and a card the song leaves down: the file has them, the project does not
        app::rowEventAdd(pj, 0, 32, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 9, 0, 1});
        app::rowEventAdd(pj, 0, 32,
                         core::Landing{core::LandKind::CardLand, core::LandGrid::Step, 0, 0, app::cardId("D07")});
        const app::Sound was = pj.sounds[7];
        ok(run(EXPORT_WAV, song, -1, app::kRowSong) == EXPORT_DONE && song.kept.size() == 1, "a row exports");
        float ql[32], qr[32];   // one audio block
        inst.render(ql, qr, 32);   // the instrument plays on, stopped
        ok(!pj.sounds[9].mute && !tp.cards.any() && !memcmp(&pj.sounds[7], &was, sizeof was),
           "and leaves the mutes, the sounds and the table as they were");
        if (song.kept.size() == 1) {
            const double twice = (song.kept[0].bytes.size() - 44) / 4 / 44100.0;
            ok(song.kept[0].path == "Export/NEW PROJECT/Song.wav", "named for the song: " + song.kept[0].path);
            ok(twice >= 8.0 && twice < 12.0 && twice > seconds + 3.0,
               "Ground 1 twice is 8 s and a tail: " + std::to_string(twice) + " against " + std::to_string(seconds));
        }
        // on the board a kit waits for its samples while it plays; a render, which reads nothing midway, must not wait
        {
            static app::Kit staged, home;
            tp.kit.staged = &staged;
            tp.songKit.home = &home;
            pj.row[0].kit = 2;
            MemFiles kit, fed;
            ok(run(EXPORT_WAV, kit, -1, app::kRowSong) == EXPORT_DONE && kit.kept.size() == 1 &&
                   kit.kept[0].bytes != song.kept[0].bytes,
               "a slot's kit is in the export");
            const uint32_t moved = tp.songKit.moved;
            tp.songKit.feeds = true;   // nothing ever answers
            tp.songKit.ready = 0;   // staged afresh, as after any other kit
            ok(run(EXPORT_WAV, fed, -1, app::kRowSong) == EXPORT_DONE && fed.kept.size() == 1 &&
                   tp.songKit.moved - moved == 2,
               "and where a card reads samples the kit comes on and goes home too: the export does not wait for a read that cannot come");
            ok(tp.songKit.feeds && !tp.songKit.on,
               "after it, a kit waits for its samples again, and the player's own sounds are on");
            tp.songKit.feeds = false;
            pj.row[0].kit = 0;
            tp.kit.staged = nullptr;
            tp.songKit.home = nullptr;
        }
        app::rowSlotRemove(pj, 0);
        pj.rowLoop = 0;
    }
    ok(!tp.playing && !tp.songPlaying && tp.startRow == -1, "the transport is as it was");

    {
        pj.grounds[2] = pj.grounds[0];
        tp.pat = 5;
        tp.songIdx = 3;
        tp.playRow = 2;
        tp.repLeft = 4;
        tp.nextPat = 7;
        tp.fill = 1;
        inst.setAutoDegrade(false);
        MemFiles f;
        audio::SongExport e(pj, tp, inst, *lib, scratch, f);
        ok(e.start(EXPORT_WAV, 2), "another Ground starts");
        ok(tp.fill == 0, "a FILL held as it starts is not in the render");
        ExportStatus st;
        int lastPercent = 0;
        bool rising = true;
        while (e.step(st)) {
            rising = rising && st.percent >= lastPercent;
            lastPercent = st.percent;
        }
        ok(st.result == EXPORT_DONE && rising && lastPercent >= 90,
           "the bar only rises, and gets there: " + std::to_string(lastPercent));
        ok(tp.pat == 5 && tp.songIdx == 3 && tp.playRow == 2 && tp.repLeft == 4 && tp.nextPat == 7,
           "the pattern and song on screen are as they were");
        ok(!inst.autoDegrade(), "and a governor turned off stays off");
        inst.setAutoDegrade(true);
        tp.pat = 0;
        tp.songIdx = 0;
        tp.nextPat = -1;
        tp.playRow = 0;
        tp.repLeft = 0;
    }

    {
        MemFiles f;
        pj.sounds[0].params[engines::prism::RELEASE] = 3000;
        tp.pat = 0;
        tp.songPlaying = 0;
        tp.playGen = tp.playGen + 1;
        tp.playing = 1;
        float dl[32], dr[32];
        for (int i = 0; i < 400; ++i) {
            inst.beginBlock();
            inst.render(dl, dr, 32);
        }
        tp.playing = 0;
        ok(run(EXPORT_WAV, f) == EXPORT_DONE, "a render after long notes");
        size_t at = 0;
        const std::vector<uint8_t>& b = f.kept[0].bytes;
        bool silentFirst = true;
        for (size_t i = 44; i < 44 + 40 * 4 && i + 1 < b.size(); i += 2) {
            int v = (int16_t)(b[i] | b[i + 1] << 8);
            silentFirst = silentFirst && v > -3000 && v < 3000;
            at += 1;
        }
        ok(silentFirst, "it starts on the song, not on what was ringing");
        pj.sounds[0].params[engines::prism::RELEASE] = 5;   // short again: what follows listens for the reverb alone
    }

    {
        MemFiles f, none;
        const int16_t time = pj.fx.delay[1];
        pj.fx.delay[0] = 0;
        pj.fx.delay[1] = 126;   // close to a second
        setSend(pj, 7, 0, 100);   // the kick's
        ok(run(EXPORT_WAV, f) == EXPORT_DONE, "with a long delay");
        setSend(pj, 7, 0, 0);
        ok(run(EXPORT_WAV, none) == EXPORT_DONE, "without");
        ok(f.kept[0].bytes.size() > none.kept[0].bytes.size() + 44100,
           "the echoes are in the file: " + std::to_string(f.kept[0].bytes.size()) + " against " +
               std::to_string(none.kept[0].bytes.size()));
        pj.fx.delay[1] = time;
    }

    {
        static int sent;
        sent = 0;
        static midi::SpscQueue<64> in;
        inst.setMidi(&in, [](const uint8_t*, int) {
            ++sent;
            return true;
        });
        for (int l = 0; l < kLanes; ++l) pj.sounds[l].midiCh = (uint8_t)(l + 1);
        MemFiles quiet;
        ok(run(EXPORT_WAV, quiet) == EXPORT_DONE, "with lanes on MIDI channels");
        ok(sent == 0, "a render plays nothing out of the MIDI socket: " + std::to_string(sent));
        audio::SongExport e(pj, tp, inst, *lib, scratch, quiet);
        ok(e.start(EXPORT_WAV, 0), "and while one runs");
        midi::Event ev;
        ev.type = midi::Type::NoteOn;
        ev.channel = 0;
        ev.data1 = 60;
        ev.data2 = 127;
        in.push(ev);
        ExportStatus st;
        e.step(st, 8);
        ok(inst.activeVoices(0) == 0, "a keyboard is not heard in it");
        e.cancel();
        while (e.step(st)) {}
        inst.setMidi(nullptr, nullptr);
        LaneMidi m[kLanes];
        defaultMidi(m);
        for (int l = 0; l < kLanes; ++l) {
            pj.sounds[l].midiCh = m[l].ch;
            pj.sounds[l].midiNote = m[l].note;
        }
    }

    MemFiles stems;
    ok(run(EXPORT_STEMS, stems) == EXPORT_DONE && stems.kept.size() == 3,
       "a WAV for each lane that plays: " + std::to_string(stems.kept.size()));
    ok(stems.kept[0].path.find(std::string("Song 1 lane 01 ") +
                               app::soundName(pj.sounds[0].engine, pj.sounds[0].preset, pj.sounds[0].role) + ".") !=
               std::string::npos &&
           stems.kept[1].path.find("Song 1 lane 08 ") != std::string::npos &&
           stems.kept[2].path.find("Song 1 lane 10 ") != std::string::npos,
       "named for the lane and what plays it: " + stems.kept[1].path);
    bool sound = true;
    for (const auto& f : stems.kept) sound = sound && wavPeak(f.bytes) > 0.01;
    ok(sound, "each holds sound");
    const size_t step = 44100 / 8;
    ok(wavStart(stems.kept[1].bytes) < 300,
       "the kick starts on step 1: " + std::to_string(wavStart(stems.kept[1].bytes)));
    ok(wavStart(stems.kept[2].bytes) + 300 > 4 * step && wavStart(stems.kept[2].bytes) < 4 * step + 300,
       "the hat alone, on step 5, in its place: " + std::to_string(wavStart(stems.kept[2].bytes)));
    ok(wavStart(stems.kept[0].bytes) + 300 > 2 * step && wavStart(stems.kept[0].bytes) < 2 * step + 600,
       "the bass on step 3, alone: " + std::to_string(wavStart(stems.kept[0].bytes)));

    // lane 1 is DUCK's source
    {
        const Project was = pj;
        for (int l = 0; l < kLanes; ++l)
            if (l != 7) pj.sounds[l].mute = l != 0;
        auto pad = laneEd(pj, 0, 0);
        for (int i = 0; i < 16; i += 4) {
            pad.st[i].ov = 1;
            laneEd(pj, 0, 7).st[i].ov = 1;
        }
        // under the master's limiter
        for (int l = 0; l < kLanes; ++l) pj.sounds[l].colour[engines::colour::LEVEL] = -120;
        const auto sumGap = [&](bool comp) {   // the sum of the stems less the mix with COMP off, in dB under that mix
            pj.fx.comp[0] = 0;
            MemFiles m, s;
            run(EXPORT_WAV, m);
            pj.fx.comp[0] = comp;
            pj.fx.comp[1] = 20;
            run(EXPORT_STEMS, s);
            if (m.kept.size() != 1 || s.kept.size() != 2) return 0.0;
            const auto at = [](const std::vector<uint8_t>& b, size_t i) {
                return i + 1 < b.size() ? (double)(int16_t)(b[i] | b[i + 1] << 8) : 0.0;
            };
            double d = 0, e = 0;
            for (size_t i = 44; i + 1 < m.kept[0].bytes.size(); i += 2) {
                const double x = at(m.kept[0].bytes, i), y = at(s.kept[0].bytes, i) + at(s.kept[1].bytes, i);
                d += (x - y) * (x - y);
                e += x * x;
            }
            return 10 * log10((d + 1) / (e + 1));
        };
        pj.sounds[7].colour[engines::colour::DUCK] = 0;
        MemFiles flat, pumped;
        run(EXPORT_WAV, flat);
        pj.sounds[7].colour[engines::colour::DUCK] = 1000;
        run(EXPORT_WAV, pumped);
        ok(flat.kept[0].bytes != pumped.kept[0].bytes, "the DUCK in this check is heard");
        pj.sounds[7].colour[engines::colour::DUCK] = 0;
        pj.sounds[7].movers[0] = moverOn(MSRC_VEL, MTGT_PUMP, 1000);
        MemFiles moved;
        run(EXPORT_WAV, moved);
        ok(flat.kept[0].bytes != moved.kept[0].bytes, "PUMP from a mover alone is heard");
        pj.sounds[7].movers[0] = Mover{};
        pj.sounds[7].colour[engines::colour::DUCK] = 1000;
        const double off = sumGap(false), on = sumGap(true);
        ok(off < -45, "the stems add up to the mix, DUCK and all: " + std::to_string(off) + " dB apart");
        ok(on < -45, "with COMP on, to the mix without it: " + std::to_string(on) + " dB apart");
        pj = was;
    }
    // the loop's end can fall anywhere in a block
    {
        const Project was = pj;
        for (int l = 0; l < kLanes; ++l) pj.sounds[l].mute = l != 7;
        for (int i = 1; i < 16; ++i) laneEd(pj, 0, 7).st[i].ov = 0;
        for (const int bpm : {100, 120, 123, 124, 137, 171}) {
            pj.bpm = bpm;
            size_t first = 0;
            for (int again = 0; again < 2; ++again) {
                MemFiles f;
                run(EXPORT_WAV, f);
                const std::vector<uint8_t>& x = f.kept[0].bytes;
                const size_t end = (size_t)(2 * 16 * 60.0 / bpm / 4 * 44100);
                int late = 0;
                for (size_t i = 44 + (end - 64) * 4; i + 1 < x.size(); i += 2)
                    late = std::max(late, abs((int16_t)(x[i] | x[i + 1] << 8)));
                ok(late < 300, "at " + std::to_string(bpm) + " no kick comes round again: " + std::to_string(late));
                if (again)
                    ok(x.size() == first, "at " + std::to_string(bpm) + " the second file is as long as the first");
                first = x.size();
            }
        }
        pj = was;
    }

    MemFiles a, b;
    run(EXPORT_STEMS, a);
    run(EXPORT_STEMS, b);
    const auto energyAt = [&](const std::vector<uint8_t>& f, size_t frame) {
        double e = 0;
        for (size_t i = 44 + frame * 4; i + 1 < f.size() && i < 44 + (frame + 4000) * 4; i += 2)
            e += fabs((double)(int16_t)(f[i] | f[i + 1] << 8));
        return e;
    };
    bool same = true;
    for (int bar = 0; bar < 2; ++bar) {
        const size_t at = 16 * step * bar + 12 * step;
        same = same && (energyAt(a.kept[2].bytes, at) > 1000) == (energyAt(b.kept[2].bytes, at) > 1000);
    }
    ok(same, "a step's PROB falls the same in every render");

    MemFiles mf;
    ok(run(EXPORT_MIDI, mf) == EXPORT_DONE && mf.kept.size() == 1 &&
           mf.kept[0].path == "Export/NEW PROJECT/Song 1.mid" && !memcmp(mf.kept[0].bytes.data(), "MThd", 4),
       "a MIDI file through the same road");

    {
        laneEd(pj, 0, 9).mute = 1;
        MemFiles m;
        ok(run(EXPORT_STEMS, m) == EXPORT_DONE && m.kept.size() == 2,
           "a muted lane has no stem: " + std::to_string(m.kept.size()));
        laneEd(pj, 0, 9).mute = 0;
    }
    for (const int kind : {EXPORT_WAV, EXPORT_STEMS, EXPORT_MIDI}) {
        MemFiles f;
        audio::SongExport e(pj, tp, inst, *lib, scratch, f);
        ok(!e.start(kind, 4) && e.why() == app::Toast::NothingPlaysHere && f.kept.empty(),
           "nothing to play makes no file, and says so");
    }
    {
        struct NoRewrite : MemFiles {
            bool rewrite(uint32_t, const void*, size_t) override { return false; }
        } f;
        ok(run(EXPORT_WAV, f) == EXPORT_FAILED && f.kept.empty() && f.removed == 1, "a refused header leaves no file");
    }

    MemFiles st;
    ok(run(EXPORT_WAV, st, 3) == EXPORT_STOPPED && st.kept.empty() && st.removed == 1,
       "STOP takes the unfinished file away");
    ok(!tp.playing, "and leaves everything as it was");
    {
        MemFiles f;
        setSend(pj, 7, 1, 120);
        run(EXPORT_WAV, f, 3);
        float tl[32], tr[32], left = 0;
        for (int i = 0; i < 40; ++i) {   // after the synth's own 5 ms release: the reverb is what is listened for
            inst.beginBlock();
            inst.render(tl, tr, 32);
            for (int k = 0; i >= 10 && k < 32; ++k) left = fabsf(tl[k]) > left ? fabsf(tl[k]) : left;
        }
        ok(left < 0.001f, "the reverb of a render given up is gone: " + std::to_string(left));
        setSend(pj, 7, 1, 0);
    }
    MemFiles st2;
    ok(run(EXPORT_STEMS, st2, 60) == EXPORT_STOPPED && st2.removed == 1,
       "STOP among the stems takes away the one it was on");
    MemFiles full;
    full.refuseAfter = 200000;
    ok(run(EXPORT_WAV, full) == EXPORT_FAILED && full.kept.empty() && full.removed == 1,
       "a card that fills up fails, and leaves no half a file");
    ok(!tp.playing, "as it was after that too");
    MemFiles no;
    no.refuseOpen = true;
    ok(run(EXPORT_WAV, no) == -1 && !tp.playing, "a file that cannot be made stops it at once, and changes nothing");
    {
        audio::SongExport e(pj, tp, inst, *lib, scratch, no);
        ok(!e.start(EXPORT_WAV, kGrounds), "no such Ground does not start");
    }

    tp.pat = 0;
    tp.playGen = tp.playGen + 1;
    tp.playing = 1;
    tp.songPlaying = 0;
    float l[32], r[32], most = 0;
    for (int i = 0; i < 2000; ++i) {
        inst.beginBlock();
        inst.render(l, r, 32);
        for (int k = 0; k < 32; ++k) most = fabsf(l[k]) > most ? fabsf(l[k]) : most;
    }
    ok(most > 0.02f, "and the instrument plays every lane again");
    tp.playing = 0;
}

static std::vector<float> oneNote(const std::function<void(Project&)>& set, SampleLib* lib, int lane = 0,
                                  int notes = 1) {
    Project* pj = new Project;
    Transport* tp = new Transport;
    audio::Instrument* inst = new audio::Instrument;
    makeNewProject(*pj);
    pj->bpm = 120;
    pj->swing = 0;
    laneEd(*pj, 0, lane).st[0].ov = 1;
    if (notes > 1) laneEd(*pj, 0, lane).st[8].ov = 1;
    laneEd(*pj, 0, lane).st[0].gate = 127;
    set(*pj);
    inst->init(44100.0, *pj, *tp, *lib);
    tp->playGen = 1;
    tp->playing = 1;
    std::vector<float> out;
    float l[32], r[32];
    for (int i = 0; i < 2600; ++i) {
        inst->beginBlock();
        inst->render(l, r, 32);
        out.insert(out.end(), l, l + 32);
    }
    return out;
}
static double difference(const std::vector<float>& a, const std::vector<float>& b) {
    double d = 0;
    for (size_t i = 0; i < a.size(); ++i) d += (a[i] - b[i]) * (a[i] - b[i]);
    return sqrt(d / (double)a.size());
}
static double rmsOf(const std::vector<float>& a) {
    double d = 0;
    for (const float x : a) d += x * x;
    return sqrt(d / (double)a.size());
}

static void testLiveControls(SampleLib* lib) {
    const auto synth = [](Project& p) {
        int16_t* v = p.sounds[0].params;
        v[engines::prism::DECAY] = 2000;
        v[engines::prism::SUSTAIN] = 1000;
        v[engines::prism::CUTOFF] = 500;
        laneEd(p, 0, 0).root = 69;
    };
    const std::vector<float> base = oneNote(synth, lib);
    ok(rmsOf(base) > 0.002, "a synth note sounds");
    const auto changes = [&](const char* name, std::function<void(Project&)> extra, const std::vector<float>& from,
                             const std::function<void(Project&)>& setup, int lane = 0) {
        const std::vector<float> a = oneNote(
            [&](Project& p) {
                setup(p);
                extra(p);
            },
            lib, lane);
        ok(difference(a, from) > 0.0003,
           std::string(name) + " changes the sound: " + std::to_string(difference(a, from)));
    };
    ok(difference(oneNote(synth, lib), base) == 0.0, "and the same project sounds the same");

    const auto drum = [](Project& p) {
        auto l = laneEd(p, 0, 7);
        l.smpParam(PG_SMP, 0) = 10;   // Bass Stab, the longest with a pitch
        l.smpParam(PG_SFLT, 1) = 90;
    };
    const std::vector<float> dry = oneNote(drum, lib, 7);
    ok(rmsOf(dry) > 0.002, "a sampler lane sounds");
    for (const uint8_t to : {(uint8_t)0, (uint8_t)MTGT_PITCH}) {   // told in 10 ms windows
        const auto held = [&](bool second, int depth) {
            return oneNote(
                [&](Project& p) {
                    drum(p);
                    auto l = laneEd(p, 0, 7);
                    // a loop held for the whole run, so the first still rings under the second
                    l.smpParam(PG_SMP, 3) = 2;
                    l.smpParam(PG_SMP, 1) = 20;
                    l.smpParam(PG_SMP, 2) = 60;
                    p.sounds[7].voices = 2;
                    l.st[0].gate = l.st[8].gate = gateOf(24 * kGatePerStep);
                    l.st[8].vel = 1;   // all but silent: what is told is the first
                    if (!second) setStepOn(stepAt(p.grounds[0], 7, 8), false);
                    l.smpParam(PG_SFLT, 1) = 70;
                    Mover m = moverOn(moverWave(audio::Wave::Sine), to, depth);
                    m.start = (uint8_t)audio::WaveStart::EachNote;
                    m.rate = -256;
                    p.sounds[7].movers[0] = m;
                },
                lib, 7, 2);
        };
        const std::vector<float> alone = held(false, 280), under = held(true, 280);
        ok(difference(alone, held(false, 0)) > 0.0003, "the mover moves it");
        double worst = 0;
        for (size_t at = 44100; at + 441 < alone.size(); at += 441) {
            const std::vector<float> a(alone.begin() + (long)at, alone.begin() + (long)at + 441),
                b(under.begin() + (long)at, under.begin() + (long)at + 441);
            if (rmsOf(a) > 0.001) worst = std::max(worst, fabs(20 * log10(rmsOf(b) / rmsOf(a))));
        }
        printf("  a sampler lane's mover under overlapping hits, target %d: the worst 10 ms is %.2f dB away\n", to,
               worst);
        ok(worst < 1.0, "a hit that still rings keeps its own mover");
    }
    changes("MOD ENV AMT+", [](Project& p) { laneEd(p, 0, 7).smpParam(PG_MOD, 5) = 127; }, dry, drum, 7);
    changes("sampler GRIT DRIFT", [](Project& p) { laneEd(p, 0, 7).smpParam(PG_GRIT, 3) = 127; }, dry, drum, 7);
    {
        const auto window = [](const std::vector<float>& a, size_t from) {
            return std::vector<float>(a.begin() + (long)from, a.begin() + (long)from + 6000);
        };
        const auto loudest = [](const std::vector<float>& a) {
            size_t at = 0;
            for (size_t i = 0; i < a.size(); ++i)
                if (fabsf(a[i]) > fabsf(a[at])) at = i;
            return at;
        };
        const size_t second = 44100;   // step 8 at 120 bpm
        const std::vector<float> still = oneNote(drum, lib, 7, 2);
        // not 0: the first hit's tail and the sends are still under the second
        const double same = difference(window(still, 0), window(still, second));
        printf("  sampler DRIFT: two hits differ by %.6f at 0\n", same);
        const auto drifting = [&](Project& p) {
            drum(p);
            laneEd(p, 0, 7).smpParam(PG_GRIT, 3) = 127;
        };
        const std::vector<float> moved = oneNote(drifting, lib, 7, 2), again = oneNote(drifting, lib, 7, 2);
        const std::vector<float> a = window(moved, 0), b = window(moved, second);
        printf("  sampler DRIFT: and by %.6f at full\n", difference(a, b));
        ok(difference(a, b) > 0.001 && difference(a, b) > 8 * same,
           "at DRIFT 0 two hits of a step are one sound; with DRIFT up each is its own");
        ok(difference(moved, again) == 0.0, "and the same run plays the same hits again");
        const double ra = rmsOf(a), rb = rmsOf(b), was = rmsOf(window(still, 0));
        ok(ra > was * 0.7 && ra < was * 1.4 && rb > was * 0.7 && rb < was * 1.4,
           "a drifted hit stays within 3 dB of the plain one");
        ok(loudest(a) < 200 || loudest(a) + 80 > loudest(window(still, 0)),
           "its start moves by 1.5 ms at most: the attack is still there");
    }
    changes("sampler GRIT WOW", [](Project& p) { laneEd(p, 0, 7).smpParam(PG_GRIT, 5) = 127; }, dry, drum, 7);
    changes("sampler GRIT CLIP", [](Project& p) { laneEd(p, 0, 7).smpParam(PG_GRIT, 6) = 127; }, dry, drum, 7);
    changes(
        "sampler GRIT COMPAND",
        [](Project& p) {
            auto l = laneEd(p, 0, 7);
            l.smpParam(PG_GRIT, 0) = 6;
            l.smpParam(PG_GRIT, 1) = 127;
        },
        oneNote(
            [&](Project& p) {
                drum(p);
                laneEd(p, 0, 7).smpParam(PG_GRIT, 0) = 6;
            },
            lib, 7),
        drum, 7);
    const auto looped = [&](Project& p) {
        drum(p);
        auto l = laneEd(p, 0, 7);
        l.smpParam(PG_SMP, 3) = 2;
        l.smpParam(PG_SMP, 1) = 20;
        l.smpParam(PG_SMP, 2) = 60;
    };
    changes(
        "sampler GRIT LOOP ERR", [](Project& p) { laneEd(p, 0, 7).smpParam(PG_GRIT, 4) = 127; },
        oneNote(looped, lib, 7), looped, 7);
    const auto backLoop = [&](Project& p) {
        looped(p);
        laneEd(p, 0, 7).smpParam(PG_SMP, 6) = 1;
    };
    changes(
        "sampler GRIT LOOP ERR in reverse", [](Project& p) { laneEd(p, 0, 7).smpParam(PG_GRIT, 4) = 127; },
        oneNote(backLoop, lib, 7), backLoop, 7);
    ok(difference(oneNote(
                      [&](Project& p) {
                          looped(p);
                          auto l = laneEd(p, 0, 7);
                          l.smpParam(PG_GRIT, 4) = 127;
                          l.smpParam(PG_GRIT, 3) = 127;
                          l.smpParam(PG_GRIT, 5) = 127;
                          l.smpParam(PG_GRIT, 7) = 0;
                      },
                      lib, 7),
                  oneNote(looped, lib, 7)) == 0.0,
       "with GRIT's MIX at 0 a sample is dry");

    {   // as FxSection binds them
        static Project apj;
        static Transport atp;
        static audio::Instrument ainst;
        makeDefaultProject(apj);
        for (int p = 0; p <= cap::kAmpSlots; ++p) apj.fx.amp[p][0] = 2;
        ainst.init(44100.0, apj, atp, *lib);
        atp.playing = true;
        float l[32], r[32];
        int wrong = 0;
        const auto blocks = [&](int n) {
            for (int i = 0; i < n; ++i) {
                ainst.beginBlock();
                for (int p = 0; p < kSounds; ++p)
                    wrong += (partDesc(apj, p).amp != 0) != (ainst.effects().ampSlot(p) >= 0);
                ainst.render(l, r, 32);
            }
        };
        blocks(100);
        const fx::FxSection& fx = ainst.effects();
        ok(fx.ampSlot(0) >= 0 && fx.ampSlot(1) >= 0 && fx.ampSlot(cap::kAmpSlots) < 0,
           "the lowest parts with an amp hold the slots");
        apj.fx.amp[0][0] = 0;   // part 0's amp off: once it has faded, the waiting part takes its slot
        blocks(400);
        ok(fx.ampSlot(0) < 0 && fx.ampSlot(cap::kAmpSlots) >= 0, "the waiting part takes the freed slot");
        // back on: it waits, it does not take a slot from a part playing through one
        apj.fx.amp[0][0] = 2;
        blocks(400);
        ok(fx.ampSlot(0) < 0 && fx.ampSlot(1) >= 0 && fx.ampSlot(cap::kAmpSlots) >= 0,
           "an amp turned back on waits for a slot");
        ok(wrong == 0,
           "at every block the amps costed are the amps holding a slot: " + std::to_string(wrong) + " wrong");
    }

    // the clock
    static midi::SpscQueue<64> in;
    static std::vector<uint8_t> sent;
    static Project pj;
    static Transport tp;
    static audio::Instrument inst;
    makeNewProject(pj);
    pj.bpm = 90;   // so that following it shows
    laneEd(pj, 0, 7).st[0].ov = 1;
    inst.init(44100.0, pj, tp, *lib);
    inst.setClockInput(true);
    inst.setMidi(&in, [](const uint8_t* b, int n) {
        sent.insert(sent.end(), b, b + n);
        return true;
    });
    float l[32], r[32];
    const auto blocks = [&](int n) {
        for (int i = 0; i < n; ++i) {
            inst.beginBlock();
            inst.render(l, r, 32);
        }
    };
    const auto real = [&](midi::Type t) {
        midi::Event e;
        e.type = t;
        in.push(e);
    };
    leader(tp, 1);
    blocks(2);
    ok(tp.mayBeLed && !tp.clockExt && !tp.playing, "CLOCK IN followed: nothing has started");
    real(midi::Type::Start);
    blocks(100);
    ok(tp.playing && tp.gstep == -1, "START plays, and it waits for the clock");
    real(midi::Type::Clock);
    blocks(2);
    ok(tp.gstep == 0, "the first tick is the first step");
    for (int i = 0; i < 5; ++i) {
        real(midi::Type::Clock);
        blocks(29);
    }
    ok(tp.gstep == 0, "five more are not a step");
    real(midi::Type::Clock);
    blocks(2);
    ok(tp.gstep == 1, "the sixth is the next");
    for (int i = 0; i < 48; ++i) {
        real(midi::Type::Clock);
        blocks(29);
    }
    ok(tp.gstep == 9, "a step for every six: " + std::to_string((int)tp.gstep));
    ok(tp.extBpm >= 117 && tp.extBpm <= 121, "the tempo heard follows the clock: " + std::to_string((int)tp.extBpm));
    ok(pj.bpm == 90, "and the song keeps its own: " + std::to_string((int)pj.bpm));
    for (const uint8_t b : sent)
        if (b >= 0xF0) ok(b == 0xFA || b == 0xF8, "following, it passes on what comes in");
    {
        int f8 = 0;
        for (const uint8_t b : sent) f8 += b == 0xF8;
        ok(f8 == 55, "each tick once, and none of its own: " + std::to_string(f8));
    }
    real(midi::Type::Stop);
    blocks(2);
    ok(!tp.playing, "STOP stops");
    const int stoppedAt = tp.gstep;
    // a master that goes on ticking while it is stopped
    for (int i = 0; i < 4; ++i) {
        real(midi::Type::Clock);
        blocks(29);
    }
    real(midi::Type::Continue);
    blocks(2);
    ok(tp.playing, "CONTINUE goes on");
    for (int i = 0; i < 2; ++i) {
        real(midi::Type::Clock);
        blocks(2);
    }
    ok((int)tp.gstep == stoppedAt, "from where it stopped: ticks while stopped do not count");
    for (int i = 0; i < 4; ++i) {
        real(midi::Type::Clock);
        blocks(29);
    }
    ok((int)tp.gstep == stoppedAt + 1, "the next step falls on its own tick: " + std::to_string((int)tp.gstep));
    real(midi::Type::Stop);
    blocks(4);
    pj.bpm = 120;
    real(midi::Type::Start);
    blocks(2);
    ok(tp.gstep == -1 && tp.pstep == 0, "START starts from the top, wherever it stopped");
    real(midi::Type::Clock);
    blocks(2);
    ok(tp.gstep == 0, "and the first tick after it is step 1 again");
    real(midi::Type::Stop);
    blocks(4);
    {
        const int was = tp.extBpm;
        real(midi::Type::Start);
        blocks(2);
        for (int i = 0; i < 20; ++i) {
            real(midi::Type::Clock);
            blocks(29);
        }
        blocks(30000);
        for (int i = 0; i < 30; ++i) {
            real(midi::Type::Clock);
            blocks(29);
        }
        ok(abs((int)tp.extBpm - was) <= 2, "a gap in the ticks leaves the tempo: " + std::to_string((int)tp.extBpm));
        real(midi::Type::Stop);
        blocks(2);
        tp.nextPat = 2;
        real(midi::Type::Start);
        blocks(2);
        ok(tp.nextPat == -1, "a START from outside drops a queued Ground (songs went with the SONG key)");
        real(midi::Type::Stop);
        blocks(2);
    }
    // CLOCK inside
    leader(tp, 0);
    pj.bpm = 120;
    sent.clear();
    real(midi::Type::Start);
    real(midi::Type::Clock);
    blocks(4);
    ok(!tp.playing && tp.clockExt == 0, "CLOCK IN ignored: nothing from outside moves it");
    ok(tp.extBpm == 0, "and the clock that was followed is forgotten");
    {
        std::vector<uint8_t> keep = sent;
        sent.clear();
        pj.bpm = 60;
        tp.playGen = tp.playGen + 1;
        tp.gstep = -1;
        tp.pstep = 0;
        tp.playing = 1;
        blocks(1378);
        pj.bpm = 240;
        blocks(2756);
        const int steps = tp.gstep + 1;
        int f8 = 0;
        for (const uint8_t b : sent) f8 += b == 0xF8;
        tp.playing = 0;
        tp.gstep = -1;
        tp.pstep = 0;   // as STOP leaves them
        blocks(2);
        ok(abs(f8 - steps * 6) <= 6,
           "60 to 240 BPM: six ticks a step all the same: " + std::to_string(f8) + " for " + std::to_string(steps));
        sent = keep;
        pj.bpm = 120;
    }
    tp.playGen = tp.playGen + 1;
    tp.playing = 1;
    blocks(1378);   // a second
    tp.playing = 0;
    blocks(2);
    int ticks = 0;
    for (const uint8_t b : sent) ticks += b == 0xF8;
    ok(!sent.empty() && sent.front() == 0xFA && sent.back() == 0xFC, "START and STOP go out");
    ok(ticks >= 47 && ticks <= 49, "and 24 ticks to a beat: " + std::to_string(ticks));
    // the SYNC sockets
    static bool syncLevel;
    static int risen;
    static bool outWas;
    syncLevel = false;
    risen = 0;
    outWas = false;
    inst.setSyncPins([] { return syncLevel; },
                     [](bool pulse) {
                         risen += pulse && !outWas;
                         outWas = pulse;
                     });
    tp.playGen = tp.playGen + 1;
    tp.gstep = -1;
    tp.pstep = 0;
    tp.playing = 1;
    blocks(1378);
    tp.playing = 0;
    blocks(2);
    ok(!outWas && risen >= 3 && risen <= 5,
       "SYNC OUT: two pulses to a beat, and low after STOP: " + std::to_string(risen));
    leader(tp, 2);
    tp.gstep = -1;
    tp.pstep = 0;
    tp.playGen = tp.playGen + 1;
    tp.playing = 1;
    blocks(2);
    // about a pulse each 345 blocks
    for (int i = 0; i < 5; ++i) {
        syncLevel = true;
        blocks(4);
        syncLevel = false;
        blocks(340);
    }
    ok(tp.gstep == 9,
       "PULSES IN: a pulse is two steps, the first one's half made up at the second: " + std::to_string((int)tp.gstep));
    {
        const int was = tp.gstep;
        syncLevel = true;
        blocks(4);
        syncLevel = false;
        blocks(1);
        syncLevel = true;
        blocks(1);
        syncLevel = false;
        blocks(340);
        ok((int)tp.gstep == was + 2, "a bounce adds nothing: " + std::to_string((int)tp.gstep - was));
    }
    ok(pj.bpm >= 110 && pj.bpm <= 125, "and the tempo follows it: " + std::to_string((int)pj.bpm));
    tp.playing = 0;
    blocks(2);
    inst.setSyncPins(nullptr, nullptr);
    leader(tp, 0);
    pj.bpm = 120;
    leader(tp, 1);
    inst.setRendering(true);
    blocks(2);
    ok(tp.clockExt == 0, "a render keeps its own time");
    {
        const int was = tp.extBpm;
        real(midi::Type::Start);
        real(midi::Type::Clock);
        blocks(4);
        ok(!tp.playing && (int)tp.extBpm == was, "and hears no clock");
    }
    inst.setRendering(false);
    inst.setClockInput(false);
    blocks(2);
    ok(tp.clockExt == 0, "with nothing that could send a clock, CLOCK stays inside: PLAY must not wait for nothing");
    inst.setClockInput(true);
    leader(tp, 0);
    blocks(2);

    // the pedal
    const auto noteEvent = [&](midi::Type t, int ch, int note, int vel) {
        midi::Event e;
        e.type = t;
        e.channel = (uint8_t)ch;
        e.data1 = (uint8_t)note;
        e.data2 = (uint8_t)vel;
        in.push(e);
    };
    for (Sound& m : pj.sounds) m.midiCh = 0;
    pj.sounds[0].params[engines::prism::SUSTAIN] = 1000;
    pj.sounds[0].params[engines::prism::RELEASE] = 150;
    inst.setLivePart(0);
    noteEvent(midi::Type::ControlChange, 0, 64, 127);
    noteEvent(midi::Type::NoteOn, 0, 60, 100);
    blocks(100);
    ok(inst.activeVoices(0) >= 1, "a key plays");
    noteEvent(midi::Type::NoteOff, 0, 60, 0);
    blocks(1000);
    ok(inst.activeVoices(0) >= 1, "the pedal holds it after the key is up");
    noteEvent(midi::Type::ControlChange, 0, 64, 0);
    blocks(3000);
    ok(inst.activeVoices(0) == 0, "and letting it up lets it go");
    noteEvent(midi::Type::NoteOn, 0, 62, 100);
    blocks(100);
    noteEvent(midi::Type::NoteOff, 0, 62, 0);
    blocks(3000);
    ok(inst.activeVoices(0) == 0, "with no pedal a note ends with its key");
    noteEvent(midi::Type::ControlChange, 15, 64, 127);
    noteEvent(midi::Type::NoteOn, 15, 60, 100);
    blocks(100);
    noteEvent(midi::Type::NoteOff, 15, 60, 0);
    blocks(500);
    ok(inst.activeVoices(0) >= 1, "channel 16 has its pedal too");
    noteEvent(midi::Type::ControlChange, 15, 121, 0);
    blocks(3000);
    ok(inst.activeVoices(0) == 0, "reset all controllers lets a held note go");
    noteEvent(midi::Type::ControlChange, 3, 64, 127);
    noteEvent(midi::Type::NoteOn, 0, 60, 100);
    blocks(100);
    noteEvent(midi::Type::NoteOff, 0, 60, 0);
    blocks(3000);
    ok(inst.activeVoices(0) == 0, "a pedal holds its own channel and no other");
    noteEvent(midi::Type::NoteOn, 3, 62, 100);
    blocks(100);
    noteEvent(midi::Type::NoteOff, 3, 62, 0);
    blocks(500);
    ok(inst.activeVoices(0) >= 1, "and it does hold that one");
    noteEvent(midi::Type::ControlChange, 3, 120, 0);
    blocks(3000);
    ok(inst.activeVoices(0) == 0, "all sound off lets it go");
    noteEvent(midi::Type::NoteOn, 3, 64, 100);
    blocks(100);
    noteEvent(midi::Type::NoteOff, 3, 64, 0);
    blocks(3000);
    ok(inst.activeVoices(0) == 0, "and takes the pedal with it");
    noteEvent(midi::Type::ControlChange, 0, 64, 127);
    for (int n = 0; n < 40; ++n) {
        noteEvent(midi::Type::NoteOn, 0, 40 + n, 100);
        blocks(4);
        noteEvent(midi::Type::NoteOff, 0, 40 + n, 0);
        blocks(4);
    }
    noteEvent(midi::Type::NoteOn, 0, 90, 100);
    blocks(50);
    noteEvent(midi::Type::NoteOff, 0, 90, 0);
    noteEvent(midi::Type::ControlChange, 0, 64, 0);
    blocks(3000);
    ok(inst.activeVoices(0) == 0, "forty notes under a pedal: keys still play, and all of it ends");
    inst.setMidi(nullptr, nullptr);
}

static void testColourLocks(SampleLib* lib) {
    namespace col = engines::colour;
    auto rig = [&](InstRig& r, int param, int value) {
        auto a = laneEd(*r.pj, 0, 0);
        a.mute = 0;
        a.eu = 0;
        a.n = 16;
        for (auto st : a.st) {
            st.ov = 0;
            st.gate = 24;
            st.nLocks = 0;
        }
        a.st[0].ov = 1;
        a.st[8].ov = 1;
        if (param >= 0) a.st[0].setLock((uint8_t)(kRtColourLock + param), (int16_t)value);
        r.tp.playing = 1;
        r.tp.playGen = 1;
        r.run(1650);   // 1.2 s: step 0 and, at 1.02 s (118 BPM), step 8
    };
    auto energy = [&](const std::vector<float>& x, double t0, double t1) {
        double s = 0;
        for (size_t i = (size_t)(t0 * 44100); i < (size_t)(t1 * 44100) && i < x.size(); ++i) s += (double)x[i] * x[i];
        return s;
    };
    InstRig plain(lib);
    rig(plain, -1, 0);
    const double l0 = energy(plain.L, 0.0, 0.12), r0 = energy(plain.R, 0.0, 0.12), l8 = energy(plain.L, 1.02, 1.14),
                 r8 = energy(plain.R, 1.02, 1.14);
    ok(l0 > 1e-4 && r0 > 1e-4 && l8 > 1e-4,
       "the plain lane sounds on both steps: " + std::to_string(l0) + " " + std::to_string(l8));
    struct Case {
        int param, value;
        const char* name;
    };
    const Case cases[] = {{col::FILTER, -700, "FILTER"}, {col::DRIVE, 1000, "DRIVE"}, {col::LEVEL, -600, "LEVEL"},
                          {col::PAN, -1000, "PAN"},      {col::BITS, 1000, "BITS"},   {col::RATE, 1000, "RATE"}};
    for (const Case& c : cases) {
        InstRig lock(lib);
        rig(lock, c.param, c.value);
        double diff = 0, after = 0;
        for (size_t i = 0; i < (size_t)(0.12 * 44100); ++i)
            diff += (double)(lock.L[i] - plain.L[i]) * (lock.L[i] - plain.L[i]) +
                (double)(lock.R[i] - plain.R[i]) * (lock.R[i] - plain.R[i]);
        for (size_t i = (size_t)(1.02 * 44100); i < (size_t)(1.14 * 44100); ++i)
            after += (double)(lock.L[i] - plain.L[i]) * (lock.L[i] - plain.L[i]) +
                (double)(lock.R[i] - plain.R[i]) * (lock.R[i] - plain.R[i]);
        ok(diff > 0.01 * (l0 + r0),
           std::string("a step's ") + c.name + " lock is heard on its step: " + std::to_string(diff / (l0 + r0)));
        ok(after < 1e-6 * (l8 + r8),
           std::string("and has let go by the lane's next hit (") + c.name + "): " + std::to_string(after / (l8 + r8)));
        if (c.param == col::PAN)
            ok(energy(lock.R, 0.0, 0.12) < 1e-6 * r0 && energy(lock.L, 0.0, 0.12) > 0.5 * l0,
               "PAN hard left: nothing on the right for that step");
        if (c.param == col::LEVEL) ok(energy(lock.L, 0.0, 0.12) < 1e-6 * l0, "LEVEL at its floor: the step is silent");
    }
}

// A step's effects lock reaches the sound, the reverb send of one step; and it lets go.
static void testFxLocks(SampleLib* lib) {
    auto rig = [&](InstRig& r, bool lockSend) {
        auto a = laneEd(*r.pj, 0, 0);
        a.mute = 0;
        a.eu = 0;
        a.n = 16;
        for (auto st : a.st) {
            st.ov = 0;
            st.gate = 24;
            st.nLocks = 0;
        }
        a.st[0].ov = 1;
        a.st[8].ov = 1;
        partEd(*r.pj, 0).voices = 2;
        if (lockSend) a.st[0].setLock(lockKey(PG_FXSEND, 1), 127);   // 0 in the part
        setSend(*r.pj, 0, 1, 0);
        r.tp.playing = 1;
        r.tp.playGen = 1;
    };
    auto energy = [&](const std::vector<float>& x, double t0, double t1) {
        double s = 0;
        for (size_t i = (size_t)(t0 * 44100); i < (size_t)(t1 * 44100) && i < x.size(); ++i) s += (double)x[i] * x[i];
        return s;
    };
    {
        InstRig lock(lib), plain(lib);
        rig(lock, true);
        rig(plain, false);
        ok(lock.inst->effects().asleep(fx::FxSection::REVERB) && plain.inst->effects().asleep(fx::FxSection::REVERB),
           "the reverb sleeps with no send");
        lock.run(40);
        plain.run(40);   // 0.03 s into step 1
        ok(!lock.inst->effects().asleep(fx::FxSection::REVERB), "the locked step wakes the reverb");
        ok(plain.inst->effects().asleep(fx::FxSection::REVERB), "without the lock it stays asleep");
        lock.run(800);
        plain.run(800);   // to ~0.6 s: well past the step (0.127 s), before the pattern comes round
        double diff = 0;
        for (size_t i = (size_t)(0.2 * 44100); i < (size_t)(0.5 * 44100) && i < lock.L.size(); ++i)
            diff += (double)(lock.L[i] - plain.L[i]) * (lock.L[i] - plain.L[i]);
        ok(diff > 1e-6, "the reverb tail of the locked step is heard after the step: " + std::to_string(diff));
        const double dry = energy(plain.L, 0.0, 0.1), wet = energy(lock.L, 0.0, 0.1);
        ok(wet > 0 && dry > 0 && fabs(wet - dry) < 0.5 * dry + 1e-9 + 5 * diff, "the note itself is the same");
        lock.tp.playing = 0;
        plain.tp.playing = 0;
        lock.run(8000);   // 5.8 s (the PLATE tail: longer than the HALL's)
        ok(lock.inst->effects().asleep(fx::FxSection::REVERB),
           "the send let go: the reverb is asleep again once its tail is out");
    }
    for (int order = 0; order < 2; ++order) {   // each is its own sound: the 127 wakes it either way
        InstRig r(lib);
        auto l0 = laneEd(*r.pj, 0, 0);
        auto l1 = laneEd(*r.pj, 0, 1);
        rig(r, false);
        l1.part = 0;
        l1.mute = 0;
        l1.eu = 0;
        l1.n = 16;
        for (auto st : l1.st) {
            st.ov = 0;
            st.gate = 24;
            st.nLocks = 0;
        }
        l1.st[0].ov = 1;
        l0.st[0].setLock(lockKey(PG_FXSEND, 1), order == 0 ? 127 : 0);
        l1.st[0].setLock(lockKey(PG_FXSEND, 1), order == 0 ? 0 : 127);
        r.run(40);
        ok(!r.inst->effects().asleep(fx::FxSection::REVERB),
           order == 0 ? "the lower lane's 127 wakes the reverb" : "the higher lane's 127 wakes the reverb");
    }
    {
        InstRig r(lib);
        app::Lock lk[1] = {{lockKey(PG_FXSEND, 1), 0, 127}};
        r.inst->fxSet(0, 0, lk, 1, 5, 0);
        r.inst->fxRelease(0, 4, 0);   // another set's release
        r.run(40);
        ok(r.inst->effects().sendLevel(0, fx::FxSection::REVERB) > 0.5f,
           "a release with another token does not let go");
        r.inst->fxRelease(1, 5, 0);   // another lane
        r.run(10);
        ok(r.inst->effects().sendLevel(0, fx::FxSection::REVERB) > 0.5f, "nor does one for another lane");
        r.inst->fxRelease(0, 5, 0);
        r.inst->fxSet(99, 0, lk, 1, 6, 0);   // no such lane
        r.inst->fxSet(0, 9, lk, 1, 7, 0);   // no such part
        r.run(5000);
        ok(r.inst->effects().sendLevel(0, fx::FxSection::REVERB) == 0.0f,
           "the right token lets go; junk lanes and parts are ignored");
    }
    {
        InstRig r(lib);
        rig(r, true);
        r.run(60);
        ok(!r.inst->effects().asleep(fx::FxSection::REVERB), "locked");
        r.tp.playing = 0;
        r.run(3);
        r.run(400);
        r.run(8000);   // 5.8 s: the PLATE tail
        ok(r.inst->effects().asleep(fx::FxSection::REVERB), "STOP lets go: nothing keeps the send up");
    }
}

static void testMonoPhrase(SampleLib* lib) {
    struct N {
        double t, d;
        int note;
    };
    const N phrase[9] = {{0.00, 0.35, 36}, {0.45, 0.12, 36}, {0.60, 0.12, 36}, {0.90, 0.25, 43}, {1.25, 0.25, 41},
                         {1.60, 0.12, 36}, {1.80, 0.35, 39}, {2.30, 0.30, 34}, {2.70, 1.00, 36}};
    for (int voices : {1, 2, 3}) {
        for (int preset : {-1}) {
            InstRig r(lib);
            midi::SpscQueue<64> q;
            auto part = partEd(*r.pj, 0);
            part.voices = (uint8_t)voices;
            r.run(1);
            r.inst->setMidi(&q, nullptr);
            auto send = [&](midi::Type t, int note, int vel) {
                midi::Event e;
                e.type = t;
                e.channel = 0;
                e.data1 = (uint8_t)note;
                e.data2 = (uint8_t)vel;
                q.push(e);
            };
            const int blocks = (int)(4.0 * 44100 / 32);
            int onAt[9], offAt[9];
            for (int k = 0; k < 9; ++k) {
                onAt[k] = (int)(phrase[k].t * 44100 / 32);
                offAt[k] = (int)((phrase[k].t + phrase[k].d) * 44100 / 32);
            }
            const size_t base = r.L.size();
            for (int b = 0; b < blocks; ++b) {
                for (int k = 0; k < 9; ++k) {
                    if (offAt[k] == b) send(midi::Type::NoteOff, phrase[k].note, 0);
                    if (onAt[k] == b) send(midi::Type::NoteOn, phrase[k].note, 100);
                }
                r.run(1);
            }
            int missed = 0;
            std::string which;
            for (int k = 0; k < 9; ++k) {
                const size_t a = base + (size_t)onAt[k] * 32, e = a + (size_t)(0.04 * 44100);
                double en = 0;
                for (size_t i = a; i < e && i < r.L.size(); ++i) en += (double)r.L[i] * r.L[i];
                if (en < 1e-7) {
                    ++missed;
                    which += " " + std::to_string(k);
                }
            }
            ok(missed == 0,
               "voices " + std::to_string(voices) + ", " + (preset < 0 ? "default patch" : presetName(preset)) +
                   ": every note of the phrase sounds (missing" + which + ")");
        }
    }
}

// Live: TEMP holds the knob from before PLAY and a release lands on `line`. The take: the same knob set by the song,
// with the release MoveTake writes. They must match sample for sample.
static void testTempInTake(SampleLib* lib) {
    struct Case {
        const char* name;
        SongKnob knob;
        int away;
    };
    const Case cases[] = {
        {"a lane's FILTER", {core::unit::Colour, MoveKind::Colour, engines::colour::FILTER, 0}, -700},
        {"a lane's LEVEL", {core::unit::Colour, MoveKind::Colour, engines::colour::LEVEL, 0}, -120},
        {"an engine's knob", {core::unit::Drum, MoveKind::Sound, 0, 0}, 900},
    };
    for (const Case& c : cases)
        for (int line : {7, 8, 16}) {   // off a hit, on one, and on the next slot's first
            enum How { Live, Take, Glides };
            const auto play = [&](How how) {
                InstRig r(lib);
                Project& pj = *r.pj;
                makeNewProject(pj);
                makeSound(pj.sounds[0], core::unit::Drum, engines::paramsOf);
                for (int l = 0; l < kLanes; ++l) pj.sounds[l].mute = l != 0;
                Ground& g = pj.grounds[0];
                g.bars = 1;
                for (int s = 0; s < 16; s += 2) {
                    StepCore& st = stepAt(g, 0, s);
                    setStepOn(st, true);
                    st.vel = 100;
                }
                rowSlotInsert(pj, 0, 0);
                rowSlotInsert(pj, 1, 0);
                const KnobSpot at = knobSpot(pj, c.knob, 0);
                const int home = valueAt(at.at, at.wide);
                TempLog& t = r.tp.temp;
                if (how == Live) {
                    t.e[0] = TempEdit{(uint32_t)((uint8_t*)at.at - (uint8_t*)&pj), (int16_t)home, (uint8_t)at.wide, 0};
                    t.n = 1;
                    t.held = 1;
                    putAt(at.at, at.wide, c.away);
                } else {
                    static MoveTake take;
                    take.clear();
                    take.turned(0, 0, c.knob, c.away);
                    take.turned(line / 16, (uint32_t)line % 16, c.knob, home, 0, how == Take);
                    take.write(pj, pj.moves, engines::paramsOf);
                }
                r.run(40);
                r.tp.startRow = 0;
                r.tp.songPlaying = 1;
                r.tp.playing = 1;
                r.tp.playGen = 1;
                while (r.tp.gstep < line - 1) r.run(1);
                r.run(8);
                if (how == Live) {
                    tempLetGo(pj, t);
                    r.tp.landings.push(
                        core::Landing{core::LandKind::TempRelease, core::LandGrid::Step, 0, 0, t.posted});
                }
                while (r.tp.gstep < line + 6) r.run(1);
                ok(valueAt(at.at, at.wide) == home, std::string(c.name) + ": home after the release");
                return r.L;
            };
            const std::vector<float> live = play(Live), take = play(Take), glides = play(Glides);
            const auto apart = [&](const std::vector<float>& v) {
                double most = 0;
                // from the 2nd hit: the first one's knob is still on its way in the take
                for (size_t i = live.size() / 4; i < live.size() && i < v.size(); ++i)
                    most = std::max(most, (double)std::fabs(v[i] - live[i]));
                return most;
            };
            const std::string n = std::string(c.name) + " let go on line " + std::to_string(line) + ": ";
            ok(live.size() == take.size() && apart(take) < 1e-5,
               n + "the take is the live pass, " + std::to_string(apart(take)));
            if (line == 8) ok(apart(glides) > 1e-3, n + "(a glide home is not: " + std::to_string(apart(glides)) + ")");
        }
}

// At rest a loop with XFADE off jumps, as the player asked; while its points move nobody chose the join, and it must
// not click (Instrument::loopHit).
static void testLoopInMotion(SampleLib* lib) {
    static std::vector<int16_t> d(88200);
    for (size_t i = 0; i < d.size(); ++i)
        d[i] = (int16_t)(9000 * sin(i * 0.031) + 5000 * sin(i * 0.0473) + 4000 * sin(i * 0.0117));
    const SampleItem keep = lib->items[0];
    lib->items[0].data = d.data(), lib->items[0].length = (uint32_t)d.size(), lib->items[0].rate = 44100,
    lib->items[0].standIn = 0;
    constexpr int kLane = 7, kHits = 24, kBlocks = 172;   // a hit each eighth at 120
    enum How { Still, Hand, Song, Pedal };
    // the largest change of slope from one sample to the next, from the third hit on
    const auto worst = [&](How how, int play) {
        InstRig r(lib);
        Project& pj = *r.pj;
        makeNewProject(pj);
        for (int l = 0; l < kLanes; ++l) pj.sounds[l].mute = l != kLane;
        int16_t* v = pj.sounds[kLane].params;
        v[0] = 0, v[1] = 20, v[2] = 28, v[3] = (int16_t)play;
        Ground& g = pj.grounds[0];
        g.bars = 1;
        setSource(g.lanes[kLane], SRC_STEPS);
        for (int s = 0; s < 16; ++s) {
            StepCore& st = stepAt(g, kLane, s);
            setStepOn(st, !(s % 2));
            st.vel = 100;
            st.gate = 100;
        }
        const SongKnob start{core::unit::Sampler, MoveKind::Sound, 1, kLane};
        if (how == Song) {   // it glides to 24, and rests there
            rowSlotInsert(pj, 0, 0);
            pj.row[0].times = 4;
            moveSet(pj.moves, moveOf(0, 0, start, 20));
            moveSet(pj.moves, moveOf(0, 2, start, 24));
            r.tp.songPlaying = 1;
        }
        r.tp.playing = 1;
        r.tp.playGen = 1;
        for (int h = 0; h < kHits; ++h) {
            if (how == Hand && h < 16) v[1] = (int16_t)(8 + h);
            if (how == Pedal && h == 1) {
                TempLog& t = r.tp.temp;
                t.e[0] = TempEdit{(uint32_t)((uint8_t*)&v[1] - (uint8_t*)&pj), 20, 2, 0, 24};
                t.n = 1;
                t.held = t.pedal = 1;
                v[1] = 24;
            }
            r.run(kBlocks * 2);
        }
        float most = 0;
        for (size_t i = (size_t)kBlocks * 32 * 5; i < r.L.size() * 2 / 3; ++i)
            most = std::max(most, fabsf(r.L[i] - 2 * r.L[i - 1] + r.L[i - 2]));
        return most;
    };
    const float still = worst(Still, 2), hand = worst(Hand, 2), song = worst(Song, 2), pedal = worst(Pedal, 2),
                gate = worst(Still, 1), once = worst(Still, 0);
    const std::string all = std::to_string(still) + " still, " + std::to_string(hand) + " by hand, " +
        std::to_string(song) + " by the song, " + std::to_string(pedal) + " by the pedal";
    ok(still > 0.02f, "a loop at rest with XFADE off is a hard one: " + all);
    ok(hand < still / 8 && song < still / 8 && pedal < still / 8,
       "while its points are moved it does not click: " + all);
    ok(gate < still / 8 && once < still / 8,
       "nor does a sample that END cuts: " + std::to_string(gate) + " gated, " + std::to_string(once) + " one-shot");
    lib->items[0] = keep;
}

static void testLaneMeters(SampleLib* lib) {
    for (int fx = 0; fx < 2; ++fx) {
        const auto make = [&] {
            std::unique_ptr<InstRig> r(new InstRig(lib));
            r->pj->sounds[0].mute = r->pj->sounds[7].mute = 0;   // a synth lane and a sampler lane
            for (int l : {0, 7}) {
                LaneHead& h = r->pj->grounds[0].lanes[l];
                setSource(h, SRC_STEPS);
                for (int i = 0; i < h.len; ++i)
                    if (i % 4 == 0) setStepOn(stepAt(r->pj->grounds[0], l, i), true);
            }
            if (!fx) {   // nothing sent, no compressor, no DUCK: the lanes go straight to the output
                r->pj->fx.comp[0] = 0;
                r->pj->fx.comp[kFxDuckDepth] = 0;
                for (Sound& so : r->pj->sounds)
                    so.colour[engines::colour::DELAY] = so.colour[engines::colour::REVERB] = 0;
            } else r->pj->sounds[0].colour[engines::colour::REVERB] = 500;
            r->tp.playing = 1;
            ++r->tp.playGen;
            return r;
        };
        const auto a = make(), b = make();
        float top0 = 0.0f, top7 = 0.0f, other = 0.0f, worst = 0.0f, loud = 0.0f;
        for (int n = 0; n < 3000; ++n) {
            if (n >= 400 && n < 1600 && n % 100 == 0) {   // MIX open, a look every 70 ms
                top0 = fmaxf(top0, b->inst->laneLevel(0));
                top7 = fmaxf(top7, b->inst->laneLevel(7));
                other = fmaxf(other, b->inst->laneLevel(3));
            }
            a->run(1);
            b->run(1);
        }
        for (size_t i = 0; i < a->L.size(); ++i) {
            worst = fmaxf(worst, fmaxf(fabsf(a->L[i] - b->L[i]), fabsf(a->R[i] - b->R[i])));
            loud = fmaxf(loud, fabsf(a->L[i]));
        }
        const std::string n = fx ? "effects on: " : "effects off: ";
        ok(loud > 0.01f && worst < 1e-4f,
           n + "looking changes nothing (" + std::to_string(worst) + " of " + std::to_string(loud) + ")");
        ok(top0 > 0.005f && top7 > 0.005f && other == 0.0f,
           n + "the lanes that play read, the silent one doesn't (" + std::to_string(top0) + ", " +
               std::to_string(top7) + ")");
    }
}

// Each sound's cost is worked out a sound a block after the line (syncParts), or at once if the load control has to
// take something. Either way it must end on the ladder a fresh start with the same song has.
static void testLandingPriced(SampleLib* lib) {
    static float load;
    const auto fresh = [&](const Project& song) {
        InstRig r(lib);
        *r.pj = song;
        r.run(4);
        return r.inst->ladder();
    };
    const auto same = [](const Ladder& a, const Ladder& b) {
        bool ok = a.count == b.count;
        for (int i = 0; ok && i < a.count; ++i)
            ok = a.steps[i].part == b.steps[i].part && a.steps[i].action == b.steps[i].action &&
                a.steps[i].savedMilli == b.steps[i].savedMilli;
        return ok;
    };
    for (const bool pressed : {false, true}) {
        InstRig r(lib);
        load = 0.2f;
        r.inst->setLoadSource([]() { return load; });
        makeVoiceStressProject(*r.pj);
        r.run(20);
        auto next = std::make_unique<Project>();
        makeStressProject(*next);
        next->sounds[1].slots.rec[0].effect = core::unit::LaneAmp;   // a lane's effect counts too
        fx::lane::defaults(*fx::lane::find(core::unit::LaneAmp), next->sounds[1].slots.rec[0].v);
        const Ladder want = fresh(*next), was = r.inst->ladder();
        ok(want.count > 0 && !same(want, was), "the two songs have ladders of their own");
        *r.pj = *next;
        r.tp.song.landed = (uint8_t)(r.tp.song.landed + 1);
        r.run(1);
        ok(same(r.inst->ladder(), was), "the block the sounds land in prices none of them");
        if (pressed) load = 1.5f;
        // a few blocks until the governor takes a step (watch: as the main loop does, so a block nothing moved in is
        // let off)
        for (int b = 0; b < (pressed ? 6 : kSounds + 1); ++b) {
            r.inst->watch();
            r.run(1);
        }
        ok(same(r.inst->ladder(), want),
           pressed ? "under load all are priced at once" : "a sound a block later the ladder is the new song's");
        ok((r.inst->degradeLevel() > 0) == pressed,
           "and the load control takes from it only when it must: " + std::to_string(r.inst->degradeLevel()));
    }
}

int main() {
    shippedPresets();
    static SampleLib lib;
    std::vector<int16_t> store(kFactoryFrames);
    buildFactorySamples(lib, store.data(), store.size());
    testHits(lib);
    testSampler(lib);
    testSamplerPitchedUp();
    testSamplerBend();
    testSamplerPool(lib);
    testResolver();
    testInstrument(&lib);
    testBlockClock(&lib);
    testFxOff(&lib);
    testColourTurned(&lib);
    testTold(&lib);
    testPedalParked(&lib);
    testSlotDownbeat(&lib);
    testKitLevelDownbeat(&lib, core::unit::Prism);
    testKitLevelDownbeat(&lib, core::unit::Sampler);
    testLaneHits(&lib);
    testLaneLoudness(&lib);
    testScatterByHand(&lib);
    testMixMovers(&lib);
    testLoudWithAllLanes(&lib);
    for (const uint8_t fxOff : {0, 0xFF})
        for (const core::UnitId to : {core::unit::Sampler, core::unit::Prism}) testRingsOverAKit(&lib, to, fxOff);
    for (const uint8_t fxOff : {0, 0xFF}) {
        double high = 0;
        for (const int root : {45, 48, 52}) high = std::max(high, testKitCutsNoStep(&lib, fxOff, root));
        ok(high > 0.5, "(one of the notes was cut high: " + std::to_string(high) + ")");
    }
    testTempInTake(&lib);
    testLoopInMotion(&lib);
    testLaneMeters(&lib);
    testReviewFindings(&lib);
    testMidi(&lib);
    testFxSection();
    testAmpSwitch(&lib);
    testAmpLevel(&lib);
    testLaneSlots(&lib);
    testSlotPan(&lib);
    testSlotLock(&lib);
    testSlotNotes(&lib);
    testSlotMove(&lib);
    testSlotsOfALoadedSong(&lib);
    testFxInstrument(&lib);
    testVoiceAdmission(&lib);
    testLandingPriced(&lib);
    testSevenParts(&lib);
    testSliceAudio(&lib);
    testSampleFind();
    testLineIn();
    testRecorder();
    testLoopAudio(&lib);
    testMonoPhrase(&lib);
    testFxLocks(&lib);
    testColourLocks(&lib);
    testChokeLanes(&lib);
    testChokeEngines(&lib);
    testSongExport(&lib);
    testExportAmp(&lib);
    testExportLateKit(&lib);
    testExportSlides(&lib);
    testStemsCoverTheSong();
    testLiveControls(&lib);
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
