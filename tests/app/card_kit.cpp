// The sound bench: what the host tools need from the C++, so they never write the file format or guess a level. tools/card_kits.py makes, levels
// and plays the card's kits with it (M27); tools/phrase_level.py levels every preset and pack sample by the same measure (A2, A6).
//   card_kit < spec      one job per line; a kit is described first, then used:
//     what KitSpec.h lists                           the kit, and `write`
//     banks <BANKS.NPK>                              PRISM's card banks, for the presets that play one (kept from then on)
//     level                                          a line per lane: `level <lane> <loudness LUFS> <peak dBFS>`, the lane alone, dry, playing its
//                                                    (`place` instead: `place <lane> <bright> <length>`, the bytes of Place.h, on the same phrase)
//                                                    role's phrase (kPhrases): what the ear gets in a song, not what one hit's peak says
//     note                                           `note <lane> <tune dB> <low %>`: one note held at the lane's own ROOT, in C: how loud its own note is
//                                                    beside its loudest partial, and how much of it lies under 200 Hz (tools/sound_notes.py)
//     loud [<Starter card>]                          `loud <lane> <LOUD> <error dB>`: COLOUR's LOUD (engines/ColourParams.h), the one that keeps the
//                                                    phrase's loudness nearest its own over the whole of DRIVE, and how far off that still is; with a
//                                                    Starter, on what its lane plays there (its phrase where that is nothing)
//     song <Starter card> <seconds> <lane, 0 all> <out.wav or ->   the Starter as PROJECTS starts it on this kit (`bare`: on its factory kit, as with no
//                                                    card): `song <card> <loudness LUFS> <peak dBFS>`, then its ten lanes on MIX's meter, dB, and
//                                                    how loud the instrument itself hears it (audio/Loudness.h: Project::loud); then `alike <card> <0..1>`:
//                                                    how much each two bars it rendered are the same sound as every other two (1: copies), or `-` under four
//     play <Starter card> <seconds> <break lane> <out.wav or ->   the Starter's Ground on this kit; the break lane, hit once a pass, joins
//                                                    half-way: `play <out> <loudness LUFS>: ...`
//     heard <Starter card> <seconds>                 a line per mover and per effect: `heard <lane> mover|slot <n> <dB> <dB>`, how much of the lane, alone in that song, is
//                                                    another sound without it (0: as loud as the lane itself), or `-` where the lane is silent there; then how much louder it is with it
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "KitSpec.h"
#include "Loudness.h"
#include "Place.h"
#include "app/FxSettings.h"
#include "app/Kit.h"
#include "app/Mover.h"
#include "app/Params.h"
#include "app/ProjectFile.h"
#include "app/SampleLib.h"
#include "app/Slicer.h"
#include "app/Starters.h"
#include "app/Theory.h"
#include "audio/CardBanks.h"
#include "audio/Instrument.h"
#include "audio/Loudness.h"
#include "audio/WaveBanks.h"
#include "engines/ColourParams.h"
#include "engines/Registry.h"

using namespace app;

namespace {

constexpr int kRate = 44100, kBlock = 32;   // count-ok: the board's rate and block


// As the panel cuts a sliced lane's sample when it lands (Ui::cutSlices).
void cut(Project& pj, const SampleLib& lib) {
    static SliceMap m;
    for (int l = 0; l < cap::kLanes; ++l) {
        const Sound& s = pj.sounds[l];
        if (s.engine != core::unit::Sampler || s.params[0] < 0 || s.params[0] >= lib.count) continue;
        const int16_t* slc = audio::sounds::pagesOf(s)[lanePageIndex(PG_SLC)];
        const SampleItem& it = lib.items[s.params[0]];
        if (slc[SLC_MODE] == SLICE_OFF || !it.data) continue;
        m = SliceMap{};
        m.sample = s.params[0];
        SliceMap* to = sliceMapFor(pj, s.params[0]);
        detectSlices(it.data, it.length, it.rate, slc[SLC_SENS], kSliceGrid[slc[SLC_GRID]], m);
        if (to) *to = m;
    }
}

struct Banks : storage::NpkSource {
    std::vector<uint8_t> b;
    uint32_t size() override { return (uint32_t)b.size(); }
    bool readAt(uint32_t at, void* d, uint32_t n) override {
        if (at > b.size() || n > b.size() - at) return false;
        memcpy(d, b.data() + at, n);
        return true;
    }
} gBanks;

constexpr auto kNoLook = [](audio::Instrument&) {};
template <typename Each, typename Look = decltype(kNoLook)>
bool render(Project& pj, const SampleLib& lib, int frames, std::vector<float>& L, std::vector<float>& R, Each each, Look look = kNoLook) {
    auto tp = std::make_unique<Transport>();
    auto inst = std::make_unique<audio::Instrument>();
    inst->init(kRate, pj, *tp, lib);
    audio::WaveBanks banks;
    if (!gBanks.b.empty()) {
        int16_t ids[audio::kCardBanksWanted];
        if (banks.attach(&gBanks) <= 0) return false;
        inst->setBanks(&banks);
        const int n = audio::cardBanksOf(pj, ids);
        while (!banks.want(ids, n)) {}
    }
    tp->playing = 1;
    tp->playGen = 1;
    float l[kBlock], r[kBlock];
    L.reserve((size_t)frames + kBlock);
    R.reserve((size_t)frames + kBlock);
    for (int n = 0; n < frames; n += kBlock) {
        each(n);
        inst->beginBlock();
        inst->render(l, r, kBlock);
        look(*inst);
        for (int i = 0; i < kBlock; ++i) {
            if (!std::isfinite(l[i]) || !std::isfinite(r[i])) return false;
            L.push_back(l[i]);
            R.push_back(r[i]);
        }
    }
    return true;
}

// What a role plays while it is measured: two bars (a pad four) at 110 BPM in the role's register, drawn from the Starters' own lanes.
struct Phrase {
    Role role;
    const char* hits;   // X accent, x hit, o ghost, over the two bars
    int root, gate;     // the MIDI note; 16 is a step
    int8_t notes[4];    // semitones, one per hit, repeated
    const char* chord;
};
constexpr Phrase kPhrases[] = {
    {Role::Kick, "X...x...X...x...", 60, 16, {0, 0, 0, 0}, nullptr},
    {Role::Snare, "....x.......x...", 60, 16, {0, 0, 0, 0}, nullptr},
    {Role::Hat, "x.o.x.o.x.o.x.o.", 60, 16, {0, 0, 0, 0}, nullptr},
    {Role::Ride, "x...x...x...x...", 60, 16, {0, 0, 0, 0}, nullptr},
    {Role::Perc, "..x..x....x..x..", 60, 16, {0, 0, 0, 0}, nullptr},
    {Role::Tom, "x.........x.o...", 60, 16, {0, 0, 0, 0}, nullptr},
    {Role::Bass, "x.....x...x.x...", 40, 20, {0, 0, 3, 7}, nullptr},
    {Role::Chord, "..x...x.....x...", 60, 24, {0, 5, -4, 3}, "MIN"},
    {Role::Lead, "x.....x...x...x.", 72, 32, {0, 7, 3, 5}, nullptr},
    {Role::Pad, "x...............................x...............................", 60, 127, {0, 5, 0, 0}, "MIN7"},
};
constexpr int kPhraseBpm = 110, kPhraseBars = 2;
constexpr Phrase kBreakPhrase = {Role::None, "x...............................", 60, 127, {0, 0, 0, 0}, nullptr};   // a sliced loop plays itself

const Phrase& phraseOf(const Sound& s) {
    if (s.engine == core::unit::Sampler && audio::sounds::pagesOf(s)[lanePageIndex(PG_SLC)][SLC_MODE] != SLICE_OFF) return kBreakPhrase;
    for (const Phrase& p : kPhrases) if ((uint8_t)p.role == s.role) return p;
    return kPhrases[4];   // count-ok: PERC, for a sound with no role
}

void atRest(Project& pj) {
    for (Sound& s : pj.sounds) {
        for (Mover& m : s.movers) m = Mover{};
        s.slots = {};
    }
}

void atDrive(Sound& s, int drive) {   // that much DRIVE instead of its own, with no LOUD, BITS, RATE or sends
    namespace col = engines::colour;
    s.colour[col::DRIVE] = (int16_t)drive;
    for (const int i : {(int)col::LOUD, (int)col::BITS, (int)col::RATE, (int)col::DELAY, (int)col::REVERB, (int)col::DUCK}) s.colour[i] = 0;
}

// Lane `lane` alone, dry, playing its role's phrase; `drive`, unless under 0: atDrive.
bool phrase(const Kit& k, const SampleLib& lib, int lane, std::vector<float>& L, std::vector<float>& R, int drive = -1) {
    static Project pj;
    makeNewProject(pj);
    applyKit(pj, k);
    atRest(pj);
    defaultFx(pj.fx);
    cut(pj, lib);
    pj.bpm = kPhraseBpm;
    Ground& g = pj.grounds[0];
    makeGround(g);
    const Phrase& ph = phraseOf(k.sounds[lane]);
    const int len = (int)strlen(ph.hits), steps = std::max(len, kPhraseBars * cap::kStepsPerBar);
    g.bars = (uint8_t)(steps / cap::kStepsPerBar);
    LaneHead& h = g.lanes[lane];
    setSource(h, SRC_STEPS);
    h.len = (uint8_t)steps;
    h.root = (uint8_t)ph.root;
    h.gate = (uint8_t)ph.gate;
    h.pitch = (uint8_t)Follow::InKey;   // the notes as written, in semitones (on the scale's nearest note, as these levels were always measured)
    for (int i = 0, hit = 0; i < steps; ++i) {
        const char c = ph.hits[i % len];
        if (c == '.') continue;
        StepCore& st = stepAt(g, lane, i);
        setStepNotch(pj, g, lane, i, ph.notes[hit++ % 4]);
        setStepOn(st, true);
        st.vel = c == 'X' ? 124 : c == 'o' ? 56 : 100;   // (as a Starter's hits: app/Starters.cpp)
        st.gate = (uint8_t)ph.gate;
        for (int n = 0; ph.chord && n < kChordCount; ++n)
            if (!strcmp(kChords[n].name, ph.chord)) setLock(g, stepPos(lane, i), lockKeyOfStep(LS_CHORD), (int16_t)n);
    }
    for (int i = 0; i < cap::kLanes; ++i) {
        pj.sounds[i].mute = i != lane;
        pj.sounds[i].colour[engines::colour::DELAY] = pj.sounds[i].colour[engines::colour::REVERB] = 0;
    }
    if (drive >= 0) atDrive(pj.sounds[lane], drive);
    refreshIdle(pj);
    return render(pj, lib, (int)(15.0 * steps / kPhraseBpm * kRate), L, R, [](int) {});
}

// The same of lane `lane` of Starter `card` on this kit, as it is dealt.
bool dealt(const Kit& k, const SampleLib& lib, int card, int lane, std::vector<float>& L, std::vector<float>& R, int drive) {
    constexpr int kSeconds = 8;
    static Project pj;
    makeNewProject(pj);
    if (!dealStarter(pj, (uint16_t)card, 0, true)) return false;
    applyKit(pj, k);
    atRest(pj);
    defaultFx(pj.fx);
    cut(pj, lib);
    for (int i = 0; i < cap::kLanes; ++i) {   // (faded, not muted: a world may be listening to them)
        pj.sounds[i].mute = 0;
        if (i != lane) pj.sounds[i].colour[engines::colour::LEVEL] = engines::colour::kParamDefs[engines::colour::LEVEL].lo;
    }
    atDrive(pj.sounds[lane], drive);
    return render(pj, lib, kSeconds * kRate, L, R, [](int) {});
}

bool driveLoud(const Kit& k, const SampleLib& lib, int card) {
    constexpr int kDrives[] = {150, 400, 1000};   // count-ok: places of the knob; what lies between follows
    for (int lane = 0; lane < cap::kLanes; ++lane) {
        if (k.sounds[lane].engine == core::kNoUnit) continue;
        bool there = card > 0;
        const auto level = [&](int drive, double& out) {
            std::vector<float> L, R;
            if (!(there ? dealt(k, lib, card, lane, L, R, drive) : phrase(k, lib, lane, L, R, drive))) return false;
            out = loudness(L, R, kRate);
            return true;
        };
        constexpr double kNothing = -90;
        double rest = 0, adds[std::size(kDrives)];   // what the clipper itself adds, without the cut
        if (!level(0, rest)) return false;
        if (there && rest < kNothing) { there = false; if (!level(0, rest)) return false; }
        for (size_t i = 0; i < std::size(kDrives); ++i) {
            if (!level(kDrives[i], adds[i])) return false;
            adds[i] -= rest + 20 * log10(engines::colour::driveCut(kDrives[i]));
        }
        int best = 0;
        double off = 1e9;
        for (int at = 1; at <= engines::colour::kParamDefs[engines::colour::LOUD].hi; ++at) {
            double worst = 0;
            for (size_t i = 0; i < std::size(kDrives); ++i) worst = fmax(worst, fabs(adds[i] + 20 * log10(engines::colour::driveCut(kDrives[i], at))));
            if (worst < off) { off = worst; best = at; }
        }
        printf("loud %d %d %.2f\n", lane, best, off);
    }
    return true;
}

bool levels(const Kit& k, const SampleLib& lib, bool places) {
    for (int lane = 0; lane < cap::kLanes; ++lane) {
        if (k.sounds[lane].engine == core::kNoUnit) continue;
        std::vector<float> L, R;
        if (!phrase(k, lib, lane, L, R)) return false;
        if (places) {
            const place::Place at = place::measure(L, R, kRate);
            printf("place %d %d %d\n", lane, place::bright(at), place::length(at));
            continue;
        }
        double peak = 0;
        for (size_t i = 0; i < L.size(); ++i) peak = fmax(peak, fmax(fabs(L[i]), fabs(R[i])));
        printf("level %d %.2f %.2f\n", lane, loudness(L, R, kRate), 20 * log10(peak + 1e-12));
    }
    return true;
}

// Lane `lane` alone, dry: one note held for two seconds at the ROOT its role gives it, in C, as the lane plays it when nobody has touched PITCH.
bool oneNote(const Kit& k, const SampleLib& lib, int lane, std::vector<float>& L, std::vector<float>& R) {
    static Project pj;
    makeNewProject(pj);
    applyKit(pj, k);
    atRest(pj);
    defaultFx(pj.fx);
    pj.bpm = 60;   // count-ok: a step is a quarter of a second
    pj.key = 0;
    Ground& g = pj.grounds[0];
    makeGround(g);
    const Sound& s = pj.sounds[lane];
    LaneHead& h = g.lanes[lane];
    setSource(h, SRC_STEPS);
    h.len = cap::kStepsPerBar;
    h.root = (uint8_t)homeRoot(s.role, s.engine, s.params, engines::paramsOf);
    StepCore& st = stepAt(g, lane, 0);
    setStepOn(st, true);
    st.vel = 100;
    st.gate = 127;
    for (int i = 0; i < cap::kLanes; ++i) {
        pj.sounds[i].mute = i != lane;
        pj.sounds[i].colour[engines::colour::DELAY] = pj.sounds[i].colour[engines::colour::REVERB] = 0;
    }
    refreshIdle(pj);
    return render(pj, lib, 3 * kRate, L, R, [](int) {});
}

// What the ear takes that note for: `tune`, dB, how loud its own note is beside its loudest partial, and `low`, how much of its energy lies under 200 Hz.
// Its own note: for a bass the first ten harmonics of the C it is played at (a string's fifth harmonic may lead); for a chord, lead or pad a C, from
// two octaves under where its role is played to one over.
struct Heard { double tune = -99, low = 0; };
Heard hear(const std::vector<float>& L, const std::vector<float>& R, Role role) {
    constexpr size_t kFft = 1 << 17, kAttack = kRate / 100, kLong = kRate * 6 / 5;   // count-ok: 0.34 Hz a bin; 10 ms; 1.2 s from the hit on
    constexpr double kNear = 0.45;   // semitones
    const auto power = [](std::vector<std::complex<double>> x) {
        place::fft(x);
        std::vector<double> p(kFft / 2);
        for (size_t k = 0; k < p.size(); ++k) p[k] = std::norm(x[k]);
        return p;
    };
    const auto hz = [](size_t k) { return (double)k * kRate / kFft; };
    const size_t n = L.size();
    std::vector<std::complex<double>> whole(kFft), hit(kFft);
    for (size_t i = 0; i < n && i < kFft; ++i) whole[i] = 0.5 * (L[i] + R[i]);
    const std::vector<double> all = power(whole);
    Heard out;
    double under = 0, sum = 0;
    for (size_t k = 0; k < all.size(); ++k) {
        if (hz(k) < 25) continue;
        sum += all[k];
        if (hz(k) < 200) under += all[k];
    }
    if (sum <= 0) return out;
    out.low = under / sum;
    std::vector<double> energy(n);
    double run = 0, top = 0;
    for (size_t i = 0; i < n; ++i) {
        const auto sq = [&](size_t j) { const double v = 0.5 * (L[j] + R[j]); return v * v; };
        run += sq(i) - (i >= kAttack ? sq(i - kAttack) : 0);
        top = fmax(top, energy[i] = run);
    }
    size_t at = 0;
    while (at < n && energy[at] < top / 10) ++at;
    at -= std::min(at, kAttack);
    for (size_t i = 0; i < kLong && at + i < n; ++i) hit[i] = 0.5 * (L[at + i] + R[at + i]) * (0.5 + 0.5 * cos(M_PI * (double)i / kLong));
    const std::vector<double> p = power(hit);
    const int home = roleDesc((uint8_t)role).home / 12 * 12;   // (a C)
    double loudest = 0, own = 0;
    for (size_t k = 1; k < p.size(); ++k) {
        if (hz(k) < 25) continue;
        const double v = p[k] * place::aWeight(hz(k)), note = 69 + 12 * log2(hz(k) / 440), up = note - home;
        bool mine = up > -24.5 && up < 12.5 && fabs(up - 12 * round(up / 12)) < kNear;
        if (role == Role::Bass) {
            mine = false;
            for (int h = 1; h <= 10; ++h) mine |= fabs(up - 12 * log2(h)) < kNear;
        }
        loudest = fmax(loudest, v);
        if (mine) own = fmax(own, v);
    }
    out.tune = own > 0 ? fmax(-99, 10 * log10(own / loudest)) : -99;
    return out;
}

bool writeWav(const std::string& out, const std::vector<float>& L, const std::vector<float>& R) {
    std::vector<int16_t> x;
    for (size_t i = 0; i < L.size(); ++i) for (float v : {L[i], R[i]}) x.push_back((int16_t)lrintf(fmaxf(-1.f, fminf(1.f, v)) * 32767.f));
    const uint32_t bytes = (uint32_t)x.size() * 2, head[11] = {0x46464952u, 36 + bytes, 0x45564157u, 0x20746D66u, 16, 1u | 2u << 16, kRate, kRate * 4, 4u | 16u << 16, 0x61746164u, bytes};
    std::ofstream f(out, std::ios::binary);
    f.write((const char*)head, sizeof head);
    f.write((const char*)x.data(), bytes);
    return (bool)f;
}

bool play(const Kit& k, const SampleLib& lib, int card, double seconds, int breakLane, const std::string& out) {
    static Project pj;
    makeNewProject(pj);
    if (!dealStarter(pj, (uint16_t)card, 0, true)) return false;
    applyKit(pj, k);
    for (Sound& s : pj.sounds) s.mute = 0;
    cut(pj, lib);
    LaneHead& h = pj.grounds[0].lanes[breakLane];
    setSource(h, SRC_STEPS);
    h.len = 32;   // count-ok: two bars, a break's length
    h.root = 60;
    StepCore& st = stepAt(pj.grounds[0], breakLane, 0);
    setStepOn(st, true);
    st.vel = 112;
    st.gate = 127;
    std::vector<float> L, R;
    const int frames = (int)(seconds * kRate);
    const double bar = 240.0 / (pj.grounds[0].bpm ? pj.grounds[0].bpm : pj.bpm) * kRate;   // (0: the Ground follows the song)
    const int join = (int)(floor(frames / bar / 4 + 0.01) * 2 * bar);   // on the two-bar line nearest the middle
    if (!render(pj, lib, frames, L, R, [&](int n) { pj.sounds[breakLane].mute = n < join - kBlock; })) return false;
    printf("play %s %.2f: the break joins at %.1f s\n", out.c_str(), loudness(L, R, kRate), join / (double)kRate);
    return out == "-" || writeWav(out, L, R);
}

// How much stretches of `len` samples are the same sound, 0..1, sample for sample: the mean over every two of them. Under 0: there are not two.
double alike(const std::vector<float>& L, const std::vector<float>& R, size_t len) {
    const size_t n = L.size() / len;
    double sum = 0;
    for (size_t a = 0; a < n; ++a)
        for (size_t b = a + 1; b < n; ++b) {
            double ab = 0, aa = 1e-9, bb = 1e-9;
            for (size_t i = 0; i < len; ++i) {
                const double x = L[a * len + i] + R[a * len + i], y = L[b * len + i] + R[b * len + i];
                ab += x * y, aa += x * x, bb += y * y;
            }
            sum += ab / sqrt(aa * bb);
        }
    return n < 2 ? -1 : sum / (double)(n * (n - 1) / 2);
}

// Starter `card` as PROJECTS starts it: on the kit described, when it names that one and `kits` is true, else on its factory kit. A line for the
// song, then its lanes' levels on MIX's meter; `out` "-" writes no file. `solo` (0: all) leaves one lane sounding.
bool song(const Kit& k, bool onCard, const SampleLib& lib, int card, double seconds, int solo, const std::string& out) {
    static Project pj;
    static Kit held;
    held = k;
    KitBank kits;
    kits.init(&held, 1);
    kits.add();
    makeNewProject(pj);
    if (!dealStarter(pj, (uint16_t)card, 0, true, onCard ? &kits : nullptr)) return false;
    if (onCard && pj.kit) return false;   // (it plays a factory kit: the Starter names another card kit, or none)
    if (solo) for (int l = 0; l < cap::kLanes; ++l) pj.sounds[l].mute = l != solo - 1;
    cut(pj, lib);
    refreshIdle(pj);
    std::vector<float> L, R;
    double lanes[cap::kLanes] = {};
    int blocks = 0;
    if (!render(pj, lib, (int)(seconds * kRate), L, R, [](int) {}, [&](audio::Instrument& inst) {
            for (int l = 0; l < cap::kLanes; ++l) lanes[l] += (double)inst.laneLevel(l) * inst.laneLevel(l);
            ++blocks;
        })) return false;
    double peak = 0;
    for (size_t i = 0; i < L.size(); ++i) peak = fmax(peak, fmax(fabs(L[i]), fabs(R[i])));
    audio::Loudness meter;   // (the instrument's own, which a song brought in while another plays is matched by)
    meter.prepare(kRate);
    for (size_t i = 0; i + kBlock <= L.size(); i += kBlock) meter.take(&L[i], &R[i], kBlock, 1.0f);
    printf("song %d %.2f %.2f", card, loudness(L, R, kRate), 20 * log10(peak + 1e-12));
    for (double x : lanes) printf(" %.1f", 10 * log10(x / blocks + 1e-12));
    printf(" %d\n", meter.value());
    const double same = alike(L, R, (size_t)(kRate * 480.0 / bpmOf(pj, pj.grounds[0])));   // two bars
    same < 0 ? printf("alike %d -\n", card) : printf("alike %d %.2f\n", card, same);
    return out == "-" || writeWav(out, L, R);
}

// The song Starter `card` is, with this kit chosen from KITS over it: `over <card> <loudness LUFS> <peak dBFS>`, as the board gives it at once.
bool over(const Kit& k, const SampleLib& lib, int card, double seconds) {
    static Project pj;
    makeNewProject(pj);
    if (!dealStarter(pj, (uint16_t)card, 0, true)) return false;
    applyKit(pj, k);
    cut(pj, lib);
    refreshIdle(pj);
    std::vector<float> L, R;
    if (!render(pj, lib, (int)(seconds * kRate), L, R, [](int) {})) return false;
    double peak = 0;
    for (size_t i = 0; i < L.size(); ++i) peak = fmax(peak, fmax(fabs(L[i]), fabs(R[i])));
    printf("over %d %.2f %.2f\n", card, loudness(L, R, kRate), 20 * log10(peak + 1e-12));
    return true;
}

// How much each mover and each effect of the kit is heard over Starter `card`: the lane alone, with it and without it.
bool heard(const Kit& k, const SampleLib& lib, int card, double seconds) {
    static Project pj;
    const auto has = [&](const Sound& s, int i) { return i < cap::kMovers ? s.movers[i].source != MSRC_OFF : s.slots.rec[i - cap::kMovers].effect != core::kNoUnit; };
    for (int lane = 0; lane < cap::kLanes; ++lane) {
        const Sound& s = k.sounds[lane];
        std::vector<float> L, R;
        for (int without = -1; without < cap::kMovers + cap::kLaneFx; ++without) {
            if (without >= 0 && !has(s, without)) continue;
            if (without < 0) {
                bool any = false;
                for (int i = 0; i < cap::kMovers + cap::kLaneFx; ++i) any = any || has(s, i);
                if (!any) break;
            }
            makeNewProject(pj);
            if (!dealStarter(pj, (uint16_t)card, 0, true)) return false;
            applyKit(pj, k);
            defaultFx(pj.fx);
            cut(pj, lib);
            for (int i = 0; i < cap::kLanes; ++i) {
                pj.sounds[i].mute = 0;
                if (i != lane) pj.sounds[i].colour[engines::colour::LEVEL] = engines::colour::kParamDefs[engines::colour::LEVEL].lo;
            }
            if (without >= cap::kMovers) pj.sounds[lane].slots.rec[without - cap::kMovers] = {};
            else if (without >= 0) pj.sounds[lane].movers[without] = Mover{};
            refreshIdle(pj);
            std::vector<float> l, r;
            if (!render(pj, lib, (int)(seconds * kRate), l, r, [](int) {})) return false;
            if (without < 0) { L = std::move(l); R = std::move(r); continue; }
            double all = 0, off = 0, bare = 0;
            for (size_t i = 0; i < L.size(); ++i) {
                all += (double)L[i] * L[i] + (double)R[i] * R[i];
                off += pow((double)L[i] - l[i], 2) + pow((double)R[i] - r[i], 2);
                bare += (double)l[i] * l[i] + (double)r[i] * r[i];
            }
            const bool slot = without >= cap::kMovers;
            printf("heard %d %s %d ", lane, slot ? "slot" : "mover", slot ? without - cap::kMovers : without);
            if (all / (double)L.size() < 1e-9) printf("- 0\n");
            else printf("%.1f %.1f\n", 10 * log10((off + 1e-12) / all), 10 * log10(all / (bare + 1e-12)));
        }
    }
    return true;
}

}  // namespace

int main() {
    static kitspec::Spec spec;
    const Kit& kit = spec.kit;
    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::string op;
        in >> op;
        const auto rest = [&] { std::string t; std::getline(in >> std::ws, t); return t; };
        bool ok = true;
        int a = -1, b = 0;
        double seconds = 0;
        if (const auto did = spec.take(op, in)) {
            ok = *did;
        } else if (op == "heard") {
            ok = (bool)(in >> a >> seconds) && heard(kit, spec.lib->lib, a, seconds);
        } else if (op == "banks") {
            std::ifstream f(rest(), std::ios::binary);
            gBanks.b.assign((std::istreambuf_iterator<char>(f)), {});
            ok = !gBanks.b.empty();
        } else if (op == "level" || op == "place") {
            ok = levels(kit, spec.lib->lib, op == "place");
        } else if (op == "note") {
            for (int lane = 0; ok && lane < cap::kLanes; ++lane) {
                if (kit.sounds[lane].engine == core::kNoUnit) continue;
                std::vector<float> L, R;
                if (!(ok = oneNote(kit, spec.lib->lib, lane, L, R))) break;
                const Heard h = hear(L, R, (Role)kit.sounds[lane].role);
                printf("note %d %ld %ld\n", lane, lrint(h.tune), lrint(h.low * 100));
            }
        } else if (op == "loud") {
            in >> b;
            ok = driveLoud(kit, spec.lib->lib, b);
        } else if (op == "play") {
            ok = (bool)(in >> a >> seconds >> b) && b >= 0 && b < cap::kLanes && play(kit, spec.lib->lib, a, seconds, b, rest());
        } else if (op == "over") {
            ok = (bool)(in >> a >> seconds) && over(kit, spec.lib->lib, a, seconds);
        } else if (op == "song" || op == "bare") {
            ok = (bool)(in >> a >> seconds >> b) && b >= 0 && b <= cap::kLanes && song(kit, op == "song", spec.lib->lib, a, seconds, b, rest());
        } else {
            ok = op.empty();
        }
        if (!ok) { fprintf(stderr, "card_kit: cannot do: %s\n", line.c_str()); return 1; }
    }
    return 0;
}
