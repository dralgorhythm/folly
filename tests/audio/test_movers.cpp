// The movers as a player hears them (firmware/src/audio/Movers.h).
#include <math.h>
#include <stdio.h>

#include <vector>

#include "audio/Movers.h"

using namespace app;
using audio::MoverHost;
using audio::MoverSum;

namespace {

int failed = 0, checks = 0;
void ok(bool c, const char* what) {
    ++checks;
    if (!c) {
        printf("FAIL %s\n", what);
        ++failed;
    }
}
bool near(float a, float b, float by = 1e-3f) { return fabsf(a - b) <= by; }

constexpr float kRate = 44100.0f;
constexpr int kBlock = 32;

engines::EngineDesc engine() {   // points: 0 any time, 1 at the hit only, 2 and 3 not there
    engines::EngineDesc d{};
    d.listen[0].name = "OPEN";
    d.listen[0].modes = engines::kSmooth | engines::kPerHit | engines::kPerBar;
    d.listen[1].name = "STRUCK";
    d.listen[1].modes = engines::kPerHit;
    d.flags = engines::kBends;
    return d;
}

struct Rig {
    MoverHost h;
    engines::EngineDesc d = engine();
    Mover m[cap::kMovers] = {};
    MoverHost::Block b{};
    MoverSum s{};
    uint32_t n = 0;
    Rig() {
        b.invRate = 1.0f / kRate;
        b.seconds = (float)kBlock / kRate;
        b.ticksPerSecond = 192.0f;
    }
    void step() {
        const double t = (double)n * kBlock / kRate * 192.0;
        b.tick = (core::Tick)t;
        b.part = (float)(t - (double)b.tick);
        b.sample = n++ * kBlock;
        h.block(0, m, d.listen, (d.flags & engines::kBends) != 0, b, 7, s);
        b.bar = false;
    }
    void run(int blocks) {
        for (int i = 0; i < blocks; ++i) step();
    }
};
Mover sine(uint8_t target, int depth, int rate = (int)core::kTicksPerBar) {
    Mover m{};
    m.source = moverWave(audio::Wave::Sine);
    m.target = target;
    m.depth = (int16_t)depth;
    m.rate = (int16_t)rate;
    return m;
}
Mover reads(uint8_t source, uint8_t target, int depth, uint8_t follow = MFOL_SMOOTH) {
    Mover m{};
    m.source = source;
    m.target = target;
    m.depth = (int16_t)depth;
    m.follow = follow;
    return m;
}

void range() {
    Rig r;
    ok(r.h.quiet(0, r.m), "four movers at rest: the lane is quiet");
    r.m[0] = sine(0, 600);
    ok(!r.h.quiet(0, r.m), "one with a source and a DEPTH is not");
    float lo = 9, hi = -9;
    for (int i = 0; i < 2 * 44100 / kBlock; ++i) {
        r.step();
        lo = fminf(lo, r.s.point[0]);
        hi = fmaxf(hi, r.s.point[0]);
    }
    ok(near(hi, 0.6f, 0.01f) && near(lo, -0.6f, 0.01f), "a SINE at DEPTH 60 swings that far both ways");
    r.m[1] = sine(0, 600);
    r.m[2] = sine(0, 600);
    r.run(500);
    float most = 0;
    for (int i = 0; i < 3000; ++i) {
        r.step();
        most = fmaxf(most, fabsf(r.s.point[0]));
    }
    ok(near(most, 1.0f), "three on one target add up, and stop at its end");
    Rig p;
    p.m[0] = reads(MSRC_WHEEL, MTGT_PITCH, 500);
    p.h.wheel(0, 1.0f);
    p.run(200);
    ok(near(p.s.lane[0], 0.25f), "half of DEPTH on PITCH is a quarter of an octave");
    p.m[0].depth = -500;
    p.run(200);
    ok(near(p.s.lane[0], -0.25f), "and its sign turns it round");
}

void sources() {
    Rig r;
    r.m[0] = reads(MSRC_WORLD + kReadingsRoom + 2, MTGT_PAN, 1000);   // World B's third reading
    r.m[1] = reads(MSRC_WORLD + kReadingsRoom + 2, MTGT_FILTER, 1000);
    r.b.world[1][2] = 0;
    r.step();
    ok(near(r.s.lane[MTGT_PAN - MTGT_PITCH], -1.0f) && near(r.s.lane[MTGT_FILTER - MTGT_PITCH], 0.0f),
       "a World at its lowest: PAN all left, FILTER where the knob is");
    r.b.world[1][2] = 65535;
    r.run(200);
    ok(near(r.s.lane[MTGT_PAN - MTGT_PITCH], 1.0f) && near(r.s.lane[MTGT_FILTER - MTGT_PITCH], 1.0f),
       "at its highest: PAN all right, FILTER all the way");
    r.m[0] = reads(200, MTGT_PAN, 1000);
    r.run(1000);
    ok(r.s.lane[MTGT_PAN - MTGT_PITCH] == 0.0f, "a source this build does not know moves nothing");
    r.d.flags = 0;
    r.m[0] = sine(MTGT_PITCH, 1000);
    r.m[1] = sine(3, 1000);
    r.run(1000);
    ok(r.s.lane[0] == 0.0f && r.s.point[3] == 0.0f,
       "PITCH where the engine can't bend, and a point it has not got: nothing");
}

void laneHits() {
    Rig r;
    r.m[0] = reads(MSRC_LANE + 3, MTGT_FILTER, 1000);
    r.m[0].rate = core::kTicksPerBeat;   // half a second at the rig's tempo
    const int f = MTGT_FILTER - MTGT_PITCH;
    const auto step = [&] {
        r.step();
        r.h.heard();
    };
    step();
    ok(r.s.lane[f] == 0.0f, "another lane's hits: nothing before the first");
    r.h.struck(2, 127);
    step();
    ok(r.s.lane[f] == 0.0f, "and nothing from a lane it does not follow");
    r.h.struck(3, 127);
    float was = 0.0f, most = 0.0f, jump = 0.0f;
    for (int i = 0; i < 8; ++i) {
        step();
        jump = fmaxf(jump, r.s.lane[f] - was);
        was = r.s.lane[f];
        most = fmaxf(most, was);
    }
    ok(most > 0.85f && jump < 0.55f, "a hard hit is there in a few blocks, and in no one step");
    for (int i = 0; i < 44100 / kBlock / 4; ++i) step();
    const float half = r.s.lane[f];
    r.h.struck(3, 1);
    step();
    ok(half < 0.3f && half > 0.2f && fabsf(r.s.lane[f] - half) < 0.01f,
       "half of RATE later a quarter is left, and a ghost note does not cut it short");
    r.run(2 * 44100 / kBlock);
    ok(r.s.lane[f] == 0.0f, "in the end it is home");
    Rig g;
    g.m[0] = reads(MSRC_ZERO + 2, MTGT_FILTER, 1000);
    g.m[0].fade = 2000;
    g.step();
    g.b.zero[2] = 65535;
    g.run(44100 / kBlock / 2);
    const float early = g.s.lane[f];
    g.run(44100 / kBlock * 3 / 2);
    ok(early > 0.3f && early < 0.7f && g.s.lane[f] > 0.93f, "GLIDE: ENERGY takes two seconds to get there");
    ok(!ofSound(reads(MSRC_LANE, MTGT_FILTER, 1)) && ofSound(reads(MSRC_TOUCH, MTGT_FILTER, 1)),
       "another lane's hits belong to the song, not to a preset");
}

// What a tone does to a mover on its loudness: the least and the most once it has settled
void laneLoudness() {
    const int f = MTGT_FILTER - MTGT_PITCH;
    const auto tone = [&](float hz, float amp, float& lo, float& hi, Rig& r, int blocks) {
        lo = 9.0f, hi = -9.0f;
        for (int b = 0, n = 0; b < blocks; ++b) {
            float l[kBlock], rr[kBlock];
            for (int i = 0; i < kBlock; ++i, ++n) l[i] = rr[i] = amp * sinf(6.2831853f * hz * (float)n / kRate);
            r.h.loud(4, audio::loudnessOf(l, rr, kBlock));
            r.step();
            if (b < blocks / 2) continue;
            lo = fminf(lo, r.s.lane[f]);
            hi = fmaxf(hi, r.s.lane[f]);
        }
    };
    float lo, hi;
    for (const int rate : {(int)core::kTicksPerBeat, (int)kFastestTicks}) {
        Rig r;
        r.m[0] = reads(MSRC_LOUD + 4, MTGT_FILTER, 1000);
        r.m[0].rate = (int16_t)rate;
        tone(220.0f, 0.5f, lo, hi, r, 1000);
        ok(near(hi, 0.5f, 0.02f) && hi - lo < 0.06f, "a steady tone holds it still, half way up at a quarter of full");
        tone(45.0f, 0.5f, lo, hi, r, 1000);
        ok(hi - lo < 0.13f, "a bass note's own wave hardly shows, however short FALL is");
        tone(220.0f, 0.0f, lo, hi, r, 6000);
        ok(hi == 0.0f, "silence: home");
    }
    float bad[kBlock], good[kBlock];
    for (int i = 0; i < kBlock; ++i) bad[i] = i & 2 ? NAN : INFINITY, good[i] = 0.5f;
    ok(audio::loudnessOf(bad, good, kBlock) == 1.0f, "a broken sound counts as full, no more");
    for (float& v : bad) v = NAN;
    ok(near(audio::loudnessOf(bad, good, kBlock), 0.5f) && audio::loudnessOf(bad, bad, kBlock) == 0.0f,
       "and one that is no number as nothing");
    ok(!ofSound(reads(MSRC_LOUD, MTGT_FILTER, 1)) && ofMix(MSRC_LOUD) && loudLane(MSRC_LANE) < 0 &&
           hitLane(MSRC_LOUD) < 0,
       "the song's own, for a lane or the mix, and no lane's hits");
}

void hits() {
    const auto plays = [](int chosen, int modes) { return app::moverFollow(chosen, (uint8_t)modes); };
    ok(plays(MFOL_SMOOTH, engines::kPerHit | engines::kPerBar) == MFOL_PER_HIT,
       "SMOOTH on a per-hit point plays per hit");
    ok(plays(MFOL_PER_BAR, engines::kSmooth) == MFOL_SMOOTH, "a FOLLOW the point lacks falls to one it has");
    ok(plays(MFOL_PER_BAR, engines::kPerHit | engines::kPerBar) == MFOL_PER_BAR, "an allowed one is kept");
    Rig r;
    r.m[0] = reads(MSRC_VEL, 1, 1000);   // asked for SMOOTH, on a point read at the hit
    r.h.hit(0, 127, 0);
    r.step();
    ok(near(r.s.point[1], 1.0f), "a hit's VEL is there in the hit's own block");
    r.h.hit(0, 0, 0);
    r.step();
    ok(near(r.s.point[1], 0.0f), "and the next hit's in its own");
    r.m[0] = sine(1, 1000);
    r.run(800);
    const float held = r.s.point[1];
    r.run(100);
    ok(r.s.point[1] == held, "a wave on a point read at the hit holds between hits");
    r.h.hit(0, 100, 0);
    r.step();
    ok(r.s.point[1] != held, "and moves with one");
    Rig b;
    b.m[0] = reads(MSRC_ZERO + 2, 0, 1000, MFOL_PER_BAR);
    b.step();
    b.b.zero[2] = 65535;
    b.run(50);
    ok(b.s.point[0] == 0.0f, "PER BAR waits");
    b.b.bar = true;
    b.step();
    ok(near(b.s.point[0], 1.0f), "for the bar line");
    Rig e;   // wherever the song is
    e.m[0] = sine(0, 1000, -100);
    e.m[0].start = (uint8_t)audio::WaveStart::EachNote;
    e.run(777);
    e.h.hit(0, 100, 0);
    e.step();
    ok(near(e.s.point[0], 0.0f), "EACH NOTE begins its cycle at the hit");
    e.run(344);   // a quarter of a second
    ok(near(e.s.point[0], 1.0f, 0.01f) && near(e.h.view(0, 0).phase, 0.25f, 0.01f),
       "and is at its top a quarter of a cycle on, as the page reads it");
}

float jump(Rig& r, int blocks) {
    float most = 0;
    for (int i = 0; i < blocks; ++i) {
        const MoverSum was = r.s;
        r.step();
        for (int k = 0; k < cap::kListenPoints; ++k) most = fmaxf(most, fabsf(r.s.point[k] - was.point[k]));
        for (int k = 0; k < kLaneTargets; ++k) most = fmaxf(most, fabsf(r.s.lane[k] - was.lane[k]));
    }
    return most;
}

void glides() {
    // a quarter of the bar at 120: the wave's top
    const auto top = [](Rig& r) {
        r.m[0] = sine(0, 1000);
        r.run(690);
    };
    constexpr float kSmall = 0.012f;   // a glide of 0.3 s at its steepest, and the wave's own step
    {
        Rig r;
        top(r);
        ok(near(r.s.point[0], 1.0f, 0.01f), "(at the top)");
        r.m[0].rate = 24;
        ok(jump(r, 500) < 0.06f, "a click of RATE glides");
    }
    {
        Rig r;
        top(r);
        r.m[0].source = moverWave(audio::Wave::Saw);
        ok(jump(r, 300) < kSmall, "a click of SOURCE glides");
    }
    {
        Rig r;
        top(r);
        r.m[0].source = MSRC_OFF;
        ok(jump(r, 500) < kSmall && r.s.point[0] == 0.0f && r.h.quiet(0, r.m),
           "OFF lets go gently, and then the lane is quiet");
    }
    {
        Rig r;
        top(r);
        r.m[0].target = MTGT_FILTER;
        ok(jump(r, 500) < kSmall && r.s.point[0] == 0.0f,
           "a click of TO: the old target falls back as the new one rises");
    }
    {
        Rig r;
        top(r);   // a detent every 60 ms
        float most = 0;
        for (uint8_t t : {(uint8_t)MTGT_FILTER, (uint8_t)MTGT_LEVEL, (uint8_t)MTGT_PAN, (uint8_t)MTGT_SEND_A}) {
            r.m[0].target = t;
            most = fmaxf(most, jump(r, 83));
        }
        most = fmaxf(most, jump(r, 500));
        ok(most < 0.12f && r.s.point[0] == 0.0f,
           "TO turned fast past four targets leaves nothing behind and never jumps far");
        printf("  TO turned fast: the largest step in a block %.3f\n", (double)most);
    }
    {
        Rig r;
        r.m[0] = reads(MSRC_WHEEL, 0, 100);
        r.h.wheel(0, 1.0f);
        r.run(100);
        r.m[0].depth = 1000;
        ok(jump(r, 200) < 0.12f && near(r.s.point[0], 1.0f), "DEPTH follows the hand without a step");
    }
}

void replays() {
    Rig a, b;
    for (Rig* r : {&a, &b}) {
        for (int i = 0; i < cap::kMovers; ++i) {
            r->m[i] = sine((uint8_t)(MTGT_FILTER + i), 700, i & 1 ? -550 : 96);
            r->m[i].source = (uint8_t)(MSRC_WAVE + 3 + i);
        }
    }
    a.run(3000);
    b.n = 2000;   // started late, as a seek does
    b.run(1000);
    ok(a.s.lane[1] == b.s.lane[1] && a.s.lane[2] == b.s.lane[2] && a.s.lane[3] == b.s.lane[3] &&
           a.s.lane[4] == b.s.lane[4],
       "WITH SONG lands on the same values after a seek");
}

void notes() {
    using audio::NoteMove;
    struct Two : Rig {
        NoteMove old{}, young{};
        bool apart = false;
        void step() {
            Rig::step();
            apart = false;
            for (NoteMove* n : {&old, &young}) apart |= h.note(0, *n, s, b);
        }
        void run(int blocks) {
            for (int i = 0; i < blocks; ++i) step();
        }
        void strike(NoteMove& n, uint8_t vel = 100) {
            h.hit(0, vel, 0);
            step();
            h.begin(0, n);
        }
        float hears(const NoteMove& n, int t) const {
            return (t == NoteMove::kBend ? s.lane[0] : s.point[t]) + (float)n.apart[t] / NoteMove::kOne;
        }
    };
    const auto each = [](audio::Wave w, uint8_t target, int depth, audio::WaveStart start) {
        Mover m = sine(target, depth, -200);
        m.source = moverWave(w);
        m.start = (uint8_t)start;
        return m;
    };
    for (const audio::WaveStart start : {audio::WaveStart::EachNote, audio::WaveStart::Once, audio::WaveStart::Hold}) {
        for (const uint8_t target : {(uint8_t)0, (uint8_t)MTGT_PITCH}) {
            const int t = target ? (int)NoteMove::kBend : 0;
            Two one, two;
            one.m[0] = two.m[0] = each(audio::Wave::Triangle, target, 900, start);
            one.m[0].fade = two.m[0].fade = 100;
            for (Two* r : {&one, &two}) {
                r->strike(r->old);
                r->strike(r->young);
                r->strike(r->old);
                r->young = r->old;
                r->run(150);
            }
            two.strike(two.young);
            one.step();
            float worst = 0, parted = 0;
            for (int i = 0; i < 2000; ++i) {
                worst = fmaxf(worst, fabsf(one.hears(one.old, t) - two.hears(two.old, t)));
                parted = fmaxf(parted, fabsf(two.hears(two.old, t) - two.hears(two.young, t)));
                one.step();
                two.step();
                if (one.apart) {
                    ok(false, "a note alone is its lane's");
                    break;
                }
            }
            ok(near(worst, 0.0f, 2e-3f), "a note keeps its own wave under a later one");
            ok(parted > 0.1f, "and the later one has another");
        }
    }
    Two v;
    v.m[0] = reads(MSRC_VEL, 0, 1000);
    v.strike(v.old, 127);
    v.run(200);
    v.strike(v.young, 32);
    v.run(200);
    ok(near(v.hears(v.old, 0), 1.0f, 2e-3f) && near(v.hears(v.young, 0), 32.0f / 127.0f, 2e-3f),
       "each note has its own VEL");
    v.m[0] = sine(0, 800);
    v.run(600);
    ok(!v.apart, "WITH SONG moves them all alike, once the glide is over");
    Two c;
    c.m[0] = each(audio::Wave::Random, MTGT_PITCH, 1000, audio::WaveStart::Hold);
    c.strike(c.old);
    c.run(1400);
    c.strike(c.young);
    c.run(20);
    ok(c.apart, "two held values");
    float step = 0;
    for (int i = 0; i < 1200; ++i) {
        const float a = c.hears(c.old, NoteMove::kBend), y = c.hears(c.young, NoteMove::kBend);
        if (i == 300) c.m[0].start = (uint8_t)audio::WaveStart::WithSong, c.m[0].source = moverWave(audio::Wave::Sine);
        if (i == 700) c.m[0].source = MSRC_OFF;
        c.step();
        step = fmaxf(step,
                     fmaxf(fabsf(c.hears(c.old, NoteMove::kBend) - a), fabsf(c.hears(c.young, NoteMove::kBend) - y)));
    }
    ok(step < 0.06f, "a click of a knob glides for a note that holds");
    ok(!c.apart && c.hears(c.old, NoteMove::kBend) == 0.0f, "and a mover set to OFF lets both go home");
    Two h;
    h.m[0] = reads(MSRC_VEL, 1, 1000);
    h.strike(h.old, 127);
    h.strike(h.young, 10);
    h.run(3);
    ok(!h.apart, "a point read at the hit takes no call of its own");
}

}   // namespace

int main() {
    range();
    sources();
    laneHits();
    laneLoudness();
    hits();
    notes();
    glides();
    replays();
    printf("movers: %d checks, %d failed; %d bytes for ten lanes\n", checks, failed, (int)sizeof(MoverHost));
    return failed ? 1 : 0;
}
