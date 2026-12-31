// What a release saved opens in every later one and plays what it played (docs/STORAGE.md). tests/storage/fixtures/
// released/<release> holds songs, a kit and sounds that release itself saved, and answers.txt, what it said of them:
// what the screen shows of each, the notes it plays, and how loud each lane is, half a second at a time, in fourteen
// bands and on each side. Louder or softer by kApart anywhere is another sound; arithmetic that rounds otherwise (0.1
// dB, the board's against this one's) is not.
//
// A FAILURE IS A SONG OF A PLAYER'S THAT CHANGED. Convert the old value where the file is read (app/ProjectFile.cpp).
// Nothing here writes answers again, and DBOY_UPDATE_GOLDEN has no say: kReleases holds each folder to its bytes.
//
// A new release that stores something new: save files that use it with that release's own build into a new folder, let
// that same build say what they are (released_test answers <folder> <its commit>), and give the folder its row in
// kReleases.
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <list>
#include <memory>
#include <string>
#include <vector>

#include "PresetHost.h"
#include "app/Kit.h"
#include "app/KitSwap.h"
#include "app/Cards.h"
#include "app/Model.h"
#include "app/PresetSound.h"
#include "app/ProjectFile.h"
#include "app/Row.h"
#include "app/SampleLib.h"
#include "app/Sequencer.h"
#include "app/Slicer.h"
#include "audio/Hearing.h"
#include "audio/Instrument.h"
#include "core/Crc32.h"
#include "engines/Drum.h"
#include "engines/Metal.h"
#include "engines/Modal.h"
#include "engines/String.h"

using namespace app;

namespace {

struct Release {
    const char* name;
    uint32_t bytes;   // of all its files, by name
};
constexpr Release kReleases[] = {
    {"1.0", 0x740a7702u}, {"1.1", 0xbecb4292u}, {"1.2", 0x3ea0c971u}, {"1.3", 0xe8ce0973u}};
constexpr double kApart = 0.3;   // dB
constexpr double kDeep = 35.0;   // dB under the loudest band of its half second: what is further down is not compared
constexpr double kQuiet = -65.0, kFloor = -90.0;

using Bytes = std::vector<uint8_t>;
using Lines = std::vector<std::string>;

int checks = 0, fails = 0;
void ok(bool good, const std::string& what) {
    ++checks;
    if (!good && ++fails <= 60) printf("FAIL %s\n", what.c_str());
}
template <class... A>
std::string say(const char* how, A... a) {
    char t[512];
    snprintf(t, sizeof t, how, a...);
    return t;
}

Bytes fileAt(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(in), {});
}
Lines filesIn(const std::string& dir) {
    Lines out;
    if (DIR* d = opendir(dir.c_str())) {
        while (dirent* e = readdir(d))
            if (e->d_name[0] != '.') out.push_back(e->d_name);
        closedir(d);
    }
    std::sort(out.begin(), out.end());
    return out;
}
bool ends(const std::string& s, const char* with) {
    const size_t n = strlen(with);
    return s.size() > n && !s.compare(s.size() - n, n, with);
}

struct Memory : ByteSource {
    const Bytes& b;
    size_t at = 0;
    explicit Memory(const Bytes& from) : b(from) {}
    bool read(void* out, size_t n) override {
        if (n > b.size() - at) return false;
        memcpy(out, b.data() + at, n);
        at += n;
        return true;
    }
};

// Every song lies in one folder with a copy of each file it could name there: only one from TO SHARE looks (1.3), by
// the keys that begin with the song's own file name.
constexpr char kShared[] = "SHARED/";
bool besideIt(const SampleItem& it) { return it.path && !strncmp(it.path, "/SHARED/", 8); }

// The player's card: the firmware's own twelve sounds and a recording, a decaying hit on each of its eight beats
constexpr int kTakeRate = 22050, kTakeFrames = 4 * kTakeRate;
struct Card {
    SampleLib lib;
    std::vector<int16_t> store = std::vector<int16_t>(kFactoryFrames), take = std::vector<int16_t>(kTakeFrames);
    std::vector<Kit> room = std::vector<Kit>(4);
    KitBank kits;
    Card() {
        buildFactorySamples(lib, store.data(), store.size());
        uint32_t noise = 1;
        for (int i = 0; i < kTakeFrames; ++i) {
            const int beat = kTakeFrames / 8, k = i / beat;
            const double t = (double)(i % beat) / kTakeRate;
            noise = noise * 1664525u + 1013904223u;
            const double hiss = (double)(int32_t)noise / 2147483648.0;
            take[(size_t)i] = (int16_t)(exp(-t * (6 + 3 * (k % 3))) *
                                        (9000 * sin(2 * M_PI * (110 + 55 * k) * t) + (k % 2 ? 5000 : 900) * hiss));
        }
        SampleItem& it = lib.items[lib.count];
        it = SampleItem{};
        strcpy(it.name, "REC0001");
        it.path = "REC/REC0001.wav";
        it.cat = (uint8_t)lib.addCategory("REC");
        it.data = take.data();
        it.length = kTakeFrames;
        it.rate = kTakeRate;
        lib.sortedEnd = ++lib.count;
        kits.init(room.data(), (int)room.size());
        static std::list<std::string> paths;
        lib.pathRoom = [](int n) { return n > 0 ? paths.emplace_back((size_t)n, 0).data() : nullptr; };
    }
    // The files a song or a kit names and this card lacks: here after all, each a copy of the recording, or gone again.
    // Returns how many.
    int others(bool here) {
        int n = 0;
        for (int i = 0; i < lib.count; ++i) {
            SampleItem& it = lib.items[i];
            if (!it.path || !strcmp(it.path, "REC/REC0001.wav")) continue;
            it.data = here ? take.data() : nullptr;
            it.length = here ? kTakeFrames : 0;
            it.rate = here ? kTakeRate : 0;
            ++n;
        }
        return n;
    }
    // The files beside a song from TO SHARE, as others() has them
    void beside() {
        for (int i = 0; i < lib.count; ++i)
            if (SampleItem& it = lib.items[i]; besideIt(it)) {
                it.data = take.data();
                it.length = kTakeFrames;
                it.rate = kTakeRate;
            }
    }
};

// What is plugged into LINE IN, the codec's words, left then right: a voice that sings a new note each half second, 40
// cents flat, and a tick on each quarter of one, high and low by turns. The two sides differ, for INPUT.
void lineIn(uint32_t at, uint32_t* rx, int frames) {
    constexpr int kHalf = 22050, kNotes[] = {0, 3, 7, 5, 10, 7, 2, -2};
    for (int i = 0; i < frames; ++i, ++at) {
        const double t = (double)(at % kHalf) / 44100, tick = (double)(at % (kHalf / 2)) / 44100;
        const double hz = 196 * pow(2.0, (kNotes[at / kHalf % 8] - 0.4) / 12);
        double voice = 0;
        for (int k = 1; k <= 8; ++k) voice += sin(2 * M_PI * k * hz * t) / k;
        voice *= 0.16 * std::min(1.0, t * 50) * exp(-3 * t);
        const double hit = 0.3 * exp(-60 * tick) * sin(2 * M_PI * (at / (kHalf / 2) % 2 ? 2600 : 110) * tick);
        rx[2 * i] = (uint32_t)(int32_t)(2147483647.0 * (voice + 0.2 * hit));
        rx[2 * i + 1] = (uint32_t)(int32_t)(2147483647.0 * (0.2 * voice + hit));
    }
}

// Values that neither the notes nor the sound tell: by their place, which never changes
struct Unheard {
    core::UnitId unit;
    int at[9];
};
constexpr Unheard kUnheard[] = {
    {core::unit::Prism,
     {35, 41, 56, 58, 59, -1}},   // BANK, O2 BANK (this card holds none), LOOP ERR, STACK DET and MIX
    {core::unit::Sampler,
     {30, 31, 46, 47, 48, 50, 51, 54, -1}},   // WHEEL, PRESSURE; SENS, GRID; AUTO, UNIT, CURVE, SEARCH
    {core::unit::LaneStutter, {4, -1}},   // LENGTH
};

// ENVELOPE's four on the engines that got it in 1.3: a sound that dies away by itself hides some of them
struct Envelope {
    core::UnitId unit;
    int attack;
};
constexpr Envelope kEnvelope[] = {{core::unit::Drum, engines::drum::ATTACK},
                                  {core::unit::Metal, engines::metal::ATTACK},
                                  {core::unit::Modal, engines::modal::ATTACK},
                                  {core::unit::String, engines::string::ATTACK}};
std::string envelope(const Sound& s) {   // "" where nobody turned it
    for (const Envelope& e : kEnvelope) {
        if (e.unit != s.engine) continue;
        int n;
        const core::ParamDef* const d = engines::paramsOf(s.engine, &n);
        std::string t = " envelope";
        bool turned = false;
        for (int i = e.attack; i < e.attack + 4; ++i) {
            t += say(" %d", s.params[i]);
            turned = turned || s.params[i] != d[i].def;
        }
        if (turned) return t;
    }
    return "";
}
std::string unheard(const Sound& s) {
    std::string t;
    for (const Unheard& u : kUnheard) {
        const int16_t* v = u.unit == s.engine ? s.params : nullptr;
        for (const auto& r : s.slots.rec)
            if (r.effect == u.unit) v = r.v;
        for (int i = 0; v && u.at[i] >= 0; ++i) t += say("%s %d", i ? "" : " and", v[u.at[i]]);
    }
    return t + envelope(s);
}

// ---- what a song says of itself: what neither its notes nor its sound would show
// What 1.0 had not is said only where a song uses it: a released folder's answers stay as they are.
Lines facts(const Project& pj, const Card& card, int missing) {
    Lines out;
    out.push_back(say("song \"%s\" bpm %d swing %d key %d scale %d master %d loud %d temp %d %d kit %d mints %d",
                      pj.name, pj.bpm, pj.swing, pj.key, pj.scale, pj.master, pj.loud, pj.tempRelease, pj.tempLand,
                      pj.kit, pj.mints));
    const FxSettings& fx = pj.fx;
    out.push_back(say("mix delay tone %d chorus tone %d return %d fades %d %d", fx.delay[3], fx.chorus[5], fx.chorus[7],
                      pj.mixMovers[0].fade, pj.mixMovers[1].fade));
    if (pj.hears || pj.lineGain || pj.lineSide)
        out.push_back(say("hears %d gain %d input %d", pj.hears, pj.lineGain, pj.lineSide));
    if (missing) out.push_back(say("samples missing %d", missing));
    SampleSet used;
    samplesNamed(pj, used, card.lib.count);
    for (int i = 0; i < card.lib.count; ++i)
        if (used[(size_t)i] && besideIt(card.lib.items[i])) out.push_back(say("beside it %s", card.lib.items[i].path));
    std::string hand = "hand";
    for (const uint16_t id : pj.hand) hand += say(" %d", id);
    out.push_back(hand);
    for (int l = 0; l < kLanes; ++l) {
        const Sound& s = pj.sounds[l];
        std::string t =
            say("lane %d engine %d preset %d voices %d priority %d mute %d role %d midi %d %d out %d %d %d %d", l + 1,
                s.engine, s.preset, s.voices, s.priority, s.mute, s.role, s.midiCh, s.midiNote, s.out.ch, s.out.note,
                s.out.plays, s.out.patch);
        if (core::playsSample(s.engine) && s.params[0] >= 0 && s.params[0] < card.lib.count) {
            t += say(" sample %s", card.lib.items[s.params[0]].name);
            for (int i = 0; i < card.lib.count; ++i)   // two of one name: which
                if (used[(size_t)i] && i != s.params[0] &&
                    !strcmp(card.lib.items[i].name, card.lib.items[s.params[0]].name)) {
                    t += say(" at %s", card.lib.items[s.params[0]].path);
                    break;
                }
        }
        if (s.slots.choke) t += say(" choke %d", s.slots.choke);
        out.push_back(t + unheard(s));
    }
    for (int i = 0; i < pj.rowLen; ++i) {
        const RowSlot& r = pj.row[i];
        const char* own = rowKitName(pj, r.kit);
        out.push_back(say("slot %d ground %d times %d kit %s", i + 1, r.ground, r.times,
                          own ? own : std::to_string(r.kit).c_str()) +
                      (r.move ? say(" move %d", r.move) : ""));
    }
    out.push_back(say("row loop %d events %d moves %d", pj.rowLoop, pj.nRowEvents, pj.moves.n));
    for (int g = 0; g < kGrounds; ++g) {
        const Ground& gr = pj.grounds[g];
        int steps = 0;
        for (int i = 0; i < cap::kGroundSteps; ++i) steps += stepOn(gr.steps[i]);
        if (!steps && !gr.worlds[0].type) continue;
        out.push_back(say("ground %d bars %d bpm %d swing %d energy %d steps %d locks %d seed %u worlds %d %d %d %d",
                          g + 1, gr.bars, gr.bpm, gr.swing, gr.rest, steps, gr.nLocks, (unsigned)gr.seed,
                          gr.worlds[0].type, gr.worlds[1].type, gr.worlds[2].type, gr.worlds[3].type));
        std::string lanes = say("ground %d arp gates and lengths away", g + 1);
        for (const LaneHead& h : gr.lanes) lanes += say(" %d/%d", h.arp.gate, h.lenAway);
        out.push_back(lanes);
    }
    for (const Phrase& p : pj.phrases)
        if (p.id) out.push_back(say("phrase %d kind %d len %d %s", p.id, p.kind, p.len, p.name));
    for (const MintedCard& m : pj.minted)
        if (m.id) out.push_back(say("card %d slot %d life %d moves %d %.12s", m.id, m.slot, m.life, m.nFx, m.name));
    return out;
}

// ---- the notes, from PLAY
struct Notes : NoteSink {
    uint32_t hash = 2166136261u;
    int n = 0;
    void add(uint32_t v) {
        for (int i = 0; i < 4; ++i) hash = (hash ^ (v >> 8 * i & 255)) * 16777619u;
    }
    int32_t noteOn(const NoteStart& s, int) override {
        ++n;
        add((uint32_t)s.tick);
        add((uint32_t)s.lane << 24 | (uint32_t)(uint8_t)s.pitch << 16 | (uint32_t)(uint8_t)s.slice << 8 |
            (uint32_t)(s.vel01 * 127.0f + 0.5f));
        return 0;
    }
    void noteOff(int, int32_t, int) override {}
};

// A lane that plays in this part, muted at the start or not
bool laneHeard(const Project& pj, int part, int lane) {
    for (int g = 0; g < kGrounds; ++g) {
        bool in = g == part;
        for (int s = 0; s < pj.rowLen; ++s) in = in || (part == kRowSong && pj.row[s].ground == g);
        if (in && lanePlaysOn(pj, pj.grounds[g], lane)) return true;
    }
    return false;
}
// What there is to play: its row, or each Ground that plays
std::vector<int> parts(const Project& pj) {
    if (pj.rowLen) return {kRowSong};
    std::vector<int> out;
    for (int g = 0; g < kGrounds; ++g) {
        bool any = false;
        for (int l = 0; l < kLanes; ++l) any = any || laneHeard(pj, g, l);
        if (any) out.push_back(g);
    }
    return out;
}

std::string notesOf(const Project& from, int part) {
    Notes out;
    const auto pj = std::make_unique<Project>(from);   // a song that plays moves its own values
    const auto tp = std::make_unique<Transport>();
    const auto seq = std::make_unique<Sequencer>(*pj, *tp, out);
    if (part == kRowSong) {
        tp->songPlaying = 1;
        tp->startRow = 0;
    } else tp->pat = (uint8_t)part;
    tp->playing = 1;
    int steps = 0;
    if (part == kRowSong)
        for (int s = 0; s < from.rowLen; ++s) steps += (int)rowSlotSteps(from, s);
    else steps = 2 * from.grounds[part].bars * cap::kStepsPerBar;
    for (int b = 0; b < 200000 && tp->playing && tp->gstep < steps; ++b) seq->process(256, (uint32_t)b * 6);
    return say("notes %d %08x", out.n, (unsigned)out.hash);
}

// ---- the sound
constexpr double kRate = 44100.0,
                 kBand[] = {55, 84, 128, 194, 296, 451, 686, 1045, 1592, 2425, 3693, 5624, 8566, 13046};
constexpr int kBands = (int)(sizeof kBand / sizeof *kBand), kEach = kBands + 2, kSlice = 22050;
struct Band {   // a band-pass, 0 dB at its middle, Q 3
    double b0, a1, a2, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    explicit Band(double hz) {
        const double w = 2 * M_PI * hz / kRate, alpha = sin(w) / 6;
        b0 = alpha / (1 + alpha);
        a1 = -2 * cos(w) / (1 + alpha);
        a2 = (1 - alpha) / (1 + alpha);
    }
    double operator()(double x) {
        const double y = b0 * (x - x2) - a1 * y1 - a2 * y2;
        x2 = x1, x1 = x, y2 = y1, y1 = y;
        return y;
    }
};
using Levels = std::vector<double>;   // kEach a slice: the bands of both sides together, the left, the right; dB
Levels levelsOf(const std::vector<float>& lr) {
    Levels out;
    std::vector<Band> bands(kBand, kBand + kBands);
    double sum[kEach] = {};
    const size_t frames = lr.size() / 2;
    for (size_t i = 0; i < frames; ++i) {
        const double l = lr[2 * i], r = lr[2 * i + 1];
        for (int b = 0; b < kBands; ++b) {
            const double y = bands[(size_t)b]((l + r) / 2);
            sum[b] += y * y;
        }
        sum[kBands] += l * l;
        sum[kBands + 1] += r * r;
        if ((i + 1) % kSlice && i + 1 < frames) continue;
        for (double& s : sum) {
            out.push_back(std::max(kFloor, 10 * log10(s / kSlice + 1e-20)));
            s = 0;
        }
    }
    return out;
}

bool playsLive(const Project& pj, int lane) { return pj.sounds[lane].engine == core::unit::Live; }
// The lane that PAWNSHOP buys from to play this one, or -1
int soldBy(const Ground& g, const LaneHead& h) {
    const WorldSetup& w = g.worlds[h.world];
    return h.over && w.type == core::unit::Pawnshop && w.hear < kLanes ? w.hear : -1;
}
// One lane as it is in the song, or all of them (-1). What it listens to plays on, unheard; the rest is muted.
Levels soundOf(const Project& from, int part, int lane, Card& card) {
    static Kit staged, home;
    const auto pj = std::make_unique<Project>(from);
    bool live = false, tapped = false;
    for (int l = 0; l < kLanes; ++l) live = live || playsLive(from, l);
    if (lane >= 0) {
        uint32_t on = 1u << lane | 1u << duckSource(from);
        for (const Mover& m : from.sounds[lane].movers)
            if (fromLane(m.source) >= 0) on |= 1u << fromLane(m.source);
        for (const Ground& g : from.grounds)
            if (soldBy(g, g.lanes[lane]) >= 0) on |= 1u << soldBy(g, g.lanes[lane]);
        for (int l = 0; l < kLanes; ++l) tapped = tapped || (from.hears && on >> l & 1 && playsLive(from, l));
        if (tapped) on |= 1u << (from.hears - 1);
        for (int l = 0; l < kLanes; ++l) {
            if (!(on >> l & 1)) pj->sounds[l].mute = 1;
            // a stem has no lane to tap: the others are turned down
            else if (tapped && l != lane) pj->sounds[l].colour[engines::colour::LEVEL] = -600;
        }
    }
    const auto tp = std::make_unique<Transport>();
    tp->kit.staged = &staged;
    tp->songKit.home = &home;
    tp->songKit.bank = &card.kits;
    const auto inst = std::make_unique<audio::Instrument>();
    inst->init(kRate, *pj, *tp, card.lib);
    inst->setAutoDegrade(false);
    inst->setRendering(!live);   // an export has no LIVE
    inst->setOnlyLane(tapped ? -1 : lane);
    // as the hosts do it (audio/Turn.h)
    static std::vector<int16_t> own(audio::Strip::kOwn), ring((size_t)(20 * kRate));
    const auto hearing = std::make_unique<audio::Hearing>();
    const auto line = std::make_unique<audio::LineIn>();
    if (live) {
        hearing->init(own.data(), (uint32_t)kRate);
        hearing->strip.lend(ring.data(), (uint32_t)ring.size());
        hearing->listen(from.hears ? audio::Hearing::Lane : audio::Hearing::Line,
                        (audio::Hearing::Channel)from.lineSide);
        line->want(audio::LineIn::Strip, true);
        inst->hearLane(inst->hears());
        inst->setStrip(&hearing->strip);
    }
    double frames;
    if (part == kRowSong) {
        tp->songPlaying = 1;
        tp->startRow = 0;
        songKitStage(*pj, *tp, 0);
        frames = rowSamples(*pj, kRate);
    } else {
        tp->pat = (uint8_t)part;
        frames = from.grounds[part].bars * 4 * 60.0 / bpmOf(from, from.grounds[part]) * kRate;
    }
    tp->playGen = 1;
    tp->playing = 1;
    std::vector<float> lr;
    constexpr int kBlock = 32;
    while ((double)lr.size() < 2 * frames) {
        float l[kBlock], r[kBlock];
        songKitStage(*pj, *tp);
        inst->watch();
        if (live && !from.hears) {
            uint32_t rx[2 * kBlock];
            lineIn((uint32_t)(lr.size() / 2), rx, kBlock);
            line->block(rx, kBlock);
            hearing->block(*line, nullptr, kBlock, inst->barNow(kBlock), 0);
        }
        inst->beginBlock();
        inst->render(l, r, kBlock);
        if (live && from.hears) hearing->block(*line, inst->heardLane(), kBlock, inst->barNow(kBlock), 0);
        for (int i = 0; i < kBlock; ++i) {
            lr.push_back(l[i]);
            lr.push_back(r[i]);
        }
    }
    return levelsOf(lr);
}
std::string written(const Levels& v) {
    std::string out;
    for (const double x : v) out += say(" %d", (int)lround(-10 * x));
    return out;
}
Levels readLevels(const char* p) {
    Levels out;
    for (char* end;; p = end) {
        const long v = strtol(p, &end, 10);
        if (end == p) return out;
        out.push_back(-0.1 * (double)v);
    }
}

// Where two renders part: "" when nobody would hear it
std::string apart(const Levels& was, const Levels& now) {
    if (was.size() != now.size() || was.empty())
        return say("it plays for %.1f s, not %.1f", (double)(now.size() / kEach) / 2, (double)(was.size() / kEach) / 2);
    double most = 0;
    size_t where = 0;
    int moved = 0;
    for (size_t i = 0; i < was.size(); ++i) {
        const auto half = was.begin() + (long)(i - i % kEach);
        const double under = std::max(kQuiet, *std::max_element(half, half + kEach) - kDeep);
        const double d = std::max(now[i], under) - std::max(was[i], under);
        if (fabs(d) <= kApart + 0.05) continue;   // the answers are written to a tenth
        ++moved;
        if (fabs(d) > fabs(most)) most = d, where = i;
    }
    if (!moved) return "";
    const int at = (int)(where % kEach);
    const std::string what = at < kBands ? say("%.0f Hz", kBand[at]) : at == kBands ? "the left" : "the right";
    return say("%d levels moved, most %+.1f dB at %.1f s in %s", moved, most, (double)(where / kEach) / 2,
               what.c_str());
}

// ---- a release's folder
bool openSong(const Bytes& file, Project& out, SampleLib& lib, int& missing, const std::string& name = "") {
    static Project scratch;
    Memory src(file);
    const std::string at = kShared + name;
    lib.songAt = name.empty() ? nullptr : at.c_str();
    lib.onCard = [](const char* path) { return !strncmp(path, kShared, sizeof kShared - 1); };
    const bool good = readProject(src, scratch, out, &lib, &missing);
    lib.songAt = nullptr;
    lib.onCard = nullptr;
    return good;
}
// A file that the song names and this card lacks. Saved now, the song must name it as it did, or it is lost for good
void keepsNames(const std::string& f, const Bytes& file, const Project& pj, const SampleLib& lib) {
    SampleSet used;
    samplesNamed(pj, used, lib.count);
    for (int i = 0; i < lib.count; ++i) {
        if (!used[(size_t)i] || besideIt(lib.items[i])) continue;
        char key[kSamplePathMax], song[16];
        bool whole;
        lib.keyOf(i, key, sizeof key);
        Memory src(file);
        ok(namesSample(src, key, key, song, whole), f + " names " + key);
    }
}
// The first of its songs, with the player's sound on lane 1
bool withPreset(Project& pj, int id) {
    if (!presetLoad(id)) return false;
    static Sound s;
    static FxSettings fx;
    if (!presetSound(pj, 0, id, s, fx)) return false;
    setEngine(pj, 0, s.engine, engines::paramsOf);
    pj.sounds[0] = s;
    pj.sounds[0].mute = 0;
    pj.fx = fx;
    return true;
}

struct Answers {
    std::string file;
    Lines lines;
};
std::vector<Answers> answersOf(const std::string& dir, Card& card) {
    std::vector<Answers> out;
    static Project pj, first;
    const Lines files = filesIn(dir);
    for (const std::string& f : files) {   // the kits before the songs that play them
        if (!ends(f, ".KIT")) continue;
        const Bytes b = fileAt(dir + "/" + f);
        Memory src(b);
        Kit* k = card.kits.next();
        const bool good = k && readKit(src, pj, *k, &card.lib) && card.kits.add(true);
        ok(good, f + " opens");
        if (good) out.push_back({f, {say("kit \"%s\" group %d", k->name, k->group)}});
    }
    const auto play = [&](Answers& a, const Project& song, int only = -1) {
        for (const int part : parts(song)) {
            a.lines.push_back(say("part %d ", part + 1) + notesOf(song, part));
            for (int l = only < 0 ? -1 : only; l < (only < 0 ? kLanes : only + 1); ++l)
                if (l < 0 || laneHeard(song, part, l))
                    a.lines.push_back(say("part %d heard %d:", part + 1, l + 1) +
                                      written(soundOf(song, part, l, card)));
        }
    };
    bool any = false;
    for (const std::string& f : files) {
        if (!ends(f, ".DBP")) continue;
        int missing = 0;
        const Bytes file = fileAt(dir + "/" + f);
        const bool good = openSong(file, pj, card.lib, missing, f);
        ok(good, f + " opens");
        if (!good) continue;
        keepsNames(f, file, pj, card.lib);
        if (!any) first = pj;
        any = true;
        Answers a{f, facts(pj, card, missing)};
        card.beside();
        play(a, pj);
        if (missing) {   // silent so far. Its files back on the card, the song plays them
            a.lines.push_back(say("files back %d", card.others(true)));
            play(a, pj);
            card.others(false);
        }
        out.push_back(a);
    }
    setSampleLib(&card.lib);
    char index[] = "/tmp/released_XXXXXX";
    const int fd = mkstemp(index);
    if (fd >= 0) close(fd);
    DirPresets sounds(dir, index);
    presetsOpen(sounds);
    for (const std::string& f : files) {
        if (!ends(f, ".PRS")) continue;
        const int id = atoi(f.c_str());
        pj = first;
        const bool good = any && withPreset(pj, id);
        ok(good, f + " opens");
        if (!good) continue;
        const Sound& s = pj.sounds[0];
        Answers a{f, {say("sound \"%s\" engine %d role %d voices %d", presetName(id), s.engine, s.role, s.voices)}};
        a.lines[0] += s.engine == core::unit::Sampler ? unheard(s) : envelope(s);
        const SampleItem* const its =
            core::playsSample(s.engine) && s.params[0] >= 0 ? &card.lib.items[s.params[0]] : nullptr;
        if (its && its->path && !its->data) {   // silent without it, as a song is
            a.lines[0] += say(" missing %s", its->path);
            // it says so itself: on another card, where no song has named that file
            static Project alone;
            const std::unique_ptr<Card> bare(new Card);
            setSampleLib(&bare->lib);
            const int at = withPreset(alone, id) ? alone.sounds[0].params[0] : -1;
            ok(at >= 0 && bare->lib.items[at].path && !strcmp(bare->lib.items[at].path, its->path),
               f + " names " + its->path);
            setSampleLib(&card.lib);
            card.others(true);
        }
        play(a, pj, 0);
        card.others(false);
        out.push_back(a);
    }
    remove(index);
    setSampleLib(nullptr);
    return out;
}

uint32_t bytesOf(const std::string& dir) {
    uint32_t crc = 0;
    for (const std::string& f : filesIn(dir)) {
        const Bytes b = fileAt(dir + "/" + f);
        crc = core::crc32(f.data(), f.size(), crc);
        crc = core::crc32(b.data(), b.size(), crc);
    }
    return crc;
}

void compare(const std::string& file, const Lines& was, const Lines& now) {
    for (size_t i = 0; i < std::max(was.size(), now.size()); ++i) {
        const std::string a = i < was.size() ? was[i] : "nothing", b = i < now.size() ? now[i] : "nothing";
        const size_t x = a.find(" heard "), y = b.find(':');
        if (x == std::string::npos || a.substr(0, y) != b.substr(0, y)) {
            ok(a == b, file + "\n       it was: " + a.substr(0, 200) + "\n       now:    " + b.substr(0, 200));
            continue;
        }
        const std::string how = apart(readLevels(a.c_str() + a.find(':') + 1), readLevels(b.c_str() + y + 1));
        const int lane = atoi(a.c_str() + x + 7);
        ok(how.empty(), file + (lane ? say(", lane %d: ", lane) : std::string(", the whole mix: ")) + how);
    }
}

void hold(const Release& r) {
    const std::string dir = std::string(DBOY_STORAGE_FIXTURES) + "/released/" + r.name;
    const uint32_t is = bytesOf(dir);
    ok(is == r.bytes, say("%s: its files are not the ones it saved (%08x)", dir.c_str(), (unsigned)is));
    std::ifstream in(dir + "/answers.txt");
    std::vector<Answers> was;
    for (std::string line; std::getline(in, line);) {
        if (line.empty() || line[0] == '#') continue;
        if (line[0] == '[') was.push_back({line.substr(1, line.size() - 2), {}});
        else if (!was.empty()) was.back().lines.push_back(line);
    }
    const auto card = std::make_unique<Card>();
    const std::vector<Answers> now = answersOf(dir, *card);
    ok(!was.empty() && was.size() == now.size(), say("%s: every file has its answers", r.name));
    for (size_t i = 0; i < std::min(was.size(), now.size()); ++i) {
        ok(was[i].file == now[i].file, was[i].file + " is there");
        compare(std::string(r.name) + "'s " + now[i].file, was[i].lines, now[i].lines);
    }
}

// For a folder that has none yet, by the build that saved it
int answer(const std::string& dir, const char* commit) {
    const auto card = std::make_unique<Card>();
    const std::vector<Answers> all = answersOf(dir, *card);
    FILE* f = fails ? nullptr : fopen((dir + "/answers.txt").c_str(), "wx");
    if (!f) {
        printf("%s: not written (a file there does not open, or it has its answers)\n", dir.c_str());
        return 1;
    }
    fprintf(f, "# %s saved these files and said this of them (tests/app/test_released.cpp). Never written again.\n",
            commit);
    for (const Answers& a : all) {
        fprintf(f, "[%s]\n", a.file.c_str());
        for (const std::string& l : a.lines) fprintf(f, "%s\n", l.c_str());
    }
    fclose(f);
    printf("{\"%s\", 0x%08x}\n", dir.c_str(), (unsigned)bytesOf(dir));
    return 0;
}

}   // namespace

#ifndef RELEASED_AS_PART
int main(int argc, char** argv) {
    projectFileInit();
    slicerInit();
    static PresetInfo room[64];
    presetsInit(room, 64);
    if (argc == 4 && !strcmp(argv[1], "answers")) return answer(argv[2], argv[3]);
    for (const Release& r : kReleases) hold(r);
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
#endif
