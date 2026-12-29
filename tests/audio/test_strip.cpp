// audio/Strip.h alone. Every sample played says when it was played, so a read of the wrong place shows.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <map>
#include <string>
#include <vector>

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
}   // namespace

int main() {
    places();
    rests();
    rows();
    lending();
    printf("strip: %d checks, %d failed\n", gChecks, gFail);
    return gFail != 0;
}
