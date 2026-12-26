// Songs saved by the builds that have been on a card open today and sound the same (release review O2): one file from each (tests/storage/fixtures,
// saved by that build), with every engine it had and what has changed since: CATHODE sounds with locks (K6), DRIVE and BITS on lanes and on steps,
// and COMP on. Each lane alone and the whole mix, against the level that build itself played them at (old_songs.txt).
// A change to an engine, an effect or the file that fails this has to convert old files on load (app/ProjectFile.cpp), not to move these numbers.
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
#include "app/OldSynth.h"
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
constexpr double kLaneOff = 1.0, kConvertedOff = 3.5, kMixOff = 2.0;   // dB: how far a lane, a lane that was CATHODE and the mix may move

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

// The file as a build wrote it whose section `tag` ended a byte earlier.
bool cutLastByte(std::vector<uint8_t>& f, const char* tag) {
    const auto n = [&](size_t i) { uint32_t v = 0; for (int b = 0; b < 4; ++b) v |= (uint32_t)f[i + b] << 8 * b; return v; };
    const auto put = [&](size_t i, uint32_t v) { for (int b = 0; b < 4; ++b) f[i + b] = (uint8_t)(v >> 8 * b); };
    for (size_t i = kFileHeaderBytes; i + 12 <= f.size(); i += 12 + n(i + 8)) {
        if (memcmp(&f[i], tag, 4)) continue;
        f.erase(f.begin() + (long)(i + 11 + n(i + 8)));
        put(i + 8, n(i + 8) - 1);
        put(8, n(8) - 1);
        put(12, crc32(f.data() + kFileHeaderBytes, f.size() - kFileHeaderBytes));
        return true;
    }
    return false;
}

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

void song(Rig& rig, const char* name, const double* was) {
    char path[512], line[128];
    snprintf(path, sizeof path, "%s/%s_song.nmpj", DBOY_STORAGE_FIXTURES, name);
    FILE* f = fopen(path, "rb");
    ok(f != nullptr, name, "the file is there");
    if (!f) return;
    auto pj = std::make_unique<Project>(), scratch = std::make_unique<Project>();
    FileSource src(f);
    int missing = 0;
    const bool read = readProject(src, *scratch, *pj, &rig.lib, &missing);
    fclose(f);
    ok(read && !missing, name, "it opens, with every sample");
    if (!read) return;
    const int converted = oldSoundsConverted();
    ok(converted == (strcmp(name, "k6") ? 0 : 3), name, "K6's three CATHODE sounds are converted, and no other build has any");   // count-ok: lanes 1, 4 and 10
    const auto wasOldSynth = [&](int l) { return converted && (l == 0 || l == 3 || l == 9); };                                  // count-ok: the same lanes

    // what a load turns into something else, by name
    namespace col = engines::colour;
    namespace pr = engines::prism;
    const Ground& g = pj->grounds[0];
    if (converted) {
        const Sound& s = pj->sounds[9];
        ok(s.engine == core::unit::Prism && s.params[pr::STACK] == 3 && s.params[pr::SUB] > 0 && s.params[pr::O2_LEVEL] != 0 && s.params[pr::FTYPE] == pr::kLadder && s.colour[col::PAN] > 500,
           name, "lane 10 keeps its stack, its sub, its second oscillator, the ladder and its place");
        ok(lockValue(g, stepPos(0, 4), pr::CUTOFF, -1) > pj->sounds[0].params[pr::CUTOFF], name, "a CUTOFF lock opens PRISM's");
        ok(lockValue(g, stepPos(0, 8), kLockColour + col::LEVEL, 1000) < pj->sounds[0].colour[col::LEVEL] - 40, name, "an AMP LEVEL lock turns its step down");
    } else if (strcmp(name, "dec22")) {
        ok(lockValue(g, stepPos(4, 4), kLockColour + col::LEVEL, -999) > pj->sounds[4].colour[col::LEVEL] + 50, name, "a DRIVE lock keeps its step's loudness");
        ok(lockValue(g, stepPos(2, 6), kLockColour + col::BITS, -1) == col::bitsFromOld(900), name, "a BITS lock names the same depth");
    } else {
        ok(lockValue(g, stepPos(4, 4), kLockColour + col::LEVEL, -999) == -999 && lockValue(g, stepPos(2, 6), kLockColour + col::BITS, -1) == 900, name, "today's locks load as they are");
    }

    for (int l = -1; l < kLanes; ++l) {
        const double now = rig.level(*pj, l), then = was[l < 0 ? kLanes : l], limit = l < 0 ? kMixOff : wasOldSynth(l) ? kConvertedOff : kLaneOff;
        snprintf(line, sizeof line, "%s %d plays at %.1f dB, %.1f in its own build (%+.1f, %.1f allowed)", l < 0 ? "the mix, not lane" : "lane", l + 1, now, then, now - then, limit);
        ok(fabs(now - then) <= limit, name, line);
        if (getenv("DBOY_VERBOSE")) printf("%s: %s\n", name, line);
    }
}
// A sound the player saved from K6's synth (lane 10 of k6_song, under their first number): listed, and the same sound as the song's lane.
void sound(Rig& rig) {
    const char* name = "k6_sound.PRS";
    uint8_t file[kPresetSize];
    FILE* f = fopen(DBOY_STORAGE_FIXTURES "/k6_sound.PRS", "rb");
    const bool there = f && fread(file, 1, sizeof file, f) == sizeof file;
    if (f) fclose(f);
    PresetRecord r;
    ok(there && parsePresetFile(file, sizeof file, r) == PresetParse::Ok, name, "it reads");
    f = fopen(DBOY_STORAGE_FIXTURES "/k6_song.nmpj", "rb");
    auto pj = std::make_unique<Project>(), scratch = std::make_unique<Project>();
    FileSource src(f);
    ok(readProject(src, *scratch, *pj, &rig.lib, nullptr), name, "its song reads");
    fclose(f);
    const Sound& s = pj->sounds[9];
    ok(r.engine == s.engine && r.id == kPresetFirstUser && !memcmp(r.v, s.params, sizeof r.v), name, "the lane's values");
    ok((r.mask & PM_LEVEL) && r.colour[engines::colour::LEVEL] == s.trim, name, "the lane's trim");
    uint8_t again[kPresetSize];
    encodePresetFile(r, again);
    PresetRecord twice;
    ok(parsePresetFile(again, sizeof again, twice) == PresetParse::Ok && !memcmp(twice.v, r.v, sizeof r.v) && !memcmp(twice.colour, r.colour, sizeof r.colour), name, "saved again, it is converted once");
    file[6] = 100; file[7] = 0;   // a library number: its translation is on the card under it
    presetWr32(file + kPresetSize - 4, presetCrc(file, kPresetSize - 4));
    ok(parsePresetFile(file, sizeof file, r) == PresetParse::Field, name, "a library sound of that synth stays out");
}

// Effects from before COMP's RATIO, ATTACK and RELEASE and ROOM's EARLY did what they say: a file without FX's last byte is heard as it was, on the song, on a step and in a move
// the song plays. A song saved today loads as it is.
void oldEffects() {
    using nemesis::dsp::CompEffect;
    const char* name = "old effects";
    constexpr int kRoom = fx::FxReverb::ROOM;
    FxSettings room = {};
    room.reverb[kFxModel] = kRoom;
    constexpr int kRatio = 2, kAttack = 3, kRelease = 4;   // COMP's knobs (app/FxParams.cpp)
    constexpr auto kBus = CompEffect::Type::Bus;
    for (int i : {kRatio, kAttack, kRelease})
        for (int v = 0; v <= fxMax(fxDef(FX_COMP, i)); ++v) {
            const auto real = [&](int at) { return i == kRatio ? compRatio(at) : fxReal(fxDef(FX_COMP, i), at); };
            const int asked = i == kRatio && v == 6 ? 12 : 0;   // (this stop said 12:1)
            const double x = asked ? asked : real(v), was = i == kRatio ? CompEffect::ratioFor(kBus, x) : i == kAttack ? CompEffect::attackMsFor(kBus, x) : CompEffect::releaseMsFor(kBus, x);
            const int now = fxFromOld(room, core::unit::FxComp, i, (int16_t)v);
            ok(fabs(real(now) / was - 1.0) < 0.05 && fxFromOld(room, core::unit::FxComp, i, (int16_t)now) == now, name, "each stop becomes the one it sounded like, once");
        }

    const auto early = [&](int v) { const float c = (float)fxFromOld(room, core::unit::FxReverb, kFxCharacter, (int16_t)v) / 127.0f; return 4.0f * c * c; };   // (FxPlate's law)
    for (int v = 0; v < 128; ++v) ok(fabsf(early(v) - 0.5f * (float)v / 127.0f) < 0.02f, name, "ROOM's first reflections are as loud as they were");
    room.reverb[kFxModel] = fx::FxReverb::HALL;
    ok(fxFromOld(room, core::unit::FxReverb, kFxCharacter, 64) == 64, name, "and no other model's knob moves");
    for (int v = 0; v < 128; ++v) {
        const int now = fxFromOld(room, core::unit::FxPunch, kPunchAmount, (int16_t)v), was = punchAmount(v), is = fx::punchFilter(punchAmount(now));
        ok(abs(was) > 750 ? now == (v < 64 ? 0 : 127) : abs(was - is) <= 12, name, "PUNCH's FILTER opens where it did, as far as the knob reaches");
        room.punch[kPunchModel] = 1;
        ok(fxFromOld(room, core::unit::FxPunch, kPunchAmount, (int16_t)v) == v, name, "and REPEAT's knob is as it was");
        room.punch[kPunchModel] = 0;
    }

    auto pj = std::make_unique<Project>(), back = std::make_unique<Project>(), scratch = std::make_unique<Project>();
    const auto load = [&](std::vector<uint8_t>& file) {
        FILE* f = fmemopen(file.data(), file.size(), "rb");
        FileSource src(f);
        const bool read = readProject(src, *scratch, *back);
        fclose(f);
        return read;
    };
    const int key = kLockFx + fxLockRow({core::unit::FxComp, kRelease}), pos = stepPos(0, 0);
    makeNewProject(*pj);
    pj->fx.comp[kRatio] = 2;
    setFxModel(pj->fx, FX_REVERB, kRoom);
    pj->fx.reverb[kFxCharacter] = 64;
    pj->fx.comp[kAttack] = 120;
    pj->fx.comp[kRelease] = 10;
    setLock(pj->grounds[0], pos, (uint8_t)key, 20);
    pj->rowLen = 1;
    pj->moves.v[pj->moves.n++] = SongMove{core::unit::FxComp, 0, 0, 4, MoveKind::Fx, kRatio, 0, 0};
    auto punched = std::make_unique<Project>();   // (a song with nothing but PUNCH turned)
    makeNewProject(*punched);
    punched->fx.punch[kPunchAmount] = 104;
    std::vector<uint8_t> f(v10::kMaxFileBytes);
    f.resize(encodeProject(*pj, f.data(), (uint32_t)f.size()));
    ok(!f.empty() && load(f), name, "a song of today opens");
    ok(back->fx.comp[kRatio] == 2 && back->fx.comp[kAttack] == 120 && back->fx.comp[kRelease] == 10 && back->fx.reverb[kFxCharacter] == 64 && lockValue(back->grounds[0], pos, key, -1) == 20 && back->moves.n == 1 && back->moves.v[0].value == 4,
       name, "and holds what was turned");
    ok(cutLastByte(f, "FX  ") && load(f), name, "as the build before wrote it, it opens");
    ok(back->fx.comp[kRatio] == 3 && back->fx.comp[kAttack] == 105 && back->fx.comp[kRelease] == 64 && back->fx.reverb[kFxCharacter] == 32 && lockValue(back->grounds[0], pos, key, -1) == 64 && back->moves.n == 1 && back->moves.v[0].value == 3,
       name, "4:1, 30 ms, 100 ms and EARLY at 25%, on the song, its step and its move");
    f.assign(v10::kMaxFileBytes, 0);
    f.resize(encodeProject(*punched, f.data(), (uint32_t)f.size()));
    ok(load(f) && back->fx.punch[kPunchAmount] == 104, name, "PUNCH as it was turned today");
    ok(cutLastByte(f, "FX  ") && load(f) && back->fx.punch[kPunchAmount] == 118, name, "and further out from the build before");

    namespace pr = engines::prism;   // PRISM's own LFO becomes a mover (app/OldLfo.h), and stays one through the next save
    makeNewProject(*punched);
    Sound& so = punched->sounds[0];
    makeSound(so, core::unit::Prism, engines::paramsOf);
    so.params[pr::LFO_DEPTH] = 300;
    for (Mover& m : so.movers) m = {};
    for (int save = 0; save < 2; ++save) {
        f.assign(v10::kMaxFileBytes, 0);
        f.resize(encodeProject(save ? *back : *punched, f.data(), (uint32_t)f.size()));
        ok(load(f) && back->sounds[0].params[pr::LFO_DEPTH] == 0 && back->sounds[0].movers[0].depth != 0 && back->sounds[0].movers[1].source == MSRC_OFF, name, "PRISM's LFO is one mover, saved once or twice");
    }
    setLock(punched->grounds[0], pos, pr::LFO_RATE, 900);   // (a step's lock is PRISM's own index, whatever page the knob is on, or none)
    f.assign(v10::kMaxFileBytes, 0);
    f.resize(encodeProject(*punched, f.data(), (uint32_t)f.size()));
    ok(load(f) && back->sounds[0].params[pr::LFO_DEPTH] == 300 && lockValue(back->grounds[0], pos, pr::LFO_RATE, -1) == 900, name, "a step that locks its RATE keeps the LFO and the lock");
}

// Steps with one to four of the old synth's knobs locked, sounds and locks at random: whatever such a step needs of PRISM and a step holds eight locks, it keeps its
// model and its loudness; no place goes to a knob that does nothing in that sound; and one with room for all has all.
void lockedSteps() {
    namespace col = engines::colour;
    namespace pr = engines::prism;
    static const int kPages[] = {PG_OSC1, PG_OSC2, PG_SUB, PG_FLT1, PG_FLT2, PG_GRIT, PG_AMP, PG_MOD, PG_GLOB};
    std::mt19937 rng(3);
    const auto any = [&](const ParamDef& d) { return (int16_t)(d.min + (int)(rng() % (unsigned)(d.max - d.min + 1))); };
    auto pj = std::make_unique<Project>();
    int crowded = 0, model = 0, level = 0, idle = 0, missing = 0;
    for (int song = 0; song < 100; ++song) {
        makeNewProject(*pj);
        Sound& so = pj->sounds[0];
        Ground& g = pj->grounds[0];
        int16_t old[old_synth::kValues] = {}, steps[cap::kMaxSteps][old_synth::kValues];
        for (int pg : kPages) for (int i = 0; i < kParamsPerPage; ++i) { const ParamDef& d = pageDef(pg).p[i]; old[pg * kParamsPerPage + i] = rng() % 3 ? (int16_t)d.def : any(d); }
        so.engine = core::unit::Cathode;
        memset(so.params, 0, sizeof so.params);
        memcpy(so.params, old, sizeof old);
        so.colour[col::LEVEL] = -100;
        for (int s = 0; s < cap::kMaxSteps; ++s) {
            memcpy(steps[s], old, sizeof old);
            for (int n = 1 + s % 4; n > 0; --n) {
                const int pg = kPages[rng() % 9], i = (int)(rng() % kParamsPerPage), key = pg * kParamsPerPage + i;
                steps[s][key] = any(pageDef(pg).p[i]);
                setLock(g, stepPos(0, s), (uint8_t)key, steps[s][key]);
            }
        }
        sanitize(*pj);
        ok(so.engine == core::unit::Prism, "locked steps", "the sound is converted");
        int16_t lane[pr::kParams], v[pr::kParams];
        int laneTrim = 0, trim = 0;
        old_synth::toPrism(old, lane, &laneTrim);
        for (int s = 0; s < cap::kMaxSteps && g.nLocks < cap::kGroundLocks; ++s) {
            const int pos = stepPos(0, s), at = so.colour[col::LEVEL];
            old_synth::toPrism(steps[s], v, &trim);
            const core::ParamDef& d = col::kParamDefs[col::LEVEL];
            const int loud = std::min((int)d.hi, std::max((int)d.lo, at + trim - laneTrim));
            int needs = (loud != at) + (old_synth::pan(steps[s]) != old_synth::pan(old)), lost = 0;
            for (int i = 0; i < pr::kParams; ++i) {
                const bool differs = v[i] != so.params[i], waits = pr::needs(v, i) != nullptr, has = lockValue(g, pos, (uint8_t)i, 32767) != 32767;
                needs += differs && !waits;
                lost += differs && !waits && lockValue(g, pos, (uint8_t)i, so.params[i]) != v[i];
                idle += has && waits;
            }
            crowded += needs > cap::kLocksPerStep;
            missing += needs <= cap::kLocksPerStep && lost > 0;
            model += lockValue(g, pos, pr::MODEL, so.params[pr::MODEL]) != v[pr::MODEL];
            level += lockValue(g, pos, kLockColour + col::LEVEL, (int16_t)at) != loud;
        }
    }
    char line[160];
    snprintf(line, sizeof line, "%d crowded steps: %d with another model, %d at another level; %d locks that do nothing; %d steps that had room and lost one", crowded, model, level, idle, missing);
    ok(crowded > 20 && !model && !level && !idle && !missing, "locked steps", line);
    printf("%s\n", line);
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

// A song and a kit from before a step stored its pitch (issue 1935): the demo as main 6c324d2 saved it, with that build's own list of where every
// note stood (before_pitch_song.txt: `lane` Ground, lane, its PITCH; `step` Ground, lane, step, position), and a card kit as ddd1519 (K18)
// wrote it. The file's version has not moved, so both open. Each note of the song is on the position it held, and a lane that said FREE says
// IN KEY, which is what FREE did (app/ProjectFile.cpp spellOldNotes; that a position plays what it played: tests/core/test_lens.cpp).
void beforePitch(Rig& rig) {
    const char* name = "before_pitch";
    auto pj = std::make_unique<Project>(), scratch = std::make_unique<Project>();
    {
        FILE* f = fopen(DBOY_STORAGE_FIXTURES "/k18_kit.KIT", "rb");
        auto kit = std::make_unique<Kit>();
        FileSource src(f);
        bool sounds = false;
        const bool read = f && readKit(src, *scratch, *kit, &rig.lib);
        for (int l = 0; read && l < kLanes; ++l) sounds = sounds || kitHas(*kit, l);
        ok(read && sounds, name, "a kit K18 wrote opens, with its sounds");
        if (f) fclose(f);
    }
    FILE* f = fopen(DBOY_STORAGE_FIXTURES "/before_pitch_song.nmpj", "rb");
    FileSource src(f);
    const bool read = f && readProject(src, *scratch, *pj, &rig.lib);
    ok(read, name, "the song reads");
    if (f) fclose(f);
    f = fopen(DBOY_STORAGE_FIXTURES "/before_pitch_song.txt", "r");
    ok(f != nullptr, name, "its list of positions");
    if (!read || !f) return;
    char line[64];
    int lanes = 0, steps = 0, moved = 0, lens = 0;
    while (fgets(line, sizeof line, f)) {
        int g, l, i, v;
        if (sscanf(line, "lane %d %d %d", &g, &l, &v) == 3) {   // count-ok: the fields of a line
            ++lanes;
            lens += pj->grounds[g].lanes[l].pitch != (v == (int)Follow::Free ? (int)Follow::InKey : v);
        } else if (sscanf(line, "step %d %d %d %d", &g, &l, &i, &v) == 4) {   // count-ok: the fields of a line
            ++steps;
            const StepCore& st = stepAt(pj->grounds[g], l, i);
            moved += !stepOn(st) || stepNotch(*pj, pj->grounds[g], l, st) != v;
        }
    }
    fclose(f);
    ok(lanes == 20 && steps == 394, name, "every lane and step of the list");   // count-ok: what the list holds
    ok(!lens, name, "FREE is IN KEY, every other PITCH as it was");
    ok(!moved, name, "every note on the position it held");
}

int main() {
    shippedPresets();
    Rig rig;
    beforePitch(rig);
    oldAmp(rig);
    sound(rig);
    lockedSteps();
    oldEffects();
    FILE* f = fopen(DBOY_STORAGE_FIXTURES "/old_songs.txt", "r");
    if (!f) { printf("no old_songs.txt\n"); return 1; }
    char line[256], name[16];
    int songs = 0;
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#') continue;
        double was[kLanes + 1];
        int at = 0, used = 0;
        if (sscanf(line, "%15s%n", name, &at) != 1) continue;
        int n = 0;
        while (n <= kLanes && sscanf(line + at, "%lf%n", &was[n], &used) == 1) { at += used; ++n; }
        ok(n == kLanes + 1, name, "a level for every lane and the mix");
        if (n == kLanes + 1) { song(rig, name, was); ++songs; }
    }
    fclose(f);
    ok(songs == 4, "old_songs.txt", "K6, K7, K8 and 2026-12-22");   // count-ok: the cards whose song files we kept; a new card adds one
    printf("%d checks, %d failed\n", gChecks, gFailed);
    return gFailed != 0;
}
