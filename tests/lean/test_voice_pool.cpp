// The shared synth voice pool (lean::VoicePool, S03 #130): parts draw their voices from one pool of cap::kVoices.
//  1. A part sharing the pool sounds bit for bit as a part with voices of its own, however the other parts have used the pool's voices.
//  2. The pool never hands out more than it has; with every voice sounding, a new note takes the oldest releasing voice, across the parts.
//  3. A voice goes back to the pool when its release has faded.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "app/Model.h"
#include "audio/PatchMap.h"
#include "core/Capacity.h"
#include "lean/LeanPart.h"

static int checks = 0, failed = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failed; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static audio::SharedTables tables;
static lean::Params prm;
constexpr int kBlock = 32;

static void render(lean::Part& p, float* l, float* r) { memset(l, 0, kBlock * 4); memset(r, 0, kBlock * 4); p.render(l, r, kBlock); }

// Part A plays the same notes with its own voices and while sharing a pool with B, which takes voices in between (no voice runs short).
static void sameSoundShared() {
    lean::Part alone, a, b;
    alone.init(44100.0f, tables);
    lean::VoicePool pool;
    pool.init(cap::kVoices);
    a.init(44100.0f, tables, &pool);
    b.init(44100.0f, tables, &pool);
    float l0[kBlock], r0[kBlock], l1[kBlock], r1[kBlock], lb[kBlock], rb[kBlock];
    bool same = true;
    for (int blk = 0; blk < 12000; ++blk) {
        // B grabs and frees voices on its own rhythm, so A's notes land on different pool voices from one note to the next
        // (a release rings for about 450 blocks: A's notes are further apart, so its voice goes back each time and the next is one B has played)
        if (blk % 130 == 0) b.noteOn(40 + blk % 12, 0.7f, prm);
        if (blk % 130 == 10) b.noteOff(40 + (blk - 10) % 12);
        if (blk % 610 == 100) { alone.noteOn(60 + blk % 7, 0.8f, prm); a.noteOn(60 + blk % 7, 0.8f, prm); }
        if (blk % 610 == 130) { alone.noteOff(60 + (blk - 130) % 7); a.noteOff(60 + (blk - 130) % 7); }
        render(alone, l0, r0);
        render(b, lb, rb);
        render(a, l1, r1);
        same = same && memcmp(l0, l1, sizeof l0) == 0 && memcmp(r0, r1, sizeof r0) == 0;
        CHECK(pool.inUse() == a.activeVoices() + b.activeVoices());
    }
    CHECK(same);
}

static void stealsOldestReleasing() {
    float l[kBlock], r[kBlock];
    {   // every part asks for all the voices it may: more than the pool has, and it never hands out more
        lean::VoicePool pool;
        pool.init(cap::kVoices);
        static lean::Part parts[app::kSounds];
        for (auto& p : parts) p.init(44100.0f, tables, &pool);
        for (int n = 0; n < lean::kMaxVoices; ++n)
            for (int p = 0; p < app::kSounds; ++p) CHECK(parts[p].noteOn(48 + n, 0.8f, prm) >= 0);
        static_assert(lean::kMaxVoices * app::kSounds > cap::kVoices, "the test asks for more than the pool has");
        CHECK(pool.inUse() == cap::kVoices);
        int sum = 0;
        for (auto& p : parts) { render(p, l, r); sum += p.activeVoices(); }
        CHECK(sum == cap::kVoices);
    }
    // four parts hold four notes each (the whole pool); part 1 lets go
    constexpr int kEach = cap::kVoices / 4;
    static_assert(kEach < lean::kMaxVoices, "a part needs a free slot left for the steal below");
    lean::VoicePool pool;
    pool.init(cap::kVoices);
    static lean::Part p[5];
    for (auto& q : p) q.init(44100.0f, tables, &pool);
    for (int k = 0; k < 4; ++k)
        for (int n = 0; n < kEach; ++n) p[k].noteOn(50 + n, 0.8f, prm);
    CHECK(pool.inUse() == cap::kVoices);
    for (int blk = 0; blk < 40; ++blk) for (auto& q : p) render(q, l, r);   // the notes sound (a note let go before its attack ends at once)
    for (int n = 0; n < kEach; ++n) p[1].noteOff(50 + n);
    for (auto& q : p) render(q, l, r);
    CHECK(p[1].activeVoices() == kEach);   // still ringing out
    // part 0 has a free slot but the pool is empty: it takes one of part 1's releasing voices, not a held one
    CHECK(p[0].noteOn(70, 0.8f, prm) >= 0);
    CHECK(p[0].activeVoices() == kEach + 1);
    CHECK(p[1].activeVoices() == kEach - 1);
    CHECK(p[2].activeVoices() == kEach && p[3].activeVoices() == kEach);
    // part 4 takes the rest of part 1's releasing voices, then the oldest held voice (part 0's first note)
    for (int n = 0; n < kEach - 1; ++n) CHECK(p[4].noteOn(72 + n, 0.8f, prm) >= 0);
    CHECK(p[1].activeVoices() == 0);
    CHECK(p[4].noteOn(80, 0.8f, prm) >= 0);
    CHECK(p[0].activeVoices() == kEach);
    CHECK(p[2].activeVoices() == kEach && p[3].activeVoices() == kEach);
    CHECK(pool.inUse() == cap::kVoices);
    for (auto& q : p) render(q, l, r);   // the moved voices render where they went
    int sum = 0;
    for (auto& q : p) sum += q.activeVoices();
    CHECK(sum == pool.inUse());
}

// A voice taken from another part fades out there over a millisecond and a half instead of stopping dead (audit, design L7's declick).
static void stealFadesOut() {
    lean::VoicePool pool;
    pool.init(1);   // one voice: the second part's note has to take it
    lean::Part a, b;
    a.init(44100.0f, tables, &pool);
    b.init(44100.0f, tables, &pool);
    float l[kBlock], r[kBlock], lb[kBlock], rb[kBlock];
    a.noteOn(60, 0.8f, prm);
    float last = 0.0f;
    for (int blk = 0; blk < 40; ++blk) { render(a, l, r); last = l[kBlock - 1]; }
    CHECK(last != 0.0f);
    CHECK(b.noteOn(67, 0.8f, prm) >= 0);
    CHECK(pool.steals() == 1);
    CHECK(a.activeVoices() == 0 && a.busy());   // its fade-out still plays
    double e0 = 0.0, e1 = 0.0;
    float first = 0.0f;
    for (int blk = 0; blk < 4; ++blk) {
        render(a, l, r);
        render(b, lb, rb);
        if (blk == 0) first = l[0];
        for (int i = 0; i < kBlock; ++i) (blk < 2 ? e0 : e1) += (double)l[i] * l[i];
    }
    CHECK(e0 > 0.0);                        // the part it left is not cut to silence at once
    CHECK(e1 == 0.0);                       // and is silent after the fade (64 samples)
    CHECK(fabsf(first - last) < 0.5f * fabsf(last) + 0.05f);   // the fade starts where the note was
    CHECK(!a.busy());
}

static void voicesComeBack() {
    lean::VoicePool pool;
    pool.init(cap::kVoices);
    lean::Part p;
    p.init(44100.0f, tables, &pool);
    float l[kBlock], r[kBlock];
    p.noteOn(60, 0.8f, prm);
    p.noteOn(64, 0.8f, prm);
    CHECK(pool.inUse() == 2);
    p.noteOff(60);
    p.noteOff(64);
    for (int blk = 0; blk < 44100 * 20 / kBlock && pool.inUse() > 0; ++blk) render(p, l, r);
    CHECK(pool.inUse() == 0);
    CHECK(p.activeVoices() == 0);
}

int main() {
    tables.build();
    static app::Sound part;
    memset(&part, 0, sizeof part);
    app::defaultSynthPages(audio::sounds::pagesOf(part));
    audio::Patch patch;
    audio::makePatch(part, nullptr, 0, 0, patch);
    lean::makeParams(patch, tables, prm);
    sameSoundShared();
    stealsOldestReleasing();
    voicesComeBack();
    stealFadesOut();
    printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
