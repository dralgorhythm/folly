// The demo's four drums from the card (app/DemoSet.cpp cardDrums, #1550): recordings from our packs when all four are there, the firmware's own when
// one is not. A tap on a lane key sits with the others too (#1619). Either way KICK is heard in bar 1, the notes are the same, and each drum stands as loud as the other set's.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "AsPositions.h"
#include "KitSpec.h"
#include "app/Model.h"
#include "audio/Instrument.h"

using namespace app;

static int fails = 0;
static void ok(bool c, const std::string& m) { if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); } }

enum Lane { KICK, CLAP, HAT, RIDE, PERC };
static const struct { int lane; const char *name, *pack, *file; } kDrums[] = {{KICK, "KICK", "BARN", "BARN DRUMS/Parade Kick.wav"},
    {CLAP, "CLAP", "BARN", "BARN DRUMS/Fat Snare.wav"}, {HAT, "HAT", "VAULT", "VAULT DRUMS/Dirty Hat.wav"}, {PERC, "PERC", "VAULT", "VAULT DRUMS/Glitch Spill.wav"}};
constexpr int kRate = 44100, kBlock = 32;   // the board's

static std::unique_ptr<kitspec::Lib> card(int without = -1) {   // a card with the set's samples, but for one
    auto lib = std::make_unique<kitspec::Lib>();
    std::string tags;
    for (int i = 0; i < (int)std::size(kDrums); ++i) {
        const std::string root = std::string(DBOY_PACKS) + "/" + kDrums[i].pack + "/Sample/", file = kDrums[i].file;
        if (i != without) ok(lib->add(file, root + file), "the pack has " + file);
        std::ifstream f(root + file.substr(0, file.find('/')) + "/TAGS.TXT");
        const std::string t((std::istreambuf_iterator<char>(f)), {});
        lib->lib.applyTags(0, lib->lib.count, t.data(), t.size());
    }
    return lib;
}

// K-weighted loudness, dB, of lane `lane` alone (-1: the mix) over `bars` bars of Ground `g`
static double loud(const SampleLib& lib, int g, int lane, int bars) {
    static Project pj;
    makeDemo(pj);
    if (g) pj.grounds[0] = pj.grounds[g];
    for (Sound& s : pj.sounds) s.mute = 0;
    auto tp = std::make_unique<Transport>();
    auto inst = std::make_unique<audio::Instrument>();
    inst->init(kRate, pj, *tp, lib);
    inst->setOnlyLane(lane);
    tp->playing = 1;
    tp->playGen = 1;
    struct Biquad {
        double b0, b1, b2, a1, a2, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        double run(double x) { const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2; x2 = x1; x1 = x; y2 = y1; y1 = y; return y; }
    };
    const Biquad shelf{1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585}, high{1, -2, 1, -1.99004745483398, 0.99007225036621};
    Biquad w[2][2] = {{shelf, high}, {shelf, high}};
    float l[kBlock], r[kBlock];
    const int frames = (int)(bars * 240.0 / bpmOf(pj, pj.grounds[0].bpm) * kRate);
    double sum = 0;
    for (int i = 0; i < frames; i += kBlock) {
        inst->beginBlock();
        inst->render(l, r, kBlock);
        for (int j = 0; j < kBlock; ++j) for (int c = 0; c < 2; ++c) { const double y = w[c][1].run(w[c][0].run(c ? r[j] : l[j])); sum += y * y; }
    }
    return 10 * log10(sum / frames + 1e-12);
}

// A tap on `lane` with the song stopped, or (-1) four bars of the song: its peak and its level, dB
struct Heard { double peak = 0, level = 0; };
static Heard heard(const SampleLib& lib, int lane) {
    static Project pj;
    makeDemo(pj);
    auto tp = std::make_unique<Transport>();
    auto inst = std::make_unique<audio::Instrument>();
    inst->init(kRate, pj, *tp, lib);
    float l[kBlock], r[kBlock];
    const auto run = [&](double seconds) {
        Heard h;
        const int blocks = (int)(seconds * kRate / kBlock);
        for (int i = 0; i < blocks; ++i) {
            inst->beginBlock();
            inst->render(l, r, kBlock);
            for (int j = 0; j < kBlock; ++j) {
                h.peak = fmax(h.peak, fmax(fabs(l[j]), fabs(r[j])));
                h.level += (l[j] * l[j] + r[j] * r[j]) / 2;
            }
        }
        h.level = 10 * log10(h.level / (blocks * kBlock) + 1e-12);
        return h;
    };
    run(0.5);
    if (lane < 0) { tp->playing = 1; tp->playGen = 1; return run(4 * 240.0 / bpmOf(pj, pj.grounds[0].bpm)); }
    tp->live.push(LiveHit{(uint8_t)lane, 100, 0, 0, 0});
    return run(1.7);
}

int main() {
    const auto all = card(), bare = std::make_unique<kitspec::Lib>();
    static Project own, with;
    setSampleLib(&bare->lib);
    makeDemo(own);
    setSampleLib(&all->lib);
    makeDemo(with);
    for (const auto& d : kDrums) {
        const Sound& s = with.sounds[d.lane];
        ok(s.engine == core::unit::Sampler && s.params[0] == all->lib.find(d.file), std::string(d.name) + " plays " + d.file + " with the card in");
    }
    static Project a, b;   // (a drum that is a sample has its notes over another home: the same positions)
    a = own;
    b = with;
    for (Ground& g : a.grounds) asPositions(own, g);
    for (Ground& g : b.grounds) asPositions(with, g);
    ok(!memcmp(a.grounds, b.grounds, sizeof a.grounds) && !memcmp(&own.fx, &with.fx, sizeof own.fx), "the notes, Worlds and effects are the same with the card and without");
    for (int l = 0; l < cap::kLanes; ++l) {
        bool drum = false;
        for (const auto& d : kDrums) drum = drum || d.lane == l;
        ok(drum || !memcmp(&own.sounds[l], &with.sounds[l], sizeof(Sound)), "lane " + std::to_string(l + 1) + " is the same with the card and without");
    }
    for (int i = 0; i < (int)std::size(kDrums); ++i) {
        const auto lacks = card(i);
        setSampleLib(&lacks->lib);
        static Project pj;
        makeDemo(pj);
        ok(!memcmp(own.sounds, pj.sounds, sizeof own.sounds), std::string("without ") + kDrums[i].file + " all four are the firmware's own");
    }

    constexpr double kHeard = -45, kApart = 0.5;   // dB
    constexpr int kTight = 3, kBars = 4;           // Ground 4 has every drum
    const auto on = [](const kitspec::Lib& lib, int g, int lane, int bars) { setSampleLib(&lib.lib); return loud(lib.lib, g, lane, bars); };
    for (const auto* lib : {all.get(), bare.get()}) {
        const double v = on(*lib, 0, KICK, 1);
        printf("KICK in bar 1, %s: %.1f dB\n", lib == all.get() ? "with the card" : "without", v);
        ok(v > kHeard, "KICK is heard in bar 1");
    }
    for (const auto& d : kDrums) {
        const double a = on(*all, kTight, d.lane, kBars), b = on(*bare, kTight, d.lane, kBars);
        printf("%-4s %6.1f dB with the card, %6.1f without\n", d.name, a, b);
        ok(fabs(a - b) < kApart, std::string(d.name) + " stands as loud with the card as without");
    }
    for (int g = 0; g <= kTight; ++g) {
        const double a = on(*all, g, -1, kBars), b = on(*bare, g, -1, kBars);
        printf("Ground %d %6.1f dB with the card, %6.1f without\n", g + 1, a, b);
        ok(fabs(a - b) < kApart, "Ground " + std::to_string(g + 1) + " is as loud with the card as without");
    }
    setSampleLib(&all->lib);
    const Heard song = heard(all->lib, -1);
    Heard tap[cap::kLanes];
    for (int l = 0; l < cap::kLanes; ++l) {
        tap[l] = heard(all->lib, l);
        printf("tap on lane %2d: peak %.2f, %6.1f dB\n", l + 1, tap[l].peak, tap[l].level);
        ok(tap[l].peak > 0.01 && tap[l].peak < song.peak * 0.75, "a tap on lane " + std::to_string(l + 1) + " is heard, and stays well under the song's peak");
    }
    printf("the song: peak %.2f, %6.1f dB\n", song.peak, song.level);
    for (const Heard& h : tap) ok(h.level < tap[KICK].level + 4, "no tap stands more than 4 dB over KICK's");
    setSampleLib(nullptr);
    printf(fails ? "demo_drums: %d failed\n" : "demo_drums: ok\n", fails);
    return fails ? 1 : 0;
}
