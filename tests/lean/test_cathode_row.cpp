// The CATHODE engine row (firmware/src/lean/LeanEngine.cpp, C3) against lean::Part, the voice it wraps:
//  1. One lane's notes through the row, in 16-sample segments with the lane clock, sound bit for bit as the part's (LFO on, so the lane
//     state's clock is exercised, a knob turned mid-note, a release).
//  2. Segments of any length (1..16, at event offsets) keep the sound: the control blocks fall elsewhere, so it is close, not exact.
//  3. A shed (the governor's cost::Action rungs) gives exactly the Params and the cost makePatch gives a degraded part.
//  4. The row meets the caps, its table is the registry's, its cost and tail come from its values.
#include <vector>
#include <math.h>
#include <new>
#include <stdio.h>
#include <string.h>

#include "app/CostBridge.h"
#include "app/Model.h"
#include "audio/HostRows.h"
#include "audio/PatchMap.h"
#include "core/Capacity.h"
#include "engines/Cathode.h"
#include "engines/Registry.h"
#include "lean/LeanPart.h"

static int checks = 0, failed = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

using engines::cathode::kDesc;
static audio::SharedTables tables;
constexpr float kSr = 44100.0f;
constexpr int kLen = 44100;

struct Sound {
    int16_t v[engines::cathode::kParams];
    lean::Params prm;
    void make() {
        static app::Sound s;
        memset(&s, 0, sizeof s);
        memcpy(s.params, v, sizeof v);
        audio::Patch p;
        audio::makePatch(s, nullptr, 0, 0, p);
        lean::makeParams(p, tables, prm);
    }
};

static void baseSound(Sound& s) {
    static app::Sound d;
    memset(&d, 0, sizeof d);
    app::defaultSynthPages(audio::sounds::pagesOf(d));
    memcpy(s.v, d.params, sizeof s.v);
    s.v[app::PG_MOD * 8 + 0] = 70;    // LFO RATE
    s.v[app::PG_MOD * 8 + 1] = 90;    // LFO DEPTH onto the cutoff
    s.v[app::PG_AMP * 8 + 3] = 30;    // a release that ends inside the render
    s.make();
}

// The row on its own: one pool slot, the lane's arena, the patch buffers.
struct Row {
    alignas(16) unsigned char voice[cap::kVoiceBytes];
    alignas(16) unsigned char patch[cap::kPatchBytes];
    alignas(16) unsigned char arena[64];
    engines::HitCtx ctx{kSr, &tables, nullptr, arena};
    engines::ModIn mod{};
    Row() { memset(voice, 0, sizeof voice); kDesc.init(arena, ctx); }
    void compile(const Sound& s) { kDesc.compile(s.v, ctx, patch); }
    void note(int n, int vel) { core::NoteEvent e{}; e.note = (int8_t)n; e.vel = (uint8_t)vel; kDesc.start(voice, patch, e, ctx); }
    void render(float* l, float* r, int n) { void* vs[1] = {voice}; kDesc.render(vs, 1, patch, mod, l, r, n); mod.t += (uint32_t)n; }
};

// What happens when: note on at 0, a knob at kTurn, release at kOff.
constexpr int kTurn = 9000, kOff = 20000;

static void exactInSixteens() {
    Sound s, turned;
    baseSound(s);
    turned = s;
    turned.v[app::PG_FLT1 * 8 + 1] = 40;   // CUTOFF down mid-note
    turned.make();
    lean::Part part;
    part.init(kSr, tables);
    Row row;
    row.compile(s);
    const int voice = part.noteOn(60, 100.0f / 127.0f, s.prm);
    row.note(60, 100);
    float pl[16], pr[16], rl[16], rr[16];
    bool same = true, sounded = false;
    for (int t = 0; t < kLen; t += 16) {
        if (t == kTurn) { part.setParams(voice, turned.prm); row.compile(turned); }
        if (t == kOff) { part.noteOff(60); kDesc.release(row.voice); }
        memset(pl, 0, sizeof pl); memset(pr, 0, sizeof pr); memset(rl, 0, sizeof rl); memset(rr, 0, sizeof rr);
        part.render(pl, pr, 16);
        row.render(rl, rr, 16);
        same = same && memcmp(pl, rl, sizeof pl) == 0 && memcmp(pr, rr, sizeof pr) == 0;
        for (float x : pl) sounded = sounded || fabsf(x) > 1e-3f;
    }
    CHECK(sounded);
    CHECK(same);
    void* vs[1] = {row.voice};
    float l[16] = {}, r[16] = {};
    CHECK(kDesc.render(vs, 1, row.patch, row.mod, l, r, 16) == 0);   // the release ended: the row says so, as the part let its voice go
    CHECK(part.activeVoices() == 0);
}

static void anySegments() {
    Sound s;
    baseSound(s);
    Row a, b;
    a.compile(s); b.compile(s);
    a.note(48, 90); b.note(48, 90);
    double e = 0, d = 0;
    static const int kCuts[] = {1, 7, 16, 3, 11, 16, 5, 13};
    float al[16], ar[16], bl[16], br[16];
    for (int t = 0, k = 0; t < kLen;) {
        const int n = kCuts[k++ % 8] < kLen - t ? kCuts[(k - 1) % 8] : kLen - t;
        memset(al, 0, sizeof al); memset(ar, 0, sizeof ar); memset(bl, 0, sizeof bl); memset(br, 0, sizeof br);
        // a renders the same stretch as b, but in whole sixteens where it can (b's cuts are the host's event offsets)
        b.render(bl, br, n);
        a.render(al, ar, n);
        for (int i = 0; i < n; ++i) { e += (double)bl[i] * bl[i]; d += ((double)al[i] - bl[i]) * ((double)al[i] - bl[i]); }
        t += n;
    }
    CHECK(e > 1.0);
    CHECK(d == 0.0);   // two rows cut the same way agree exactly: the segment length is all that moves the sound
    // against the part's sixteens: the same note, cut at odd places, stays within -40 dB of it
    lean::Part part;
    part.init(kSr, tables);
    Row c;
    c.compile(s);
    part.noteOn(48, 90.0f / 127.0f, s.prm);
    c.note(48, 90);
    static float P[kLen], C[kLen];
    memset(P, 0, sizeof P); memset(C, 0, sizeof C);
    float junk[16];
    for (int t = 0; t < kLen; t += 16) { memset(junk, 0, sizeof junk); part.render(P + t, junk, 16); }
    for (int t = 0, k = 0; t < kLen;) {
        int n = kCuts[k++ % 8];
        if (n > kLen - t) n = kLen - t;
        float jr[16] = {};
        c.render(C + t, jr, n);
        t += n;
    }
    double pe = 0, pd = 0;
    for (int i = 0; i < kLen; ++i) { pe += (double)P[i] * P[i]; pd += ((double)P[i] - C[i]) * ((double)P[i] - C[i]); }
    const double db = 10.0 * log10(pd / pe);
    printf("cathode row: odd segments vs the part's sixteens %.1f dB\n", db);
    CHECK(db < -40.0);
}

static void descriptor() {
    CHECK(engines::fitsCaps(kDesc));
    CHECK(audio::rowOf(core::unit::Cathode) == &kDesc);
    CHECK(audio::rowOf(core::unit::Drum) == engines::find(core::unit::Drum));
    CHECK(audio::hostArenaBytes() >= kDesc.arenaBytes);
    int n = 0;
    CHECK(engines::paramsOf(core::unit::Cathode, &n) == kDesc.params && n == kDesc.nParams);
    Sound s;
    baseSound(s);
    Row row;
    row.compile(s);
    CHECK(kDesc.cost(row.patch) >= 1.0f && kDesc.cost(row.patch) < 4.0f);
    CHECK(kDesc.tail(row.patch) > 0.0f && kDesc.tail(row.patch) < 10.0f);
}

// The row's Params, compiled and shed, against makePatch(degraded) + makeParams, byte for byte.
static bool shedMatches(const Sound& s, uint16_t mask, float* rowCost, float* refCost) {
    Row row;
    row.compile(s);
    kDesc.shed(row.patch, mask);
    static app::Sound so;
    memset(&so, 0, sizeof so);
    memcpy(so.params, s.v, sizeof s.v);
    audio::Patch ap;
    audio::makePatch(so, nullptr, 0, mask, ap);
    alignas(16) unsigned char buf[sizeof(lean::Params)];
    memset(buf, 0, sizeof buf);
    lean::Params* ref = new (buf) lean::Params();
    lean::makeParams(ap, tables, *ref);
    *rowCost = kDesc.cost(row.patch);
    *refCost = cost::voiceCost(app::descOfPages(ap.p), app::kFwCost);
    return memcmp(row.patch, buf, sizeof buf) == 0;   // Params leads the row's patch
}

static void shedRungs() {
    Sound a, b;
    baseSound(a);
    auto set = [](Sound& s, int page, int knob, int v) { s.v[page * 8 + knob] = (int16_t)v; };
    // everything a rung takes: a detuned, wide stack, drive, sync, the converter, a heavy filter 1 and an active filter 2
    set(a, app::PG_SUB, 4, 4); set(a, app::PG_SUB, 5, 40); set(a, app::PG_SUB, 7, 90);
    set(a, app::PG_FLT1, 3, 50); set(a, app::PG_OSC2, 6, 80); set(a, app::PG_OSC2, 7, 60);
    set(a, app::PG_GRIT, 0, 8); set(a, app::PG_GRIT, 1, 40);
    set(a, app::PG_FLT1, 0, 4); set(a, app::PG_FLT2, 5, 1); set(a, app::PG_FLT2, 0, 1);
    a.make();
    b = a;   // the heavy model on filter 2 instead
    set(b, app::PG_FLT1, 0, 0); set(b, app::PG_FLT2, 0, 5);
    b.make();
    const Sound* sounds[] = {&a, &b};
    for (const Sound* s : sounds) {
        float full = 0, r = 0;
        CHECK(shedMatches(*s, 0, &full, &r) && full == r);
        for (int act = 0; act <= (int)cost::Action::F2Off; ++act) {
            float rc = 0, fc = 0;
            const bool same = shedMatches(*s, (uint16_t)(1u << act), &rc, &fc);
            if (!same || rc != fc) printf("FAIL shed rung %d: params %s, cost %.3f vs %.3f\n", act, same ? "same" : "differ", rc, fc);
            CHECK(same && rc == fc);
            // (one rung alone can cost more: sync off lets osc 1's stack sound again; the ladder never takes such a step on its own)
        }
        float rc = 0, fc = 0;
        CHECK(shedMatches(*s, 0x1FF, &rc, &fc) && rc == fc && rc < full);
        printf("cathode row: shed from %.2f u to %.2f u with every rung\n", full, rc);
    }
}

// A hit's detune (DRIFT's pitch, design L22; N00b #357): 0 is the note as ever, +100 cents sounds a semitone up (key tracking still follows the
// note itself, so it is near note 61, not identical)
static void detune() {
    Sound s;
    baseSound(s);
    auto one = [&](int note, int cents) {
        Row row;
        row.compile(s);
        core::NoteEvent e{}; e.note = (int8_t)note; e.vel = 100; e.detune = (int8_t)cents;
        kDesc.start(row.voice, row.patch, e, row.ctx);
        std::vector<float> l(8192), r(8192);
        for (int t = 0; t < 8192; t += 16) row.render(&l[t], &r[t], 16);
        return l;
    };
    const std::vector<float> at = one(60, 0), up = one(61, 0), det = one(60, 100);
    auto dist = [](const std::vector<float>& a, const std::vector<float>& b) { double d = 0; for (size_t i = 0; i < a.size(); ++i) d += (a[i] - b[i]) * (a[i] - b[i]); return d; };
    CHECK(one(60, 0) == at);
    CHECK(det != at);
    CHECK(dist(det, up) < 0.1 * dist(det, at));
}

int main() {
    tables.build();
    detune();
    exactInSixteens();
    anySegments();
    shedRungs();
    descriptor();
    printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
