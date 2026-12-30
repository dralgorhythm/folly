// app/Spread.h: a take in bars becomes a lane each for its low, middle and high sounds, and together they play it as it
// was.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "app/Params.h"
#include "app/SampleLib.h"
#include "app/Spread.h"
#include "audio/Instrument.h"
#include "audio/Sounds.h"
#include "audio/Strip.h"
#include "engines/Registry.h"

using namespace app;

namespace {
int gChecks = 0, gFail = 0;
void ok(bool c, const std::string& what) {
    ++gChecks;
    if (!c) {
        ++gFail;
        printf("FAIL %s\n", what.c_str());
    }
}

constexpr int kRate = 44100, kBlock = 32;
uint32_t gSeed = 1;
float noise() {
    gSeed = gSeed * 1664525u + 1013904223u;
    return (float)(int32_t)gSeed / 2147483648.0f;
}
void strike(std::vector<float>& to, double at, int kind) {
    float low = 0.0f;
    for (int i = 0; i < kRate / 3 && (size_t)at + (size_t)i < to.size(); ++i) {
        const float x = (float)i / kRate;
        const float w = noise();
        low += 0.3f * (w - low);
        to[(size_t)at + (size_t)i] += kind == 0 ? 0.6f * expf(-14 * x) * sinf(6.2832f * 60 * x)
            : kind == 1                         ? 0.6f * expf(-22 * x) * (0.6f * sinf(6.2832f * 800 * x) + low * 0.5f)
                                                : 0.35f * expf(-45 * x) * (w - low);
    }
}

struct Beat {
    int bars = 2, bpm = 120, swing = 0;
    std::vector<std::pair<double, int>> hits;   // in steps, and which kind
    std::vector<int16_t> take;
    void play() {
        const double len = kRate * 15.0 / bpm;
        std::vector<float> x((size_t)(bars * 16 * len));
        for (auto& h : hits) {
            const int s = (int)h.first;
            strike(x, (s + (s & 1 ? swing * 0.01 : 0.0) + h.first - s) * len, h.second);
        }
        take.clear();
        for (float v : x) take.push_back((int16_t)lrintf(32000.0f * std::max(-1.0f, std::min(1.0f, v))));
    }
};
// a kick, a snare and hats, some of them off the grid
Beat beat(int swing) {
    Beat b;
    b.swing = swing;
    for (int bar = 0; bar < 2; ++bar) {
        const double at = 16 * bar;
        for (double s : {0.0, 7.0, 10.0}) b.hits.push_back({at + s, 0});
        for (double s : {4.0, 12.3}) b.hits.push_back({at + s, 1});
        for (double s : {2.0, 5.8, 8.6, 14.1}) b.hits.push_back({at + s, 2});
    }
    b.play();
    return b;
}

struct Rig {
    std::unique_ptr<Project> pj{new Project};
    std::unique_ptr<Transport> tp{new Transport};
    std::unique_ptr<SampleLib> lib{new SampleLib};
    std::vector<int16_t> store = std::vector<int16_t>(kFactoryFrames);
    std::unique_ptr<audio::Instrument> in{new audio::Instrument};
    std::unique_ptr<SpreadRoom> room{new SpreadRoom};
    int sample = 0;
    explicit Rig(const Beat& b) {
        buildFactorySamples(*lib, store.data(), store.size());
        makeDefaultProject(*pj);
        pj->bpm = (uint16_t)b.bpm;
        pj->swing = (uint8_t)b.swing;
        defaultFx(pj->fx);
        for (Ground& g : pj->grounds) {
            g.bpm = kFollowBpm, g.swing = kFollowSwing;
            for (StepCore& s : g.steps) setStepOn(s, false);
            for (LaneHead& h : g.lanes) setSource(h, SRC_STEPS);
        }
        sample = lib->count;
        SampleItem& it = lib->items[lib->count++];
        memset(&it, 0, sizeof it);
        strcpy(it.name, "TAKE");
        it.data = b.take.data();
        it.length = (uint32_t)b.take.size();
        it.rate = kRate;
    }
    std::vector<float> play(int samples) {
        in->init(kRate, *pj, *tp, *lib);
        std::vector<float> out;
        float l[kBlock], r[kBlock];
        tp->playing = true, tp->playGen = tp->playGen + 1;
        while ((int)out.size() < samples) {
            in->beginBlock();
            in->render(l, r, kBlock);
            in->watch(), in->prebuild();
            out.insert(out.end(), l, l + kBlock);
        }
        return out;
    }
};

// As RecordMode::keepTake
bool writes(Spread& s, Project& pj, SliceMap& m, const Beat& b, int bars, int swing) {
    if (!s.fits(pj, bars)) return false;
    s.place((uint32_t)b.take.size(), bars, swing);
    for (int g = 0; g < cap::kGrounds; ++g) s.write(pj, m, g);
    return true;
}

void asItWas(int swing) {
    const std::string name = "swing " + std::to_string(swing) + ": ";
    const Beat b = beat(swing);
    Rig r(b);
    Spread s;
    s.listen(b.take.data(), (uint32_t)b.take.size(), kRate, *r.room);
    ok(s.n == (int)b.hits.size() && s.lanes == 3, name + std::to_string(s.n) + " sounds, " + std::to_string(s.lanes));
    auto want = b.hits;
    std::sort(want.begin(), want.end());
    for (int i = 0; i < s.n && i < (int)want.size(); ++i)
        ok(s.sound[i].kind == want[(size_t)i].second,
           name + "sound " + std::to_string(i) + " is of kind " + std::to_string(s.sound[i].kind));
    ok(s.choose(*r.pj, 4, 0) && !s.taken, name + "free lanes");
    SliceMap* m = sliceMapFor(*r.pj, r.sample);
    m->sample = (int16_t)r.sample;
    for (int k = 0; k < s.lanes; ++k) {
        makeSound(r.pj->sounds[s.lane[k]], core::unit::Sampler, engines::paramsOf);
        defaultSampler(r.pj->sounds[s.lane[k]].params);
        audio::sounds::pagesOf(r.pj->sounds[s.lane[k]])[lanePageIndex(PG_SMP)][0] = (int16_t)r.sample;
    }
    ok(writes(s, *r.pj, *m, b, b.bars, swing), name + "written");
    const std::vector<float> out = r.play(3 * (int)b.take.size() + 4096);
    // The second time round, against the take, sixteenth by sixteenth. A tick falls between two samples, so what is
    // compared is the mean of eight: a hiss a sample late is no fault.
    const long len = (long)b.take.size() / (b.bars * 16), n = (long)b.take.size();
    double worst = 1, low = 9, high = 0;
    for (long from = 0; from + len <= n; from += len) {
        double xy = 0, xx = 1e-9, yy = 1e-9;
        for (long i = from; i < from + len - 8; i += 4) {
            double x = 0, y = 0;
            for (long k = i; k < i + 8; ++k) x += b.take[(size_t)k], y += out[(size_t)(n + k)] * 32768.0;
            xy += x * y, xx += x * x, yy += y * y;
        }
        if (xx < 1e8) continue;   // next to silence
        worst = std::min(worst, xy / sqrt(xx * yy));
        low = std::min(low, xy / xx), high = std::max(high, xy / xx);
    }
    ok(worst > 0.8 && high < 1.25 * low,
       name + "the lanes play the take: at worst " + std::to_string(worst) + ", gains " + std::to_string(low) + " to " +
           std::to_string(high));
}

void lanes() {
    const Beat b = beat(0);
    Rig r(b);
    Spread s;
    s.listen(b.take.data(), (uint32_t)b.take.size(), kRate, *r.room);
    const auto busy = [&](int l) { setStepOn(stepAt(r.pj->grounds[2], l, 3), true); };
    for (int l = 0; l < cap::kLanes; ++l)
        if (l != 1 && l != 6) busy(l);
    ok(s.choose(*r.pj, 8, 0) && s.taken && s.lane[0] == 8 && s.lane[1] == 9 && s.lane[2] == 0,
       "two are free: the lane in hand and the next ones");
    ok(s.choose(*r.pj, 8, 1u << 9) && s.lane[1] == 0 && s.lane[2] == 1, "never one that is kept");
    ok(!s.choose(*r.pj, 8, 0x3FC), "too few");
    // locks full: nothing changes
    Ground& g = r.pj->grounds[1];
    for (int st = 0; st < kMaxSteps; ++st)
        for (int k = 0; k < kLocksPerStep; ++k) setLock(g, stepPos(3, st), (uint8_t)k, 1);
    for (int st = 0; st < kMaxSteps; ++st)
        for (int k = 0; k < kLocksPerStep; ++k) setLock(g, stepPos(4, st), (uint8_t)k, 1);
    std::unique_ptr<Project> was{new Project(*r.pj)};
    s.choose(*r.pj, 8, 0);
    SliceMap* m = sliceMapFor(*r.pj, r.sample);
    memcpy(was.get(), r.pj.get(), sizeof *was);
    if (g.nLocks > cap::kGroundLocks - s.n)
        ok(!writes(s, *r.pj, *m, b, 2, 0) && !memcmp(was.get(), r.pj.get(), sizeof *was),
           "no room for its locks: nothing changes");
}

// Longer than a lane's steps: it would play the take cut off, and write on into the next lane
void tooLong() {
    for (const int bars : {Spread::kBarsMost, Spread::kBarsMost + 1, 8}) {
        Beat b;
        b.bars = bars;
        for (int bar = 0; bar < bars; ++bar)
            for (const auto& [s, kind] : {std::pair{0.0, 0}, {4.0, 1}, {8.0, 2}})
                b.hits.push_back({16 * bar + s, kind});
        b.play();
        Rig r(b);
        Spread s;
        s.listen(b.take.data(), (uint32_t)b.take.size(), kRate, *r.room);
        s.choose(*r.pj, 8, 0x7F);   // the last lanes: past them lie the Ground's locks
        SliceMap* m = sliceMapFor(*r.pj, r.sample);
        std::unique_ptr<Project> was{new Project};
        memcpy(was.get(), r.pj.get(), sizeof *was);
        const bool goes = bars <= Spread::kBarsMost, went = writes(s, *r.pj, *m, b, bars, 0);
        ok(s.lanes == 3 && goes == went && goes == s.fits(*was, bars), std::to_string(bars) + " bars on three lanes");
        if (!goes) ok(!memcmp(was.get(), r.pj.get(), sizeof *was), std::to_string(bars) + " bars: nothing changes");
    }
}

void few() {
    Beat b;
    b.hits = {{0.0, 0}, {6.0, 0}, {16.0, 0}, {22.0, 0}};
    b.play();
    Rig r(b);
    Spread s;
    s.listen(b.take.data(), (uint32_t)b.take.size(), kRate, *r.room);
    ok(s.n == 4 && s.lanes == 1, "one kind of sound, one lane: " + std::to_string(s.lanes));
    b.hits.clear();
    b.play();
    s.listen(b.take.data(), (uint32_t)b.take.size(), kRate, *r.room);
    ok(s.n == 0 && !s.choose(*r.pj, 0, 0), "silence makes none");
    // more than a map has cuts for: the loudest stay
    b.bars = 4;
    b.bpm = 100;
    for (int i = 0; i < 64; ++i) b.hits.push_back({(double)i, i % 4 ? 2 : 0});
    b.play();
    s.listen(b.take.data(), (uint32_t)b.take.size(), kRate, *r.room);
    int low = 0;
    for (int i = 0; i < s.n; ++i) low += s.sound[i].kind == 0;
    ok(s.n == kSlices - 1 && low == 16, "of 64 the loudest stay: " + std::to_string(s.n) + ", " + std::to_string(low));
}
}   // namespace

int main() {
    asItWas(0);
    asItWas(30);
    lanes();
    tooLong();
    few();
    printf("%d checks, %d failed\n", gChecks, gFail);
    return gFail != 0;
}
