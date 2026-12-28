// SCOPE (gfx/scenes/Scope.h) and the wave it holds still (gfx/Trace.h), at the board's pace: every knob of the lane is
// seen in all ten colours, nothing jumps, and it comes to rest after STOP.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <fstream>
#include <functional>
#include <iterator>
#include <vector>

#include "../core/Check.h"
#include "app/Model.h"
#include "gfx/Spectrum.h"
#include "gfx/Trace.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/Scope.h"

namespace gfx {   // (this test leaves out the page the pages' scratch lives beside)
Waves gWaves;
Columns gColumns;
PictureVoice gPictureVoice;
}   // namespace gfx

using namespace gfx;

static uint8_t arena[kFrameArenaBytes];
using Picture = std::vector<uint16_t>;

// At 120 BPM: a note every quarter of a second, two bars in four
struct Water {
    std::vector<uint8_t> file;
    Backdrop still;
    scenes::ScopeIn in;
    int16_t ring[spectrum::kSamples] = {};
    double at = 0.0;   // samples
    float hz = 110.0f, loud = 0.5f, low = 1.0f, high = 0.3f, decays = 9.0f;   // body, highs, how fast a note dies (1/s)
    Water() {
        const std::string here = __FILE__;
        std::ifstream f(here.substr(0, here.rfind('/')) + "/../board/backdrops/openwater.nbd", std::ios::binary);
        file.assign(std::istreambuf_iterator<char>(f), {});
        CHECK(Backdrop::parse(file.data(), file.size(), still), "the picture is there");
        gWaves.key = 0;
        in.c = app::kPartHex[0];
        in.nowMs = 500000;
        in.playing = true;
        in.echoMs = 375.0f;
        in.again = 0.45f;
        in.roomMs = 2500.0f;
    }
    void sound(int n) {
        for (int i = 0; i < n; ++i, at += 1.0) {
            const float t = (float)(at / spectrum::kRate), since = fmodf(t, 0.25f), w = 6.2831853f * hz * since;
            const float v = in.playing
                ? loud * expf(-decays * since) * (low * sinf(w) + high * sinf(17.0f * w) * expf(-20.0f * since))
                : 0.0f;
            ring[(size_t)at % spectrum::kSamples] = (int16_t)(32000.0f * std::max(-1.0f, std::min(1.0f, v)));
        }
    }
    void next(Picture* px = nullptr) {
        in.nowMs += 33;
        sound((int)(spectrum::kRate * 0.033f));
        in.ring = ring;
        in.head = (int)((size_t)at % spectrum::kSamples);
        const double s = at / spectrum::kRate;
        if (in.playing) in.through = (float)(fmod(s, 4.0) / 4.0);
        in.loud = in.playing ? loud * expf(-decays * fmodf((float)s, 0.25f)) : 0.0f;
        in.duck = in.playing ? expf(-6.0f * fmodf((float)s, 0.5f)) : 0.0f;
        Canvas cv(arena, sizeof arena);
        cv.begin(still);
        scenes::scope(cv, in);
        CHECK(!cv.overflowed(), "it fits the list");
        if (!px) return;
        px->resize((size_t)kWidth * kHeight);
        for (int y = 0; y < kHeight; y += 20) cv.raster(px->data() + (size_t)y * kWidth, y, 20);
    }
    void play(int pictures) {
        while (pictures-- > 0) next();
    }
};

// in art pixels, over the lower knobs
static int differs(const Picture& a, const Picture& b, int from = 0, int to = 480) {
    int n = 0;
    for (int i = from * kWidth; i < to * kWidth; ++i) n += a[(size_t)i] != b[(size_t)i];
    return n / 9;
}

static Picture after(const std::function<void(Water&)>& before, const std::function<void(Water&)>& turn) {
    Water w;
    before(w);
    w.play(150);
    turn(w);
    w.play(45);   // a second and a half: older sound has left the picture
    Picture p;
    w.next(&p);
    return p;
}

static void testKnobs() {
    const struct {
        const char* name;
        std::function<void(Water&)> turn;
    } kKnobs[] = {
        {"LEVEL", [](Water& w) { w.in.gain = -8.0f; }}, {"PAN", [](Water& w) { w.in.pan = 0.3f; }},
        {"LOW", [](Water& w) { w.low = 0.5f; }},        {"HIGH", [](Water& w) { w.high = 0.08f; }},
        {"COMP", [](Water& w) { w.decays = 5.0f; }},    {"PUMP", [](Water& w) { w.in.pump = 0.6f; }},
        {"DELAY", [](Water& w) { w.in.echo = 0.4f; }},  {"REVERB", [](Water& w) { w.in.room = 0.4f; }},
        {"CHORUS", [](Water& w) { w.in.sway = 0.6f; }},
    };
    for (const int lane : {0, 3, 7}) {
        const auto pick = [&](Water& w) {
            w.in.lane = lane;
            w.in.c = app::kPartHex[lane];
        };
        const Picture as = after(pick, [](Water&) {});
        for (const auto& k : kKnobs) {
            const int n = differs(as, after(pick, k.turn));
            if (!lane) printf("%s moves %d art px\n", k.name, n);
            CHECK(n >= 150, "%s is hardly seen on lane %d: %d art px", k.name, lane + 1, n);
        }
    }
}

static void testColours() {   // against the sky behind it, and against a silent lane
    for (int lane = 0; lane < app::kSounds; ++lane) {
        const auto pick = [&](Water& w) {
            w.in.lane = lane;
            w.in.c = app::kPartHex[lane];
        };
        const int n = differs(after(pick, [](Water&) {}),
                              after(
                                  [&](Water& w) {
                                      pick(w);
                                      w.loud = 0.0f;
                                  },
                                  [](Water&) {}),
                              0, 249);
        CHECK(n > 900, "lane %d's land is %d art px", lane + 1, n);
    }
}

static void testNoJump() {   // two times two bars, so that the boat comes round
    Water w;
    w.in.echo = w.in.room = 0.5f;
    w.play(60);
    Picture a, b;
    w.next(&a);
    int land = 0, water = 0;
    for (int i = 0; i < 150; ++i, a.swap(b)) {
        w.next(&b);
        land = std::max(land, differs(a, b, 0, 249));
        water = std::max(water, differs(a, b, 249, 480));
    }
    printf("from picture to picture at most %d art px of the land, %d of the water\n", land, water);
    CHECK(land < 320 * 83 / 12, "the land jumps: %d", land);
    CHECK(water < 320 * 77 / 4, "the water jumps: %d", water);
}

static void testRest() {
    Water w;
    w.in.echo = w.in.room = w.in.sway = 0.5f;
    w.play(150);
    w.in.playing = false;
    w.play(100);
    Picture a, b;
    w.next(&a);
    w.play(30);
    w.next(&b);
    CHECK(differs(a, b) == 0, "three seconds past STOP it still moves: %d art px", differs(a, b));
    w.in.pan = 0.5f;
    w.play(15);
    w.next(&b);
    CHECK(differs(a, b) > 150, "at rest a knob is seen too");
}

// Stopped, a note every quarter second for a second, a rest longer than any page waits, and one more
static void testByHand() {
    const auto up = [] { return reinterpret_cast<const uint8_t*>(&gWaves.a); };   // the land's heights come first
    const auto columns = [&] { return std::count_if(up(), up() + kWidth / 3, [](uint8_t v) { return v > 60; }); };
    Water w;
    w.in.playing = false;
    Picture calm, p;
    w.next(&calm);
    const auto tap = [&](int pictures) {
        w.in.playing = true;   // (only this rig's sound)
        for (int i = 0; i < pictures; ++i) {
            w.in.nowMs += 33;
            w.sound((int)(spectrum::kRate * 0.033f));
            w.in.ring = w.ring;
            w.in.head = (int)((size_t)w.at % spectrum::kSamples);
            w.in.loud = 0.4f;
            w.in.playing = false;
            Canvas cv(arena, sizeof arena);
            cv.begin(w.still);
            scenes::scope(cv, w.in);
            w.in.playing = true;
        }
        w.in.playing = false;
    };
    tap(30);
    const auto first = columns();
    w.next(&p);
    CHECK(first > 15, "a second played by hand, stopped, leaves %d columns of land", (int)first);
    CHECK(differs(calm, p, 0, 249) > 150, "and it is seen: %d art px", differs(calm, p, 0, 249));
    w.play(60);
    const auto rested = columns();
    w.play(30);
    CHECK(columns() == rested, "in silence the boat lies still");
    w.in.nowMs += 5000;
    tap(30);
    CHECK(columns() > first + 10, "a note after a rest goes on from the last: %d columns, then %d", (int)first,
          (int)columns());
}

static void testLaneChange() {
    Water w;
    w.loud = 0.8f;
    w.decays = 1.0f;
    w.play(160);
    Picture a, b;
    w.next(&a);
    w.in.lane = 4;
    w.in.c = app::kPartHex[4];
    memset(w.ring, 0, sizeof w.ring);   // its ring begins empty (fx/lane/LaneScope.h)
    int most = 0;
    for (int i = 0; i < 12; ++i, a.swap(b)) {
        w.next(&b);
        most = std::max(most, differs(a, b, 270, 480));
    }
    printf("a lane change moves at most %d art px of the water\n", most);
    CHECK(most < 320 * 70 / 4, "the wave jumps as the lane changes: %d", most);
}

static int highest(const Picture& p, const Picture& calm) {   // the row of the first thing over a calm sea
    for (int i = 0; i < 249 * kWidth; ++i)
        if (p[(size_t)i] != calm[(size_t)i]) return i / kWidth;
    return 249;
}

static void testTwoLaneChanges() {   // the second while the first lane's land still sinks
    Water w;
    w.loud = 0.0f;
    Picture calm, p;
    w.next(&calm);
    Water v;
    v.loud = 0.9f;
    v.decays = 3.0f;
    v.play(100);
    v.next(&p);
    int was = highest(p, calm);
    v.loud = 0.0f;
    for (int i = 0; i < 14; ++i) {
        if (i == 0 || i == 6) {
            ++v.in.lane;
            v.in.c = app::kPartHex[v.in.lane];
            memset(v.ring, 0, sizeof v.ring);
        }
        v.next(&p);
        const int row = highest(p, calm);
        // (under it is the boat)
        if (row < 210) CHECK(row >= was, "after the second lane change the land rises from row %d to %d", was, row);
        was = row;
    }
}

static void testSlow() {   // 40 BPM: the boat needs longer for a column than a picture takes
    for (const int ms : {16, 25, 33}) {
        Water w;
        w.in.bpm = 40.0f;
        int lost = 0, hits = 0;
        double at = 0.0;
        Picture calm, p;
        for (int hit = 0; hit < 24; ++hit) {
            gWaves.key = 0;
            const double from = at, tick = from + 0.4 + 0.0071 * hit;   // between two pictures
            for (int f = 0; f < 1300 / ms; ++f) {
                const int n = (int)(spectrum::kRate * 0.001f * (float)ms);
                static int16_t ring[spectrum::kSamples];
                memmove(ring, ring + n, sizeof ring - (size_t)n * sizeof ring[0]);
                for (int i = 0; i < n; ++i) {
                    const double t = at + i / (double)spectrum::kRate - tick;
                    ring[spectrum::kSamples - n + i] =
                        t >= 0.0 && t < 0.02 ? (int16_t)(20000.0 * sin(6.283185 * 400.0 * t)) : 0;
                }
                at += n / (double)spectrum::kRate;
                w.in.nowMs += (uint32_t)ms;
                w.in.ring = ring;
                w.in.head = 0;
                w.in.through = (float)(fmod(at, 12.0) / 12.0);
                Canvas cv(arena, sizeof arena);
                cv.begin(w.still);
                scenes::scope(cv, w.in);
            }
            // the land's heights come first in the scratch
            const uint8_t* const up = reinterpret_cast<const uint8_t*>(&gWaves.a);
            ++hits;
            lost += *std::max_element(up, up + kWidth / 3) < 100;
        }
        CHECK(!lost, "%d of %d hits leave no land at 40 BPM, %d ms a picture", lost, hits, ms);
    }
}

static void testLight() {   // a hill is lit on the side the sun is
    const auto one = [&](float pan) {
        return after([](Water& w) { w.decays = 3.0f; }, [=](Water& w) { w.in.pan = pan; });
    };
    const Picture left = one(-1.0f), right = one(1.0f);
    const int n = differs(left, right, 130, 215);   // over the sun itself: only hills are there
    CHECK(n > 100, "the hills turn over with the sun: %d art px", n);
    printf("the hills turn over with the sun: %d art px\n", n);
}

static void testUnheard() {   // LEVEL at OFF, or another lane alone
    const auto unheard = [](Water& w) { w.in.gain = -60.0f; };
    const Picture calm = after(
                      [&](Water& w) {
                          unheard(w);
                          w.loud = 0.0f;
                      },
                      [](Water&) {}),
                  off = after(unheard, [](Water&) {});
    int n = 0;
    for (int i = 0; i < 480 * kWidth; ++i) n += calm[(size_t)i] != off[(size_t)i];
    CHECK(n < 60 * 9, "a lane that isn't heard still moves %d art px", n / 9);   // (the boat may ride a little)
}

static void testNothing() {
    Water w;
    w.next();
    scenes::ScopeIn in = w.in;
    in.ring = nullptr;   // a lane whose sound can't be read
    Canvas cv(arena, sizeof arena);
    for (int i = 0; i < 20; ++i) {
        in.nowMs += 33;
        in.lane = i % app::kSounds;
        in.bpm = i & 1 ? 20.0f : 300.0f;
        in.gain = i & 1 ? -90.0f : 12.0f;
        cv.begin(w.still);
        scenes::scope(cv, in);
        CHECK(!cv.overflowed(), "it fits the list");
    }
}

// However far on the ring is
static void testStill() {
    for (const float hz : {55.0f, 110.0f, 261.6f, 587.3f, 880.0f, 1318.5f, 2793.8f}) {
        static int16_t ring[spectrum::kSamples];
        Trace t;
        t.begin();
        double at = 0.0;
        float was[Trace::kPoints] = {}, most = 0.0f;
        for (int p = 0; p < 90; ++p) {
            at += 33.0 * spectrum::kRate / 1000.0;
            for (int i = 0; i < spectrum::kSamples; ++i) {
                const double w = 6.283185307 * (double)hz * (at + i) / spectrum::kRate;
                ring[i] = (int16_t)(9000.0 * (sin(w) + 0.4 * sin(2.0 * w)));
            }
            t.hear(ring, 0, 33.0f);
            int16_t y[kWidth];
            t.across(y, 10000.0f);
            for (int i = 0; i < Trace::kPoints; ++i) {
                const float v = (float)y[i * 5] / 10000.0f;
                if (p > 60) most = std::max(most, fabsf(v - was[i]));
                was[i] = v;
            }
        }
        int crossings = 0;
        for (int i = 1; i < Trace::kPoints; ++i) crossings += was[i - 1] <= 0.0f && was[i] > 0.0f;
        printf("%.0f Hz: %d cycles, moves %.2f of its height at most\n", (double)hz, crossings, (double)most);
        CHECK(most < (hz < 2000.0f ? 0.2f : 0.3f), "%.0f Hz does not hold still: %.2f of its height", (double)hz,
              (double)most);
        CHECK(crossings >= 1 && crossings <= 16, "%.0f Hz shows %d cycles", (double)hz, crossings);
        CHECK(t.tall() > 0.9f, "a steady tone stands at its full height");
    }
}

int main() {
    testStill();
    testNothing();
    testUnheard();
    testLaneChange();
    testLight();
    testTwoLaneChanges();
    testSlow();
    testRest();
    testByHand();
    testNoJump();
    testColours();
    testKnobs();
    return done();
}
