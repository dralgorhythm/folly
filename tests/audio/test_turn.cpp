// The order inside one block (audio/Turn.h), with a cable from LINE OUT to LINE IN as long as the board's: when a LIVE
// lane plays what came in, and that the strip and a take have the song's bar lines where its sound comes back.
#include "LivePlayer.h"
#include "audio/Turn.h"

namespace {
constexpr int kLate = 120;   // AudioEngine::kInputLate

struct Board : Player {
    audio::Recorder recorder;
    std::vector<float> wire = std::vector<float>(kLate, 0.0f);   // what LINE IN gets, from the first sample on
    std::vector<long> bars;   // the samples the song's bars begin at
    bool cable = false;

    Board() {
        hearing.listen(audio::Hearing::Line, audio::Hearing::Both);
        line.want(audio::LineIn::Strip, true);
        inst->setStrip(&strip, kLate);
        in.clear(), out.clear();
    }
    void turn() {
        const size_t at = out.size();
        uint32_t rx[2 * kBlock];
        for (int i = 0; i < kBlock; ++i)
            rx[2 * i] = rx[2 * i + 1] =
                (uint32_t)(int32_t)((cable ? wire[at + (size_t)i] : plugged((uint32_t)i)) * 2147483000.0f);
        float l[kBlock], r[kBlock];
        audio::playBlock(inst.get(), line, hearing, recorder, rx, l, r, kBlock, kLate);
        if (const BarNow b = inst->barNow(kBlock); b.at >= 0) bars.push_back((long)at + b.at);
        out.insert(out.end(), l, l + kBlock), wire.insert(wire.end(), l, l + kBlock);
        in.insert(in.end(), line.left(), line.left() + kBlock);
        if (at % (8 * kBlock) == 0) inst->watch(), inst->prebuild();
    }
    void turns(double s) {
        for (int n = (int)(s * kRate / kBlock); n > 0; --n) turn();
    }
};

void inTheSameBlock() {
    Board b;
    b.knob(live::PLAYS) = live::ALWAYS;
    b.inst->lookEverywhere(true);
    b.turns(0.6);
    const size_t at = b.out.size() - 8000;
    ok(b.like(at, (long)at, 1, 4000) > 0.99, "LIVE plays a block's input in that block");
}

void whereTheBarIs() {
    Board b;
    b.cable = true;
    b.pj->sounds[0].mute = 0;
    for (Ground& g : b.pj->grounds) {
        setSource(g.lanes[0], SRC_STEPS);
        for (int s = 0; s < 16; s += 4) {
            StepCore& c = stepAt(g, 0, s);
            setStepOn(c, true);
            c.vel = 120;
        }
    }
    b.turns(0.1);
    b.play();
    std::vector<int16_t> room((size_t)(4 * kRate));
    audio::Recorder::Config c;
    c.source = audio::Recorder::Line;
    c.bars = 1;
    c.late = kLate;
    b.recorder.start(room.data(), (uint32_t)room.size(), c);
    b.turns(6.5);
    ok(b.bars.size() >= 3 && b.strip.lines() >= 2, "bars went by");
    const long end = (long)b.out.size();
    int lines = 0;
    for (int i = 0; i < b.strip.lines(); ++i) {
        const long at = end - (long)(b.strip.end() - b.strip.line(i).at);
        lines += std::count(b.bars.begin(), b.bars.end(), at - kLate) == 1;
    }
    ok(lines == b.strip.lines(),
       "the strip's bar lines are where the bars come back: " + std::to_string(lines) + " of " +
           std::to_string(b.strip.lines()));
    ok(b.recorder.state() == audio::Recorder::Done && b.recorder.frames() == 4 * kBeat, "a bar was taken");
    // the take and what KEEP LAST would keep of the same bar are one sound
    double off = 1.0;
    for (const long bar : b.bars) {
        double d = 0.0;
        for (int i = 0; i < 4 * kBeat; ++i) {
            const long at = bar + kLate + i;
            d = std::max(d, at < end ? fabs((double)room[(size_t)i] / 32767.0 - b.in[(size_t)at]) : 1.0);
        }
        off = std::min(off, d);
    }
    ok(off < 1e-3, "and a take begins where the strip's line is: off by " + std::to_string(off));
}
}   // namespace

int main() {
    inTheSameBlock();
    whereTheBarIs();
    printf("%d checks, %d failed\n", gChecks, gFail);
    return gFail != 0;
}
