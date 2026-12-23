// PRISM's old LFO as a mover (app/OldLfo.h, W100): each destination and each shape, FREE and from the note, on one held note, against the engine's own
// LFO. Also what keeps it: a locked or moved LFO knob, and a lane with no mover free.
// `prism_lfo_test DIR`: every preset of a folder that uses one, how far it lands from how it was (the figures in docs/manifest/).
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <string>
#include <vector>

#include "app/Model.h"
#include "app/PresetFile.h"
#include "app/OldLfo.h"
#include "app/SampleLib.h"
#include "audio/Instrument.h"
#include "engines/Registry.h"

using namespace app;
namespace pr = engines::prism;

namespace {

constexpr double kRate = 44100.0;
constexpr int kBlock = 32;
int failed = 0, checks = 0;
void ok(bool c, const char* what) { ++checks; if (!c) { printf("FAIL %s\n", what); ++failed; } }

SampleLib& lib() {
    static SampleLib* l = nullptr;
    static std::vector<int16_t> store;
    if (!l) { l = new SampleLib; store.assign(kFactoryFrames, 0); buildFactorySamples(*l, store.data(), store.size()); }
    return *l;
}

// Lane 0 alone with sound `s`, dry, a note held for `seconds` (played live: no step line in the way).
std::vector<float> held(const Sound& s, float seconds) {
    static Project pj;
    makeProject(pj, engines::paramsOf);
    pj.sounds[0] = s;
    pj.sounds[0].midiCh = 1;
    for (int e = 0; e < kSends; ++e) setSend(pj, 0, e, 0);
    Transport tp;
    auto* inst = new audio::Instrument;
    inst->init(kRate, pj, tp, lib());
    static midi::SpscQueue<64> in;   // count-ok: the instrument's own size
    inst->setMidi(&in, nullptr);
    std::vector<float> out;
    float l[kBlock], r[kBlock];
    const int blocks = (int)(seconds * kRate / kBlock);
    for (int b = 0; b < blocks; ++b) {
        if (b == 8) { midi::Event e; e.type = midi::Type::NoteOn; e.channel = 0; e.data1 = 57; e.data2 = 100; in.push(e); }
        inst->beginBlock();
        inst->render(l, r, kBlock);
        for (int i = 0; i < kBlock; ++i) out.push_back(l[i] + r[i]);
    }
    delete inst;
    return out;
}
double energy(const std::vector<float>& a) { double e = 0; for (float x : a) e += (double)x * x; return e; }
// How far `b` is from `a`, dB under `a`.
double off(const std::vector<float>& a, const std::vector<float>& b) {
    double d = 0;
    for (size_t i = 0; i < a.size(); ++i) d += ((double)a[i] - b[i]) * ((double)a[i] - b[i]);
    return 10.0 * log10((d + 1e-20) / (energy(a) + 1e-20));
}
// The level in windows of 10 ms, dB: the worst and the usual (median) difference where `a` is within 40 dB of its peak.
void levels(const std::vector<float>& a, const std::vector<float>& b, double& worst, double& usual) {
    const size_t w = (size_t)(kRate / 100);
    std::vector<double> x, y, d;
    for (size_t i = 0; i + w <= a.size(); i += w) {
        double p = 1e-12, q = 1e-12;
        for (size_t k = i; k < i + w; ++k) { p += (double)a[k] * a[k]; q += (double)b[k] * b[k]; }
        x.push_back(10 * log10(p)); y.push_back(10 * log10(q));
    }
    const double top = *std::max_element(x.begin(), x.end());
    for (size_t i = 0; i < x.size(); ++i) if (x[i] > top - 40) d.push_back(fabs(x[i] - y[i]));
    std::sort(d.begin(), d.end());
    worst = d.empty() ? 0 : d.back();
    usual = d.empty() ? 0 : d[d.size() / 2];
}

Sound plain() {
    Sound s;
    makeSound(s, core::unit::Prism, engines::paramsOf);
    const int16_t* v = engines::presetValues(pr::kDesc, "SAW BASS");
    memcpy(s.params, v, sizeof(int16_t) * pr::kParams);
    s.params[pr::SUSTAIN] = 1000;
    s.params[pr::CUTOFF] = 500;
    return s;
}

void each() {
    static const char* const kDest[] = {"PITCH", "TIMBRE", "CUTOFF", "MORPH", "LEVEL"};
    static const char* const kShape[] = {"SINE", "TRI", "SAW", "HOLD", "SQUARE"};
    for (int free = 0; free < 2; ++free)
        for (int dest = 0; dest < pr::kLfoDests; ++dest)
            for (int shape = 0; shape < pr::kLfoShapes; ++shape) {
                Sound was = plain();
                was.params[pr::LFO_RATE] = 420;
                was.params[pr::LFO_DEPTH] = 400;
                was.params[pr::LFO_DEST] = (int16_t)dest;
                was.params[pr::LFO_SHAPE] = (int16_t)shape;
                was.params[pr::LFO_FREE] = (int16_t)free;
                Sound now = was, still = was;
                still.params[pr::LFO_DEPTH] = 0;
                ok(prismLfoMoves(now.params, now.movers) && !now.params[pr::LFO_DEPTH], "it becomes a mover");
                const std::vector<float> a = held(was, 1.5f), b = held(now, 1.5f), c = held(still, 1.5f);
                double worst, usual;
                levels(a, b, worst, usual);
                const double left = off(a, b), moves = off(a, c);
                printf("%-6s %-6s %s: %6.1f dB away (without it %6.1f), level %.2f dB usually, %.2f at worst\n", kDest[dest], kShape[shape], free ? "FREE" : "NOTE", left, moves, usual, worst);
                const bool dice = shape == pr::kHold;   // (its own throws: other values, as loud on the whole)
                ok(usual < (dice ? 1.0 : 0.6) && worst < (dice ? 5.0 : 3.2), "as loud as it was, all the way");
                // (HOLD throws its own dice, and MORPH's detuned pulses never meet again after the first sample that differs)
                if (shape != pr::kHold && dest != pr::kToMorph) ok(left < moves - 8.0, "and far nearer to it than the sound with no LFO");
            }
}

// What keeps the engine's own LFO.
void kept() {
    static Project pj;
    const auto song = [&] {
        makeProject(pj, engines::paramsOf);
        pj.sounds[2] = plain();
        pj.sounds[2].params[pr::LFO_DEPTH] = 300;
    };
    const auto depth = [&] { return pj.sounds[2].params[pr::LFO_DEPTH]; };
    song();
    oldLfosMove(pj);
    ok(depth() == 0 && pj.sounds[2].movers[0].target == MTGT_PITCH && pj.sounds[2].movers[0].depth == 224 && pj.sounds[2].movers[0].rate == -500, "a song's LFO moves");
    const Sound once = pj.sounds[2];
    oldLfosMove(pj);
    ok(!memcmp(&once, &pj.sounds[2], sizeof once), "once");
    song();
    setLock(pj.grounds[3], stepPos(2, 5), pr::LFO_RATE, 900);
    oldLfosMove(pj);
    ok(depth() == 300 && pj.sounds[2].movers[0].source == MSRC_OFF, "a step that locks its RATE keeps it");
    song();
    setLock(pj.grounds[3], stepPos(1, 5), pr::LFO_RATE, 900);
    oldLfosMove(pj);
    ok(depth() == 0, "another lane's does not");
    song();
    pj.moves.n = 1;
    pj.moves.v[0] = {};
    pj.moves.v[0].kind = MoveKind::Sound;
    pj.moves.v[0].unit = core::unit::Prism;
    pj.moves.v[0].index = pr::LFO_DEPTH;
    pj.moves.v[0].at = 2;
    oldLfosMove(pj);
    ok(depth() == 300, "a song that turns its DEPTH keeps it");
    song();
    for (Mover& m : pj.sounds[2].movers) m = moverOn(moverWorld(0, 0), 0, 100);
    oldLfosMove(pj);
    ok(depth() == 300, "and so does a lane with no mover free");
}

void library(const char* dir) {
    DIR* d = opendir(dir);
    if (!d) { printf("no folder %s\n", dir); ++failed; return; }
    std::vector<std::string> files;
    while (dirent* e = readdir(d)) { const std::string n = e->d_name; if (n.size() > 4 && n.substr(n.size() - 4) == ".PRS") files.push_back(n); }
    closedir(d);
    std::sort(files.begin(), files.end());
    for (const std::string& f : files) {
        uint8_t body[kPresetMaxBytes + 1];
        FILE* in = fopen((std::string(dir) + "/" + f).c_str(), "rb");
        const size_t n = in ? fread(body, 1, sizeof body, in) : 0;
        if (in) fclose(in);
        PresetRecord r;
        if (parsePresetFile(body, n, r) != PresetParse::Ok || r.engine != core::unit::Prism || r.v[pr::LFO_DEPTH] <= 0) continue;
        Sound was;
        makeSound(was, r.engine, engines::paramsOf);
        memcpy(was.params, r.v, sizeof r.v);
        memcpy(was.colour, r.colour, sizeof r.colour);
        was.colour[engines::colour::LEVEL] = 0;
        Sound now = was;
        ok(prismLfoMoves(now.params, now.movers), "it becomes a mover");
        const std::vector<float> a = held(was, 2.0f), b = held(now, 2.0f);
        double worst, usual;
        levels(a, b, worst, usual);
        printf("%-28s dest %d shape %d free %d: %6.1f dB away, whole %+.2f dB, level %.2f usually, %.2f at worst\n", f.c_str(), r.v[pr::LFO_DEST], r.v[pr::LFO_SHAPE], r.v[pr::LFO_FREE], off(a, b),
               10 * log10(energy(b) / energy(a)), usual, worst);
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1) library(argv[1]);
    else { each(); kept(); }
    printf("prism lfo: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
