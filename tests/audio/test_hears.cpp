// A lane heard in place of the line input (Instrument::hearLane, Hearing::Lane): what of it is on the strip, that
// nothing off the strip gets back on it, and whose hits its sounds count as.
#include "LivePlayer.h"
#include "worlds/Pawnshop.h"
#include "worlds/Registry.h"

namespace {

std::vector<int> values;
int heard = 0, offBeat = 0;   // ticks past its beat, the most
// a World that plays every beat, and counts what it is told
worlds::WorldDesc spy() {
    worlds::WorldDesc d = worlds::pawnshop::kDesc;
    d.reset = [](void*, uint32_t, const uint8_t*) {};
    d.tick = [](void*, const worlds::WorldIn& in, worlds::WorldOut& out) {
        heard += in.nHeard;
        for (int i = 0; i < in.nHeard; ++i) values.push_back(in.oldest ? -1 : in.heard[i].value);
        for (int i = 0; i < in.nHeard; ++i)
            offBeat = std::max(offBeat,
                               abs((int)((in.tick - in.ago[i] + 2 * cap::kTicksPerStep) % (4 * cap::kTicksPerStep)) -
                                   2 * cap::kTicksPerStep));
        if (in.tick % (4 * cap::kTicksPerStep) == 0) out.hits[out.n++] = worlds::WorldHit{0, 120, 64, 0};
    };
    d.names = true;
    return d;
}

// the loudest sample on the strip from there on, 32767 full scale
int most(const audio::Strip& strip, uint32_t from) {
    int m = 0;
    for (uint32_t i = from; i != strip.end(); ++i)
        m = std::max(m, (int)((float)abs(strip.ring()[strip.index(i)]) * strip.whole(i)));
    return m;
}

// lane 0 plays a kick on every beat
struct Lanes : Player {
    explicit Lanes(int hears) {
        byLane = true;
        plugged = [](uint32_t) { return 0.0f; };
        hearing.listen(audio::Hearing::Lane, audio::Hearing::Both);
        inst->hearLane(hears);
        inst->setStrip(&strip, 600);   // the line input's, which is not a lane's: 5 ticks
        pj->sounds[0].mute = 0;
        for (Ground& g : pj->grounds) {
            setSource(g.lanes[0], SRC_STEPS);
            for (int s = 0; s < 16; s += 4) {
                StepCore& c = stepAt(g, 0, s);
                setStepOn(c, true);
                c.vel = 120;
            }
        }
    }
};

int loudest(int hears, const std::function<void(Lanes&)>& with = [](Lanes&) {}) {
    Lanes p(hears);
    with(p);
    const uint32_t from = p.strip.end();
    p.play();
    p.run(2);
    return most(p.strip, from);
}

void whatIsHeard() {
    const int kick = loudest(0);
    ok(kick > 2000, "a lane is heard: " + std::to_string(kick));
    ok(loudest(1) == 0, "another lane isn't it");
    ok(loudest(-1) == 0, "no lane is silence");
    ok(loudest(0, [](Lanes& p) { p.pj->sounds[0].colour[engines::colour::LEVEL] = 0; }) > kick * 9 / 10,
       "with its LEVEL down it is still heard");
    ok(loudest(0, [](Lanes& p) { p.pj->sounds[0].mute = 1; }) == 0, "a muted lane is silent");
}

// The input is on the strip first, and the LIVE lane plays it. Then the strip hears that lane.
void nothingGoesRound() {
    Player p;
    p.knob(live::PLAYS) = live::ALWAYS;
    p.knob(live::WHEN) = live::BEAT;   // so it has something to play when the input stops
    p.run(1.6);
    const double loud = p.loud(p.out.size() - 4000, 4000);
    ok(loud > -40, "the LIVE lane sounds: " + std::to_string(loud));
    p.byLane = true;
    p.plugged = [](uint32_t) { return 0.0f; };
    p.hearing.listen(audio::Hearing::Lane, audio::Hearing::Both);
    p.inst->hearLane(kLane);
    const uint32_t from = p.strip.end();
    p.play();
    p.run(1);
    const int back = most(p.strip, from);
    ok(back == 0, "nothing off the strip goes back on it: " + std::to_string(back));
}

// A World in this slot hears the LIVE lane. How many sounds are told, over two bars of a kick a beat.
int toldWith(int slot, const std::function<void(Lanes&)>& with) {
    const worlds::WorldDesc d = spy();
    worlds::lend(&d);
    Lanes p(0);
    for (Ground& g : p.pj->grounds) {
        g.worlds[slot].type = d.id;
        g.worlds[slot].hear = kLane;
        g.worlds[slot].mischief = g.worlds[slot].cycle = 0;
    }
    with(p);
    heard = 0;
    p.play();
    p.run(4);
    return heard;
}
void inWorld(Lanes& p, int lane, int slot) {
    for (Ground& g : p.pj->grounds) intoWorld(g.lanes[lane], slot, 0);
}

void whoseHits() {
    const auto plain = [](Lanes&) {};
    const int all = toldWith(0, plain);
    ok(all >= 7, "a World is told a lane's sounds: " + std::to_string(all));
    ok(offBeat <= 1, "on the beat: " + std::to_string(offBeat) + " ticks off");
    ok(toldWith(1, plain) == all, "in any slot");
    // the kick's lane is played by a World in `slot`, or follows one that is
    const auto played = [](int slot, bool follow) {
        return [=](Lanes& p) {
            inWorld(p, follow ? 1 : 0, slot);
            if (follow) p.pj->sounds[1].mute = 0;
            if (follow)
                for (Ground& g : p.pj->grounds) setSource(g.lanes[0], SRC_FOLLOW), g.lanes[0].follow = 1;
            for (Ground& g : p.pj->grounds) g.worlds[slot].type = worlds::pawnshop::kDesc.id;
        };
    };
    ok(toldWith(0, played(1, false)) == 0, "not those of a lane a later slot plays");
    ok(toldWith(0, played(0, false)) == 0, "nor of its own");
    ok(toldWith(1, played(0, false)) >= 7, "a lower slot's, yes");
    ok(toldWith(1, played(0, true)) >= 7, "and those of a lane that follows it");
    ok(toldWith(0, played(0, true)) == 0, "nor of one that follows its own");
}

// A World hears how high a step is, whether it runs ahead of the song or not, and a lane that plays its hits with RANGE
// 7 plays the same place of the scale again.
void howHigh() {
    for (int n = -7; n <= 7; ++n)
        ok(hitNotch(worlds::heightOf(n), 0, 7) == n, "a height gives its place back: " + std::to_string(n));
    const std::vector<int> tune = {0, 2, 7, -3};
    for (const int quantize : {0, 100}) {
        const auto played = [&](Lanes& p) {
            p.pj->sounds[0].role = (uint8_t)Role::Lead;
            for (Ground& g : p.pj->grounds) {
                g.worlds[0].hear = 0;
                g.worlds[0].quantize = (uint8_t)quantize;
                for (int i = 0; i < 4; ++i) setStepNotch(*p.pj, g, 0, 4 * i, tune[(size_t)i]);
            }
            values.clear();
        };
        toldWith(0, played);
        ok(values.size() >= 7, "a World hears a lane's steps: " + std::to_string(values.size()));
        for (size_t i = 0; i < values.size(); ++i)
            ok(values[i] == worlds::heightOf(tune[i % 4]),
               "step " + std::to_string(i) + ", QUANTIZE " + std::to_string(quantize) + ": " +
                   std::to_string(values[i]));
    }
}

// What a hand plays is as high as the step that plays the same, and an echo as high as what it follows.
void sameHeight() {
    const auto alone = [](Lanes& p) {
        for (Ground& g : p.pj->grounds) {
            g.worlds[0].hear = 0;
            for (StepCore& c : g.steps) setStepOn(c, false);
        }
    };
    for (const Role role : {Role::Kick, Role::Bass, Role::Lead, Role::Chord})
        for (const int key : {0, 2, 9})
            for (const int scale : {0, 1, 2})
                for (const int base : {0, 1}) {
                    const worlds::WorldDesc d = spy();
                    worlds::lend(&d);
                    Lanes p(0);
                    p.pj->key = (uint8_t)key;
                    p.pj->scale = (uint8_t)scale;
                    p.pj->sounds[0].role = (uint8_t)role;
                    alone(p);
                    for (Ground& g : p.pj->grounds) {
                        g.lanes[0].base = (int8_t)base;
                        g.worlds[0].type = d.id;
                        g.worlds[0].mischief = g.worlds[0].cycle = 0;
                    }
                    p.play();
                    p.run(0.5);
                    std::string wrong;
                    const auto hit = [&](int notch, int want, bool exact = false) {
                        values.clear();
                        LiveHit h{0, 100, 0, 0, 0};
                        h.notch = (int8_t)notch;
                        h.exact = exact;
                        p.tp->live.push(h);
                        p.run(0.3);
                        const int got = values.empty() ? -1 : values[0];
                        if (got != worlds::heightOf(want))
                            wrong += " " + std::to_string(want) + "->" +
                                (got < 0 ? "none" : std::to_string(hitNotch(got, 0, 7)));
                    };
                    hit(kLiveBase, 0);
                    for (int n = -7; n <= 7; ++n) hit(n, n);
                    if (role == Role::Lead && scale == 1 && !base)   // MAJOR, on KEYS: in semitones
                        for (int n = 0; n < 8; ++n) hit(std::vector<int>{0, 2, 4, 5, 7, 9, 11, 12}[(size_t)n], n, true);
                    ok(wrong.empty(),
                       "role " + std::to_string((int)role) + " key " + std::to_string(key) + " scale " +
                           std::to_string(scale) + " BASE " + std::to_string(base) +
                           ", the lane's own key, then -7 to 7:" + wrong);
                }
    const std::vector<int> tune = {0, 2, 7, -3};
    toldWith(0, [&](Lanes& p) {
        alone(p);
        p.pj->sounds[0].role = p.pj->sounds[1].role = (uint8_t)Role::Lead;
        p.pj->sounds[1].mute = 0;
        for (Ground& g : p.pj->grounds) {
            setSource(g.lanes[0], SRC_FOLLOW), g.lanes[0].follow = 1;
            setSource(g.lanes[1], SRC_STEPS);
            for (int i = 0; i < 4; ++i)
                setStepOn(stepAt(g, 1, 4 * i), true), setStepNotch(*p.pj, g, 1, 4 * i, tune[(size_t)i]);
        }
        values.clear();
    });
    ok(values.size() >= 7, "a World hears an echo: " + std::to_string(values.size()));
    std::string got;
    bool same = true;
    for (size_t i = 0; i < values.size(); ++i)
        got += " " + std::to_string(values[i]), same = same && values[i] == worlds::heightOf(tune[i % 4]);
    ok(same, "an echo is as high as its step:" + got);
}

// The same sound upside down on the other side leaves nothing of L+R, and the strip says so. Nothing else does.
void sidesCancel() {
    const auto told = [](float right, float hiss, float gain, audio::Hearing::Channel c = audio::Hearing::Both) {
        static std::vector<int16_t> own(audio::Strip::kOwn);
        audio::LineIn in;
        audio::Hearing h;
        h.init(own.data(), kRate);
        in.want(audio::LineIn::Strip, true);
        h.listen(audio::Hearing::Line, c);
        for (int b = 0; b < kRate / kBlock; ++b) {
            uint32_t rx[2 * kBlock];
            for (int i = 0; i < kBlock; ++i) {
                const float x = gain * white(0);
                rx[2 * i] = (uint32_t)(int32_t)(x * 2147483000.0f);
                rx[2 * i + 1] = (uint32_t)(int32_t)((x * right + hiss * white(0)) * 2147483000.0f);
            }
            in.block(rx, kBlock);
            h.block(in, nullptr, kBlock, BarNow{}, 0);
        }
        const bool was = h.strip.cancels();
        h.listen(audio::Hearing::Line, audio::Hearing::Left);
        ok(!h.strip.cancels(), "another INPUT is another start");
        return was;
    };
    ok(told(-1.0f, 0.0f, 1.0f), "a balanced cable cancels out");
    ok(told(-0.95f, 0.001f, 0.1f), "a real one, quieter, too");
    ok(!told(-1.0f, 0.0f, 1.0f, audio::Hearing::Left), "not with one side picked");
    ok(!told(1.0f, 0.0f, 1.0f), "the same on both sides doesn't");
    ok(!told(0.0f, 0.0f, 1.0f), "nor a guitar, on one side");
    ok(!told(0.0f, 1.0f, 1.0f), "nor two sounds, a side each");
    ok(!told(-0.7f, 0.0f, 1.0f), "nor a very wide one");
    ok(!told(-1.0f, 0.0f, 0.003f), "nor the input's own noise");
}

void onAndOff() {
    Player p;
    p.knob(live::PLAYS) = live::ALWAYS;
    ok(p.inst->listens(), "a LIVE lane wants the input");
    p.inst->setRendering(true);
    ok(!p.inst->listens(), "not while a song is rendered");
    p.inst->setRendering(false);
    p.run(0.5);
    p.inst->setStrip(nullptr);
    p.run(0.1);
    ok(p.loud(p.out.size() - 2000, 2000) < -150, "without a strip the lane is silent");
    p.inst->setStrip(&p.strip);
    p.run(0.2);
    ok(p.loud(p.out.size() - 2000, 2000) > -40, "and sounds again with it");
    setEngine(*p.pj, kLane, core::unit::Drum, engines::paramsOf);
    ok(!p.inst->listens(), "another engine doesn't");
}

}   // namespace

int main() {
    whatIsHeard();
    nothingGoesRound();
    whoseHits();
    howHigh();
    sameHeight();
    sidesCancel();
    onAndOff();
    printf("hears: %d checks, %d failed\n", gChecks, gFail);
    return gFail ? 1 : 0;
}
