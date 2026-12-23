// The sound bench: what the host tools need from the C++, so they never write the file format or guess a level. tools/card_kits.py makes, levels
// and plays the card's kits with it (M27); tools/phrase_level.py levels every preset and pack sample by the same measure (A2, A6).
//   card_kit < spec      one job per line; a kit is described first, then used:
//     kit <NAME>                                     a new kit, its effects the defaults
//     file <n> <folder>/<file.wav> <path>            the pack file a sound plays, sorted by name; `tags <folder> <TAGS.TXT>` once per folder
//     fx <view> <index> <value>                      one stored effect value
//     sound <lane> <unit> <role> <voices> <trim> [<preset id>]   lane 0 first (the id is what the lane is called by); then its values:
//     p <index> <value> | c <index> <value>          the engine's (a sampler's: see s) and COLOUR's, as stored
//     s <PAGE> <knob> <value>                        a sampler page's knob by its names, a list's value by its word
//     m <source> <target> <start> <follow> <depth> <rate> <skew> <phase> <fade>   its next mover, as stored (app/Mover.h). `level` and `loud` leave
//                                                    the movers out: a wave swings round the knob, and the measure is what it swings round
//     sample <folder>/<file.wav>                     what a sampler or GRAIN sound plays
//     write <file.KIT>
//     banks <BANKS.NPK>                              PRISM's card banks, for the presets that play one (kept from then on)
//     level                                          a line per lane: `level <lane> <loudness LUFS> <peak dBFS>`, the lane alone, dry, playing its
//                                                    (`place` instead: `place <lane> <bright> <length>`, the bytes of Place.h, on the same phrase)
//                                                    role's phrase (kPhrases): what the ear gets in a song, not what one hit's peak says
//     loud [<Starter card>]                          `loud <lane> <LOUD> <error dB>`: COLOUR's LOUD (engines/ColourParams.h), the one that keeps the
//                                                    phrase's loudness nearest its own over the whole of DRIVE, and how far off that still is; with a
//                                                    Starter, on what its lane plays there (its phrase where that is nothing)
//     song <Starter card> <seconds> <lane, 0 all> <out.wav or ->   the Starter as PROJECTS starts it on this kit (`bare`: on its factory kit, as with no
//                                                    card): `song <card> <loudness LUFS> <peak dBFS>`, then its ten lanes on MIX's meter, dB, and
//                                                    how loud the instrument itself hears it (audio/Loudness.h: Project::loud)
//     play <Starter card> <seconds> <break lane> <out.wav or ->   the Starter's Ground on this kit; the break lane, hit once a pass, joins
//                                                    half-way: `play <out> <loudness LUFS>: ...`
//     heard <Starter card> <seconds>                 a line per mover: `heard <lane> <mover> <dB>`, how much of the lane, alone in that song, is
//                                                    another sound without it (0: as loud as the lane itself), or `-` where the lane is silent there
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

#include "SaveTo.h"
#include "Loudness.h"
#include "Place.h"
#include "app/PrismLfo.h"
#include "app/FxParams.h"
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
#include "audio/Sounds.h"
#include "audio/WaveBanks.h"
#include "engines/ColourParams.h"
#include "engines/Registry.h"

using namespace app;

namespace {

constexpr int kRate = 44100, kBlock = 32;   // count-ok: the board's rate and block
constexpr int kPages[] = {PG_SMP, PG_SFLT, PG_SAMP, PG_MOD, PG_GRIT, PG_SLC, PG_LOOP};

struct Lib {   // the built-in samples, then the kit's own, sorted by name as the card's are
    SampleLib lib;
    std::vector<int16_t> store = std::vector<int16_t>(kFactoryFrames);
    std::vector<std::unique_ptr<std::string>> names;
    std::vector<std::unique_ptr<std::vector<int16_t>>> audio;
    Lib() { buildFactorySamples(lib, store.data(), store.size()); }
    bool add(const std::string& name, const std::string& path) {
        std::ifstream f(path, std::ios::binary);
        const std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), {});
        const auto rd = [&](size_t at, int n) { uint32_t v = 0; for (int i = 0; i < n && at + (size_t)i < b.size(); ++i) v |= (uint32_t)b[at + (size_t)i] << (8 * i); return v; };
        uint32_t rate = 0;
        auto x = std::make_unique<std::vector<int16_t>>();
        for (size_t at = 12; at + 8 <= b.size(); at += 8 + rd(at + 4, 4) + (rd(at + 4, 4) & 1)) {   // 16-bit mono, chunks in any order
            if (!memcmp(&b[at], "fmt ", 4) && rd(at + 8, 2) == 1 && rd(at + 10, 2) == 1 && rd(at + 22, 2) == 16) rate = rd(at + 12, 4);
            if (!memcmp(&b[at], "data", 4)) for (size_t i = 0; i + 1 < rd(at + 4, 4); i += 2) x->push_back((int16_t)rd(at + 8 + i, 2));
        }
        if (!rate || x->size() < 2 || lib.count >= kMaxSamples) return false;
        names.push_back(std::make_unique<std::string>(name));
        SampleItem& it = lib.items[lib.count++];
        it = SampleItem{};
        it.path = names.back()->c_str();
        it.length = (uint32_t)x->size();
        it.rate = rate;
        it.data = x->data();
        audio.push_back(std::move(x));
        lib.sortedEnd = lib.count;
        return true;
    }
};

struct File : ByteSink, ByteSource {
    std::vector<uint8_t> b;
    size_t at = 0;
    bool write(const void* d, size_t n) override { b.insert(b.end(), (const uint8_t*)d, (const uint8_t*)d + n); return true; }
    bool read(void* d, size_t n) override { if (at + n > b.size()) return false; memcpy(d, b.data() + at, n); at += n; return true; }
};

bool setSampler(Sound& s, const std::string& page, const std::string& knob, const std::string& value) {
    for (int id : kPages) {
        const PageDef& pg = pageDef(id);
        if (page != pg.title) continue;
        for (int i = 0; i < kParamsPerPage; ++i) {
            const app::ParamDef& d = pg.p[i];
            if (!d.name || knob != d.name) continue;
            int v = -1;
            if (d.list) { for (int k = 0; k <= d.max; ++k) if (value == d.list[k]) v = k; if (v < 0) return false; }
            else { char* end; v = (int)strtol(value.c_str(), &end, 10); if (*end || v < d.min || v > d.max) return false; }
            audio::sounds::pagesOf(s)[lanePageIndex(id)][i] = (int16_t)v;
            return true;
        }
    }
    return false;
}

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

void atRest(Project& pj) { for (Sound& s : pj.sounds) for (Mover& m : s.movers) m = Mover{}; }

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
    h.source = SRC_STEPS;
    h.len = (uint8_t)steps;
    h.root = (uint8_t)ph.root;
    h.gate = (uint8_t)ph.gate;
    h.pitch = 0;   // Follow::Free: the notes as written
    for (int i = 0, hit = 0; i < steps; ++i) {
        const char c = ph.hits[i % len];
        if (c == '.') continue;
        StepCore& st = stepAt(g, lane, i);
        st.flags |= kStepOn;
        st.vel = c == 'X' ? 124 : c == 'o' ? 56 : 100;   // (as a Starter's hits: app/Starters.cpp)
        st.gate = (uint8_t)ph.gate;
        st.note = ph.notes[hit++ % 4];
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
    h.source = SRC_STEPS;
    h.len = 32;   // count-ok: two bars, a break's length
    h.root = 60;
    StepCore& st = stepAt(pj.grounds[0], breakLane, 0);
    st.flags |= kStepOn;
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

// How much each mover of the kit is heard over Starter `card`: the lane alone, with it and without it.
bool heard(const Kit& k, const SampleLib& lib, int card, double seconds) {
    static Project pj;
    for (int lane = 0; lane < cap::kLanes; ++lane) {
        std::vector<float> L, R;
        for (int without = -1; without < cap::kMovers; ++without) {
            if (without >= 0 && k.sounds[lane].movers[without].source == MSRC_OFF) continue;
            if (without < 0 && !std::any_of(std::begin(k.sounds[lane].movers), std::end(k.sounds[lane].movers), [](const Mover& m) { return m.source != MSRC_OFF; })) break;
            makeNewProject(pj);
            if (!dealStarter(pj, (uint16_t)card, 0, true)) return false;
            applyKit(pj, k);
            defaultFx(pj.fx);
            cut(pj, lib);
            for (int i = 0; i < cap::kLanes; ++i) {
                pj.sounds[i].mute = 0;
                if (i != lane) pj.sounds[i].colour[engines::colour::LEVEL] = engines::colour::kParamDefs[engines::colour::LEVEL].lo;
            }
            if (without >= 0) pj.sounds[lane].movers[without] = Mover{};
            refreshIdle(pj);
            std::vector<float> l, r;
            if (!render(pj, lib, (int)(seconds * kRate), l, r, [](int) {})) return false;
            if (without < 0) { L = std::move(l); R = std::move(r); continue; }
            double all = 0, off = 0;
            for (size_t i = 0; i < L.size(); ++i) {
                all += (double)L[i] * L[i] + (double)R[i] * R[i];
                off += pow((double)L[i] - l[i], 2) + pow((double)R[i] - r[i], 2);
            }
            if (all / (double)L.size() < 1e-9) printf("heard %d %d -\n", lane, without);
            else printf("heard %d %d %.1f\n", lane, without, 10 * log10((off + 1e-12) / all));
        }
    }
    return true;
}

}  // namespace

int main() {
    auto lib = std::make_unique<Lib>();
    setSampleLib(&lib->lib);
    static Kit kit;
    Sound* s = nullptr;
    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::string op;
        in >> op;
        const auto rest = [&] { std::string t; std::getline(in >> std::ws, t); return t; };
        const auto tabs = [&] { std::vector<std::string> f; std::istringstream r(rest()); for (std::string t; std::getline(r, t, '\t');) f.push_back(t); f.resize(3); return f; };
        bool ok = true;
        int a = -1, b = 0;
        if (op == "kit") {
            lib = std::make_unique<Lib>();
            setSampleLib(&lib->lib);
            memset(&kit, 0, sizeof kit);
            strncpy(kit.name, rest().c_str(), sizeof kit.name - 1);
            for (Sound& x : kit.sounds) makeSound(x, core::kNoUnit, engines::paramsOf);
            defaultFx(kit.fx);
        } else if (op == "group") {
            ok = (bool)(in >> a) && a > 0 && a < kKitGroupCount;
            kit.group = (uint8_t)a;
        } else if (op == "file") {
            const auto f = tabs();
            ok = lib->add(f[0], f[1]);
        } else if (op == "tags") {
            std::ifstream f(rest());
            const std::string t((std::istreambuf_iterator<char>(f)), {});
            ok = !t.empty();
            lib->lib.applyTags(0, lib->lib.count, t.data(), t.size());
        } else if (op == "fx") {
            int v = 0;
            ok = (bool)(in >> a >> b >> v);
            if (ok) fxValues(kit.fx, a, 0)[b] = (int16_t)v;
        } else if (op == "sound") {
            int unit = 0, role = 0, voices = 1, trim = 0, preset = -1;
            ok = (bool)(in >> a >> unit >> role >> voices >> trim) && a >= 0 && a < cap::kLanes;
            if (!(in >> preset)) preset = -1;   // (none: the lane goes by its role)
            if (ok) {
                s = &kit.sounds[a];
                makeSound(*s, (core::UnitId)unit, engines::paramsOf);
                if (unit == core::unit::Sampler) {
                    int16_t synth[kSynthPages][kParamsPerPage];
                    defaultSynthPages(synth);
                    defaultLanePages(audio::sounds::pagesOf(*s));
                    memcpy(audio::sounds::pagesOf(*s)[PG_GLOB], synth[PG_GLOB], sizeof synth[PG_GLOB]);
                }
                s->preset = (int16_t)preset;
                s->role = (uint8_t)role;
                s->voices = (uint8_t)voices;
                s->trim = (int16_t)trim;
            }
        } else if (op == "p" || op == "c") {
            ok = s && (in >> a >> b) && a >= 0 && a < (op == "p" ? cap::kSoundParams : cap::kColourParams);
            if (ok) (op == "p" ? s->params : s->colour)[a] = (int16_t)b;
        } else if (op == "s") {
            const auto f = tabs();
            ok = s && setSampler(*s, f[0], f[1], f[2]);
        } else if (op == "m") {
            int v[9];   // count-ok: a mover's fields
            for (int& x : v) ok = ok && (in >> x);
            Mover* const end = s ? std::end(s->movers) : nullptr;
            Mover* const to = s ? std::find_if(std::begin(s->movers), end, [](const Mover& m) { return m.source == MSRC_OFF; }) : nullptr;
            ok = ok && s && to != end;
            if (ok) *to = {(uint8_t)v[0], (uint8_t)v[1], (uint8_t)v[2], (uint8_t)v[3], (int16_t)v[4], (int16_t)v[5], (int16_t)v[6], (uint16_t)v[7], (uint16_t)v[8]};
        } else if (op == "heard") {
            double seconds = 0;
            ok = (bool)(in >> a >> seconds) && heard(kit, lib->lib, a, seconds);
        } else if (op == "sample") {
            const int at = lib->lib.find(rest().c_str());
            ok = s && at >= 0;
            if (ok) s->params[0] = (int16_t)at;
        } else if (op == "write") {
            const std::string path = rest();
            File f;
            static Project scratch;
            static Kit back;
            int missing = 0;
            for (Sound& so : kit.sounds) if (so.engine == core::unit::Prism) prismLfoMoves(so.params, so.movers);   // (as reading it does)
            ok = writeKit(kit, f, &lib->lib) && readKit(f, scratch, back, &lib->lib, &missing) && missing == 0;   // (what the device will read)
            for (int l = 0; ok && l < cap::kLanes; ++l)
                ok = back.sounds[l].engine == kit.sounds[l].engine && !memcmp(back.sounds[l].params, kit.sounds[l].params, sizeof kit.sounds[l].params) &&
                     !memcmp(back.sounds[l].colour, kit.sounds[l].colour, sizeof kit.sounds[l].colour) && !memcmp(back.sounds[l].movers, kit.sounds[l].movers, sizeof kit.sounds[l].movers) && back.sounds[l].trim == kit.sounds[l].trim;
            ok = ok && !memcmp(&back.fx, &kit.fx, sizeof kit.fx) && back.group == kit.group;
            std::ofstream o(path, std::ios::binary);
            if (ok) o.write((const char*)f.b.data(), (std::streamsize)f.b.size());
            ok = ok && (bool)o;
        } else if (op == "banks") {
            std::ifstream f(rest(), std::ios::binary);
            gBanks.b.assign((std::istreambuf_iterator<char>(f)), {});
            ok = !gBanks.b.empty();
        } else if (op == "level" || op == "place") {
            ok = levels(kit, lib->lib, op == "place");
        } else if (op == "loud") {
            in >> b;
            ok = driveLoud(kit, lib->lib, b);
        } else if (op == "play") {
            double seconds = 0;
            ok = (bool)(in >> a >> seconds >> b) && b >= 0 && b < cap::kLanes && play(kit, lib->lib, a, seconds, b, rest());
        } else if (op == "over") {
            double seconds = 0;
            ok = (bool)(in >> a >> seconds) && over(kit, lib->lib, a, seconds);
        } else if (op == "song" || op == "bare") {
            double seconds = 0;
            ok = (bool)(in >> a >> seconds >> b) && b >= 0 && b <= cap::kLanes && song(kit, op == "song", lib->lib, a, seconds, b, rest());
        } else {
            ok = op.empty();
        }
        if (!ok) { fprintf(stderr, "card_kit: cannot do: %s\n", line.c_str()); return 1; }
    }
    return 0;
}
