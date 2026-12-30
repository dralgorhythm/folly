// LIVE on its own: a strip that hears something made up, and one lane of the engine. Every sample it plays has to be
// one that came in at the time its knobs say. The lane that stays open and the hits on top: tests/audio.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Measure.h"
#include "audio/Marks.h"
#include "audio/Strip.h"
#include "engines/Live.h"

namespace live = engines::live;

namespace {
void ok(bool c, const std::string& what) { ::ok(c, what.c_str()); }

constexpr int kBlock = 32, kRate = 44100, kBar = 2 * kRate, kBeat = kBar / 4;
uint32_t gSeed = 1;
float noise() {
    gSeed = gSeed * 1664525u + 1013904223u;
    return (float)(int32_t)gSeed / 2147483648.0f;
}
float hiss(uint32_t) { return 0.3f * noise(); }

struct Rig {
    audio::Strip strip;
    audio::Marks marks;
    std::vector<int16_t> own = std::vector<int16_t>(audio::Strip::kOwn), ring;
    alignas(16) unsigned char patch[cap::kPatchBytes] = {};
    alignas(16) unsigned char voice[cap::kVoiceBytes] = {};
    int16_t v[live::kParams];
    engines::HitCtx ctx{(float)kRate};
    engines::ModIn mod{};
    std::vector<float> in, out;
    std::function<float(uint32_t)> plugged = hiss;
    std::vector<int> segs = {kBlock};
    uint32_t began = 0;   // the block's first place on the strip
    bool alive = false, fed = true;

    explicit Rig(uint32_t frames, std::initializer_list<std::pair<int, int>> knobs = {}) : ring(frames) {
        strip.init(own.data(), kRate);
        if (frames) strip.lend(ring.data(), frames);
        marks.init(kRate);
        ctx.strip = &strip;
        mod.bar = kBar;
        for (int i = 0; i < live::kParams; ++i) v[i] = live::kDesc.params[i].def;
        for (auto& k : knobs) v[k.first] = (int16_t)k.second;
        compile();
    }
    void compile() { live::kDesc.compile(v, ctx, patch); }
    void turn(int p, int to) {
        v[p] = (int16_t)to;
        compile();
    }
    void run(int samples) {
        for (int b = samples / kBlock; b > 0; --b) {
            float x[kBlock], y[kBlock] = {};
            for (float& f : x) f = plugged((uint32_t)in.size()), in.push_back(f);
            if (fed) {
                strip.block(x, kBlock, BarNow{}, 0);
                marks.block(strip, x, kBlock);
                began = strip.end() - kBlock;
            } else began += kBlock;
            void* one[] = {voice};
            for (int i = 0, k = 0; i < kBlock; ++k) {
                const int n = std::min(segs[(size_t)k % segs.size()], kBlock - i);
                mod.at = began + (uint32_t)i;
                alive = live::kDesc.render(one, 1, patch, mod, y + i, nullptr, n) != 0;
                i += n;
            }
            out.insert(out.end(), y, y + kBlock);
        }
    }
    void hit(int note = -1, int value = 0, int vel = 127) {
        engines::NoteEvent ev{};
        ev.note = (int8_t)note;
        ev.value = (uint8_t)value;
        ev.vel = (uint8_t)vel;
        ev.gate = 1000;
        live::kDesc.start(voice, patch, ev, ctx);
    }
    void open() { live::kDesc.open(voice, patch); }
    // how alike out[at..] and the input are, `from` its first sample there and `dir` its way: -1..1
    double like(long at, long from, int dir, int n) const {
        double xy = 0, xx = 1e-12, yy = 1e-12;
        for (int i = 0; i < n; ++i) {
            const long k = from + dir * i;
            const double x = k >= 0 && k < (long)in.size() ? in[(size_t)k] : 0, y = out[(size_t)(at + i)];
            xy += x * y, xx += x * x, yy += y * y;
        }
        return xy / sqrt(xx * yy);
    }
    double best(long at, long from, int dir, int n = 3000, int by = 40) const {
        double b = 0;
        for (long d = -by; d <= by; ++d) b = std::max(b, like(at, from + d, dir, n));
        return b;
    }
    double loud(long at, int n) const {
        double s = 0;
        for (int i = 0; i < n; ++i) s += out[(size_t)(at + i)] * out[(size_t)(at + i)];
        return 10 * log10(s / n + 1e-20);
    }
    double hz(int n) const {
        double most = 0, f = 0;
        const size_t at = out.size() - (size_t)n;
        for (double q = 100; q < 1000; q += 0.5) {
            double a = 0, b = 0;
            for (int i = 0; i < n; ++i)
                a += out[at + (size_t)i] * cos(q * 2 * M_PI * i / kRate),
                    b += out[at + (size_t)i] * sin(q * 2 * M_PI * i / kRate);
            if (a * a + b * b > most) most = a * a + b * b, f = q;
        }
        return f;
    }
    float jump(long from) const {
        float most = 0;
        for (size_t i = (size_t)from + 1; i < out.size(); ++i) most = std::max(most, fabsf(out[i] - out[i - 1]));
        return most;
    }
    long now() const { return (long)out.size(); }
};

float tone(uint32_t t) { return 0.3f * sinf((float)(6.283185307 * fmod((double)t * 220.0 / kRate, 1.0))); }

void times() {
    for (const std::vector<int>& segs : {std::vector<int>{32}, std::vector<int>{1, 7, 20}}) {
        Rig r(5 * kBar);
        r.segs = segs;
        r.run(kBar + kBeat);
        const int ago[] = {0, kBar / 16, kBar / 8, kBeat, 2 * kBeat, kBar};
        for (int w = live::NOW; w <= live::BAR; ++w) {
            r.turn(live::WHEN, w);
            r.hit();
            const long at = r.now();
            r.run(8000);
            ok(r.like(at + 400, at + 400 - ago[w], 1, 7000) > 0.999,
               std::string(live::kDesc.params[live::WHEN].list[w]) + " to the sample");
        }
        r.turn(live::WHEN, live::BEAT);
        r.turn(live::REVERSE, 1);
        r.hit();
        const long at = r.now();
        r.run(8000);
        ok(r.best(at + 400, at - 400, -1) > 0.98, "backwards from the moment of the hit");
        live::kDesc.release(r.voice);
        r.run(kRate / 5);
        ok(!r.alive && r.loud(r.now() - 1000, 1000) < -100, "let go, it ends");
        r.hit();
        r.run(3200);
        r.strip.lend(nullptr, 0);
        r.run(kRate / 2);
        ok(r.loud(r.now() - 1000, 1000) > -40, "with its room taken it plays what its own ring has");
    }
}

// A lane is held lower on the strip than the line input, and played as it was heard, also after another turn of HEARS
void ofLanes() {
    Rig r(5 * kBar, {{live::WHEN, live::BEAT}});
    r.strip.ofLane(true);
    r.plugged = [](uint32_t t) { return 7.0f * tone(t); };   // 6 dB over full scale
    r.run(kBar);
    r.hit();
    long at = r.now();
    r.run(8000);
    ok(r.like(at + 400, at + 400 - kBeat, 1, 7000) > 0.9999, "a loud lane isn't cut off");
    const double level = r.loud(at + 400, 7000), in = 20 * log10(2.1 / sqrt(2.0));
    r.strip.turn(1.0f, 2);
    r.strip.ofLane(false);
    r.plugged = tone;
    r.hit();
    at = r.now();
    r.run(kBeat);
    ok(fabs(r.loud(at + 400, 7000) - level) < 0.1, "it is as loud once HEARS is turned");
    r.run(kBeat);
    ok(fabs(r.loud(r.now() - 7000, 7000) - (level - 20 * log10(7.0))) < 0.1, "and then the line input as it is");
    ok(level > in && level < in + 2.3, "as loud as it came in: " + std::to_string(level - in));
}

void tuned() {
    for (const uint32_t frames : {0u, (uint32_t)(5 * kBar)})
        for (const int semis : {12, 7, -5, 24}) {
            Rig r(frames, {{live::TUNE, semis * 10}});
            r.plugged = tone;
            r.run(kBeat);
            r.hit();
            r.run(kRate + 3200);
            const double f = r.hz(20000), want = 220 * pow(2, semis / 12.0);
            ok(fabs(f / want - 1) < 0.06, "TUNE " + std::to_string(semis) + ": " + std::to_string(f) + " Hz");
            const double level = r.loud(r.now() - 30000, 30000);
            // a hit at 127 is 2.1 dB over one at 100, as every engine's
            ok(level > -12.4 && level < -10.4, "as loud as it came in: " + std::to_string(level));
            double softest = 0;
            for (long k = r.now() - 30000; k + 512 <= r.now(); k += 128) softest = std::min(softest, r.loud(k, 512));
            ok(softest > level - 0.5, "also where the heads change: " + std::to_string(softest));
        }
}

// a thump, a tock and a hat, a beat apart, twice
float kit(uint32_t t) {
    const int beat = (int)(t / kBeat), in = (int)(t % kBeat);
    if (beat < 1 || beat > 6 || in > kRate / 5) return 0.0f;
    const float x = (float)in / kRate;
    if (beat % 3 == 1) return 0.5f * expf(-20 * x) * sinf(6.2832f * 70 * x);
    if (beat % 3 == 2) return 0.4f * expf(-25 * x) * sinf(6.2832f * 700 * x);
    return 0.5f * expf(-40 * x) * noise() * ((t & 1) ? 1.0f : -1.0f);
}

void sounds() {
    Rig r(5 * kBar);
    r.plugged = kit;
    r.run(9 * kBeat);
    ok(r.strip.marks() == 6, "six sounds, six marks: " + std::to_string(r.strip.marks()));
    const auto plays = [&](int beat) {
        const long at = r.now();
        r.run(4000);
        return r.best(at + 500, beat * kBeat + 500, 1, 2500, 200) > 0.95;
    };
    const std::pair<int, int> want[] = {{live::HIT1, 6}, {live::HIT1 + 1, 5}, {live::HIT1 + 5, 1},
                                        {live::LOW, 4},  {live::MID, 5},      {live::HIGH, 6}};
    for (auto& w : want) {
        r.turn(live::WHEN, w.first);
        r.hit();
        ok(plays(w.second),
           std::string(live::kDesc.params[live::WHEN].list[w.first]) + " plays beat " + std::to_string(w.second));
    }
    r.turn(live::WHEN, live::HIT1 + 7);
    r.run(kRate / 2);
    r.hit();
    r.run(4000);
    ok(!r.alive && r.loud(r.now() - 2000, 2000) < -100, "there is no eighth: silence");

    r.turn(live::WHEN, live::NOW);
    const int second = r.strip.mark(4).number;
    r.hit(-1, second);
    ok(plays(2), "a World's hit plays the mark it names, whatever WHEN says");
    r.run(kBeat);
    ok(!r.alive, "and ends where the next sound begins");
    r.hit(60, 99);
    r.run(4000);
    ok(!r.alive && r.loud(r.now() - 2000, 2000) < -100, "a mark that is gone is silence, never another sound");

    r.turn(live::WHEN, live::MID);
    r.hit(r.ctx.tonic + 12);
    long at = r.now();
    r.run(4000);
    const auto crossings = [&](long from, int n) {
        int c = 0;
        for (int i = 1; i < n; ++i) c += r.out[(size_t)(from + i)] > 0.0f && r.out[(size_t)(from + i - 1)] <= 0.0f;
        return (double)c * kRate / n;
    };
    ok(fabs(crossings(at, 2200) / 1400 - 1) < 0.05,
       "a last sound follows the note: " + std::to_string(crossings(at, 2200)));
    r.hit(r.ctx.tonic + 12, second);
    at = r.now();
    r.run(4000);
    ok(fabs(crossings(at, 2200) / 700 - 1) < 0.05,
       "one that a World names doesn't: " + std::to_string(crossings(at, 2200)));

    // the newest goes on as long as it lasts, until another begins
    Rig s(5 * kBar, {{live::WHEN, live::HIT1}});
    const long next = 4 * kBeat;
    s.plugged = [=](uint32_t t) {
        return t < (uint32_t)kBeat ? 0.0f : t < (uint32_t)next ? 0.2f * tone(t) : 0.5f * noise();
    };
    s.run(2 * kBeat);
    s.hit();
    at = s.now();
    s.run(5 * kBeat);
    ok(s.best(at + 2 * kBeat, 3 * kBeat, 1, 4000, 400) > 0.99, "a held note goes on while it sounds");
    ok(!s.alive && s.loud(at + 3 * kBeat + 400, 4000) < -100, "and the noise that began after it isn't in it");
}

// A last sound held for long, or bent while it is held: the head still stops where the sound does
void held() {
    const auto from = [](uint32_t t) { return t < 20000 ? 0.0f : tone(t); };
    const float usual = 0.3f * 6.2832f * 220 / kRate;
    {
        Rig r(20 * kRate, {{live::WHEN, live::HIT1}});
        r.plugged = from;
        r.run(kBar);
        r.hit();
        const long at = r.now();
        r.run(15 * kRate);
        ok(r.alive && r.loud(r.now() - 8000, 8000) > -20, "held for 15 seconds, it still sounds");
        ok(r.jump(at + 400) < 2 * usual, "without a step: " + std::to_string(r.jump(at + 400)));
    }
    for (const float up : {0.25f, 1.0f}) {
        Rig r(20 * kRate, {{live::WHEN, live::HIT1}});
        r.plugged = from;
        r.run(20000 + kBeat);
        r.hit();
        const long at = r.now();
        r.run(3200);
        for (int i = 1; i <= 20; ++i) r.mod.bend = up * (float)i / 20, r.run(160);
        r.run(4 * kRate);
        ok(r.jump(at + 400) < 5 * usual, "bent up, it meets the input softly: " + std::to_string(r.jump(at + 400)));
    }
    Rig r(20 * kRate, {{live::WHEN, live::HIT1 + 1}});
    r.plugged = [](uint32_t t) { return t / kBeat == 2 ? tone(t) : t / kBeat == 3 ? 0.4f * noise() : 0.0f; };
    r.run(6 * kBeat);
    r.hit();
    const long at = r.now();
    r.run(1600);
    r.mod.bend = 1.0f;
    r.run(kBeat + 4000);
    ok(r.jump(at) < 5 * usual, "bent up, nothing of the next sound is in it: " + std::to_string(r.jump(at)));
    // 40 BPM, two octaves up, backwards: as far as a head ever goes
    Rig s(20 * kRate, {{live::WHEN, live::BAR}, {live::REVERSE, 1}, {live::TUNE, 240}});
    s.plugged = tone;
    s.mod.bar = 6.0f * kRate;
    s.run(18 * kRate);
    s.hit();
    const long b = s.now();
    s.run(12 * kRate);
    double soft = 0;
    for (long i = b + 2000; i + 4000 < s.now(); i += 4000) soft = std::min(soft, s.loud(i, 4000));
    ok(soft > -20, "a slow bar backwards has no hole: " + std::to_string(soft));
}

void smooth() {
    // struck again, turned, tuned, slid and let go: never a step that the sound itself doesn't have
    Rig r(5 * kBar);
    r.plugged = tone;
    r.run(kBar + 3200);
    const long from = r.now();
    const float usual = 0.3f * 6.2832f * 220 / kRate;
    r.hit();
    for (int i = 0; i < 12; ++i) {
        r.run(1600);
        if (i % 3 == 0) r.turn(live::WHEN, i % 6);
        if (i % 3 == 1) r.hit();
        if (i % 3 == 2) r.turn(live::REVERSE, i % 2);
    }
    r.turn(live::REVERSE, 0);
    r.hit();
    for (int i = 0; i < 60; ++i) r.mod.bend = (float)i * 0.01f, r.run(320);
    live::kDesc.release(r.voice);
    r.run(kRate / 4);
    ok(r.jump(from) < 3.5f * usual, "no click: " + std::to_string(r.jump(from)) + " against " + std::to_string(usual));
}

void opened() {
    Rig r(5 * kBar, {{live::PLAYS, live::ALWAYS}});
    ok(live::kDesc.opens(r.patch) == engines::Open::Moves, "ALWAYS: a hit moves the open sound");
    r.run(kBar + 3200);
    r.open();
    long at = r.now();
    r.run(2 * kBar);
    ok(r.like(at + 400, at + 400, 1, 2 * kBar - 800) > 0.999, "it stays open, as it comes in");
    r.open();
    at = r.now();
    r.run(3200);
    ok(r.like(at, at, 1, 3200) > 0.9999, "opened again as it is, not a sample changes");
    r.turn(live::WHEN, live::BEAT);
    r.open();
    at = r.now();
    r.run(6400);
    ok(r.like(at + 400, at + 400 - kBeat, 1, 6000) > 0.999, "a step's own time moves it");
    r.turn(live::WHEN, live::LOW);
    ok(live::kDesc.opens(r.patch) == engines::Open::Adds, "one of the last sounds goes on top of it");
    r.open();
    at = r.now();
    r.run(6400);
    ok(r.like(at + 400, at + 400, 1, 6000) > 0.999, "and the open sound itself is now");
    live::kDesc.release(r.voice);
    r.run(kRate / 5);
    ok(!r.alive, "shut");
    r.turn(live::PLAYS, live::ON_STEPS);
    ok(live::kDesc.opens(r.patch) == engines::Open::No, "ON STEPS has none");
}

void anything() {
    Rig r(3 * kBar);
    uint32_t seed = 7;
    const auto dice = [&](int n) {
        seed = seed * 1664525u + 1013904223u;
        return (int)((seed >> 8) % (uint32_t)n);
    };
    for (int i = 0; i < 3000; ++i) {
        const int k = dice(live::kParams);
        const core::ParamDef& d = live::kDesc.params[k];
        r.turn(k, dice(8) ? d.lo + dice(d.hi - d.lo + 1) : dice(65536) - 32768);
        if (dice(3) == 0) r.hit(dice(128), dice(4) ? 0 : dice(128), dice(128));
        if (dice(9) == 0) r.open();
        if (dice(9) == 0) live::kDesc.release(r.voice);
        if (dice(5) == 0) r.mod.bar = dice(4) ? (float)(20000 + dice(400000)) : 0.0f;
        if (dice(5) == 0) r.mod.intoBar = (float)(dice(400000) - 100000);
        if (dice(4) == 0)
            for (float& l : r.mod.listen) l = (float)(dice(201) - 100) * 0.01f;
        if (dice(4) == 0) r.mod.bend = (float)(dice(481) - 240) * 0.02f;
        if (dice(60) == 0) r.strip.lend(dice(2) ? r.ring.data() : nullptr, (uint32_t)r.ring.size());
        if (dice(4) == 0) r.segs = {1 + dice(32), 1 + dice(32)};
        const bool loudly = dice(3) > 0;
        r.plugged = [=](uint32_t t) { return loudly && t % 9000 < 3000 ? 0.5f * noise() : 0.0f; };
        r.run(320 + dice(4000));
        r.in.clear();
        float most = 0;
        for (float x : r.out) most = std::max(most, fabsf(x));
        if (!(most < 1.5f)) {
            ok(false, "anything goes: " + std::to_string(most));
            return;
        }
        r.out.clear();
    }
    ok(true, "anything goes");
}

// Nobody feeds the strip and the lane plays on: what lies beside the strip's memory never counts.
void stoodStill() {
    constexpr uint32_t kRoom = 3 * kBeat, kBeside = 2 * kBeat;
    for (const int semis : {24, 7, -5, -24}) {
        int differ = 0;
        for (int from = 0; from < 40; ++from) {
            std::vector<int16_t> room[2];
            std::unique_ptr<Rig> r[2];
            for (int k = 0; k < 2; ++k) {
                gSeed = 1;
                room[k].assign(kRoom + 2 * kBeside, (int16_t)(k ? 30000 : 0));
                r[k].reset(new Rig(0, {{live::TUNE, semis * 10}}));
                r[k]->strip.lend(room[k].data() + kBeside, kRoom);
                r[k]->plugged = tone;
                r[k]->run(kRoom + kBeat / 2 + from * 160);
                r[k]->hit();
                r[k]->run(kBeat);
                r[k]->fed = false;
            }
            for (int b = 0; b < 60; ++b) {
                for (auto& it : r) it->run(kBlock);
                // a voice holds places and numbers, no pointer
                if (memcmp(r[0]->voice, r[1]->voice, sizeof r[0]->voice) != 0) ++differ, b = 60;
            }
        }
        ok(!differ,
           "TUNE " + std::to_string(semis) + ", the strip stands still: " + std::to_string(differ) +
               " of 40 read beside it");
    }
}

void descriptor() {
    checkDescriptor(live::kDesc);
    std::vector<IdRow> r;
    for (int i = 0; i < live::kDesc.nParams; ++i)
        r.push_back({"live." + std::to_string(i), live::kDesc.params[i].name});
    const std::string e = checkIdList(here() + "/../core/ids/live.ids", r);
    ok(e.empty(), e);
}
}   // namespace

int main() {
    descriptor();
    times();
    ofLanes();
    tuned();
    sounds();
    held();
    smooth();
    opened();
    stoodStill();
    anything();
    return done();
}
