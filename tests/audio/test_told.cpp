// The sounds found on the strip, told to the Worlds that hear a LIVE lane (Sequencer::found): which, when, how high and
// under what name, and that a World plays them again by that name, on the lane it hears.
#include "LivePlayer.h"
#include "worlds/Pawnshop.h"
#include "worlds/Registry.h"

namespace {

struct Told {
    core::Tick at;
    int channel, vel, name;
    bool operator==(const Told& o) const { return at == o.at && channel == o.channel && name == o.name; }
};
std::vector<Told> told;
int oldest = 0;
int sayAt = -1, sayName = 0;   // the step of the bar to play on, and the value

// a World that writes down what it is told
void spyTick(void*, const worlds::WorldIn& in, worlds::WorldOut& out) {
    for (int i = 0; i < in.nHeard; ++i)
        told.push_back({in.tick - (in.ago ? in.ago[i] : 0), in.heard[i].channel, in.heard[i].vel, in.heard[i].value});
    oldest = in.oldest;
    if (sayAt >= 0 && in.tick % core::kTicksPerBar == (core::Tick)(sayAt * cap::kTicksPerStep))
        out.hits[out.n++] = worlds::WorldHit{0, 127, (uint8_t)sayName, 0};
}
worlds::WorldDesc spy() {
    worlds::WorldDesc d = worlds::pawnshop::kDesc;
    d.reset = [](void*, uint32_t, const uint8_t*) {};
    d.tick = spyTick;
    d.names = true;
    return d;
}

// low or high ones, at a sample of the input. Each its own noise, so that one is known from another
struct Input {
    struct One {
        long at;
        bool high;
        float loud;
    };
    std::vector<One> all;
    float at(uint32_t i) const {
        float v = 0;
        for (size_t k = 0; k < all.size(); ++k) {
            const long n = (long)i - all[k].at;
            if (n < 0 || n > kRate / 6) continue;
            const float t = (float)n / kRate, end = 1 - 6 * t;   // no click there, which would be a sound too
            v += end *
                (all[k].high ? white(0) * 3 * all[k].loud * expf(-30 * t)
                             : all[k].loud * expf(-16 * t) * sinf(6.2832f * (60 + 7 * (float)k) * t));
        }
        return v;
    }
};

// PLAY at 1 s; beats from there
constexpr long kPlayAt = (long)(kRate / kBlock) * kBlock;
void setUp(Player& p, const worlds::WorldDesc& d, Input& in, int quantize = 0) {
    told.clear();
    worlds::lend(&d);
    p.fed = true;
    p.plugged = [&in](uint32_t i) { return in.at(i); };
    for (Ground& g : p.pj->grounds) {
        WorldSetup& w = g.worlds[0];
        w.type = d.id;
        w.hear = kLane;
        w.mischief = w.cycle = 0;
        w.quantize = (uint8_t)quantize;
        for (int k = 0; k < cap::kWorldKnobs; ++k) w.knobs[k] = d.knob[k].def;
        intoWorld(g.lanes[kLane], 0, 0);
        for (LaneHead& h : g.lanes)
            if (&h != &g.lanes[kLane]) setSource(h, SRC_STEPS);
    }
    while ((long)p.in.size() < kPlayAt) p.block();
    p.play();
}
void runTo(Player& p, double beats) {
    while ((double)p.in.size() < (double)kPlayAt + beats * kBeat) p.block();
}
core::Tick tickOfBeat(double b) { return (core::Tick)lround(b * 4 * cap::kTicksPerStep); }

const std::vector<double> kBeats = {0.5, 1, 1.75, 2.5, 3.26, 4, 5.5, 6, 7.25};
Input some(long shift) {
    Input in;
    for (size_t i = 0; i < kBeats.size(); ++i)
        in.all.push_back({kPlayAt + (long)(kBeats[i] * kBeat) + shift, i % 3 == 1, i % 2 ? 0.7f : 0.3f});
    return in;
}

std::vector<Told> heardWith(long shift, int quantize) {
    Player p;
    Input in = some(shift);
    const worlds::WorldDesc d = spy();
    sayAt = 6, sayName = 0;   // its own hits, on the lane it hears
    setUp(p, d, in, quantize);
    for (int s = 0; s < 16; s += 3) p.step(s, {});   // and steps, which it isn't told either
    runTo(p, 8);
    return told;
}

void whatIsTold() {
    const std::vector<Told> t = heardWith(0, 0);
    ok(t.size() == kBeats.size(), std::to_string(t.size()) + " of " + std::to_string(kBeats.size()) + " are told");
    for (size_t i = 0; i < t.size() && i < kBeats.size(); ++i) {
        const std::string n = "sound " + std::to_string(i) + ": ";
        ok(abs((int)(t[i].at - tickOfBeat(kBeats[i]))) <= 1,
           n + "tick " + std::to_string(t[i].at) + ", not " + std::to_string(tickOfBeat(kBeats[i])));
        ok((t[i].channel == 2) == (i % 3 == 1), n + "channel " + std::to_string(t[i].channel));
        ok(i == 0 || t[i].name == t[i - 1].name + 1, n + "name " + std::to_string(t[i].name));
        ok(i == 0 || (i % 3 == 1) != ((i - 1) % 3 == 1) || (t[i].vel > t[i - 1].vel) == (i % 2 != 0),
           n + "vel " + std::to_string(t[i].vel));
    }
    ok(oldest == (t.empty() ? -1 : t[0].name), "the oldest that has its sound: " + std::to_string(oldest));
    for (const long shift : {-9L, 7L, 20L}) ok(heardWith(shift, 0).size() == t.size(), "all of them, a little off");
    const std::vector<Told> q = heardWith(0, 1);
    ok(q == t, "the same with QUANTIZE");
}

void notStopped() {
    Player p;
    Input in = some(-kPlayAt / 2);
    const worlds::WorldDesc d = spy();
    sayAt = -1;
    setUp(p, d, in);
    p.tp->playing = false;
    runTo(p, 4);
    ok(told.empty(), "nothing is told while it is stopped");
}

double likeInput(const Player& p, double outBeat, double inBeat) {
    double best = -1;
    const long out = kPlayAt + (long)(outBeat * kBeat), from = kPlayAt + (long)(inBeat * kBeat);
    for (long d = -400; d <= 400; ++d) best = std::max(best, p.like((size_t)out + 600, from + 600 + d, 1, 2000));
    return best;
}

void playedByName() {
    for (const bool names : {true, false}) {
        Player p;
        Input in = some(0);
        in.all.resize(4);
        worlds::WorldDesc d = spy();
        d.names = names;
        sayAt = -1;
        setUp(p, d, in);
        runTo(p, 3.5);
        ok(told.size() == 4, "four told");
        if (told.size() != 4) return;
        sayAt = 0, sayName = told[2].name;   // the low one on 1.75
        runTo(p, 6);
        const double was = likeInput(p, 4, kBeats[2]);
        if (names) ok(was > 0.98, "the lane plays the sound the World names: " + std::to_string(was));
        else ok(was < 0.5, "a World's measure names no sound: " + std::to_string(was));
    }
}

// The effect sings the steps' note, whatever sounds a World plays. The World's is one that is gone, so it is silent.
void noNoteForTheEffects() {
    const auto sung = [](int name) {
        noise = 1;
        Player p;
        Input in;
        worlds::WorldDesc d = spy();
        sayAt = -1;
        p.knob(live::PLAYS) = live::ALWAYS;
        p.knob(live::WHEN) = live::BEAT;
        const fx::lane::EffectDesc& singer = *fx::lane::find(core::unit::LaneSinger);
        fx::lane::Settings& s = p.pj->sounds[kLane].slots;
        fx::lane::Record& r = s.rec[s.places()[0]];
        r.effect = singer.id;
        fx::lane::defaults(singer, r.v);
        setUp(p, d, in);
        p.plugged = [](uint32_t t) { return 0.3f * white(t); };
        for (Ground& g : p.pj->grounds) g.lanes[kLane].combine = COMB_BOTH;
        p.step(2, {}, 4);
        sayAt = name ? 6 : -1, sayName = name;
        runTo(p, 4);
        return p.out;
    };
    const std::vector<float> none = sung(0), named = sung(100);
    ok(*std::max_element(none.begin() + kPlayAt, none.end()) > 0.01f, "the effect sounds");
    ok(named == sung(101), "which sound it is changes nothing");
    double most = 0;
    for (size_t i = 0; i < none.size(); ++i) most = std::max(most, (double)fabsf(none[i] - named[i]));
    ok(most < 1e-3, "a sound by its number is no note to the lane's effect: " + std::to_string(most));
}

void theShop() {
    Player p;
    Input in = some(0);
    setUp(p, worlds::pawnshop::kDesc, in);
    for (Ground& g : p.pj->grounds) g.lanes[kLane].channel = worlds::pawnshop::kAll;
    runTo(p, 16);
    double loud = -200;
    for (double b = 8; b < 15.5; b += 0.25) loud = std::max(loud, p.loud((size_t)(kPlayAt + b * kBeat), kBeat / 4));
    ok(loud > -40, "PAWNSHOP plays on by itself what came in, on the lane it hears: " + std::to_string(loud) + " dB");
}

}   // namespace

int main() {
    whatIsTold();
    notStopped();
    playedByName();
    noNoteForTheEffects();
    theShop();
    worlds::lend(nullptr);
    printf("%d checks, %d failed\n", gChecks, gFail);
    return gFail != 0;
}
