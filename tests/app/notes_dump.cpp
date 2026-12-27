// Plays the songs the firmware ships through the sequencer on the host and writes down every note it starts: one line a note,
//   lane tick pitch sampler
// `tick` is the note's musical tick since PLAY (NoteStart::tick), `pitch` what the instrument is handed (a synth lane: the MIDI note, the
// scale already applied; a sampler lane: semitones from the sample's pitch), `sampler` which of the two it is. The lines stand in the order
// the sequencer hands the notes over.
//   notes_dump <out dir> [scenario ...]      (no scenario: all of them)
// writes <out dir>/<scenario>/<song>-g<ground>.notes for every song and each of its Grounds that plays anything (Ground 0 is the first), and
// prints a line of counts for each file. Songs: the 35 Starters by their card number (as render_song's STARTER), then demo (DemoSet's
// project, each Ground), demosong (the same as its song row, once through: demosong-row.notes), default, demov0, exact and stress.
// Scenarios, each set before PLAY (kScenarios below): home, key+2, key+7, scale-swap, scale-pent, base+1, root+12, root+3, wander, fill.
// Environment: ONLY=<song> one song; BARS=<n> how long a Ground plays (32); VIA=instrument the notes as the whole Instrument is handed
// them, its audio rendered and thrown away (slow: a check that the sequencer alone plays the same, which it does).
// The card: KITS=<folder> its kit files (content/made/kits, which the build target card_kit_files makes) and SAMPLES=<folder> its sample
// packs (content/packs). With both, each Starter that names a card kit is played on it as well, as a device with the card plays it, its
// loops cut into slices as the panel cuts them when the kit lands: <card number>k. And DEMO with the card's drums on it: demok, demosongk.
//
// Where the notes are taken: app::NoteSink::noteOn (app/Sequencer.h), the one door the sequencer hands every note start through, to the
// instrument on the board and to a MIDI export's collector (app/MidiExport.cpp). Nothing here reads or writes a step: a project is built
// by the firmware's own builders and only its key, scale, lane heads, progression and transport are touched, so this file compiles
// whatever a step stores.
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <algorithm>
#include <string>
#include <vector>

#include "PresetHost.h"
#include "app/HitRing.h"
#include "app/Kit.h"
#include "app/Model.h"
#if __has_include("app/Spelling.h")
#include "app/Spelling.h"
#endif
#include "app/ProjectFile.h"
#include "app/SampleLib.h"
#include "app/Sequencer.h"
#include "app/Slicer.h"
#include "app/Starters.h"
#include "app/Theory.h"
#include "app/Transport.h"
#include "audio/Instrument.h"
#include "audio/Sounds.h"
#include "core/Landing.h"
#include "core/Tick.h"

using namespace app;

namespace {

constexpr double kRate = 44100.0;
constexpr int kBlock = 32;   // the board's block
constexpr int kRow = -1;     // the song row, not a Ground

struct Note {
    uint8_t lane, sampler;
    int8_t pitch;
    uint32_t tick;
};
struct Tape {
    std::vector<Note> notes;
    uint32_t end = 0;   // the first tick past the bars asked for
    void keep(const NoteStart& n) {
        if (n.tick < end) notes.push_back(Note{n.lane, (uint8_t)(n.sampler ? 1 : 0), n.pitch, (uint32_t)n.tick});
    }
};

// The sequencer alone: every start is taken, and each gets an end of its own, as a voice gives it
class Listener : public NoteSink {
   public:
    explicit Listener(Tape& t) : tape_(t) {}
    int32_t noteOn(const NoteStart& n, int) override {
        tape_.keep(n);
        next_ = (next_ + 1) & 0x7fffffff;
        return next_;
    }
    void noteOff(int, int32_t, int) override {}

   private:
    Tape& tape_;
    int32_t next_ = 0;
};

// The whole instrument, with an ear at its door
class Heard : public audio::Instrument {
   public:
    Tape* tape = nullptr;
    int32_t noteOn(const NoteStart& n, int offset) override {
        tape->keep(n);
        return audio::Instrument::noteOn(n, offset);
    }
};

// ---- the songs
enum Kind { kStarter, kDemo, kDemoSong, kDefault, kDemoV0, kExact, kStress };
struct Song {
    std::string id;
    Kind kind;
    uint16_t card;
    const char* name;
    bool onCard = false;   // with the card's kits and samples
};

SampleLib& factoryLib() {   // the samples a device with no card has
    static SampleLib* lib = nullptr;
    static std::vector<int16_t> store;
    if (!lib) {
        lib = new SampleLib;
        store.resize(kFactoryFrames);
        buildFactorySamples(*lib, store.data(), store.size());
    }
    return *lib;
}

// The card's samples (SAMPLES): the built-in ones, then every WAV of every pack under <pack>/Sample/<folder>/, by its path on the card
// (<folder>/<file>), sorted as the card's index is, each folder with its TAGS.TXT. As tests/app/KitSpec.h reads a file (16 bit, mono).
SampleLib* gCard = nullptr;
std::vector<std::string> list(const std::string& dir) {
    std::vector<std::string> names;
    if (DIR* d = opendir(dir.c_str())) {
        while (const dirent* e = readdir(d)) if (e->d_name[0] != '.') names.push_back(e->d_name);
        closedir(d);
    }
    std::sort(names.begin(), names.end());
    return names;
}
std::vector<uint8_t> bytesOf(const std::string& path) {
    std::vector<uint8_t> b;
    if (FILE* f = fopen(path.c_str(), "rb")) {
        uint8_t buf[65536];
        for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) b.insert(b.end(), buf, buf + n);
        fclose(f);
    }
    return b;
}
void readSamples(const std::string& packs) {
    struct File { std::string key, path, folder; };
    std::vector<File> files;
    for (const std::string& pack : list(packs))
        for (const std::string& folder : list(packs + "/" + pack + "/Sample"))
            for (const std::string& name : list(packs + "/" + pack + "/Sample/" + folder))
                if (name.size() > 4 && !strcasecmp(name.c_str() + name.size() - 4, ".wav"))
                    files.push_back(File{folder + "/" + name, packs + "/" + pack + "/Sample/" + folder + "/" + name, packs + "/" + pack + "/Sample/" + folder});
    std::sort(files.begin(), files.end(), [](const File& a, const File& b) { return strcmp(a.key.c_str(), b.key.c_str()) < 0; });
    gCard = new SampleLib(factoryLib());
    SampleLib& lib = *gCard;
    int skipped = 0;
    for (size_t i = 0, first = (size_t)lib.count; i < files.size(); ++i) {
        const std::vector<uint8_t> b = bytesOf(files[i].path);
        const auto rd = [&](size_t at, int n) { uint32_t v = 0; for (int k = 0; k < n && at + (size_t)k < b.size(); ++k) v |= (uint32_t)b[at + (size_t)k] << (8 * k); return v; };
        uint32_t rate = 0;
        std::vector<int16_t>* x = new std::vector<int16_t>;   // (kept: the library points into it)
        for (size_t at = 12; at + 8 <= b.size(); at += 8 + rd(at + 4, 4) + (rd(at + 4, 4) & 1)) {
            if (!memcmp(&b[at], "fmt ", 4) && rd(at + 8, 2) == 1 && rd(at + 10, 2) == 1 && rd(at + 22, 2) == 16) rate = rd(at + 12, 4);
            if (!memcmp(&b[at], "data", 4)) for (size_t k = 0; k + 1 < rd(at + 4, 4); k += 2) x->push_back((int16_t)rd(at + 8 + k, 2));
        }
        if (!rate || x->size() < 2 || lib.count >= kMaxSamples) { ++skipped; delete x; }
        else {
            SampleItem& it = lib.items[lib.count++];
            it = SampleItem{};
            const std::string file = files[i].key.substr(files[i].key.find('/') + 1);
            snprintf(it.name, sizeof it.name, "%.*s", (int)file.size() - 4, file.c_str());
            it.path = (new std::string(files[i].key))->c_str();
            it.length = (uint32_t)x->size();
            it.rate = rate;
            it.data = x->data();
            it.role = SampleLib::roleOfFolder(files[i].folder.substr(files[i].folder.rfind('/') + 1).c_str());
        }
        if (i + 1 == files.size() || files[i + 1].folder != files[i].folder) {   // the folder's last: its tags
            const std::vector<uint8_t> t = bytesOf(files[i].folder + "/TAGS.TXT");
            if (!t.empty()) lib.applyTags((int)first, lib.count, (const char*)t.data(), t.size());
            first = (size_t)lib.count;
        }
    }
    lib.sortedEnd = lib.count;
    fprintf(stderr, "samples: %d of the card's read from %s%s\n", lib.count - factoryLib().count, packs.c_str(), skipped ? " (some are not 16 bit mono: left out)" : "");
    if (lib.count == factoryLib().count) exit(2);
}

// As the panel cuts a sliced lane's sample when its kit lands (Ui::cutSlices; tests/app/card_kit.cpp cut)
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

// The card's kits (KITS), or none
KitBank* gKits = nullptr;
void readKits(const char* folder) {
    std::vector<std::string> names;
    if (DIR* d = opendir(folder)) {
        while (const dirent* e = readdir(d)) if (strstr(e->d_name, ".KIT")) names.push_back(e->d_name);
        closedir(d);
    }
    std::sort(names.begin(), names.end());
    if (names.empty()) { fprintf(stderr, "no kits in %s\n", folder); exit(2); }
    gKits = new KitBank;
    gKits->init(new Kit[names.size()], (int)names.size());
    static Project scratch;
    int missing = 0;
    for (const std::string& n : names) {
        const std::vector<uint8_t> b = bytesOf(std::string(folder) + "/" + n);
        struct Src : ByteSource {
            const std::vector<uint8_t>& b;
            size_t p = 0;
            explicit Src(const std::vector<uint8_t>& x) : b(x) {}
            bool read(void* d, size_t len) override { if (p + len > b.size()) return false; memcpy(d, b.data() + p, len); p += len; return true; }
        } src(b);
        int lacks = 0;
        if (!readKit(src, scratch, *gKits->next(), gCard, &lacks)) { fprintf(stderr, "%s: not a kit\n", n.c_str()); exit(2); }
        if (lacks) fprintf(stderr, "%s: %d of its samples are not among SAMPLES\n", n.c_str(), lacks);
        missing += lacks;
        gKits->add();
    }
    fprintf(stderr, "kits: %d read from %s, %d samples missing\n", gKits->count(), folder, missing);
}

std::vector<Song> songs() {
    std::vector<Song> all;
    for (int i = 0; i < kStarterCount; ++i) all.push_back(Song{std::to_string(kStarters[i].card), kStarter, kStarters[i].card, kStarters[i].name});
    for (int i = 0; gKits && i < kStarterCount; ++i)
        if (kStarters[i].cardKit && gKits->find(kStarters[i].cardKit) >= 0)
            all.push_back(Song{std::to_string(kStarters[i].card) + "k", kStarter, kStarters[i].card, kStarters[i].cardKit, true});
    all.push_back(Song{"demo", kDemo, 0, "DEMO (DemoSet)"});
    all.push_back(Song{"demosong", kDemoSong, 0, "DEMO as its song row"});
    all.push_back(Song{"default", kDefault, 0, "the boot project"});
    all.push_back(Song{"demov0", kDemoV0, 0, "the first demo"});
    all.push_back(Song{"exact", kExact, 0, "the exact scene"});
    all.push_back(Song{"stress", kStress, 0, "the stress scene"});
    if (gKits) {
        all.push_back(Song{"demok", kDemo, 0, "DEMO with the card's drums", true});
        all.push_back(Song{"demosongk", kDemoSong, 0, "DEMO as its song row, with the card's drums", true});
    }
    return all;
}

const SampleLib& libOf(const Song& s) { return s.onCard ? *gCard : factoryLib(); }

bool made(const Song& s, Project& pj) {
    setSampleLib(s.onCard ? gCard : nullptr);   // what a builder finds samples in (DEMO's card drums): none without the card, as render_song
    switch (s.kind) {
        case kStarter:   // as render_song's STARTER and PROJECTS' row; on the card, with its kit (pj.kit: it took a factory kit after all)
            makeNewProject(pj);
            if (!dealStarter(pj, s.card, 0, true, s.onCard ? gKits : nullptr) || (s.onCard && pj.kit)) return false;
            if (s.onCard) cut(pj, *gCard);
            return true;
        case kDemo: return makeDemo(pj);
        case kDemoSong: { const bool ok = makeDemo(pj); makeDemoSong(pj); return ok; }
        case kDefault: makeDefaultProject(pj); return true;
        case kDemoV0: makeDemoV0(pj); return true;
        case kExact: makeExactScene(pj); return true;
        case kStress: makeStressProject(pj); return true;
    }
    return false;
}

// The song, built; with SAVE=<folder> also kept there as a song file, and with LOAD=<folder> read back from the file another build kept there:
// what a song saved by that build plays in this one.
bool build(const Song& s, Project& pj) {
    if (!made(s, pj)) return false;
    static std::vector<uint8_t> file(1u << 20);
    if (const char* to = getenv("SAVE")) {
        const uint32_t n = encodeProject(pj, file.data(), (uint32_t)file.size(), &libOf(s));
        FILE* f = n ? fopen((std::string(to) + "/" + s.id + ".nmpj").c_str(), "wb") : nullptr;
        if (!f || fwrite(file.data(), 1, n, f) != n || fclose(f) != 0) { fprintf(stderr, "%s: not saved\n", s.id.c_str()); return false; }
    }
    if (const char* from = getenv("LOAD")) {
        const std::vector<uint8_t> b = bytesOf(std::string(from) + "/" + s.id + ".nmpj");
        struct Src : ByteSource {
            const std::vector<uint8_t>& b;
            size_t p = 0;
            explicit Src(const std::vector<uint8_t>& x) : b(x) {}
            bool read(void* d, size_t len) override { if (p + len > b.size()) return false; memcpy(d, b.data() + p, len); p += len; return true; }
        } src(b);
        static Project scratch;
        if (!readProject(src, scratch, pj, &libOf(s))) { fprintf(stderr, "%s: its file is not read\n", s.id.c_str()); return false; }
    }
    return true;
}

// ---- the scenarios: what is changed before PLAY
const char* const kScenarios[] = {"home", "key+2", "key+7", "scale-swap", "scale-pent", "base+1", "root+12", "root+3", "wander", "fill"};

int scaleNamed(const char* name) {
    for (int i = 0; i < kScaleCount; ++i) if (!strcmp(kScales[i].name, name)) return i;
    fprintf(stderr, "no scale %s\n", name);
    exit(2);
}
int clampTo(int v, Range r) { return v < r.lo ? r.lo : v > r.hi ? r.hi : v; }

bool known(const std::string& sc) {
    for (const char* k : kScenarios) if (sc == k) return true;
    return false;
}

void change(const std::string& sc, Project& pj) {
    const int major = scaleNamed("MAJOR"), minor = scaleNamed("MINOR"), dorian = scaleNamed("DORIAN");
    if (sc == "key+2") pj.key = (uint8_t)((pj.key + 2) % 12);
    else if (sc == "key+7") pj.key = (uint8_t)((pj.key + 7) % 12);
    else if (sc == "scale-swap") pj.scale = (uint8_t)(pj.scale == major ? minor : pj.scale == minor ? major : pj.scale == dorian ? major : dorian);
    else if (sc == "scale-pent") pj.scale = (uint8_t)scaleNamed("MIN PENT");
    else if (sc == "base+1") { for (Ground& g : pj.grounds) for (LaneHead& h : g.lanes) h.base = (int8_t)clampTo(h.base + 1, lim::kBase); }
    else if (sc == "root+12") { for (Ground& g : pj.grounds) for (LaneHead& h : g.lanes) h.root = (uint8_t)clampTo(h.root + 12, lim::kRoot); }
    else if (sc == "root+3") { for (Ground& g : pj.grounds) for (LaneHead& h : g.lanes) h.root = (uint8_t)clampTo(h.root + 3, lim::kRoot); }
    else if (sc == "wander") { for (Ground& g : pj.grounds) g.prog.wander = 60; }
    // home and fill change nothing here: FILL is held while it plays (Run::fill)
}

// FILL goes down so that it lands on the first step of bar 3 and up so that it lands on the first step of bar 5 (bars from 1): posted as
// the FILL key posts it (Ui.cpp: a landing on the Step grid), once the step before has begun.
struct FillHand {
    bool on = false, down = false, up = false;
    void look(Transport& tp) {
        if (!on) return;
        if (!down && tp.gstep >= 2 * cap::kStepsPerBar - 1) down = tp.landings.push(core::Landing{core::LandKind::Fill, core::LandGrid::Step, FH_FILL, 0, 0});
        if (down && !up && tp.gstep >= 4 * cap::kStepsPerBar - 1) up = tp.landings.push(core::Landing{core::LandKind::Fill, core::LandGrid::Step, FH_NONE, 0, 0});
    }
};

int rowBars(const Project& pj) {   // the song row once through
    int bars = 0;
    for (int s = 0; s < pj.rowLen; ++s) bars += pj.row[s].times * pj.grounds[pj.row[s].ground < kGrounds ? pj.row[s].ground : 0].bars;
    return bars;
}

// Plays `pj` from PLAY: Ground `ground` round and round, or the row (kRow), for `bars` bars and one more, so that what leans or strums
// over the last line is in. What falls in the bars asked for is kept.
void play(Project& pj, const SampleLib& lib, int ground, int bars, bool fill, bool whole, Tape& tape) {
    tape.notes.clear();
    tape.end = (uint32_t)bars * core::kTicksPerBar;
    Transport* tp = new Transport;
    if (ground == kRow) { tp->songPlaying = 1; tp->startRow = 0; }   // (as a MIDI export starts the row)
    else tp->pat = (uint8_t)ground;
    FillHand hand;
    hand.on = fill;
    const int32_t last = (bars + 1) * cap::kStepsPerBar;
    const long most = (long)((bars + 2) * 4 * 60.0 / lim::kBpm.lo * kRate / kBlock);   // the slowest tempo there is: nothing runs for ever
    if (whole) {
        Heard* inst = new Heard;
        inst->tape = &tape;
        inst->init(kRate, pj, *tp, lib);
        tp->playing = 1;
        tp->playGen = 1;
        float l[kBlock], r[kBlock];
        for (long b = 0; b < most && tp->playing && tp->gstep < last; ++b) {
            hand.look(*tp);
            inst->beginBlock();
            inst->render(l, r, kBlock);
        }
        delete inst;
    } else {
        Listener sink(tape);
        HitRing* ring = new HitRing;   // (the instrument's sequencer has one: what a card that plays hits again reads)
        Sequencer* seq = new Sequencer(pj, *tp, sink);
        seq->setSampleRate(kRate);
        seq->setHitRing(ring);
        tp->playing = 1;
        tp->playGen = 1;
        for (long b = 0; b < most && tp->playing && tp->gstep < last; ++b) {
            hand.look(*tp);
            seq->process(kBlock, 0);
        }
        delete seq;
        delete ring;
    }
    delete tp;
}

bool makeDirs(const std::string& path) {
    for (size_t i = 1; i <= path.size(); ++i)
        if (i == path.size() || path[i] == '/') {
            const std::string part = path.substr(0, i);
            if (mkdir(part.c_str(), 0755) != 0 && errno != EEXIST) { perror(part.c_str()); return false; }
        }
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: notes_dump <out dir> [scenario ...]\n  scenarios:");
        for (const char* k : kScenarios) fprintf(stderr, " %s", k);
        fprintf(stderr, "\n  ONLY=<song>  BARS=<n>  VIA=instrument  KITS=<content/made/kits> SAMPLES=<content/packs>\n");
        return 2;
    }
    shippedPresets();   // the library, as the card would give it (render_song's first line)
    projectFileInit();
    slicerInit();
    if (!getenv("KITS") != !getenv("SAMPLES")) { fprintf(stderr, "KITS and SAMPLES go together: a card has both\n"); return 2; }
    if (getenv("SAMPLES")) readSamples(getenv("SAMPLES"));
    if (getenv("KITS")) readKits(getenv("KITS"));
    const std::string out = argv[1];
    std::vector<std::string> wanted;
    for (int i = 2; i < argc; ++i) {
        if (!known(argv[i])) { fprintf(stderr, "no scenario %s\n", argv[i]); return 2; }
        wanted.push_back(argv[i]);
    }
    if (wanted.empty()) for (const char* k : kScenarios) wanted.push_back(k);
    const char* only = getenv("ONLY");
    const int bars = getenv("BARS") ? atoi(getenv("BARS")) : 32;
    const bool whole = getenv("VIA") && !strcmp(getenv("VIA"), "instrument");
    if (bars < 1) { fprintf(stderr, "BARS is at least 1\n"); return 2; }

    static Project pj;
    Tape tape;
    bool ok = true;
    int played = 0;
    for (const std::string& sc : wanted) {
        const std::string dir = out + "/" + sc;
        if (!makeDirs(dir)) return 1;
        long files = 0, total = 0, synth = 0, sampler = 0, silent = 0;
        for (const Song& s : songs()) {
            if (only && s.id != only) continue;
            if (!build(s, pj)) { fprintf(stderr, "%s: could not be built\n", s.id.c_str()); ok = false; continue; }
            // its Grounds that play anything, before a scenario changes it; the row is one file
            std::vector<int> grounds;
            if (s.kind == kDemoSong) grounds.push_back(kRow);
            else for (int g = 0; g < kGrounds; ++g) if (!groundEmpty(pj, pj.grounds[g])) grounds.push_back(g);
            if (grounds.empty()) { fprintf(stderr, "%s: no Ground plays anything\n", s.id.c_str()); ok = false; }
            for (int g : grounds) {
                build(s, pj);   // a new copy each time: a run may write the project (a card, a kit, the row)
                change(sc, pj);
                const int len = g == kRow ? rowBars(pj) : bars;
                play(pj, libOf(s), g, len, sc == "fill", whole, tape);
                const std::string path = dir + "/" + s.id + (g == kRow ? std::string("-row") : "-g" + std::to_string(g)) + ".notes";
                FILE* f = fopen(path.c_str(), "wb");
                if (!f) { perror(path.c_str()); return 1; }
                long ns = 0, nd = 0;
                uint32_t lanes = 0;
                for (const Note& n : tape.notes) {
                    fprintf(f, "%d %u %d %d\n", n.lane, (unsigned)n.tick, n.pitch, n.sampler);
                    (n.sampler ? nd : ns)++;
                    lanes |= 1u << n.lane;
                }
                if (fclose(f) != 0) { perror(path.c_str()); return 1; }
                char how[cap::kLanes + 1] = {};   // each lane's lens, by its id (a build from before the lens: its PITCH)
                for (int l = 0; l < cap::kLanes; ++l) {
                    const app::LaneHead& h = pj.grounds[g == kRow ? 0 : g].lanes[l];
#if __has_include("app/Spelling.h")
                    how[l] = (char)('0' + (int)app::lensOf(pj, h, l));
#else
                    how[l] = (char)('0' + h.pitch);
#endif
                }
                printf("%s\t%s\t%s\t%d bars\t%ld notes\t%ld synth\t%ld sampler\t%d lanes\t%s\t%s\n", sc.c_str(), s.id.c_str(),
                       g == kRow ? "row" : ("g" + std::to_string(g)).c_str(), len, ns + nd, ns, nd, __builtin_popcount(lanes), s.name, how);
                ++files;
                total += ns + nd;
                synth += ns;
                sampler += nd;
                if (ns + nd == 0) ++silent;
                ++played;
            }
        }
        printf("# %s: %ld files, %ld notes (%ld synth, %ld sampler), %ld files with no note\n", sc.c_str(), files, total, synth, sampler, silent);
    }
    if (!played) { fprintf(stderr, "nothing played%s\n", only ? ": no such song" : ""); return 2; }
    return ok ? 0 : 1;
}
