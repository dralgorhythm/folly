// A chord step on a sound that is a whole chord, or on a lane of one voice, plays the chord's root alone (app/ChordSound.h): sample for sample what
// the lane plays with no chord on the step. An FM voice plays the step's own chord on that root, not its sound's. A song from before the rule keeps
// every note.
//   ctest --test-dir tests/build -R chord_sound
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "SaveTo.h"
#include "app/ChordSound.h"
#include "app/Kit.h"
#include "app/Model.h"
#include "app/PresetSound.h"
#include "app/ProjectFile.h"
#include "app/SampleLib.h"
#include "app/Theory.h"
#include "audio/Instrument.h"
#include "engines/Registry.h"

using namespace app;
namespace fm = engines::fm;

namespace {
int checks = 0, fails = 0;
void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}

struct MemSink : ByteSink {
    std::vector<uint8_t> bytes;
    bool write(const void* d, size_t n) override { bytes.insert(bytes.end(), (const uint8_t*)d, (const uint8_t*)d + n); return true; }
};
struct MemSource : ByteSource {
    const std::vector<uint8_t>& bytes;
    size_t pos = 0;
    explicit MemSource(const std::vector<uint8_t>& b) : bytes(b) {}
    bool read(void* d, size_t n) override {
        if (pos + n > bytes.size()) return false;
        memcpy(d, bytes.data() + pos, n);
        pos += n;
        return true;
    }
};

struct Step { int chord, inv, spread, strum, own = -1; };   // own: a CHORD lock on the FM sound, or none
constexpr Step kSingle{0, 0, 0, 0};
int typeOf(const char* name) {
    for (int i = 0; i < kChordCount; ++i) if (!strcmp(kChords[i].name, name)) return i;
    return 0;
}

struct Rig {
    SampleLib lib;
    std::vector<int16_t> store = std::vector<int16_t>(kFactoryFrames);
    std::unique_ptr<Project> pj{new Project};
    Rig() { buildFactorySamples(lib, store.data(), store.size()); }

    // lane 1 alone: FM with `chord` in its voices, a step on beats 1 and 3
    void lane(int chord, int voices, Follow f, int key, int scale) {
        makeDefaultProject(*pj);
        pj->key = (uint8_t)key;
        pj->scale = (uint8_t)scale;
        for (int l = 0; l < kLanes; ++l) pj->sounds[l].mute = l != 0;
        v10::setEngine(*pj, 0, core::unit::Fm, engines::paramsOf);
        pj->sounds[0].params[fm::CHORD] = (int16_t)chord;
        pj->sounds[0].voices = (uint8_t)voices;
        LaneHead& h = pj->grounds[0].lanes[0];
        setSource(h, SRC_STEPS);
        h.len = 16;
        h.root = 60;
        h.pitch = (uint8_t)f;
    }
    std::vector<float> play(const Step& s, int note = 0) {
        Ground& g = pj->grounds[0];
        for (int i = 0; i < 16; ++i) {
            StepCore& c = stepAt(g, 0, i);
            setStepNotch(*pj, g, 0, i, note);   // (the position the lane counts: a semitone, a degree, a chord tone)
            setStepOn(c, i % 8 == 0);
            clearLocks(g, stepPos(0, i));
        }
        for (int i = 0; i < 16; i += 8) {
            const int v[] = {s.chord, s.inv, s.spread, s.strum};
            for (int k = 0; k < kLockSteps; ++k) if (v[k]) setLock(g, stepPos(0, i), lockKeyOfStep((LockStep)k), (int16_t)v[k]);
            if (s.own >= 0) setLock(g, stepPos(0, i), fm::CHORD, (int16_t)s.own);
        }
        Transport tp;
        std::unique_ptr<audio::Instrument> inst(new audio::Instrument);
        inst->init(44100.0, *pj, tp, lib);
        tp.playing = 1;
        tp.playGen = 1;
        std::vector<float> out;
        float l[32], r[32];
        for (int b = 0; b < 44100 * 2 / 32; ++b) {
            inst->beginBlock();
            inst->render(l, r, 32);
            out.insert(out.end(), l, l + 32);
            out.insert(out.end(), r, r + 32);
        }
        return out;
    }
};
bool sounds(const std::vector<float>& x) { for (float v : x) if (v > 0.01f) return true; return false; }

// What the lane plays for `s`, as one FM voice on the root (or its octave: an inversion lifts the root with the notes under it): its CHORD, or -1.
int oneVoice(Rig& r, const Step& s, int note, bool chordSound) {
    const std::vector<float> got = r.play(s, note);
    if (!sounds(got)) return -1;
    uint8_t& root = r.pj->grounds[0].lanes[0].root;
    const uint8_t was = root;
    int found = -1;
    for (int oct : {0, 12})
        for (int c = 0; c < (chordSound ? (int)fm::kChordTypes : 1) && found < 0; ++c) {
            root = (uint8_t)(was + oct);
            if (r.play({0, 0, 0, 0, chordSound ? c : -1}, note) == got) found = c;
        }
    root = was;
    return found;
}

void testRoot(Rig& r) {
    const struct { const char* name; Follow f; int note; } lanes[] = {{"IN KEY", Follow::InKey, 0}, {"IN KEY on the second step of the scale", Follow::InKey, 2}, {"KEY", Follow::Key, 1}};
    const Step steps[] = {{typeOf("MIN7"), 0, 0, 0}, {typeOf("MIN"), 1, 0, 0}, {typeOf("MAJ7"), 2, 1, 0}, {typeOf("MIN"), 2, 0, 30}};
    for (const auto& l : lanes)
        for (const bool chord : {true, false}) {
            r.lane(chord ? fm::kMaj7 : fm::kOff, chord ? 4 : 1, l.f, 2, 2);
            for (const Step& s : steps)
                ok(oneVoice(r, s, l.note, chord) >= 0, std::string(l.name) + (chord ? ", a chord sound: " : ", one voice: ") + kChords[s.chord].name + " inversion " + std::to_string(s.inv) + (s.strum ? " strummed" : "") + " is one voice on the root, at once");
        }
    // LEAN moves the lane's hits off the line by a copy of each (Sequencer::pushLeaning): the copy carries the mark
    r.lane(fm::kMin7, 4, Follow::InKey, 0, 0);
    const std::vector<float> straight = r.play(kSingle);
    for (int lean : {-10, 10}) {
        r.pj->grounds[0].lanes[0].lean = (int8_t)lean;
        const std::vector<float> leant = r.play(kSingle);
        ok(leant != straight && r.play({typeOf("MIN7"), 0, 0, 30}) == leant, "a leaned chord plays its root alone, leaned");
    }
    // a lane that follows the chord: its voicing is led, so the root's octave is the voicing's; one note sounds, of the root's pitch class
    r.lane(fm::kMinor, 4, Follow::Chord, 2, 2);
    const std::vector<float> one = r.play({typeOf("MIN"), 0, 0, 0});
    bool found = false;
    for (int oct : {-12, 0, 12})
        for (int c = fm::kSus4; c < fm::kChordTypes; ++c) {
            r.pj->grounds[0].lanes[0].root = (uint8_t)(60 + oct);
            found = found || r.play({0, 0, 0, 0, c}) == one;
        }
    ok(sounds(one) && found, "a CHORD lane's led chord too");
}

// An FM chord sound takes the step's chord, so it stays in the song's key
void testTaken(Rig& r) {
    const struct { const char* step; int own; } types[] = {{"MAJ", fm::kMajor}, {"MIN", fm::kMinor}, {"SUS2", fm::kSus2}, {"SUS4", fm::kSus4}, {"DIM", fm::kDim}, {"AUG", fm::kAug}, {"MAJ7", fm::kMaj7},
                                                           {"MIN7", fm::kMin7}, {"DOM7", fm::kDom7}, {"MIN9", fm::kMin7}};
    ok(sizeof types / sizeof types[0] + 2 == (size_t)kChordCount - 1, "every chord a step can have");
    r.lane(fm::kMaj7, 4, Follow::InKey, 0, 0);
    for (const auto& t : types) ok(oneVoice(r, {typeOf(t.step), 0, 0, 0}, 0, true) == t.own, std::string("a MAJ7 sound on a step's ") + t.step);
    for (const char* two : {"5TH", "OCT"}) {
        const Step s{typeOf(two), 0, 0, 0};
        r.pj->sounds[0].params[fm::CHORD] = fm::kMaj7;
        const std::vector<float> got = r.play(s);
        r.pj->sounds[0].params[fm::CHORD] = fm::kOff;
        ok(sounds(got) && got == r.play(s), std::string("a step's ") + two + " is two plain notes");
    }
    // on every degree of a minor key, whatever the sound's own chord, no note leaves the key
    const auto inKey = [&](int pitch) { return scaleNote(pitch, 9, 2) == pitch; };
    for (const Follow f : {Follow::Key, Follow::InKey})
        for (int d : {0, 1, 2, 3, 4, 5, 6, 7, 8, 10})
            for (const char* step : {"MAJ", "MIN7"}) {
                r.lane(fm::kDom7, 4, f, 9, 2);
                r.pj->grounds[0].lanes[0].root = 57;
                const int own = oneVoice(r, {typeOf(step), 0, 0, 0}, d, true);
                const int root = f == Follow::Key ? degreeNote(57, 2, d) : scaleNote(57 + d, 9, 2);
                int n = 0;
                const int8_t* iv = fm::chordNotes(own < 0 ? 0 : own, &n);
                bool in = own >= 0 && n > 2;
                if (own < 0) {   // (the scale bent the step's chord into none FM has: each of its notes sounds, plain)
                    const Step s{typeOf(step), 0, 0, 0};
                    const std::vector<float> got = r.play(s, d);
                    r.pj->sounds[0].params[fm::CHORD] = fm::kOff;
                    in = f == Follow::InKey && got == r.play(s, d);
                }
                for (int k = 0; k < n; ++k) in = in && inKey(root + iv[k]);
                ok(in, std::string(step) + (f == Follow::Key ? " on KEY's notch " : " on IN KEY's semitone ") + std::to_string(d) + " stays in A minor: CHORD " + std::to_string(own));
            }
    r.lane(fm::kStack, 4, Follow::InKey, 0, 0);
    ok(oneVoice(r, {typeOf("MIN"), 0, 0, 0}, 0, true) == fm::kStack, "STACK is fifths and octaves: it stays under a minor chord");
    ok(oneVoice(r, {typeOf("DIM"), 0, 0, 0}, 0, true) == fm::kDim, "but not under one with no fifth");
    r.lane(fm::kMaj7, 4, Follow::InKey, 0, 0);
    ok(r.play({typeOf("MIN"), 0, 0, 0, fm::kSus4}) == r.play({0, 0, 0, 0, fm::kSus4}), "a step that locks CHORD keeps it");
}

void testKept(Rig& r) {
    const Step min{typeOf("MIN"), 0, 0, 0};
    r.lane(fm::kOff, 4, Follow::InKey, 0, 0);
    ok(r.play(min) != r.play(kSingle), "a sound that is one note plays the whole chord");
    r.lane(fm::kFifth, 4, Follow::InKey, 0, 0);
    ok(r.play(min) != r.play(kSingle), "and one that is a fifth: a chord step stays a chord");
    r.lane(fm::kOff, 4, Follow::InKey, 0, 0);
    r.pj->sounds[0].params[fm::CHORD] = fm::kMin7;
    r.pj->sounds[0].stacks = 1;
    ok(r.play(min) != r.play(kSingle), "a song from before the rule keeps every note");
    r.pj->grounds[0].lanes[0].arp.mode = 1;
    const std::vector<float> was = r.play(min);
    r.pj->sounds[0].stacks = 0;
    ok(r.play(min) == was, "an arpeggio still walks the chord");
}

void testWhich(Rig& r) {
    r.lane(fm::kOff, 4, Follow::InKey, 0, 0);
    Sound s = r.pj->sounds[0];
    const Lock on{(uint8_t)fm::CHORD, 0, fm::kMajor};
    ok(rootOnly(s, r.lib, &on, 0) == RootOnly::No && rootOnly(s, r.lib, &on, 1) == RootOnly::ChordSound, "a step that locks CHORD on is a chord sound");
    s.engine = core::unit::Sampler;
    s.params[0] = 3;
    ok(rootOnly(s, r.lib, &on, 0) == RootOnly::No, "a sample of one note is not");
    r.lib.items[3].path = "LOFT TONES/Rave Stab Min.wav";
    const char tags[] = "Rave Stab Min.wav\tCHORD\t60\t-9.4\t-\t0.590\t0.5\tWHOLE\n";
    ok(r.lib.applyTags(3, 4, tags, sizeof tags - 1) == 1 && r.lib.items[3].level == 1 && rootOnly(s, r.lib, &on, 0) == RootOnly::ChordSound, "one its folder's TAGS.TXT calls WHOLE is");
    const char plain[] = "Rave Stab Min.wav\tCHORD\t60\t-9.4\t-\t0.590\t0.5\n";
    r.lib.applyTags(3, 4, plain, sizeof plain - 1);
    ok(rootOnly(s, r.lib, &on, 0) == RootOnly::No, "and no other");
    r.lib.items[3].path = nullptr;
}

// A MIN9 step on a KEY lane: on the V of a minor key the scale's ninth rubs the root, so the eleventh is played (Theory.h easeNinth).
void testNinth(Rig& r) {
    const Step ninth{typeOf("MIN9"), 0, 0, 0};
    const auto both = [&](int degree) {
        r.lane(fm::kOff, 8, Follow::Key, 0, kScaleMinor);
        const std::vector<float> now = r.play(ninth, degree);
        r.pj->grounds[0].flatNinths = 1;
        return std::pair{now, r.play(ninth, degree)};
    };
    const auto [five, wasFive] = both(4);
    const auto [one, wasOne] = both(0);
    ok(sounds(five) && five != wasFive, "the V of a minor key plays another note than its flat ninth");
    ok(sounds(one) && one == wasOne, "the I, whose ninth is clean, plays as it did");
}

// STRING, MODAL, METAL and DRUM are one object a lane: a chord's notes would end one another there at any VOICES
void testOneObject(Rig& r) {
    int objects = 0;
    for (const uint8_t unit : {core::unit::String, core::unit::Modal, core::unit::Metal, core::unit::Drum, core::unit::Prism}) {
        r.lane(fm::kOff, 4, Follow::InKey, 0, 0);
        v10::setEngine(*r.pj, 0, unit, engines::paramsOf);
        r.pj->sounds[0].voices = 4;
        const bool one = engines::find(unit)->flags & engines::kOneObject;
        objects += one;
        const std::vector<float> root = r.play(kSingle);
        ok(sounds(root) && (r.play({typeOf("MIN"), 0, 0, 0}) == root) == one, std::string(engines::find(unit)->name) + (one ? " plays a chord step's root" : " plays the whole chord"));
    }
    ok(objects == 4, "four engines are one object a lane");
}

void testFile(Rig& r) {
    r.lane(fm::kMin7, 4, Follow::InKey, 0, 0);
    std::unique_ptr<Project> back(new Project), scratch(new Project);
    for (int stacks : {0, 1}) {
        r.pj->sounds[0].stacks = (uint8_t)stacks;
        MemSink f;
        MemSource src(f.bytes);
        ok(writeProject(*r.pj, f, &r.lib) && readProject(src, *scratch, *back, &r.lib) && back->sounds[0].stacks == stacks, "saved and loaded: " + std::to_string(stacks));
    }
    std::unique_ptr<Kit> kit(new Kit), kb(new Kit);
    kitOf(*r.pj, "STACKS", *kit);
    MemSink f;
    MemSource src(f.bytes);
    ok(kit->sounds[0].stacks == 1 && writeKit(*kit, f, &r.lib) && readKit(src, *scratch, *kb, &r.lib) && kb->sounds[0].stacks == 0, "a kit from a file brings the rule");
    for (const char* name : {"k8", "dec22"}) {
        FILE* o = fopen((std::string(DBOY_STORAGE_FIXTURES "/") + name + "_song.nmpj").c_str(), "rb");
        struct Src : ByteSource { FILE* f; bool read(void* d, size_t n) override { return fread(d, 1, n, f) == n; } } os;
        os.f = o;
        bool all = o && readProject(os, *scratch, *back, &r.lib);
        for (int l = 0; l < kLanes; ++l) all = all && back->sounds[l].stacks == 1;
        if (o) fclose(o);
        ok(all, std::string(name) + "'s song keeps its chords as they were");
    }
    v10::setEngine(*back, 0, core::unit::Fm, engines::paramsOf);
    ok(back->sounds[0].stacks == 0, "a sound chosen since then does not");
}

// NoteStart::toRoot is a distance inside one voiced chord. Every chord type's width in every inversion, close and open; twice it leaves room for a scale and a STACK
// (chordVoicing), so none reads as kChordRoot or kChordOther
void testWidest() {
    int widest = 0;
    for (int type = 0; type < kChordCount; ++type)
        for (int inv = 0; inv <= lim::kInv.hi; ++inv)
            for (int spread = 0; spread <= 1; ++spread) {
                int v[kMaxChordNotes];
                const int n = chordNotes(0, type, inv, spread, v);
                const auto [lo, hi] = std::minmax_element(v, v + n);
                widest = std::max(widest, *hi - *lo);
            }
    ok(widest > 0 && 2 * widest < NoteStart::kChordRoot, "the widest chord is far from the marks: " + std::to_string(widest) + " semitones");
}
}  // namespace

int main() {
    Rig r;
    testRoot(r);
    testTaken(r);
    testKept(r);
    testWhich(r);
    testNinth(r);
    testOneObject(r);
    testFile(r);
    testWidest();
    printf("chord sound: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
