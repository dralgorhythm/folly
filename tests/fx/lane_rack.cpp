// A lane's three slots inside the effects section (fx/lane/LaneRack.h): they change their own lane and no other, stand
// before the fader and the sends, ring on when the lane stops, follow the tempo, and are gone when the section is
// cleared.
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

#include "app/FxSettings.h"
#include "fx/FxSection.h"
#include "fx/lane/Shortwave.h"

namespace {
constexpr float kSr = 44100.0f;
constexpr int kBlock = 32, P = fx::FxSection::kSounds;
int fails = 0;
void ok(bool good, const char* what) {
    printf("%s %s\n", good ? "  " : "FAIL", what);
    fails += !good;
}

struct Rig {
    std::vector<uint32_t> lines = std::vector<uint32_t>(4 * (cap::kFxLineBytes / sizeof(uint32_t)));
    std::unique_ptr<fx::FxSection> s = std::make_unique<fx::FxSection>();
    app::FxSettings f;
    float l[P][kBlock], r[P][kBlock], gain[P];
    int at = 0, bpm = 120, side = -1;
    float poke = 0.0f;   // goes into the next block's lane 1, on `side`: once
    double right = 0.0;   // the energy of the mix's right side
    Rig() {
        app::defaultFx(f);
        s->setLaneLines(lines.data(), 4);
        s->init(kSr);
        for (float& g : gain) g = 1.0f;
        s->apply(f, bpm);
    }
    void put(int lane, core::UnitId effect, int wet) {
        fx::lane::Settings w = {};
        w.rec[0].effect = effect;
        fx::lane::defaults(*fx::lane::find(effect), w.rec[0].v);
        w.rec[0].v[fx::lane::WET] = (int16_t)wet;
        s->setLane(lane, w);
    }
    // a block with a tone on each lane of `mask`; the left of the mix goes on the end of `out`
    void block(uint32_t mask, std::vector<float>& out) {
        float *pl[P], *pr[P], ol[kBlock] = {}, orr[kBlock] = {};
        for (int p = 0; p < P; ++p) {
            pl[p] = l[p];
            pr[p] = r[p];
            for (int i = 0; i < kBlock; ++i)
                l[p][i] = r[p][i] = (mask >> p) & 1u ? 0.2f * std::sin(0.02f * (float)(p + 2) * (float)(at + i)) : 0.0f;
        }
        s->apply(f, bpm);
        s->setPlace(0.0f, true, kBlock);
        if (side >= 0) (side ? r : l)[0][5] = poke;
        side = -1;
        if (s->active()) s->process(pl, pr, gain, mask, ol, orr, kBlock);
        out.insert(out.end(), ol, ol + kBlock);
        for (float x : orr) right += (double)x * x;
        at += kBlock;
    }
    std::vector<float> play(uint32_t mask, float seconds) {
        std::vector<float> out;
        for (int b = (int)(seconds * kSr) / kBlock; b-- > 0;) block(mask, out);
        return out;
    }
};
float peak(const std::vector<float>& v, size_t from = 0) {
    float p = 0.0f;
    for (size_t i = from; i < v.size(); ++i) p = std::fmax(p, std::fabs(v[i]));
    return p;
}
}   // namespace

int main() {
    using namespace core;
    {
        Rig a;
        ok(!a.s->active(), "empty slots: the section has nothing to do");
        a.put(3, unit::LaneDelay, 0);
        ok(!a.s->active(), "WET at 0: nor then");
        a.put(3, unit::LaneDelay, 500);
        ok(a.s->active(), "an effect with some WET: it has");
    }
    {
        Rig a;
        const uint8_t chord[] = {50, 53, 57, 60};
        for (const int lane : {0, P - 1}) a.put(lane, unit::LaneShortwave, 1000);
        for (int k = 0; k < fx::lane::Place::kNotes; ++k) a.s->laneChord()[k] = chord[k];
        a.play(~0u, 0.1f);
        int told = 0;
        for (const int lane : {0, P - 1})
            for (int k = 0; k < fx::lane::Place::kNotes; ++k)
                told +=
                    (int)std::lround(a.s->laneLevel(lane, 0, fx::lane::kVoiceNotes + k) * 128.0f) % 12 == chord[k] % 12;
        ok(told == 2 * fx::lane::Place::kNotes, "the song's chord reaches the effects of every lane");
    }
    {   // lane 2 alone, with and without an effect on lane 0: MAIN's glide is the same in both
        Rig a, b;
        a.f.send[2][0] = b.f.send[2][0] = 40;   // (both sections run)
        b.put(0, unit::LaneCrush, 1000);
        ok(a.play(4, 0.5f) == b.play(4, 0.5f), "an effect on one lane leaves the others as they were, bit for bit");
    }
    {
        Rig a;
        a.put(1, unit::LaneDelay, 1000);
        a.play(2, 1.0f);
        ok(a.s->ringing(), "a delay that has heard something rings");
        const float after = peak(a.play(0, 0.3f));
        ok(after > 0.02f, "the lane stops and its echoes go on");
        a.gain[1] = 0.0f;
        ok(peak(a.play(0, 0.1f)) == 0.0f, "the fader stands after the slots: down, and nothing is heard");
        a.gain[1] = 1.0f;
        a.play(0, 12.0f);
        ok(!a.s->ringing(), "and in the end it sleeps");
        const float asleep = a.s->asleepUnits();
        a.play(2, 1.0f);
        ok(asleep > 0.3f && a.s->asleepUnits() == 0.0f,
           "the governor hears of it before the hit that wakes it, not after");
        a.s->clear();
        ok(!a.s->ringing() && peak(a.play(0, 0.5f)) == 0.0f, "cleared: no echo is left");
        a.s->setLane(1, fx::lane::Settings{});
        a.play(0, 0.1f);
        ok(!a.s->active(), "the slot emptied: the section has nothing to do again");
    }
    {   // a song that used every line, then another: its effects are there from its first block
        bool same = true;
        for (const UnitId next : {unit::LaneDelay, unit::LaneRoom, unit::LaneChorus, unit::LaneCrush}) {
            Rig used, fresh;
            for (int l = 0; l < 4; ++l) used.put(l, unit::LaneDelay, 1000);
            used.play(15, 1.0f);
            used.s->clear();
            for (int l = 0; l < 4; ++l) used.s->setLane(l, fx::lane::Settings{});
            used.at = 0;
            for (Rig* g : {&used, &fresh}) g->put(5, next, 1000);
            const std::vector<float> a = used.play(32, 0.6f), b = fresh.play(32, 0.6f);
            float d = 0.0f;
            for (size_t i = 0; i < a.size(); ++i) d = std::fmax(d, std::fabs(a[i] - b[i]));
            same = same && peak(b) > 0.05f && d < 1e-4f;
        }
        ok(same, "after a song that used every line a new song's effects play from its first hit");
    }
    // WET opened under a held tone while the section was asleep: the effect hears the tone come up, not begin at full
    {
        Rig a, b;
        const auto corner = [](const std::vector<float>& v) {
            float c = 0.0f;
            for (size_t i = 2; i < v.size(); ++i) c = std::fmax(c, std::fabs(v[i] - 2.0f * v[i - 1] + v[i - 2]));
            return c;
        };
        const auto on = [](Rig& g, std::vector<float>& out, float seconds) {
            for (int k = (int)(seconds * kSr) / kBlock; k-- > 0;) {
                g.block(1, out);
                if (!g.s->active()) g.s->satOut(1);
            }
        };
        std::vector<float> skip, got;
        a.put(0, unit::LaneChorus, 0);
        on(a, skip, 0.503f);
        a.put(0, unit::LaneChorus, 1000);
        on(a, got, 0.2f);
        printf("     sharpest corner %.5f\n", corner(got));
        ok(peak(got) > 0.1f && corner(std::vector<float>(got.begin() + 8 * kBlock, got.end())) < 0.004f,
           "WET opened under a held tone: no edge in what comes out");
    }
    {   // cap::kAmpSlots amps, for the parts' own and the slots' together
        Rig a;
        for (int p = 0; p < cap::kAmpSlots; ++p) a.f.amp[p][0] = 2;
        a.play(1, 0.1f);
        const uint8_t all = a.s->ampHeld();
        a.put(5, unit::LaneAmp, 1000);
        a.play(1 << 5, 0.3f);
        const bool waits = a.s->lanes().cost(5) == 0.0f && a.s->ampHeld() == all;
        a.f.amp[0][0] = 0;   // a part lets go
        a.play(1 << 5, 0.3f);
        ok(waits && a.s->lanes().cost(5) > 0.0f,
           "an AMP in a slot waits for one a part has, and takes it when the part lets go");
        a.f.amp[0][0] = 2;
        a.play(1, 0.3f);
        const bool dry = !(a.s->ampHeld() & 1);
        a.s->setLane(5, fx::lane::Settings());
        a.play(1, 0.3f);
        ok(dry && (a.s->ampHeld() & 1), "... and the other way round");
    }
    {   // a note's start reaches only the effects of its own lane
        Rig a;
        for (int p : {1, 2}) a.put(p, unit::LaneCrease, 1000);
        a.play(6, 4.0f);
        const float before = std::max(a.s->lanes().level(1, 0, 0), a.s->lanes().level(2, 0, 0));
        a.s->struck(1u << 2);
        a.play(6, 0.001f);
        a.s->struck(0);
        a.play(6, 0.02f);
        ok(before < 0.15f && a.s->lanes().level(1, 0, 0) < 0.15f && a.s->lanes().level(2, 0, 0) > 0.3f,
           "a note that starts is heard by its own lane's effects");
    }
    {
        Rig a;
        a.f.send[1][1] = 127;
        a.put(1, unit::LaneDelay, 1000);
        a.play(2, 1.0f);
        a.gain[1] = 1.0f;
        const float tail = peak(a.play(0, 1.0f), (size_t)(0.6f * kSr));
        ok(tail > 0.005f, "a send hears the slots");
    }
    {   // an eighth dotted: 375 ms at 120, 750 at 60
        for (const int bpm : {120, 60}) {
            Rig a;
            a.bpm = 90;
            a.put(0, unit::LaneDelay, 1000);
            a.play(0, 0.2f);
            a.bpm = bpm;
            a.play(0, 2.0f);
            a.play(1, 0.02f);
            const std::vector<float> echo = a.play(0, 1.0f);
            size_t i = 0;
            while (i < echo.size() && std::fabs(echo[i]) < 0.02f) ++i;
            const float ms = 1000.0f * ((float)i / kSr + 0.02f), want = 0.75f * 60000.0f / (float)bpm;
            printf("     %d BPM: the first echo at %.0f ms, wanted %.0f\n", bpm, ms, want);
            ok(std::fabs(ms - want) < 12.0f, "TIME follows the tempo");
        }
    }
    {   // one bad number in a lane that goes on playing: it may start again, but not stay silent
        const auto after = [](int id, int side, float poke) {   // id < 0: LOW, MID and HIGH, and COMP
            Rig a;
            const int16_t tone[4] = {60, -30, 40, 0}, comp[4] = {0, 0, 0, 600};
            if (id < 0) a.s->setStrip(0, id == -1 ? tone : comp);
            else a.put(0, (core::UnitId)id, 700);
            a.play(1, 1.0f);
            a.side = side;
            a.poke = poke;
            a.play(1, 3.0f);
            double left = 0.0;
            a.right = 0.0;
            for (float x : a.play(1, 1.0f)) left += (double)x * x;
            return 10.0 * std::log10(std::fmin(left, a.right) / kSr + 1e-20);   // (the quieter side)
        };
        for (int id = -2; id < 1000; ++id) {
            const fx::lane::EffectDesc* const d = id > 0 ? fx::lane::find((core::UnitId)id) : nullptr;
            if (id >= 0 && !d) continue;
            const double was = after(id, -1, 0.0f);
            for (const float poke : {NAN, INFINITY, 1e20f, 3e4f, 40.0f})
                for (int side : {0, 1}) {
                    const double now = after(id, side, poke);
                    char what[128];
                    snprintf(what, sizeof what, "%s after one %g on the %s: %.1f dB, %.1f without",
                             d              ? d->name
                                 : id == -1 ? "LOW, MID, HIGH"
                                            : "COMP",
                             (double)poke, side ? "right" : "left", now, was);
                    // a sweep that starts again is elsewhere, so 10 dB; a lane that is gone is under -100
                    ok(now > was - 10.0 && now < was + (id < 0 ? 1.0 : 10.0), what);
                }
        }
    }
    printf("%s lane_rack\n", fails ? "FAIL" : "ok");
    return fails != 0;
}
