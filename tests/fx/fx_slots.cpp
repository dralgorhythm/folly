// The send slots (FxSection::setSlot, X10b, design 12.1): A and B each hold one shared effect; a part's send column feeds the effect in
// that slot; asking a slot for the other's effect swaps them; an effect taken out of its slot hears nothing more and rings out to sleep;
// an effect in no slot hears nothing (the chorus's old column is retired). The defaults are today's routing. THROW: a held part's send is full.
#include <cmath>
#include <cstdio>

#include "app/FxSettings.h"
#include "fx/FxSection.h"

static int fails = 0;
static void ok(bool c, const char* what) {
    std::printf("%s %s\n", c ? "ok" : "FAIL", what);
    if (!c) ++fails;
}

using S = fx::FxSection;
constexpr float kSr = 44100.0f;
constexpr int kBlock = S::kChunk, kFeeds = S::kSounds;

// `sec` seconds of noise on part 0 (or silence)
static void run(S& s, float sec, bool sound) {
    static float bl[kFeeds][kBlock], br[kFeeds][kBlock];
    float gain[kFeeds];
    for (int p = 0; p < kFeeds; ++p) gain[p] = 1.0f;
    static unsigned seed = 1;
    for (int k = 0; k < (int)(sec * kSr) / kBlock; ++k) {
        float* pl[kFeeds];
        float* pr[kFeeds];
        for (int p = 0; p < kFeeds; ++p) {
            for (int i = 0; i < kBlock; ++i) {
                seed = seed * 1664525u + 1013904223u;
                bl[p][i] = br[p][i] = sound && p == 0 ? 0.3f * ((float)(seed >> 9) / 4194304.0f - 1.0f) : 0.0f;
            }
            pl[p] = bl[p];
            pr[p] = br[p];
        }
        float oL[kBlock] = {}, oR[kBlock] = {};
        s.process(pl, pr, gain, sound ? 1u : 0u, oL, oR, kBlock);
    }
}

int main() {
    static S s;
    s.init(kSr);
    app::FxSettings fs;
    app::defaultFx(fs);
    for (int p = 0; p < kFeeds; ++p) for (int c = 0; c < app::kSends; ++c) fs.send[p][c] = 0;
    fs.send[0][0] = 100;   // part 0 sends on column A only
    s.apply(fs, 120);
    ok(s.slotEffect(0) == S::DELAY && s.slotEffect(1) == S::REVERB, "the defaults: A = DELAY, B = REVERB");
    run(s, 0.3f, true);
    ok(!s.asleep(S::DELAY) && s.asleep(S::REVERB) && s.asleep(S::CHORUS), "column A feeds the delay");
    s.setSlot(0, S::CHORUS);
    ok(s.slotEffect(0) == S::CHORUS && s.slotEffect(1) == S::REVERB, "A takes the chorus");
    ok(s.sendLevel(0, S::DELAY) == 0.0f && s.sendLevel(0, S::CHORUS) > 0.7f, "column A's send moves to the chorus");
    run(s, 0.3f, true);
    ok(!s.asleep(S::CHORUS) && !s.asleep(S::DELAY), "the chorus hears it; the delay is still ringing out");
    run(s, 12.0f, true);   // (the tail to -100 dB, then the delay's longest time and 1.5 s more)
    ok(s.asleep(S::DELAY) && !s.asleep(S::CHORUS) && s.asleep(S::REVERB), "out of its slot, the delay rings out and sleeps");
    s.setSlot(1, S::CHORUS);
    ok(s.slotEffect(0) == S::REVERB && s.slotEffect(1) == S::CHORUS, "B asks for A's chorus: they swap");
    ok(s.sendLevel(0, S::REVERB) > 0.7f && s.sendLevel(0, S::CHORUS) == 0.0f, "column A now feeds the reverb");
    s.setSlot(0, S::DELAY);
    s.setSlot(1, S::REVERB);
    fs.send[0][0] = 0;
    fs.send[0][2] = 90;   // the chorus's own column, while it has no slot
    s.apply(fs, 120);
    ok(s.sendLevel(0, S::CHORUS) == 0.0f && s.sendLevel(0, S::DELAY) == 0.0f, "no slot: the chorus hears nothing (its old column is retired)");
    s.setSlot(1, S::CHORUS);
    ok(s.sendLevel(0, S::CHORUS) == 0.0f, "in a slot, the chorus hears only that slot's column");
    {   // the project's slots arrive through apply()
        app::FxSettings ps = fs;
        ps.slots[0] = app::SLOT_REVERB;
        ps.slots[1] = app::SLOT_DELAY;
        ps.send[0][0] = 100;
        s.apply(ps, 120);
        ok(s.slotEffect(0) == S::REVERB && s.slotEffect(1) == S::DELAY && s.sendLevel(0, S::REVERB) > 0.7f, "apply: the project's slots, A = REVERB");
        ps.slots[0] = app::SLOT_DELAY;
        ps.slots[1] = app::SLOT_CHORUS;
        s.apply(ps, 120);
        ok(s.slotEffect(0) == S::DELAY && s.slotEffect(1) == S::CHORUS, "apply: A = DELAY, B = CHORUS");
    }
    s.setSlot(5, S::DELAY);   // count-ok: an out-of-range slot
    s.setSlot(0, 7);          // count-ok: an out-of-range effect
    ok(s.slotEffect(0) == S::DELAY && s.slotEffect(1) == S::CHORUS, "out of range: nothing moves");
    {   // THROW: part 2's send on slot A is full while held, whatever its knob; let go, back to the knob, and the echoes ring out
        static S t;
        t.init(kSr);
        app::FxSettings ts;
        app::defaultFx(ts);
        for (int p = 0; p < kFeeds; ++p) for (int c = 0; c < app::kSends; ++c) ts.send[p][c] = 0;
        ts.send[2][0] = 30;   // count-ok: a low knob
        t.apply(ts, 120);
        t.setThrow(2, 0, true);
        ok(t.thrown(2, 0) && t.sendLevel(2, S::DELAY) == 1.0f && t.sendLevel(2, S::REVERB) == 0.0f, "a throw: the slot's send is full");
        t.setThrow(2, 0, false);
        ok(!t.thrown(2, 0) && std::fabs(t.sendLevel(2, S::DELAY) - 30.0f / 127.0f) < 1e-6f, "let go: back to the knob");
        t.setThrow(2, 1, true);
        t.setSlot(1, S::CHORUS);   // the throw follows the slot to its new effect
        ok(t.sendLevel(2, S::CHORUS) == 1.0f && t.sendLevel(2, S::REVERB) == 0.0f, "a held throw follows its slot's effect");
        t.setThrow(kFeeds, 0, true);   // no such part
        ok(!t.thrown(0, 0) && !t.thrown(kFeeds - 1, 0), "out of range: nothing thrown");
    }
    {   // MIDI's switches (#400): a slot off hears nothing, not even a throw, and its tail rings out; on again, back to the knobs.
        // An insert off fades the part's amp out and keeps its amp slot; on again, it runs.
        static S t;
        t.init(kSr);
        app::FxSettings ts;
        app::defaultFx(ts);
        for (int p = 0; p < kFeeds; ++p) for (int c = 0; c < app::kSends; ++c) ts.send[p][c] = 0;
        ts.send[0][0] = 100;   // count-ok: part 0 into slot A
        ts.amp[0][0] = 2;      // count-ok: part 0's amp on (CRUNCH)
        t.apply(ts, 120);
        run(t, 0.2f, true);
        ok(t.ampRunning(0) && !t.asleep(S::DELAY), "on: the amp runs and the delay hears part 0");
        t.setSlotOn(0, false);
        t.setThrow(0, 0, true);
        ok(!t.slotOn(0) && t.slotOn(1) && t.sendLevel(0, S::DELAY) == 0.0f, "slot A off: no send, not even a throw");
        t.setThrow(0, 0, false);
        t.setInsertOn(0, false);
        t.apply(ts, 120);   // (the insert lands on the next apply, as the ladder's does)
        run(t, 0.3f, true);
        ok(!t.insertOn(0) && !t.ampRunning(0) && t.ampSlot(0) >= 0, "insert off: the amp fades out and keeps its slot");
        ok(!t.asleep(S::DELAY) && t.tailPeak(S::DELAY) > 0.0f, "slot A off: its tail still rings");
        run(t, 8.0f, false);
        ok(t.asleep(S::DELAY), "slot A off: the tail rings out to sleep");
        t.setSlotOn(0, true);
        t.setInsertOn(0, true);
        t.apply(ts, 120);
        run(t, 0.05f, true);
        ok(std::fabs(t.sendLevel(0, S::DELAY) - 100.0f / 127.0f) < 1e-6f && t.ampRunning(0) && !t.asleep(S::DELAY), "both on again: back to the knobs");
        t.setSlotOn(cap::kSendSlots, false);
        t.setInsertOn(kFeeds, false);
        ok(t.slotOn(0) && t.slotOn(1) && t.insertOn(0) && t.insertOn(kFeeds - 1), "out of range: nothing switches");
    }
    std::printf("%s fx_slots\n", fails ? "FAIL" : "ok");
    return fails ? 1 : 0;
}
