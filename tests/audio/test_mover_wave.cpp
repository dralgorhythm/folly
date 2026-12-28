// A mover's waves (firmware/src/audio/MoverWave.h): out of range, a click where cycles join, two lanes at one rate
// drifting apart, a replay that differs, a run that restarts itself or never fades in.
#include <math.h>
#include <stdio.h>
#include <initializer_list>

#include "audio/MoverWave.h"

using namespace audio;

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

const char* const kNames[kWaves] = {"SINE", "TRIANGLE", "SAW", "SQUARE", "PLUCK", "RANDOM", "WANDER"};
constexpr float kInv = 1.0f / 44100.0f;

WaveSet set(Wave w, float skew = 0.5f) {
    WaveSet s;
    s.wave = w;
    s.skew = skew;
    s.cycleTicks = core::kTicksPerBar;
    return s;
}

void range() {
    for (int w = 0; w < kWaves; ++w)
        for (float skew : {0.0f, 0.1f, 0.5f, 0.9f, 1.0f})
            for (int one = 0; one < 2; ++one) {
                WaveSet s = set((Wave)w, skew);
                s.oneWay = one != 0;
                float lo = 9, hi = -9;
                for (uint32_t c = 0; c < 200; ++c)
                    for (int i = 0; i < 100; ++i) {
                        const float v = waveAt(s, {(float)i / 100.0f, c}, 77);
                        lo = v < lo ? v : lo;
                        hi = v > hi ? v : hi;
                    }
                char what[96];
                snprintf(what, sizeof what, "%s, SKEW %.1f, %s: %.3f to %.3f", kNames[w], skew,
                         one ? "one way" : "both ways", lo, hi);
                ok(lo >= (one ? 0.0f : -1.0f) - 1e-4f && hi <= 1.0001f && hi - lo > (one ? 0.6f : 1.2f), what);
            }
}

// No edge anywhere, the join of two cycles included.
void joins() {
    for (Wave w : {Wave::Sine, Wave::Triangle, Wave::Wander, Wave::Random}) {
        const WaveSet s = set(w, w == Wave::Random ? 1.0f : 0.3f);
        float was = waveAt(s, {0.0f, 0}, 5), most = 0;
        for (uint32_t c = 0; c < 50; ++c)
            for (int i = 0; i < 1000; ++i) {
                const float v = waveAt(s, {(float)i / 1000.0f, c}, 5);
                most = fmaxf(most, fabsf(v - was));
                was = v;
            }
        ok(most < 0.02f, kNames[(int)w]);
    }
    // Late in a long song.
    const WaveSet s = set(Wave::Wander);
    float was = waveAt(s, {0.0f, 3000000000u}, 5), most = 0;
    for (int i = 0; i < 5000; ++i) {
        const float v = waveAt(s, {(float)(i % 1000) / 1000.0f, 3000000000u + (uint32_t)i / 1000u}, 5);
        most = fmaxf(most, fabsf(v - was));
        was = v;
    }
    ok(most < 0.02f, "WANDER after three thousand million cycles");
}

void shapes() {
    ok(near(waveAt(set(Wave::Sine), {0.25f, 0}, 0), 1) && near(waveAt(set(Wave::Sine), {0.75f, 0}, 0), -1),
       "SINE's top and bottom");
    ok(near(waveAt(set(Wave::Sine, 0.2f), {0.1f, 0}, 0), 1) && near(waveAt(set(Wave::Sine, 0.2f), {0.6f, 0}, 0), -1),
       "SKEW leans SINE");
    ok(near(waveAt(set(Wave::Triangle, 0.8f), {0.8f, 0}, 0), 1), "SKEW moves TRIANGLE's top");
    ok(near(waveAt(set(Wave::Saw), {0.0f, 0}, 0), 1) && near(waveAt(set(Wave::Saw), {0.5f, 0}, 0), 0),
       "SAW falls straight at SKEW's middle");
    ok(waveAt(set(Wave::Square, 0.25f), {0.24f, 0}, 0) == 1 && waveAt(set(Wave::Square, 0.25f), {0.26f, 0}, 0) == -1,
       "SQUARE's WIDTH");
    const WaveSet hard = set(Wave::Random, 0.0f);
    ok(waveAt(hard, {0.0f, 9}, 3) == waveAt(hard, {0.99f, 9}, 3) &&
           waveAt(hard, {0.0f, 9}, 3) != waveAt(hard, {0.0f, 10}, 3),
       "RANDOM holds, then changes");
    ok(waveAt(hard, {0.5f, 9}, 3) != waveAt(hard, {0.5f, 9}, 4), "two movers throw their own dice");
}

void song() {
    WaveSet s = set(Wave::Sine);
    s.cycleTicks = 96;
    WavePlace a = songPlace(s, 96 * 7 + 24, 0.0f, 0, kInv);
    ok(a.cycle == 7 && near(a.p, 0.25f), "WITH SONG: the transport says where");
    ok(near(songPlace(s, 96 * 7 + 24, 0.5f, 0, kInv).p, 24.5f / 96), "and the part of a tick");
    s.phase = 0.9f;
    a = songPlace(s, 96 * 7 + 24, 0.0f, 0, kInv);
    ok(a.cycle == 8 && near(a.p, 0.15f), "PHASE carries into the next cycle");
    s.phase = 0.0f;
    s.cycleTicks = 0;
    s.hz = 2.0f;
    a = songPlace(s, 0, 0.0f, 44100u * 3600u + 11025u, kInv);
    ok(a.cycle == 7200 && near(a.p, 0.5f, 0.01f), "Hz: an hour in, still in its place");
}

void runs() {
    WaveSet s = set(Wave::Sine);
    s.start = WaveStart::EachNote;
    s.cycleTicks = 0;
    s.hz = 5.0f;
    s.fadeSec = 0.1f;
    WaveRun r;
    r.begin(s, 40);
    ok(r.up == 0.0f && r.place().p == 0.0f && r.place().cycle == 40, "a run begins at its start, at nothing");
    for (int i = 0; i < 50; ++i) r.advance(s, 0.001f, 192.0f);
    ok(near(r.up, 0.5f, 0.01f) && near(r.place().p, 0.25f, 0.01f), "FADE rises while the wave runs");
    for (int i = 0; i < 1000; ++i) r.advance(s, 0.001f, 192.0f);
    ok(r.up == 1.0f && r.place().cycle == 45, "FADE stops at the top; cycles are counted");
    s.fadeSec = 0.0f;
    r.begin(s, 0);
    ok(r.up == 1.0f, "no FADE: all of it at once");
    s.cycleTicks = 192;   // one second at 192 ticks a second
    r.begin(s, 0);
    for (int i = 0; i < 250; ++i) r.advance(s, 0.001f, 192.0f);
    ok(near(r.place().p, 0.25f, 0.01f), "a run in beats follows the tempo");
    s.start = WaveStart::Once;
    for (int i = 0; i < 5000; ++i) r.advance(s, 0.001f, 192.0f);
    ok(r.done && r.place().cycle == 0 && r.place().p > 0.99f, "ONCE stops at the end of its cycle");
    s.start = WaveStart::EachNote;
    s.cycleTicks = 0;
    s.hz = 3000.0f;
    r.begin(s, 0);
    r.advance(s, 0.001f, 192.0f);
    ok(r.place().cycle == 3 && r.place().p >= 0.0f && r.place().p < 1.0f,
       "a cycle shorter than a block stays in its range");
}

}   // namespace

int main() {
    range();
    joins();
    shapes();
    song();
    runs();
    printf("mover waves: %d checks, %d failed\n", checks, failed);
    return failed != 0;
}
