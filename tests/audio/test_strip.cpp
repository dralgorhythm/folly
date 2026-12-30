// audio/Strip.h alone. Every sample played says when it was played, so a read of the wrong place shows.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include "audio/KeepLast.h"
#include "audio/Strip.h"

namespace {
int gChecks = 0, gFail = 0;
void ok(bool c, const std::string& what) {
    ++gChecks;
    if (!c) {
        ++gFail;
        printf("FAIL %s\n", what.c_str());
    }
}

constexpr int kBlock = 32, kRate = 44100;
constexpr uint32_t kBar = 1000 * kBlock;

// 15 bits of a number that is another at every place near it
int16_t voice(uint32_t t, float level) {
    uint32_t h = t * 2654435761u;
    h ^= h >> 15;
    const float x = (float)(int)(h % 65535u - 32767) / 32767.0f;
    return (int16_t)(x * level * 32767.0f);
}

struct Rig {
    audio::Strip strip;
    std::vector<int16_t> own, room;
    std::map<uint32_t, int16_t> was;   // by place, as last written
    uint32_t played = 0;
    int bar = -1;
    double toLine = 0, barLen = kBar;
    bool playing = true;
    int late = 0;
    explicit Rig(uint32_t frames) : own(audio::Strip::kOwn), room(frames) {
        strip.init(own.data(), kRate);
        if (frames) strip.lend(room.data(), frames);
    }
    void block(float level) {
        BarNow now;
        now.playing = playing;
        if (playing) {
            if (toLine < kBlock) now.at = (int)toLine, now.bar = ++bar, toLine += barLen;
            toLine -= kBlock;
        }
        float x[kBlock];
        int16_t in[kBlock];
        for (int i = 0; i < kBlock; ++i)
            in[i] = voice(played++, level), x[i] = ((float)in[i] + (in[i] < 0 ? -0.25f : 0.25f)) / 32767.0f;
        const uint32_t from = strip.end();
        strip.block(x, kBlock, now, late);
        // a step back happens on the line, or after the block
        const uint32_t moved = from + kBlock - strip.end();
        const int line = now.playing && now.at >= 0 ? now.at + late : 0;
        for (int i = 0; i < kBlock; ++i)
            was[playing && moved && i >= line ? from + (uint32_t)i - moved : from + (uint32_t)i] = in[i];
    }
    void bars(double n, float level) {
        for (int b = (int)(n * kBar / kBlock); b > 0; --b) block(level);
    }
    // everything it says it holds is what was played there
    bool honest() const {
        for (uint32_t ago = strip.held(); ago; --ago) {
            const uint32_t at = strip.end() - ago;
            const auto w = was.find(at);
            if (!strip.holds(at) || w == was.end() || strip.ring()[strip.index(at)] != w->second) return false;
        }
        return !strip.holds(strip.end()) && !strip.holds(strip.end() - strip.held() - 1);
    }
    int16_t sample(uint32_t at) const { return strip.ring()[strip.index(at)]; }
};

void places() {
    for (const uint32_t frames : {0u, 5 * kBar + 77, 9 * kBar}) {
        Rig r(frames);
        bool all = true;
        for (int i = 0; i < 12; ++i) {
            r.bars(1.3, i % 5 < 2 ? 0.3f : 0.0f);
            all = all && r.honest();
        }
        r.playing = false;
        for (int i = 0; i < 12; ++i) {
            r.bars(0.9, i % 6 < 1 ? 0.3f : 0.0f);
            all = all && r.honest();
        }
        ok(all, "it holds what it says, over wraps, rests and STOP, with " + std::to_string(frames) + " frames lent");
    }
    Rig r(5 * kBar);
    uint32_t before = r.strip.end();
    bool round = false;
    while (!round) {
        r.block(0.3f);
        round = r.strip.end() < before;
        before = r.strip.end();
        if (r.was.size() > 6 * kBar) r.was.erase(r.was.begin(), std::next(r.was.begin(), 32));
    }
    // the map's order breaks at the turn: start it anew
    r.was.clear();
    r.bars(6, 0.3f);
    ok(r.honest() && r.strip.held() == 5 * kBar, "the count goes round and nothing is lost");
}

void rests() {
    Rig r(9 * kBar + 77);
    r.bars(6, 0.3f);
    const uint32_t end = r.strip.end(), last = r.strip.line(r.strip.lines() - 1).at;
    std::vector<int16_t> phrase;
    for (uint32_t at = last; at != end; ++at) phrase.push_back(r.sample(at));
    r.bars(40.5, 0.0f);
    bool same = true;
    for (uint32_t i = 0; i < phrase.size(); ++i)
        same = same && r.strip.holds(last + i) && r.sample(last + i) == phrase[i];
    ok(same && r.honest(), "forty silent bars later the phrase is where it was, sample for sample");
    const int n = r.strip.lines();
    ok(r.strip.line(n - 1).bar == 46 && !r.strip.line(n - 1).loud, "its last line is the song's bar now");
    r.bars(1.5, 0.3f);
    ok(r.strip.line(r.strip.lines() - 2).loud && r.strip.line(r.strip.lines() - 1).bar == 47,
       "and new bars go on from there");

    Rig hiss(9 * kBar + 77);
    hiss.bars(2, 0.003f);
    hiss.bars(4, 0.3f);
    const uint32_t from = hiss.strip.line(2).at;
    hiss.bars(40, 0.003f);
    ok(hiss.strip.holds(from), "hiss is no sound: it rests over it");
    hiss.bars(12, 0.02f);
    ok(!hiss.strip.holds(from), "a quiet instrument is one: it doesn't");

    Rig off(9 * kBar + 77);
    off.playing = false;
    off.bars(1, 0.3f);
    const uint32_t first = off.strip.end() - kBar;
    off.bars(60, 0.0f);
    ok(off.strip.holds(first) && off.honest(), "stopped, it rests a second at a time");
}

void rows() {
    Rig r(9 * kBar + 77);
    r.late = 96;
    r.bars(5.5, 0.3f);
    bool even = r.strip.lines() == 6;
    for (int i = 1; i < r.strip.lines(); ++i) even = even && r.strip.line(i).at - r.strip.line(i - 1).at == kBar;
    ok(even && r.sample(r.strip.line(0).at) == voice(96, 0.3f), "a line is where its sound came in");
    r.bars(20, 0.3f);
    ok(r.strip.lines() == audio::Strip::kLines, "it keeps eight whole bars and the one coming in");
    r.bar = 3;
    r.bars(1, 0.3f);
    ok(r.strip.lines() == 1 && r.strip.line(0).bar == 4, "the song went elsewhere: a new row");

    Rig clock(9 * kBar + 77);   // an outside clock, 2 ms out one way and the other
    for (int i = 0; i < 6; ++i) {
        clock.barLen = kBar + (i % 2 ? 50.0 : -40.0);
        clock.bars(1, 0.3f);
    }
    ok(clock.strip.lines() >= 6, "a clock that wavers doesn't end the row");
    clock.barLen = kBar * 0.98;   // 120 to 122
    clock.bars(3.2, 0.3f);
    bool one = clock.strip.lines() >= 3;
    for (int i = 1; i < clock.strip.lines(); ++i)
        one = one && abs((int)(clock.strip.line(i).at - clock.strip.line(i - 1).at) - (int)(kBar * 0.98)) < 60;
    ok(one, "a tempo turned by hand does: the row has one length");

    Rig stop(9 * kBar + 77);
    stop.bars(3.5, 0.3f);
    stop.playing = false;
    stop.bars(2, 0.0f);
    ok(stop.strip.lines() == 4, "after STOP the bars played are still known");
    stop.playing = true;
    stop.bar = -1;
    stop.toLine = 0;
    stop.bars(0.5, 0.3f);
    ok(stop.strip.lines() == 1, "PLAY begins a new row");
}

void lending() {
    Rig r(5 * kBar);
    r.bars(3, 0.3f);
    r.strip.lend(nullptr, 0);
    r.was.clear();
    ok(!r.strip.held() && !r.strip.lines() && r.strip.size() == audio::Strip::kOwn,
       "taken back, it is empty and has its own");
    r.bars(1.5, 0.3f);
    ok(r.honest() && r.strip.held() == audio::Strip::kOwn, "which goes on with the sound of now");
    r.strip.freeze(true);
    const uint32_t end = r.strip.end();
    r.block(0.3f);
    ok(r.strip.end() == end, "frozen, nothing comes in");
    r.strip.lend(r.room.data(), 5 * kBar);
    r.was.clear();
    float bad[kBlock];
    for (float& v : bad) v = NAN;
    r.strip.block(bad, kBlock, BarNow{}, 0);
    ok(r.strip.held() == kBlock && r.sample(r.strip.end() - 1) == 0,
       "lent again it hears again, and no sane number is silence");
}

using audio::Kept;
using audio::Strip;

// The strip holds a lane 12 dB lower than the line input, and every place on it tells how it is held
void lanesAreLower() {
    Rig r(12 * kBar);
    const auto feed = [&](bool lane, float x) {
        r.strip.turn(1.0f, r.strip.whole(r.strip.end()) > 1.0f ? 3 : -1);
        r.strip.ofLane(lane);
        const uint32_t from = r.strip.end();
        for (int b = 0; b < 100; ++b) {
            float in[kBlock];
            for (float& v : in) v = x;
            r.strip.block(in, kBlock, BarNow{}, 0);
        }
        return from;
    };
    const auto reads = [&](uint32_t at, float x) {
        return r.strip.holds(at) &&
            fabsf((float)r.strip.ring()[r.strip.index(at)] / 32767.0f * r.strip.whole(at) - x) < 2e-4f;
    };
    r.bars(0.1, 0.3f);
    const uint32_t a = feed(true, 3.2f), b = feed(false, 0.5f), c = feed(true, 0.5f);
    ok(reads(a, 3.2f) && reads(b - 1, 3.2f), "a lane 10 dB over full scale is whole");
    ok(reads(b, 0.5f) && reads(c - 1, 0.5f) && r.strip.ring()[r.strip.index(b)] == 16383,
       "the line input is as it was");
    ok(reads(c, 0.5f) && reads(r.strip.end() - 1, 0.5f), "and each part is read as it was heard");
    const uint32_t d = feed(false, 0.4f), e = feed(true, 0.3f);
    ok(reads(d, 0.4f) && reads(e, 0.3f) && reads(c, 0.5f), "after another turn too");
    bool right = true;
    for (uint32_t at = r.strip.end() - r.strip.held(); at != r.strip.end(); at += 16)
        right = right && r.strip.whole(at) == ((at - b) < c - b || (at - d) < e - d ? 1.0f : Strip::kLaneWhole);
    ok(right && !r.strip.holds(a - 1), "of more turns than it notes, no part is read at another's level");
    for (int i = 0; i < 6; ++i) feed(true, 0.2f);
    ok(r.strip.holds(d) && reads(d, 0.4f), "lanes beside each other are taken for one before that");
}

// What KEEP LAST gives: `from` is the sample played at its beginning
bool plays(const Kept& k, uint32_t from, uint32_t frames, float level) {
    for (uint32_t i = 0; i < frames; ++i)
        if (k.at[i] != voice(from + i, level)) return false;
    return true;
}

// Folly hears another thing from the middle of a bar on
void levelsParts() {
    for (const bool beside : {true, false}) {
        Strip::Last l;
        Kept k;
        Rig r(0);
        constexpr uint32_t kRing = 9 * kBar + 77;
        std::vector<int16_t> pool(500 + kRing), room(8 * kBar);
        r.strip.lend(pool.data() + 500, kRing);
        r.bars(2, 0.3f);
        r.strip.turn(9.0f, 7);   // long gone
        r.strip.ofLane(true);
        r.bars(8.5, 0.3f);
        r.strip.turn(0.25f, 2);
        const uint32_t turned = r.played - 5 * kBar;
        r.bars(2.8, 0.3f);
        ok(r.strip.last(true, true, l) && l.bars == 8 && l.firstBar == 5, "eight bars, of two things");
        if (beside) copyLast(r.strip, l, room.data(), k);
        else r.strip.freeze(true), takeRing(r.strip, l, pool.data() + 500, pool.data(), k);
        int lane = 4;
        ok(levelParts(l, 0.5f, lane, k) == 0.5f * Strip::kLaneWhole && lane == 4,
           "the louder one's gain is left, and it is of the last");
        bool same = true;
        for (uint32_t i = 0; i < 8 * kBar; ++i) {
            const float was = (float)(voice(5 * kBar + i, 0.3f) / 4);   // as a lane is held
            same = same && k.at[i] == (int16_t)(i < turned ? was * 0.5f : was);
        }
        ok(same, "each sample by its own thing's gain");
    }
    Rig r(9 * kBar + 77);
    r.bars(4.2, 0.3f);
    r.strip.turn(0.25f, 2);
    std::vector<int16_t> room(8 * kBar);
    Strip::Last l;
    Kept k;
    int lane = -1;
    ok(r.strip.last(true, true, l) && copyLast(r.strip, l, room.data(), k) && levelParts(l, 1.0f, lane, k) == 0.0f &&
           lane == 2 && plays(k, 0, 4 * kBar, 0.3f),
       "turned after its last bar: all of it is of what was heard before, untouched");
    for (int i = 0; i < 6; ++i) r.bars(0.1, 0.3f), r.strip.turn(1.0f, i);
    ok(r.strip.last(true, true, l) && l.turns == Strip::kTurns && l.turn[0].lane == 2, "of many turns the last ones");
}

// The knob goes over more lanes than the strip notes: the four bars before are still the first lane's
void sweptOver() {
    for (int to = 2; to <= 12; ++to) {
        Rig r(9 * kBar + 77);
        r.strip.ofLane(true);
        r.bars(4.1, 0.3f);
        for (int lane = 1; lane < to; ++lane) r.strip.turn(lane == 1 ? 0.1f : 0.8f, lane), r.bars(0.05, 0.3f);
        std::vector<int16_t> room(8 * kBar);
        Strip::Last l;
        Kept k;
        int lane = to;
        ok(r.strip.last(true, true, l) && copyLast(r.strip, l, room.data(), k), "there are bars");
        ok(levelParts(l, 0.8f, lane, k) == 0.0f && lane == 1 && plays(k, 0, 1000, 0.3f / Strip::kLaneWhole),
           "HEARS swept from lane 1 to " + std::to_string(to) + ": the take is of lane " + std::to_string(lane));
    }
}

void keepsBars() {
    Strip::Last l;
    Kept k;
    for (const bool beside : {true, false}) {
        const std::string how = beside ? ", beside the strip" : ", in the strip's own room";
        Rig r(0);
        constexpr uint32_t kRing = 9 * kBar + 77;
        std::vector<int16_t> pool(500 + kRing);
        r.strip.lend(pool.data() + 500, kRing);
        r.bars(13.3, 0.3f);
        std::vector<int16_t> room(8 * kBar);
        ok(r.strip.last(true, true, l) && l.bars == 8 && l.firstBar == 5, "the last eight whole bars" + how);
        if (beside) {
            r.strip.stay(true);
            ok(copyLast(r.strip, l, room.data(), k), "copied");
        } else {
            r.strip.freeze(true);
            takeRing(r.strip, l, pool.data() + 500, pool.data(), k);
            ok(k.at == pool.data(), "it begins where the samples end");
        }
        ok(k.bars == 8 && k.firstBar == 5 && k.line[8] == 8 * kBar && plays(k, 5 * kBar, 8 * kBar, 0.3f),
           "sample for sample" + how);
    }
    {
        Rig r(9 * kBar + 77);
        r.bars(12.5, 0.3f);
        std::vector<int16_t> room(8 * kBar);
        r.strip.last(true, true, l);
        r.strip.stay(true);
        r.bars(1.7, 0.3f);   // it goes on faster than the copy
        const bool some = copyLast(r.strip, l, room.data(), k);
        ok(some && k.bars > 4 && k.bars < 8 && k.firstBar == 4 + 8 - k.bars && k.line[0] == 0 &&
               k.line[k.bars] == (uint32_t)k.bars * kBar && plays(k, (uint32_t)k.firstBar * kBar, k.line[k.bars], 0.3f),
           "what was written over is left out, by whole bars: " + std::to_string(k.bars));
        r.bars(9, 0.3f);
        ok(!copyLast(r.strip, l, room.data(), k), "all of it written over: nothing");
    }
    {
        Rig r(9 * kBar + 77);
        r.bars(0.7, 0.3f);
        ok(!r.strip.last(true, true, l), "no whole bar yet: nothing");
        r.bars(3, 0.3f);
        ok(r.strip.last(true, true, l) && l.bars == 3, "then as many as there are");
        r.bars(40, 0.0f);
        std::vector<int16_t> room(8 * kBar);
        ok(r.strip.last(true, true, l) && copyLast(r.strip, l, room.data(), k) && l.bars == 4 &&
               plays(k, 0, 3 * kBar, 0.3f),
           "forty silent bars later they are still there");
        r.strip.stay(true);
        const uint32_t end = r.strip.end();
        r.bars(3, 0.0f);
        ok(r.strip.end() - end == 3 * kBar, "it takes no step back while it is copied");
        r.strip.stay(false);
        r.bars(1.5, 0.3f);
        ok(r.strip.last(true, true, l) && l.firstBar + l.bars == 48, "and a new bar is the last");
    }
    {
        Rig r(3 * kBar + 77);
        r.bars(9.2, 0.3f);
        ok(r.strip.last(true, true, l) && l.bars == 2 && l.firstBar == 7, "a short strip gives what it holds");
        r.bar = 20;
        r.bars(2.0, 0.3f);
        ok(r.strip.last(true, true, l) && l.bars == 1 && l.firstBar == 21,
           "the song went elsewhere: only the bars since");
    }
    {
        Rig r(12 * kBar);
        r.bars(5.5, 0.3f);
        r.playing = false;
        r.bars(6, 0.0f);
        ok(r.strip.last(true, false, l) && l.bars == 5, "after STOP: the bars played before it");
        ok(r.strip.last(false, false, l) && !l.bars, "FREE: the one sound");
    }
}

void keepsOne() {
    Strip::Last l;
    Kept k;
    Rig r(9 * kBar + 77);
    ok(!r.strip.last(false, false, l), "nothing was played: nothing");
    r.playing = false;
    r.bars(3, 0.001f);
    ok(!r.strip.last(true, false, l), "hiss is nothing either");
    r.bars(1, 0.3f);   // an older sound
    r.bars(3, 0.001f);
    const uint32_t from = r.played;
    r.bars(1, 0.3f);
    r.bars(0.5, 0.001f);   // a breath
    r.bars(1, 0.3f);
    r.bars(30, 0.001f);
    std::vector<int16_t> room(9 * kBar);
    ok(r.strip.last(true, false, l) && !l.bars && copyLast(r.strip, l, room.data(), k),
       "stopped: the last thing played");
    const uint32_t before = kRate / 20, frames = k.line[1];
    ok(frames >= 5 * kBar / 2 + before && frames <= 5 * kBar / 2 + before + kRate / 2 + kBlock,
       "with its breath in it, and no more than half a second after: " + std::to_string(frames));
    Kept body = k;
    body.at += before;
    ok(plays(body, from, kBar, 0.3f), "from 50 ms before it began");
}
// The input's hiss: -63 dB, with some of the mains' hum. A gate over it takes nothing of what is played.
void hush() {
    constexpr int kSecs = 9, kAll = kSecs * kRate / kBlock * kBlock, kFrom = 3 * kRate;
    const auto pluck = [](int i, float peak, float hz) {
        const float t = (float)(i - kFrom) / kRate;
        return t < 0.0f ? 0.0f : peak * std::min(t * 200.0f, 1.0f) * expf(-t * 2.0f) * sinf(6.2831853f * hz * t);
    };
    for (const bool gated : {false, true})
        for (const float hz : {41.0f, 330.0f}) {
            std::vector<int16_t> own(audio::Strip::kOwn), room((size_t)kAll + kBlock);
            std::vector<float> in((size_t)kAll);
            audio::Strip strip;
            strip.init(own.data(), kRate);
            strip.lend(room.data(), (uint32_t)room.size());
            strip.stay(true);
            strip.gate(gated);
            uint32_t seed = 1;
            const auto any = [&] { return (float)(int32_t)(seed = seed * 1664525u + 1013904223u) / 2147483648.0f; };
            for (int i = 0; i < kAll; ++i)
                in[(size_t)i] = (any() + any() + any()) * 0.0007f +
                    0.0003f * sinf(6.2831853f * 60.0f * (float)i / kRate) + pluck(i, 0.03f, hz);
            for (int i = 0; i < kAll; i += kBlock) strip.block(&in[(size_t)i], kBlock, BarNow{}, 0);
            // its error against the input, and what is left of it, in dB over the samples from a to b seconds
            const auto db = [&](double a, double b, bool error) {
                double sum = 0;
                const int from = (int)(a * kRate), to = std::min((int)(b * kRate), kAll);
                for (int i = from; i < to; ++i) {
                    const double x = room[(size_t)i] / 32767.0 - (error ? in[(size_t)i] : 0.0f);
                    sum += x * x;
                }
                return 10 * log10(sum / (to - from) + 1e-12);
            };
            const std::string at = " (" + std::to_string((int)hz) + " Hz)";
            if (!gated) {
                ok(db(0, kSecs, true) < -90, "no gate: all of it" + at);
                continue;
            }
            ok(db(1.5, 2.9, false) < -110, "silence is silent" + at + ": " + std::to_string(db(1.5, 2.9, false)));
            ok(db(3.0, 3.02, true) < -65,
               "a soft note keeps its start" + at + ": " + std::to_string(db(3.0, 3.02, true)));
            ok(db(3.02, 3.9, true) < -90, "and its body" + at + ": " + std::to_string(db(3.02, 3.9, true)));
            ok(db(3.9, 5.5, true) < -60, "and its tail" + at + ": " + std::to_string(db(3.9, 5.5, true)));
            ok(db(7.5, 8.9, false) < -110, "and then it's silent again" + at);
            double jump = 0;   // of the gate's gain alone, where it falls
            for (int i = 4 * kRate; i < kAll; ++i) {
                const auto off = [&](int k) { return room[(size_t)k] / 32767.0 - in[(size_t)k]; };
                jump = std::max(jump, fabs(off(i) - off(i - 1)));
            }
            ok(jump < 0.006, "and it falls with no click" + at + ": " + std::to_string(jump));
        }
}
}   // namespace

int main() {
    places();
    rests();
    rows();
    lending();
    keepsBars();
    lanesAreLower();
    sweptOver();
    levelsParts();
    keepsOne();
    hush();
    printf("strip: %d checks, %d failed\n", gChecks, gFail);
    return gFail != 0;
}
