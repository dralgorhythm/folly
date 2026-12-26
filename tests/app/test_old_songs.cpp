// Sounds from before today's effects and movers, where presets, kits and songs still bring them: a lane's amp becomes the AMP effect (app/OldAmp.h) and
// PRISM's own LFO a mover (app/OldLfo.h), and they sound as they did. A kit K18 wrote opens; a sound saved from CATHODE, the engine that is gone, stays out.
// A song from before a step stored its pitch is refused (tests/storage: test_card.cpp testOldSong, test_project_file_v10.cpp testOlderIsRefused).
//   ctest --test-dir tests/build -R old_songs
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <memory>
#include <random>
#include <vector>

#include "PresetHost.h"
#include "app/FxParams.h"
#include "app/Kit.h"
#include "app/Model.h"
#include "app/OldAmp.h"
#include "app/ProjectFile.h"
#include "app/Params.h"
#include "app/SampleLib.h"
#include "app/Spelling.h"
#include "audio/Instrument.h"
#include "engines/ColourParams.h"
#include "engines/Prism.h"
#include "fx/FxReverb.h"
#include <nemesis/dsp/CompEffect.h>

using namespace app;

namespace {
constexpr double kRate = 44100.0, kSeconds = 4.0;
constexpr int kBlock = 32;

int gChecks = 0, gFailed = 0;
void ok(bool good, const char* song, const char* what) {
    ++gChecks;
    if (!good) { ++gFailed; printf("FAIL  %s: %s\n", song, what); }
}

struct FileSource : ByteSource {
    FILE* f;
    explicit FileSource(FILE* file) : f(file) {}
    bool read(void* out, size_t n) override { return fread(out, 1, n, f) == n; }
};

struct Rig {
    SampleLib lib;
    std::vector<int16_t> store = std::vector<int16_t>(kFactoryFrames);
    Rig() { buildFactorySamples(lib, store.data(), store.size()); }
    double level(const Project& song, int only, std::vector<float>* heard = nullptr, float rest = 0.0f) {   // (after `rest` seconds stopped) RMS dBFS of the song with lane `only` alone (-1: all of them)
        auto pj = std::make_unique<Project>(song);
        if (only >= 0) {
            for (int l = 0; l < kLanes; ++l) pj->sounds[l].mute = l != only;
            pj->fx.comp[0] = 0;   // (alone, a lane would sit at another point of the compressor's curve)
        }
        Transport tp;
        auto inst = std::make_unique<audio::Instrument>();
        inst->init(kRate, *pj, tp, lib);
        float l[kBlock], r[kBlock];
        for (int b = 0; b < (int)(rest * kRate / kBlock); ++b) { inst->beginBlock(); inst->render(l, r, kBlock); }
        tp.playing = 1;
        tp.playGen = 1;
        double sum = 0;
        const int blocks = (int)(kSeconds * kRate / kBlock);
        for (int b = 0; b < blocks; ++b) {
            inst->beginBlock();
            inst->render(l, r, kBlock);
            for (int i = 0; i < kBlock; ++i) sum += l[i] * l[i] + r[i] * r[i];
            if (heard) heard->insert(heard->end(), l, l + kBlock);
        }
        return 10 * log10(sum / (2.0 * blocks * kBlock) + 1e-12);
    }
};

// A sound the player saved from K6's synth: skipped as a bad file is, whatever its number (that engine is gone).
void sound() {
    const char* name = "k6_sound.PRS";
    uint8_t file[kPresetSize];
    FILE* f = fopen(DBOY_STORAGE_FIXTURES "/k6_sound.PRS", "rb");
    const bool there = f && fread(file, 1, sizeof file, f) == sizeof file;
    if (f) fclose(f);
    PresetRecord r;
    ok(there && parsePresetFile(file, sizeof file, r) == PresetParse::Field, name, "a player's sound of that synth stays out");
    file[6] = 100; file[7] = 0;   // a library number
    presetWr32(file + kPresetSize - 4, presetCrc(file, kPresetSize - 4));
    ok(parsePresetFile(file, sizeof file, r) == PresetParse::Field, name, "and so does a library sound of it");
}

// PRISM's own LFO becomes a mover as a song loads, and stays one through the next save
void oldLfo() {
    const char* name = "old LFO";
    auto pj = std::make_unique<Project>(), back = std::make_unique<Project>(), scratch = std::make_unique<Project>();
    const auto load = [&](std::vector<uint8_t>& file) {
        FILE* f = fmemopen(file.data(), file.size(), "rb");
        FileSource src(f);
        const bool read = readProject(src, *scratch, *back);
        fclose(f);
        return read;
    };
    const int pos = stepPos(0, 0);
    std::vector<uint8_t> f;
    namespace pr = engines::prism;
    makeNewProject(*pj);
    Sound& so = pj->sounds[0];
    makeSound(so, core::unit::Prism, engines::paramsOf);
    so.params[pr::LFO_DEPTH] = 300;
    for (Mover& m : so.movers) m = {};
    for (int save = 0; save < 2; ++save) {
        f.assign(v10::kMaxFileBytes, 0);
        f.resize(encodeProject(save ? *back : *pj, f.data(), (uint32_t)f.size()));
        ok(load(f) && back->sounds[0].params[pr::LFO_DEPTH] == 0 && back->sounds[0].movers[0].depth != 0 && back->sounds[0].movers[1].source == MSRC_OFF, name, "PRISM's LFO is one mover, saved once or twice");
    }
    setLock(pj->grounds[0], pos, pr::LFO_RATE, 900);   // (a step's lock is PRISM's own index, whatever page the knob is on, or none)
    f.assign(v10::kMaxFileBytes, 0);
    f.resize(encodeProject(*pj, f.data(), (uint32_t)f.size()));
    ok(load(f) && back->sounds[0].params[pr::LFO_DEPTH] == 300 && lockValue(back->grounds[0], pos, pr::LFO_RATE, -1) == 900, name, "a step that locks its RATE keeps the LFO and the lock");
}
}  // namespace

// The amp a lane had as an insert is the AMP in one of its slots (app/OldAmp.h): first, with its locks, and it sounds as it did.
void oldAmp(Rig& rig) {
    const char* name = "old amp";
    for (int i = 0; i < kFxParams; ++i)
        for (int v = i == 0 ? 1 : 0; v <= fxMax(fxDef(FX_AMP, i)); ++v) ok(old_amp::fromSlot(i, old_amp::toSlot(i, v)) == v, name, "a preset saved again holds the same amp");
    constexpr int kLane = 2, kOther = 5;
    constexpr int16_t kSet[kFxParams] = {2, 90, 70, 50, 80, 64, 3, 90};
    fx::lane::Settings alone = {};
    int16_t amp[kFxParams], saved[kFxParams];
    memcpy(amp, kSet, sizeof amp);
    ok(!ampFromSlot(alone, saved) && ampToSlot(alone, amp) == 0 && ampFromSlot(alone, saved) && !memcmp(saved, kSet, sizeof saved), name, "SAVE finds the sound's amp in its slot");
    const auto lockOf = [](int value) { return (uint8_t)(kLockFx + fxLockRow({core::unit::FxAmp, (uint8_t)value})); };
    auto was = std::make_unique<Project>(), now = std::make_unique<Project>(), back = std::make_unique<Project>(), scratch = std::make_unique<Project>();
    makeNewProject(*was);
    Sound& so = was->sounds[kLane];
    makeSound(so, core::unit::Prism, engines::paramsOf);
    so.colour[engines::colour::PAN] = 0;   // (off centre it differs on purpose: the insert summed a panned lane to the middle, a slot is panned after it)
    Ground& g = was->grounds[0];
    for (int i = 0; i < kMaxSteps; i += 4) { StepCore& s = stepAt(g, kLane, i); setStepOn(s, true); s.gate = 60; }
    g.lanes[kLane].euK = 0;
    memcpy(was->fx.amp[kLane], kSet, sizeof kSet);
    *now = *was;
    oldAmpsMove(*now);
    std::vector<float> a, b;
    const double loud = rig.level(*was, kLane, &a), loudNow = rig.level(*now, kLane, &b);
    double err = 0, sum = 0;
    for (size_t i = 0; i < a.size(); ++i) { sum += a[i] * a[i]; err += (a[i] - b[i]) * (a[i] - b[i]); }
    printf("  an old amp in a slot: %.2f dB, was %.2f; %.1f dB apart\n", loudNow, loud, 10 * log10(sum / (err + 1e-20)));
    ok(loud > -60 && fabs(loud - loudNow) < 0.1 && sum > 300 * err, name, "it sounds as it did, 25 dB over what differs");

    // the first note, after silence: the amp is in from its start, however much softer it plays than what goes in (issue 1366)
    was->fx.amp[kLane][7] = 10;   // (LEVEL)
    *now = *was;
    oldAmpsMove(*now);
    a.clear();
    b.clear();
    rig.level(*was, kLane, &a, 1.0f);
    rig.level(*now, kLane, &b, 1.0f);
    const auto first = [](const std::vector<float>& x) {
        size_t from = 0;
        while (from < x.size() && fabsf(x[from]) < 1e-5f) ++from;
        float top = 0.0f;
        for (size_t i = from; i < x.size() && i < from + 8820; ++i) top = std::max(top, fabsf(x[i]));   // (100 ms, both sides)
        return 20.0 * log10(top + 1e-9);
    };
    printf("  its first note's peak: %.2f dB, was %.2f\n", first(b), first(a));
    ok(first(a) > -90 && first(b) < first(a) + 0.5, name, "its first note comes through the amp, not dry");
    memcpy(was->fx.amp[kLane], kSet, sizeof kSet);

    // among effects of the lane's own, with locks: read as an old file
    so.slots.rec[0].effect = core::unit::LaneDelay;
    so.slots.rec[2].effect = core::unit::LaneCrush;
    so.slots.order = 5;   // 3 2 1
    const int pos = stepPos(kLane, 4), far = stepPos(kOther, 4);
    ok(setLock(g, pos, lockOf(7), 20) && setLock(g, pos, lockOf(1), 127) && setLock(g, pos, (uint8_t)(kLockFx + fxLockRow({core::unit::FxReverb, 1})), 9) && setLock(g, pos, slotLockKey(0, 0), 300) && setLock(g, far, lockOf(1), 5), name, "(locks)");
    const auto load = [&]() {
        std::vector<uint8_t> f(v10::kMaxFileBytes);
        f.resize(encodeProject(*was, f.data(), (uint32_t)f.size()));
        FILE* in = fmemopen(f.data(), f.size(), "rb");
        FileSource src(in);
        const bool read = readProject(src, *scratch, *back);
        fclose(in);
        return read;
    };
    ok(load(), name, "it opens");
    const fx::lane::Settings& s = back->sounds[kLane].slots;
    ok(soundsAmp(s) == 1 && s.places()[0] == 1 && s.places()[1] == 2 && s.places()[2] == 0, name, "the amp is first and the others keep their order");
    ok(back->fx.amp[kLane][0] == 0 && back->fx.amp[kLane][1] == fxDefault(FX_AMP, 1), name, "and is no insert any more");
    const Ground& h = back->grounds[0];
    ok(h.nLocks == 5 && lockValue(h, pos, slotLockKey(1, 2), -1) == 1000 && lockValue(h, pos, slotLockKey(1, 8), -999) == old_amp::toSlot(7, 20) && lockValue(h, pos, slotLockKey(0, 0), -1) == 300 && lockValue(h, far, lockOf(1), -1) == 5,
       name, "its locks went along, and nobody else's");
    bool sorted = true;
    for (int i = 1; i < h.nLocks; ++i) sorted = sorted && (h.locks[i - 1].pos < h.locks[i].pos || (h.locks[i - 1].pos == h.locks[i].pos && h.locks[i - 1].key < h.locks[i].key));
    ok(sorted, name, "in the pool's order");
    *was = *back;
    ok(load() && !memcmp(&back->sounds[kLane], &was->sounds[kLane], sizeof(Sound)), name, "saved again, it is the same");

    // where it stays an insert
    memcpy(was->fx.amp[kLane], kSet, sizeof kSet);
    was->sounds[kLane].slots.rec[1].effect = core::unit::LaneChorus;
    was->sounds[kLane].slots.rec[1].v[old_amp::kGain] = 0;
    ok(load() && back->fx.amp[kLane][0] == 2 && back->sounds[kLane].slots.rec[1].effect == core::unit::LaneChorus, name, "three slots taken: it plays on as it was");
    was->sounds[kLane].slots = {};
    was->rowLen = 1;
    was->moves.v[was->moves.n++] = SongMove{core::unit::FxAmp, 0, 0, 40, MoveKind::Fx, 1, kLane, 0};
    was->moves.v[was->moves.n++] = SongMove{core::unit::FxAmp, 8, 1, 127, MoveKind::Fx, 1, kLane, 0};
    was->moves.v[was->moves.n++] = SongMove{core::unit::FxAmp, 8, 1, 127, MoveKind::Fx, 1, kOther, 0};
    ok(load() && soundsAmp(back->sounds[kLane].slots) == 0 && back->moves.n == 3 && back->moves.v[0].at == kOther && back->moves.v[0].kind == MoveKind::Fx, name, "one whose DRIVE the song turns goes too");
    const SongKnob drive{core::unit::LaneAmp, MoveKind::Slot, 2, kLane};
    ok(knobOf(back->moves.v[1]) == drive && back->moves.v[1].value == old_amp::toSlot(1, 40) && back->moves.v[2].step == 8 && back->moves.v[2].jump && back->moves.v[2].value == 1000, name, "with the song's turns of it");
    *was = *back;
    ok(load() && !memcmp(&back->moves, &was->moves, sizeof(MoveList)), name, "which are saved and load again");
}

void kit(Rig& rig) {
    FILE* f = fopen(DBOY_STORAGE_FIXTURES "/k18_kit.KIT", "rb");
    auto scratch = std::make_unique<Project>();
    auto kit = std::make_unique<Kit>();
    FileSource src(f);
    bool sounds = false;
    const bool read = f && readKit(src, *scratch, *kit, &rig.lib);
    for (int l = 0; read && l < kLanes; ++l) sounds = sounds || kitHas(*kit, l);
    ok(read && sounds, "k18_kit", "a kit K18 wrote opens, with its sounds");
    if (f) fclose(f);
}

int main() {
    shippedPresets();
    Rig rig;
    kit(rig);
    oldAmp(rig);
    sound();
    oldLfo();
    printf("%d checks, %d failed\n", gChecks, gFailed);
    return gFailed != 0;
}
