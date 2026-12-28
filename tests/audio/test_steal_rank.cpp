// The shared pool's steal order and the governor's tail rung (audio/VoicePool.h, W13 B, architecture 2026-12-21), on
// fake clients:
//  1. StealRank: falling voices (released, or held on an engine that falls on its own) before sustaining held ones; the
//  quietest 6 dB step
//     first; the oldest among equals; a client that reports nothing keeps the old order (released oldest first, then
//     held oldest first).
//  2. victim() takes the first in that order across clients.
//  3. endQuiet(): only falling voices under the threshold, quietest first, stopping once the units asked for are given
//  back; each through
//     the steal fade (the voice's next samples, ramped to silence), and with every fade busy the rest wait (never a
//     dead stop).
#include <stdio.h>
#include <string.h>

#include "core/capacity/Voices.h"
#include "audio/VoicePool.h"

using audio::StealRank;
using audio::VoiceClient;
using audio::VoicePool;

static int checks = 0, failed = 0;
#define CHECK(c) \
    do { \
        ++checks; \
        if (!(c)) { \
            ++failed; \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
        } \
    } while (0)

namespace {

// A client whose voices carry their own level, held flag and cost in their first bytes; it renders a constant 0.5 for
// the fade.
struct Fake final : VoiceClient {
    struct V {
        float level;
        uint8_t held;
        float cost;
    };
    bool falls = false, knows = true;
    int taken = 0, lastSlot = -1;
    static V& of(void* v) { return *static_cast<V*>(v); }
    static const V& of(const void* v) { return *static_cast<const V*>(v); }
    bool voiceHeld(const void* v) const override { return of(v).held != 0; }
    void fadeVoice(void*, float* l, float* r, int frames) override {
        for (int i = 0; i < frames; ++i) {
            l[i] += 0.5f;
            r[i] += 0.5f;
        }
    }
    void voiceTaken(int slot) override {
        ++taken;
        lastSlot = slot;
    }
    float voiceLevel(const void* v) const override { return knows ? of(v).level : 1.0f; }
    bool voiceFalls(const void*) const override { return falls; }
    float voiceCost(const void* v) const override { return of(v).cost; }
};

void* play(VoicePool& pool, Fake& c, int slot, float level, bool held, float cost = 1.0f) {
    void* v = pool.acquire(&c, slot);
    if (v) {
        Fake::of(v).level = level;
        Fake::of(v).held = held;
        Fake::of(v).cost = cost;
    }
    return v;
}

void rankOrder() {
    // the 6 dB step is the float's exponent: 0.3 and 0.4 share one, 0.2 is a step down, silence is the lowest
    CHECK(StealRank::stepOf(0.3f) == StealRank::stepOf(0.4f));
    CHECK(StealRank::stepOf(0.2f) < StealRank::stepOf(0.3f));
    CHECK(StealRank::stepOf(0.0f) < StealRank::stepOf(1e-30f));
    const StealRank relLoud = StealRank::of(false, false, 0.5f, 1), relQuiet = StealRank::of(false, false, 0.01f, 9);
    const StealRank heldSus = StealRank::of(true, false, 0.0001f, 0), heldFall = StealRank::of(true, true, 0.001f, 5);
    CHECK(relQuiet.before(relLoud));   // the quieter goes first, though it is younger
    // any falling voice before a sustaining held one, however quiet that one is
    CHECK(relLoud.before(heldSus));
    CHECK(heldFall.before(relQuiet));   // a struck body held down ranks by its level like a released voice
    CHECK(StealRank::of(false, false, 0.3f, 2).before(StealRank::of(false, false, 0.4f, 3)));   // equal step: the older
    CHECK(StealRank::of(false, false, 0.4f, 2).before(StealRank::of(false, false, 0.3f, 3)));
    // sustaining, as loud: oldest first
    CHECK(StealRank::of(true, false, 1.0f, 2).before(StealRank::of(true, false, 1.0f, 3)));
    // sustaining: the one heard least, though younger
    CHECK(StealRank::of(true, false, 0.1f, 3).before(StealRank::of(true, false, 1.0f, 2)));
}

void victimAcrossClients() {
    VoicePool pool;
    pool.init(4);
    Fake a, b;
    play(pool, a, 0, 0.8f, false);   // released, loud, oldest
    play(pool, b, 0, 0.9f, true);   // held, sustaining
    void* quiet = play(pool, b, 1, 0.02f, false);   // released, quiet, younger
    play(pool, a, 1, 0.5f, false);
    int own = -9;
    CHECK(pool.victim(&a, own) == quiet);   // b's quiet tail, not a's oldest
    CHECK(own == -1 && b.taken == 1 && b.lastSlot == 1);
    // a client that knows no levels: the old order, the oldest released voice first
    VoicePool p2;
    p2.init(3);
    Fake c;
    c.knows = false;
    play(p2, c, 0, 0.0f, true);
    void* oldRel = play(p2, c, 1, 0.9f, false);
    play(p2, c, 2, 0.01f, false);
    CHECK(p2.victim(&c, own) == oldRel && own == 1);
}

void tailRung() {
    VoicePool pool;
    pool.init(6);
    Fake a;
    a.falls = true;   // a struck engine: its held voices are ranked too
    play(pool, a, 0, 0.5f, false);   // loud: stays
    play(pool, a, 1, 0.005f, false, 0.6f);   // under -40 dB
    play(pool, a, 2, 0.002f, true, 0.6f);   // held but falling, quieter: goes first
    play(pool, a, 3, 0.009f, false, 0.6f);
    Fake s;   // a sustaining engine's held quiet voice is never a tail
    play(pool, s, 0, 0.001f, true);
    CHECK(pool.inUse() == 5);
    float freed = pool.endQuiet(0.01f, 1.0f);   // two voices of 0.6 u cover 1 u
    CHECK(freed > 1.0f && freed < 1.3f);
    CHECK(a.taken == 2 && pool.inUse() == 3 && pool.tailsEnded() == 2);
    CHECK(pool.fadesPlaying(&a) == 2);   // through the steal fade
    // the fade: the voice's own samples, ramped to silence, then gone
    float l[64] = {}, r[64] = {};
    pool.playFades(&a, l, r, 64);
    CHECK(l[0] > 0.95f && l[63] == 0.0f);   // two fades of 0.5 starting near full, ending at 0
    CHECK(pool.fadesPlaying(&a) == 0);
    freed = pool.endQuiet(0.01f, 10.0f);   // all that is left under the line
    CHECK(a.taken == 3 && s.taken == 0 && pool.inUse() == 2);
    CHECK(pool.endQuiet(0.01f, 10.0f) == 0.0f);
    // every fade busy: the rung waits rather than cutting
    VoicePool p2;
    p2.init(cap::kVoices);
    Fake q;
    for (int i = 0; i < cap::kVoices; ++i) play(p2, q, i, 0.001f, false);
    p2.endQuiet(0.01f, 100.0f);
    CHECK((int)p2.tailsEnded() == cap::kStealFades);
    CHECK(p2.inUse() == cap::kVoices - cap::kStealFades);
}

}   // namespace

int main() {
    rankOrder();
    victimAcrossClients();
    tailRung();
    printf("steal_rank: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
