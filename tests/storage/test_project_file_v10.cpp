// NMPJ, the v10 project file (app/ProjectFile.h, namespace app::v10; cutover X02 #136): save-load-save gives the same bytes, a typical project
// fits in 40 KB, locks are stored as ParamIds, unknown sections and unknown engines survive, and a damaged file never replaces the project.
#include <stdio.h>
#include <string.h>

#include <memory>

#include <algorithm>
#include <initializer_list>
#include <string>

#include "core/capacity/Kits.h"
#include "core/capacity/Phrases.h"
#include "app/FactoryPhrases.h"
#include "app/Harmony.h"
#include "app/Kit.h"
#include "app/PhraseBank.h"
#include "app/Landings.h"
#include "app/Mint.h"
#include "app/Row.h"
#include "app/Take.h"
#include "fx/FxModels.h"
#include "../app/FinishedSong.h"
#include "../core/Check.h"
#include "V10File.h"
#include "app/Deck.h"
#include "app/FxParams.h"
#include "app/LaneBytes.h"

using namespace v10file;
using app::Kit;
using app::kitOf;
using app::applyKit;

static Project a, b, c;   // ~140 KB each: not on the stack

static bool load(const std::vector<uint8_t>& f, Project& out) {
    MemSource src(f);
    return readProject(src, c, out, registryParams);
}

// Find a GRND section's payload in a file, or -1.
static long findSection(const std::vector<uint8_t>& f, uint32_t t, int nth = 0) {
    size_t at = kFileHeaderBytes;
    while (at + 12 <= f.size()) {
        uint32_t tg, len;
        memcpy(&tg, &f[at], 4);
        memcpy(&len, &f[at + 8], 4);
        if (tg == t && nth-- == 0) return (long)at;
        at += 12 + len;
    }
    return -1;
}

static void testRoundTrip() {
    makeProject(a, registryParams);
    sanitize(a, registryParams);
    std::vector<uint8_t> f1 = save(a);
    ok(load(f1, b) && !memcmp(&a, &b, sizeof(a)), "a new project loads back byte for byte");
    ok(save(b) == f1, "new project: save-load-save is byte-identical");
    printf("  new project: %zu bytes\n", f1.size());

    makeTypical(a);
    f1 = save(a);
    ok(load(f1, b), "typical project loads");
    ok(!memcmp(&a, &b, sizeof(a)), "typical project loads back byte for byte");
    ok(save(b) == f1, "typical project: save-load-save is byte-identical");
    ok(f1.size() < 40 * 1024, "a typical project is under 40 KB");
    printf("  typical project: %zu bytes (in memory %zu)\n", f1.size(), sizeof(Project));
    a.sounds[2].trim = -225;
    a.sounds[2].role = (uint8_t)app::Role::Lead;   // role scroll: a sound's role and the project's factory kit id are saved
    a.kit = 7;
    ok(load(save(a), b) && b.sounds[2].role == (uint8_t)app::Role::Lead && b.sounds[2].trim == -225 && b.kit == 7 && !memcmp(&a, &b, sizeof(a)), "a sound's role and trim and the kit id load back");
    a.sounds[2].role = (uint8_t)app::Role::Arp;   // a phrase KIND, never a sound's role: reads as NONE
    ok(load(save(a), b) && b.sounds[2].role == 0, "a role no sound may carry loads as NONE");
    makeTypical(a);

    // every Ground full: the cap
    for (Ground& g : a.grounds) {
        g.bars = cap::kGroundBars;
        g.rest = (uint8_t)((&g - a.grounds) % cap::kRanks);   // every Energy rest level (P03)
        for (int i = 0; i < cap::kGroundSteps; ++i) { setStepOn(g.steps[i], true); setStepNote(g.steps[i], i % 13 - 6); }
        for (int i = 0; i < cap::kGroundLocks; ++i) setLock(g, i, (uint8_t)(kLockColour + i % 4), (int16_t)i);
    }
    sanitize(a, registryParams);
    f1 = save(a);
    ok(load(f1, b) && !memcmp(&a, &b, sizeof(a)) && save(b) == f1, "a full project round-trips");
    ok(f1.size() < 192 * 1024, "and leaves the names of its samples their part of the card's kSongRoom (board/Card.cpp)");
    printf("  full project: %zu bytes\n", f1.size());
}

static void testLocksAreParamIds() {
    makeProject(a, registryParams);
    setEngine(a, 3, core::unit::Metal, registryParams);
    Ground& g = a.grounds[0];
    setStepOn(g.steps[stepPos(3, 5)], true);
    setLock(g, stepPos(3, 5), (uint8_t)(kLockColour + engines::colour::PAN), 250);
    sanitize(a, registryParams);
    const std::vector<uint8_t> f = save(a);
    const long gr = findSection(f, kTagGround);
    ok(gr > 0, "the Ground has a section");
    // the lock's record: lane 3, step 5, kind PARAM, index PAN, unit Colour (13), value 250; the in-memory key appears nowhere as a key
    const uint8_t want[] = {3, 5, 0, (uint8_t)engines::colour::PAN, (uint8_t)core::unit::Colour, 0, 250, 0};
    bool found = false;
    for (size_t i = (size_t)gr; i + sizeof(want) <= f.size(); ++i) found = found || !memcmp(&f[i], want, sizeof(want));
    ok(found, "a lock is stored as lane, step and ParamId {Colour, PAN}");
    ok(load(f, b) && lockValue(b.grounds[0], stepPos(3, 5), (uint8_t)(kLockColour + engines::colour::PAN), 0) == 250, "and comes back on the key");

    // an engine lock names the lane's engine; if the file's KIT gives the lane another engine, the lock does not retarget onto it
    setLock(a.grounds[0], stepPos(3, 5), 2, 77);
    std::vector<uint8_t> f2 = save(a);
    const long kit = findSection(f2, kTagKit);
    // KIT payload: u8 count, then lane 0's record (u16 len, u16 engine ...). Walk to lane 3 and rewrite its engine to Drum.
    size_t at = (size_t)kit + 12 + 1;
    for (int i = 0; i < 3; ++i) at += 2 + (f2[at] | f2[at + 1] << 8);
    f2[at + 2] = (uint8_t)core::unit::Drum;
    restamp(f2);
    ok(load(f2, b) && b.sounds[3].engine == core::unit::Drum, "the edited file loads with Drum on lane 3");
    ok(lockValue(b.grounds[0], stepPos(3, 5), 2, -1) == -1, "a Metal lock is dropped on a Drum lane, not moved onto Drum's parameter 2");
    ok(lockValue(b.grounds[0], stepPos(3, 5), (uint8_t)(kLockColour + engines::colour::PAN), 0) == 250, "the COLOUR lock stays");
}

// Effect locks (X10b part 1): stored by ParamId, never the in-memory key; on load a FX id this build does not lock (newer, setup, retired) is dropped
// and the rest stay.
static void testFxLocks() {
    makeProject(a, registryParams);
    Ground& g = a.grounds[0];
    setStepOn(g.steps[stepPos(1, 2)], true);
    const int depth = lockKeyOf(core::ParamId{core::unit::FxComp, (uint8_t)app::kFxDuckDepth}, a.sounds[1].engine);
    const int thresh = lockKeyOf(core::ParamId{core::unit::FxComp, 1}, a.sounds[1].engine);
    const int drive = lockKeyOf(core::ParamId{core::unit::FxAmp, 1}, a.sounds[1].engine);
    ok(depth >= kLockFx && thresh >= kLockFx && drive >= kLockFx, "DUCK DEPTH, COMP THRESH and AMP DRIVE have effect lock keys on any lane");
    ok(lockKeyOf(core::ParamId{core::unit::FxDelay, (uint8_t)app::kFxModel}, a.sounds[1].engine) < 0 &&
       lockKeyOf(core::ParamId{core::unit::FxReverb, 0}, a.sounds[1].engine) >= kLockFx && lockKeyOf(core::ParamId{core::unit::FxSend, 0}, a.sounds[1].engine) < 0,
       "MODEL (setup) and the retired FxSend DELAY have none; REVERB SIZE has one");
    setLock(g, stepPos(1, 2), (uint8_t)depth, 40);
    setLock(g, stepPos(1, 2), (uint8_t)thresh, 77);
    setLock(g, stepPos(1, 2), (uint8_t)drive, 91);
    sanitize(a, registryParams);
    std::vector<uint8_t> f = save(a);
    const long gr = findSection(f, kTagGround);
    const uint8_t want[] = {1, 2, 0, 1, (uint8_t)core::unit::FxComp, 0, 77, 0};   // lane 1, step 2, PARAM, THRESH, FxComp, 77
    long at = -1;
    for (size_t i = (size_t)gr; i + sizeof(want) <= f.size() && at < 0; ++i) if (!memcmp(&f[i], want, sizeof(want))) at = (long)i;
    ok(at > 0, "an effect lock is stored as lane, step and ParamId {FxComp, THRESH}");
    ok(load(f, b) && lockValue(b.grounds[0], stepPos(1, 2), (uint8_t)depth, -1) == 40 && lockValue(b.grounds[0], stepPos(1, 2), (uint8_t)thresh, -1) == 77 &&
       lockValue(b.grounds[0], stepPos(1, 2), (uint8_t)drive, -1) == 91, "all three come back");
    f[(size_t)at + 3] = 200;   // THRESH -> FxComp.200, an id from a newer build
    restamp(f);
    ok(load(f, b) && lockValue(b.grounds[0], stepPos(1, 2), (uint8_t)thresh, -1) == -1 && lockValue(b.grounds[0], stepPos(1, 2), (uint8_t)depth, -1) == 40 &&
       lockValue(b.grounds[0], stepPos(1, 2), (uint8_t)drive, -1) == 91, "an unknown effect id is dropped; the other locks stay");
    int first = 0;
    f[(size_t)at + 3] = (uint8_t)app::kFxModel; f[(size_t)at + 4] = (uint8_t)core::unit::FxDelay;   // -> DELAY.MODEL, setup
    restamp(f);
    ok(load(f, b) && findLocks(b.grounds[0], stepPos(1, 2), &first) == 2, "a setup id is dropped too");
}

static void testUnknowns() {
    // an engine this build lacks keeps its id, its values and its locks, and saves them back
    makeTypical(a);
    const UnitId kFuture = 999;
    a.sounds[2].engine = kFuture;
    for (int i = 0; i < 30; ++i) a.sounds[2].params[i] = (int16_t)(i * 11 - 40);
    setLock(a.grounds[0], stepPos(2, 1), 7, 1234);
    sanitize(a, registryParams);
    std::vector<uint8_t> f = save(a);
    ok(load(f, b) && b.sounds[2].engine == kFuture && b.sounds[2].params[29] == 279 && lockValue(b.grounds[0], stepPos(2, 1), 7, 0) == 1234,
       "an unknown engine keeps its id, values and locks");
    ok(save(b) == f, "and saves back the same bytes");

    // an unknown section, and a known one with a newer version, are skipped
    std::vector<uint8_t> g(f.begin(), f.begin() + kFileHeaderBytes);
    const uint8_t extra[] = {'C', 'A', 'R', 'D', 1, 0, 0, 0, 5, 0, 0, 0, 1, 2, 3, 4, 5,
                             'M', 'E', 'T', 'A', 9, 0, 0, 0, 2, 0, 0, 0, 0xEE, 0xEE};
    g.insert(g.end(), extra, extra + sizeof(extra));
    g.insert(g.end(), f.begin() + kFileHeaderBytes, f.end());
    g[6] = (uint8_t)(g[6] + 2);
    restamp(g);
    ok(load(g, b) && !memcmp(&a, &b, sizeof(a)), "an unknown section and a newer META are skipped");

    // a newer writer's longer records: an extra byte at the end of META is skipped, a missing tail keeps the defaults
    const long meta = findSection(f, kTagMeta);
    std::vector<uint8_t> h(f);
    h.insert(h.begin() + meta + 12 + (h[meta + 8] | h[meta + 9] << 8), 0x55);
    h[meta + 8] = (uint8_t)(h[meta + 8] + 1);
    restamp(h);
    ok(load(h, b) && !memcmp(&a, &b, sizeof(a)), "a longer META (a newer writer) loads the same project");
    std::vector<uint8_t> k(f);
    k.erase(k.begin() + meta + 12 + (k[meta + 8] | k[meta + 9] << 8) - 1);   // drop MASTER, the last field
    k[meta + 8] = (uint8_t)(k[meta + 8] - 1);
    restamp(k);
    ok(load(k, b) && b.master == 100 && b.bpm == a.bpm, "a shorter META (an older writer) gives the missing field its default");
}

// A file whose sounds are from before DRIVE, BITS, the keys' levels, DECAY or a chord sound's rule were as they are, or whose steps hold no pitch, is
// refused and nothing moves: it would play something else. (The mark is near the end of each sound: one byte, the movers, and the byte that says "no
// effects of its own" follow it.)
static void testOlderIsRefused() {
    makeTypical(a);
    std::vector<uint8_t> f = save(a);
    size_t at = (size_t)findSection(f, kTagKit) + 12;
    const int n = f[at++];
    constexpr size_t kAfter = 1 + 2 + 14 * cap::kMovers + 1 + sizeof(app::LaneOut);
    const size_t first = at + 2 + (size_t)(f[at] | f[at + 1] << 8) - kAfter - 1;
    ok(n == cap::kLanes && f[first] == 5, "a sound says which build's values it holds");
    makeProject(b, registryParams);
    static Project before;
    memcpy((void*)&before, (const void*)&b, sizeof b);
    std::vector<uint8_t> x(f);
    x[first] = 3;
    restamp(x);
    ok(!load(x, b) && !memcmp(&b, &before, sizeof b), "a song with one sound from before is refused, and the song in memory stays");
    x[first] = 6;
    restamp(x);
    ok(load(x, b) && !memcmp(&a, &b, sizeof a), "a later build's opens");
    {   // marked 4, from before GLIDE: a reading's FADE was a wave's leftover, and is dropped; a wave keeps its own
        app::Mover* const m = a.sounds[0].movers;
        const app::Mover was[2] = {m[0], m[1]};
        m[0] = app::moverOn(app::moverWorld(0, 0), app::MTGT_FILTER, 500);
        m[1] = app::moverOn(app::moverWave(audio::Wave::Sine), app::MTGT_PAN, 500);
        m[0].fade = m[1].fade = 700;
        std::vector<uint8_t> y = save(a);
        ok(load(y, b) && b.sounds[0].movers[0].fade == 700, "a reading's GLIDE is saved");
        y[first] = 4;
        restamp(y);
        ok(load(y, b) && b.sounds[0].movers[0].fade == 0 && b.sounds[0].movers[1].fade == 700, "a sound from before GLIDE opens as it played");
        m[0] = was[0];
        m[1] = was[1];
        a.mixMovers[2] = app::moverOn(app::MSRC_LANE + 3, app::MIX_INTO, -700);
        a.mixMovers[2].rate = 96;
        ok(load(save(a), b) && !memcmp(a.mixMovers, b.mixMovers, sizeof a.mixMovers), "the mix's own movers are saved");
        a.mixMovers[2] = {};
    }
    // The mark on a song's steps, the last byte of META: only a song with a lit step under a rhythm meant something else before it
    const auto unmarked = [&] {
        std::vector<uint8_t> o = save(a);
        o[(size_t)findSection(o, kTagMeta) + 12 + (size_t)(o[(size_t)findSection(o, kTagMeta) + 8] | o[(size_t)findSection(o, kTagMeta) + 9] << 8) - 1] = 0;
        restamp(o);
        return o;
    };
    LaneHead& h = a.grounds[0].lanes[1];
    h.under = SRC_STEPS;
    setStepOn(stepAt(a.grounds[0], 1, 3), true);
    ok(load(unmarked(), b), "a song from before the mark loads");
    h.under = SRC_EUCLID; h.euK = 5;
    const bool now = load(save(a), b) && b.grounds[0].lanes[1].euK == 5 && stepOn(stepAt(b.grounds[0], 1, 3));
    ok(now && !load(unmarked(), b), "one with a lit step under a rhythm loads as saved today, and is refused from before");
    setStepOn(stepAt(a.grounds[0], 1, 3), false);
    for (int i = 0; i < h.len; ++i) setStepOn(stepAt(a.grounds[0], 1, i), false);
    ok(load(unmarked(), b), "and a rhythm with nothing under it is the same in both");
    std::vector<uint8_t> later = save(a);
    ++later[(size_t)findSection(later, kTagMeta) + 12 + (size_t)(later[(size_t)findSection(later, kTagMeta) + 8] | later[(size_t)findSection(later, kTagMeta) + 9] << 8) - 1];
    restamp(later);
    ok(!load(later, b), "a mark from a later build, whose steps may mean another thing, is refused");
    memcpy((void*)&b, (const void*)&before, sizeof b);
    // one lane's record a byte short of its home: the lanes come after the Ground's number and its own record, and a count
    x = f;
    const size_t gr = (size_t)findSection(x, kTagGround), own = gr + 12 + 1;
    const size_t lane = own + 2 + (size_t)(x[own] | x[own + 1] << 8) + 1;
    const int len = x[lane] | x[lane + 1] << 8, keep = app::laneBytesThrough(offsetof(LaneHead, home)) - 1;
    x.erase(x.begin() + (long)lane + 2 + keep, x.begin() + (long)lane + 2 + len);
    x[lane] = (uint8_t)keep;
    uint32_t size;
    memcpy(&size, &x[gr + 8], 4);
    size -= (uint32_t)(len - keep);
    memcpy(&x[gr + 8], &size, 4);
    restamp(x);
    ok(!load(x, b) && !memcmp(&b, &before, sizeof b), "and so is one whose steps hold positions, not pitches");

    // a build of 2026-12-26 that kept an older song left a mark on what was to sound as it did: four places
    const auto endOf = [&](size_t rec) { return rec + 2 + (size_t)(f[rec] | f[rec + 1] << 8); };
    const size_t owns = endOf(own) - 5 * cap::kChordSlots - 2;   // count-ok: what each chord has of its own, and the table's two sizes
    size_t world = endOf(own) + 1;
    for (int l = 0; l < cap::kLanes; ++l) world = endOf(world);
    const struct { const char* what; size_t at; } marks[] = {{"a chord sound on a chord step", first + 1}, {"MIN9", owns - 7}, {"PEAK", owns - 5}, {"a World's MISCHIEF", endOf(world + 1) - 1}};   // count-ok: back over laneFxOff, PEAK and fitted
    for (const auto& m : marks) {
        x = f;
        ok(x[m.at] == 0, m.what);
        x[m.at] = 1;
        restamp(x);
        ok(!load(x, b) && !memcmp(&b, &before, sizeof b), m.what);
    }
}

// X10: DELAY and REVERB store MODEL and CHARACTER after their eight knobs. A file from before (8 columns) loads them as the defaults, and a
// picked model round-trips
static void testFxModels() {
    makeTypical(a);
    app::setFxModel(a.fx, app::FX_DELAY, 5);    // PITCH
    app::setFxModel(a.fx, app::FX_REVERB, 4);   // CLOUD
    a.fx.reverb[app::kFxCharacter] = 100;
    std::vector<uint8_t> f = save(a);
    ok(load(f, b) && !memcmp(&a, &b, sizeof(a)) && save(b) == f, "a picked model and CHARACTER round-trip");
    // rewrite the FX section as an older writer had it: every block 8 columns wide
    const long fx = findSection(f, kTagFx);
    ok(fx > 0, "the file has an FX section");
    std::vector<uint8_t> g(f.begin(), f.begin() + fx + 12);
    size_t at = (size_t)fx + 12;
    const int blocks = f[at];
    g.push_back(f[at++]);
    for (int i = 0; i < blocks; ++i) {
        const int unit = f[at] | f[at + 1] << 8, rows = f[at + 2], cols = f[at + 3];
        const bool model = unit == core::unit::FxDelay || unit == core::unit::FxReverb;
        const int keep = model ? app::kFxParams : cols;
        g.insert(g.end(), f.begin() + (long)at, f.begin() + (long)at + 4);
        g[g.size() - 1] = (uint8_t)keep;
        at += 4;
        for (int r = 0; r < rows; ++r) {
            g.insert(g.end(), f.begin() + (long)at, f.begin() + (long)at + 2 * keep);
            at += 2 * (size_t)cols;
        }
    }
    at = (size_t)fx + 12 + (size_t)(f[(size_t)fx + 8] | f[(size_t)fx + 9] << 8);   // (a byte after the blocks, and the mix's movers: that writer had neither)
    const uint32_t len = (uint32_t)(g.size() - (size_t)fx - 12);
    memcpy(&g[(size_t)fx + 8], &len, 4);
    g.insert(g.end(), f.begin() + (long)at, f.end());
    restamp(g);
    ok(load(g, b), "an 8-column FX section loads");
    ok(b.fx.delay[app::kFxModel] == 0 && b.fx.delay[app::kFxCharacter] == app::fxCharacterDefault(app::FX_DELAY, 0) &&
           b.fx.reverb[app::kFxModel] == fx::kReverbDefaultModel &&
           b.fx.reverb[app::kFxCharacter] == app::fxCharacterDefault(app::FX_REVERB, fx::kReverbDefaultModel),
       "and gives MODEL and CHARACTER their defaults (DIGITAL, PLATE)");
    ok(!memcmp(b.fx.delay, a.fx.delay, sizeof(int16_t) * app::kFxParams) && !memcmp(b.fx.reverb, a.fx.reverb, sizeof(int16_t) * app::kFxParams) &&
           !memcmp(b.fx.amp, a.fx.amp, sizeof(a.fx.amp)),
       "the eight knobs and every other block load as written");
}

static void testDamage() {
    makeTypical(a);
    const std::vector<uint8_t> f = save(a);
    makeProject(b, registryParams);
    memcpy(b.name, "UNTOUCHED", 10);
    static Project before;
    memcpy(&before, &b, sizeof(b));
    std::vector<uint8_t> x(f);
    x[x.size() / 2] ^= 0x10;
    ok(!load(x, b) && !memcmp(&b, &before, sizeof(b)), "a flipped bit fails the CRC and leaves the project alone");
    x = f;
    x.resize(x.size() - 3);
    ok(!load(x, b) && !memcmp(&b, &before, sizeof(b)), "a short file fails");
    x = f;
    x[4] = 2;
    ok(!load(x, b), "a newer format version is refused");
    x = f;
    x[0] = 'D';
    ok(!load(x, b), "another magic is refused");
    x = f;
    x.push_back(0);
    restamp(x);
    ok(!load(x, b), "bytes after the last section are refused");
    MemSource src(f);
    FileHeader hd;
    app::SlotInfo info;
    ok(readHeader(src, hd), "the header reads alone");
    headerInfo(hd, info);
    ok(!strcmp(info.name, "TYPICAL") && info.bpm == 128 && info.usedPatterns == 8, "the slot list's summary: name, bpm, Grounds used");
}

// H02: the harmony fields (lane PITCH, BASE, RANGE, STRAY, REACH; the Ground's progression) default to today's behaviour, survive a save, and
// clamp on load.
static void testHarmony() {
    makeProject(a, registryParams);
    const Ground& g0 = a.grounds[0];
    ok(g0.prog.length == 1 && g0.prog.slots[0].degree == 0 && g0.prog.rate == 1 && g0.prog.advance == ADV_BAR, "a new Ground is a drone on I");
    bool free = true;
    for (const LaneHead& h : g0.lanes) ok(!h.lean && !h.accent, "a new lane plays on the grid, with no accent");
    for (const LaneHead& h : g0.lanes) free = free && h.pitch == (uint8_t)app::Follow::Auto && !h.base && !h.range && !h.stray && !h.rests;
    ok(free, "a new lane is AUTO (its sound's role says; none: semitones, FREE), no STRAY");

    Ground& g = a.grounds[3];   // only the progression differs: the Ground is still worth a section
    static const uint8_t kLoop[] = {0, 4, 5, 3};   // I V vi IV
    for (int i = 0; i < 4; ++i) g.prog.slots[i].degree = kLoop[i];
    g.prog.length = 4; g.prog.rate = 2; g.prog.wander = 15; g.prog.advance = ADV_WORLD; g.prog.world = 1; g.prog.channel = 3;
    g.prog.turnaround = 1;
    g.prog.stack = 2; g.prog.spread = 1;   // H03: ninths, open
    g.prog.slots[2].flags = kSlotBorrow;   // vi borrowed: a bVI
    a.grounds[4].fxOff = 1u << app::OFF_REVERB | 1u << app::OFF_PUNCH;   // M23: alone, it is still worth a section
    Ground& h = a.grounds[5];
    h.lanes[2].pitch = (uint8_t)app::Follow::Chord; h.lanes[2].base = -3; h.lanes[2].range = 4; h.lanes[2].stray = 10; h.lanes[2].rests = 35;
    h.lanes[7].pitch = (uint8_t)app::Follow::Key;
    h.lanes[1].lean = app::lim::kLean.lo; h.lanes[2].lean = 7;   // LEAN is the lane's, on this Ground
    h.lanes[1].accent = -35; h.lanes[2].accent = app::lim::kAccent.hi;   // and so is ACCENT
    sanitize(a, registryParams);
    std::vector<uint8_t> f1 = save(a);
    ok(load(f1, b) && !memcmp(&a, &b, sizeof(a)) && save(b) == f1, "harmony round-trips byte for byte");
    for (int s = 0; s < app::kStacks; ++s) { g.prog.stack = (uint8_t)s; ok(load(save(a), b) && b.grounds[3].prog.stack == s, "each STACK is saved and loaded"); }

    // what a load clamps
    h.lanes[1].pitch = 200; h.lanes[1].base = 100; h.lanes[1].range = 99; h.lanes[1].stray = 255; h.lanes[1].unused = 9; h.lanes[1].rests = 200; h.lanes[1].lean = 100; h.lanes[2].lean = -100; h.lanes[1].accent = 127; h.lanes[2].accent = -128;
    g.prog.length = 0; g.prog.rate = 0; g.prog.slots[6].degree = 9; g.prog.slots[6].flags = 0xfe | kSlotBorrow; g.prog.advance = 9; g.prog.turnaround = 5;
    g.prog.world = 9; g.prog.channel = 99; g.prog.wander = 200; g.prog.stack = 7; g.prog.spread = 9;
    sanitize(a, registryParams);
    const LaneHead& l = h.lanes[1];
    ok(a.grounds[4].fxOff == (1u << app::OFF_REVERB | 1u << app::OFF_PUNCH), "the effects off in a Ground stay");
    a.grounds[4].fxOff = 0xff;
    a.grounds[7].laneFxOff = 0xffffffffu;   // alone, it is worth a section too
    for (int i : {4, 7}) sanitize(a.grounds[i]);
    ok(a.grounds[4].fxOff == app::kFxOffAll && a.grounds[7].laneFxOff == app::kLaneFxOffAll, "a bit no effect has goes");
    ok(load(save(a), b) && b.grounds[7].laneFxOff == app::kLaneFxOffAll, "a lane's effects off in a Ground stay");
    ok(l.lean == app::lim::kLean.hi && h.lanes[2].lean == app::lim::kLean.lo, "LEAN clamps to half a step each way");
    ok(l.accent == app::lim::kAccent.hi && h.lanes[2].accent == app::lim::kAccent.lo, "ACCENT clamps to its range");
    ok(l.pitch == (uint8_t)app::Follow::Free && l.base == app::lim::kBase.hi && l.range == app::lim::kRange.hi && l.stray == app::lim::kStray.hi && l.unused == 0 && l.rests == app::kThinAll,
       "lane harmony clamps (an unknown PITCH plays FREE)");
    {   // a song that held REACH, which is gone, plays every hit it did: nobody's REACH is their THIN
        h.lanes[1].unused = 14; h.lanes[1].rests = 0;
        const std::vector<uint8_t> old = save(a);
        ok(load(old, b) && b.grounds[5].lanes[1].unused == 0 && b.grounds[5].lanes[1].rests == 0, "a lane with REACH loads with THIN off");
        h.lanes[1].unused = 0;
    }
    ok(g.prog.length == 1 && g.prog.rate == 1 && g.prog.slots[6].degree == app::lim::kChordDegree.hi && g.prog.slots[6].flags == kSlotBorrow && g.prog.advance == ADV_BAR &&
       g.prog.turnaround == 1 && g.prog.world == cap::kWorldSlots - 1 && g.prog.channel == cap::kWorldChannels - 1 && g.prog.wander == app::lim::kWander.hi &&
       g.prog.stack == app::lim::kStack.hi && g.prog.spread == app::lim::kSpread.hi,
       "the progression clamps");
}

// F01: phrases. A new project holds none and writes no PHRS; a lane on SRC_PHRASE names one by id, with ROTATE and RATE; the project's
// phrases round-trip (only their steps in use are stored); a load clamps; keepPhrase fills, replaces and reuses a slot no lane plays.
static void testPhrases() {
    makeProject(a, registryParams);
    sanitize(a, registryParams);
    ok(findSection(save(a), kTagPhrases) < 0, "a project with no phrase writes no PHRS");
    for (const LaneHead& h : a.grounds[0].lanes) ok(!h.phrase && !h.rotate && !h.rates, "a new lane names no phrase");
    app::Phrase ph;
    memset(&ph, 0, sizeof ph);
    ph.id = 7; ph.kind = (uint8_t)app::Role::Hat; ph.len = 12;
    memcpy(ph.name, "DRUNK HATS", 11);
    for (int i = 0; i < ph.len; ++i) { freshStep(ph.steps[i], 20); setStepOn(ph.steps[i], i % 3 != 0); ph.steps[i].micro = (int8_t)(i % 4 - 2); }
    ok(keepPhrase(a, ph) == 0 && phraseAt(a, 7) == &a.phrases[0] && !phraseAt(a, 8), "keepPhrase takes the first free slot; phraseAt finds it by id");
    app::Phrase bass = ph;
    bass.id = 300; bass.kind = (uint8_t)app::Role::Bass; bass.len = 64; memcpy(bass.name, "LONG BASS\0", 11);
    for (int i = 0; i < 64; ++i) app::setPhraseNotch(bass.steps[i], i % 7);
    ok(keepPhrase(a, bass) == 1, "a second one, the next slot");
    LaneHead& l = a.grounds[2].lanes[4];
    setSource(l, SRC_PHRASE); l.phrase = 7; l.rotate = 3; setPhraseRate(l, PR_HALF); setStepRate(l, PR_DOUBLE); l.len = 12;
    setSource(a.grounds[2].lanes[7], SRC_PHRASE); a.grounds[2].lanes[7].phrase = 300; setPhraseRate(a.grounds[2].lanes[7], PR_DOUBLE);
    sanitize(a, registryParams);
    std::vector<uint8_t> f1 = save(a);
    ok(findSection(f1, kTagPhrases) >= 0, "PHRS written");
    ok(load(f1, b) && !memcmp(&a, &b, sizeof(a)) && save(b) == f1, "phrases and the lanes that play them round-trip byte for byte");
    printf("  phrases: a 12-step and a 64-step phrase, %zu bytes\n", f1.size());

    // keepPhrase: the same id is replaced in place; a full table reuses a slot no lane plays, never one a lane plays
    ph.len = 5;
    ok(keepPhrase(a, ph) == 0 && a.phrases[0].len == 5, "the same id replaces its own slot");
    for (int i = 2; i < cap::kProjectPhrases; ++i) { app::Phrase q = ph; q.id = (uint16_t)(1000 + i); ok(keepPhrase(a, q) == i, "filling"); }
    app::Phrase more = ph; more.id = 2000;
    const int got = keepPhrase(a, more);
    ok(got >= 2 && a.phrases[got].id == 2000 && phraseAt(a, 7) && phraseAt(a, 300), "full: a slot no lane plays is reused, the two played stay");
    for (int g = 0; g < cap::kGrounds; ++g)
        for (int i = 0; i < cap::kProjectPhrases; ++i) { setSource(a.grounds[g].lanes[i % cap::kLanes], SRC_PHRASE); }
    for (int i = 0; i < cap::kProjectPhrases; ++i) a.grounds[i].lanes[0].phrase = a.phrases[i].id;
    more.id = 2001;
    ok(keepPhrase(a, more) < 0 && !phraseAt(a, 2001), "every slot played: nothing changes");

    // what a load clamps
    makeProject(a, registryParams);
    a.phrases[3] = bass; a.phrases[3].len = 200; a.phrases[3].kind = 99; memset(a.phrases[3].name, 'X', kPhraseName);
    a.phrases[3].steps[0].vel = 0; a.phrases[3].steps[1].prob = 250;
    a.phrases[5] = bass;   // a second copy of id 300
    a.phrases[6].len = 9;  // an empty slot with junk
    a.grounds[0].lanes[0].rotate = 200; a.grounds[0].lanes[0].rates = 0xff; a.grounds[0].lanes[0].under = 77;
    sanitize(a, registryParams);
    const app::Phrase& p3 = a.phrases[3];
    ok(p3.len == cap::kPhraseSteps && p3.kind == (uint8_t)app::Role::None && p3.name[kPhraseName - 1] == 0 && p3.steps[0].vel >= 1 && p3.steps[1].prob <= 100,
       "a phrase clamps: length, an unknown KIND, the name, its steps");
    app::Phrase zero;
    memset(&zero, 0, sizeof zero);
    ok(!a.phrases[5].id && !memcmp(&a.phrases[5], &zero, sizeof zero) && !memcmp(&a.phrases[6], &zero, sizeof zero), "a second copy of an id goes; an empty slot is all zero");
    ok(a.grounds[0].lanes[0].rotate == cap::kPhraseSteps - 1 && a.grounds[0].lanes[0].rates == 0 && heardFrom(a.grounds[0].lanes[0]) == SRC_STEPS,
       "ROTATE and RATE clamp; an unknown source plays steps");
    ok(app::metricRank(0) == 0 && app::metricRank(8) == 1 && app::metricRank(2) == 2 && app::metricRank(15) == 3, "metric rank: bar, beat, eighth, sixteenth");

    // the bank a lane scrolls: first copy of an id wins, the scroll walks one KIND
    static app::Phrase store[4];
    app::PhraseBank bank;
    bank.init(store, 4);
    app::Phrase k = ph; k.id = 1; k.kind = (uint8_t)app::Role::Kick;
    app::Phrase h2 = ph; h2.id = 2;
    app::Phrase k3 = k; k3.id = 3;
    ok(bank.add(k) && bank.add(h2) && !bank.add(h2) && bank.add(k3) && bank.count() == 3, "the bank adds, refusing an id it holds");
    ok(bank.next(0, 1, (uint8_t)app::Role::Kick) == 2 && bank.next(2, 1, (uint8_t)app::Role::Kick) < 0 && bank.next(2, -1, (uint8_t)app::Role::None) == 1,
       "the scroll walks one KIND, or all");
    app::Phrase k4 = k; k4.id = 4; app::Phrase k5 = k; k5.id = 5;
    ok(bank.add(k4) && !bank.add(k5), "and stops at its capacity");
}

// A take (app/Take.h): what the hand did over the song goes into the row where it landed, plays back the same from the song's first step, and
// is the same again after a save and a load.
static void testTake() {
    const auto ok = [](bool good, const std::string& what) { ::ok(good, what.c_str()); };
    using core::Landing; using core::LandKind; using core::LandGrid;
    const auto hit = [](int slot, int step, Landing l, int was = 0, int wasSel = 0) {
        return app::TakeHit{app::RowEvent{(uint8_t)slot, 0, (uint16_t)step, l}, 0, (uint8_t)wasSel, (uint16_t)was};
    };
    const auto muteOf = [](int lane, int on) { return Landing{LandKind::MuteSet, LandGrid::Bar, (uint8_t)lane, 0, (uint16_t)on}; };
    const auto fillOf = [](int hold) { return Landing{LandKind::Fill, LandGrid::Step, (uint8_t)hold, 0, 0}; };
    const auto line = [](const app::RowEvent& e) {
        return std::to_string(e.slot) + ":" + std::to_string(e.step) + " " + std::to_string((int)e.what.kind) + "/" + std::to_string(e.what.a) + "/" + std::to_string(e.what.v);
    };
    const auto lines = [&] { std::string v; for (int i = 0; i < a.nRowEvents; ++i) v += line(a.rowEvents[i]) + "; "; return v; };
    const auto song = [] {   // two bars twice, then one bar
        makeTypical(a);
        a.grounds[1].bars = 2; a.grounds[2].bars = 1;
        app::rowSlotInsert(a, 0, 1); app::rowSlotInsert(a, 1, 2);
        a.row[0].times = 2;
    };
    const int M = (int)LandKind::MuteSet, F = (int)LandKind::Fill, L = (int)LandKind::CardLand, U = (int)LandKind::CardLift;
    const auto str = [](std::initializer_list<int> v) { std::string s; int i = 0; for (int x : v) s += std::to_string(x) + (i == 0 ? ":" : i == 1 ? " " : i < 4 ? "/" : "; "), i = (i + 1) % 5; return s; };
    static app::Take t;
    song();
    t.add(hit(0, 16, muteOf(3, 1), 0)); t.add(hit(0, 40, fillOf(1))); t.add(hit(0, 45, fillOf(0))); t.add(hit(1, 0, muteOf(3, 0), 1));
    ok(t.write(a) == 0 && t.count() == 0, "a take goes into the row whole, and is empty again");
    ok(lines() == str({0, 0, M, 3, 0, 0, 16, M, 3, 1, 0, 40, F, 1, 0, 0, 45, F, 0, 0, 1, 0, M, 3, 0}),
       "each change where it landed, and the lane it was first to mute starts the song as it was: " + lines());
    std::vector<uint8_t> f = save(a);
    ok(load(f, b) && !memcmp(&a, &b, sizeof a), "the take survives a save and a load");
    {   // played back: the same changes on the same steps
        app::RowCursor cur;
        app::rowSeek(cur, 0);
        std::string got;
        for (int g = b.row[0].ground; g >= 0; g = app::rowWrap(b, cur))
            for (uint32_t s = 0; s < (uint32_t)b.grounds[g].bars * cap::kStepsPerBar; ++s)
                app::rowDue(b, cur, s, [&](const Landing& l) { got += line(app::RowEvent{cur.slot, 0, (uint16_t)app::rowPlace(b, cur, s), l}) + "; "; });
        ok(got == lines(), "and plays the same changes on the same steps: " + got);
    }
    // over a song that has changes: the mute it already sets is not seeded again, and one on the same step is replaced
    t.add(hit(0, 32, muteOf(3, 0), 1)); t.add(hit(1, 0, muteOf(3, 1), 0));
    ok(t.write(a) == 0 && lines() == str({0, 0, M, 3, 0, 0, 16, M, 3, 1, 0, 32, M, 3, 0, 0, 40, F, 1, 0, 0, 45, F, 0, 0, 1, 0, M, 3, 1}),
       "a second take over the first: " + lines());

    // cards: the one that was down when the take began starts the song
    const uint16_t what = app::cardId("D07");
    const app::CardDef* d = app::deckCard(what);
    song();
    t.add(hit(0, 16, Landing{LandKind::CardLand, LandGrid::Bar, 4, 0, what}, app::kNoCard)); t.add(hit(1, 0, Landing{LandKind::CardLift, LandGrid::Bar, (uint8_t)d->slot, 0, 0}, what, 4));
    ok(t.write(a) == 0 && lines() == str({0, 16, L, 4, what, 1, 0, U, (int)d->slot, 0}), "a card lands and lifts; the table was empty, so nothing is set at the start: " + lines());
    song();
    t.add(hit(0, 16, Landing{LandKind::CardLift, LandGrid::Bar, (uint8_t)d->slot, 0, 0}, what, 4));
    ok(t.write(a) == 0 && lines() == str({0, 0, L, 4, what, 0, 16, U, (int)d->slot, 0}), "a card lifted that was down before the take: the song starts with it: " + lines());

    // FILL still down when the take ends
    song();
    t.add(hit(0, 40, fillOf(1)));
    t.write(a);
    ok(lines() == str({0, 40, F, 1, 0, 0, 48, F, 0, 0}), "FILL never let go: let go on the next bar line: " + lines());
    song();
    t.add(hit(0, 60, fillOf(2)));
    t.write(a);
    ok(lines() == str({0, 60, F, 2, 0, 1, 0, F, 0, 0}), "in a slot's last bar: on the next slot's first step: " + lines());
    song();
    t.add(hit(1, 9, fillOf(1)));
    t.write(a);
    ok(lines() == str({0, 0, F, 0, 0, 1, 9, F, 1, 0}), "in the song's last bar: at its start, for a song that loops: " + lines());

    // no room, no slot
    song();
    int n = 0;
    while (t.add(hit(0, n % 64, Landing{LandKind::Chord, LandGrid::Bar, 2, 0, 0}))) ++n;
    ok(n == cap::kRowEvents && t.write(a) == 0 && a.nRowEvents == cap::kRowEvents, "a take holds as many as the row, and they fit an empty one");
    t.add(hit(0, 0, muteOf(1, 1))); t.add(hit(0, 1, muteOf(1, 0)));
    ok(t.write(a) == 2 && a.nRowEvents == cap::kRowEvents, "a full row takes no more, and the take says how many it lost");
    song();
    t.add(hit(1, 0, muteOf(1, 1))); t.add(hit(0, 40, muteOf(2, 1)));
    app::rowSlotRemove(a, 1); a.row[0].times = 1;
    ok(t.write(a) == 2, "a change whose slot is gone, or is shorter now, is lost and counted");
}

// The song row (app/Row.h, section ROW): a project with no row writes no section; slots and their changes round-trip; an edit keeps the
// changes with their slot and in order; a load clamps; the cursor plays each change once, on its step, and walks the slots.
static void testRow() {
    using core::Landing; using core::LandKind; using core::LandGrid;
    makeTypical(a);
    ok(!a.rowLen && findSection(save(a), kTagRow) < 0, "a project with no row writes no ROW");
    const size_t plain = save(a).size();
    a.grounds[1].bars = 2; a.grounds[2].bars = 1;
    ok(app::rowSlotInsert(a, 0, 1) && app::rowSlotInsert(a, 1, 2) && a.rowLen == 2, "two slots");
    a.row[0].times = 2;
    ok(app::rowSlotSteps(a, 0) == 64 && app::rowSlotSteps(a, 1) == 16, "a slot lasts its Ground's length, times over");
    const Landing mute{LandKind::MuteSet, LandGrid::Bar, 3, 0, 1}, card{LandKind::CardLand, LandGrid::Bar, 2, 0, 41},
        chord{LandKind::Chord, LandGrid::Beat, 4, 0, 1}, fill{LandKind::Fill, LandGrid::Step, 1, 0, 0};
    ok(app::rowEventAdd(a, 1, 8, fill) && app::rowEventAdd(a, 0, 32, card) && app::rowEventAdd(a, 0, 0, mute) && app::rowEventAdd(a, 0, 32, chord),
       "four changes, added out of order");
    ok(a.nRowEvents == 4 && a.rowEvents[0].what.kind == LandKind::MuteSet && a.rowEvents[1].what.kind == LandKind::CardLand &&
       a.rowEvents[2].what.kind == LandKind::Chord && a.rowEvents[3].slot == 1, "they sit in (slot, step) order; two on a step in the order added");
    ok(a.rowEvents[0].what.grid == LandGrid::Step && a.rowEvents[2].what.v == 0, "stored without a grid, and a chord without REC");
    ok(!app::rowEventAdd(a, 0, 64, fill) && !app::rowEventAdd(a, 2, 0, fill), "none past a slot's end or in a slot that is not there");
    for (LandKind k : {LandKind::MuteFlip, LandKind::TempRelease, LandKind::KitSwap})
        ok(!app::rowEventAdd(a, 0, 0, Landing{k, LandGrid::Step, 0, 0, 0}), "a kind that points at RAM or flips is refused");
    a.rowLoop = 1;
    a.row[1].kit = 5;
    memcpy(&b, &a, sizeof a);
    sanitize(a, registryParams);
    ok(!memcmp(&a, &b, sizeof a), "a valid row comes out of sanitize byte for byte");
    std::vector<uint8_t> f = save(a);
    ok(findSection(f, kTagRow) >= 0 && f.size() - plain == 12 + 3 + 2 * 4 + 3 + 4 * 8, "ROW: 12 B of frame, 4 B a slot, 8 B a change");
    ok(load(f, b) && !memcmp(&a, &b, sizeof a) && save(b) == f, "the row round-trips byte for byte");

    // the cursor: slot 0 is Ground 1 (two bars) twice, then slot 1, then round again
    app::RowCursor cur;
    app::rowSeek(cur, 0);
    std::vector<int> got;
    auto play = [&](uint32_t pstep) { app::rowDue(a, cur, pstep, [&](const Landing& l) { got.push_back((int)l.kind * 1000 + (int)pstep); }); };
    for (uint32_t s = 0; s < 32; ++s) play(s);
    ok(got == std::vector<int>{(int)LandKind::MuteSet * 1000}, "first pass: the mute on its first step, nothing else");
    ok(app::rowWrap(a, cur) == 1 && cur.slot == 0 && cur.pass == 1, "the wrap: the same Ground again");
    got.clear();
    for (uint32_t s = 0; s < 32; ++s) play(s);
    ok(got == (std::vector<int>{(int)LandKind::CardLand * 1000, (int)LandKind::Chord * 1000}), "second pass: step 32 of the slot is its step 0, both changes in order");
    ok(app::rowWrap(a, cur) == 2 && cur.slot == 1 && cur.pass == 0, "then the next slot's Ground");
    got.clear();
    for (uint32_t s = 4; s < 16; ++s) play(s);
    ok(got == std::vector<int>{(int)LandKind::Fill * 1000 + 8}, "a slot joined part way plays what is still to come");
    ok(app::rowWrap(a, cur) == 1 && cur.slot == 0 && cur.pass == 0, "a row that loops goes back to its first slot");
    app::rowSeek(cur, 0);
    play(5);
    got.clear();
    play(6);
    ok(got.empty(), "a change whose step has gone by is passed over, not played late");
    {   // the row changes under a cursor in the middle of a slot: what is still to come plays, once, whatever came or went before it
        const Landing late{LandKind::MuteSet, LandGrid::Step, 5, 0, 1};
        memcpy(&b, &a, sizeof a);
        app::rowSeek(cur, 0);
        got.clear();
        for (uint32_t s = 0; s < 32; ++s) {
            if (s == 7) ok(app::rowEventAdd(a, 0, 3, late) && app::rowEventAdd(a, 0, 20, late), "changes go in behind the cursor and ahead of it");
            if (s == 22) { app::rowEventRemove(a, 0); app::rowEventRemove(a, 0); }
            play(s);
        }
        ok(got == (std::vector<int>{(int)LandKind::MuteSet * 1000, (int)LandKind::MuteSet * 1000 + 20}), "the one ahead plays, the one behind does not");
        app::rowWrap(a, cur);
        got.clear();
        for (uint32_t s = 0; s < 32; ++s) play(s);
        ok(got.size() == 2, "and two taken out behind it cost the second pass nothing");
        memcpy(&a, &b, sizeof a);
    }
    {   // a mute (or FILL) on a step that has one for the same lane takes its place, and is the last of that step
        memcpy(&b, &a, sizeof a);
        const Landing off{LandKind::MuteSet, LandGrid::Step, 3, 0, 0}, other{LandKind::MuteSet, LandGrid::Step, 4, 0, 1};
        ok(app::rowEventAdd(a, 0, 0, other) && app::rowEventAdd(a, 0, 0, off) && a.nRowEvents == b.nRowEvents + 1 && a.rowEvents[0].what.a == 4 &&
           a.rowEvents[1].what.a == 3 && a.rowEvents[1].what.v == 0 && a.rowEvents[2].what.kind == LandKind::CardLand,
           "a lane's mute set again on the same step: one change, the last one made");
        memcpy(&a, &b, sizeof a);
    }
    a.rowLoop = 0;
    app::rowSeek(cur, 1);
    ok(app::rowWrap(a, cur) == -1, "a row that stops ends after its last slot");

    // edits move a slot's changes with it
    ok(app::rowSlotInsert(a, 0, 5) && a.rowLen == 3 && a.row[1].ground == 1 && a.row[1].times == 2 && a.rowEvents[0].slot == 1 && a.rowEvents[3].slot == 2,
       "a slot put in front moves the others, and their changes, up one");
    app::rowSlotRemove(a, 1);
    ok(a.rowLen == 2 && a.row[1].ground == 2 && a.nRowEvents == 1 && a.rowEvents[0].slot == 1 && a.rowEvents[0].what.kind == LandKind::Fill,
       "a slot taken out takes its changes; the rest move down");
    app::rowEventRemove(a, 0);
    ok(a.nRowEvents == 0 && a.rowEvents[0].what.kind == LandKind::MuteFlip && a.rowEvents[0].slot == 0, "a change removed leaves zeroes behind");
    while (app::rowSlotInsert(a, a.rowLen, 0)) {}
    ok(a.rowLen == cap::kRowSlots, "the row fills to its capacity and then refuses");
    int n = 0;
    while (app::rowEventAdd(a, n % 3, (uint32_t)(n % 16), chord)) ++n;
    ok(n == cap::kRowEvents && !app::rowEventAdd(a, 0, 0, fill), "and so do its changes");
    ok(load(save(a), b) && !memcmp(&a, &b, sizeof a), "a full row round-trips");
    printf("  a full row: %zu bytes more\n", save(a).size() - plain);

    // a load clamps: a slot's Ground and times, a change in no slot, a kind a row cannot hold; a later build's kind is kept and not played
    makeTypical(a);
    app::rowSlotInsert(a, 0, 1); app::rowSlotInsert(a, 1, 2);
    a.row[0].ground = 200; a.row[0].times = 0; a.row[1].times = 99; a.row[5].ground = 9; a.rowLoop = 7;
    a.nRowEvents = 5;
    a.rowEvents[0] = app::RowEvent{1, 9, 4, Landing{LandKind::Fill, LandGrid::Bar, 1, 9, 0}};
    a.rowEvents[1] = app::RowEvent{0, 0, 2, Landing{(LandKind)200, LandGrid::Bar, 7, 0, 77}};
    a.rowEvents[2] = app::RowEvent{4, 0, 0, fill};
    a.rowEvents[3] = app::RowEvent{0, 0, 2, Landing{LandKind::KitSwap, LandGrid::Step, 0, 0, 0}};
    a.rowEvents[4] = app::RowEvent{0, 0, 1, mute};
    sanitize(a, registryParams);
    ok(a.row[0].ground == 0 && a.row[0].times == 1 && a.row[1].times == 16 && a.row[5].ground == 0 && a.rowLoop == 1, "slots clamp; a slot past the row is zeroed");
    ok(a.nRowEvents == 3 && a.rowEvents[0].what.kind == LandKind::MuteSet && (int)a.rowEvents[1].what.kind == 200 && a.rowEvents[1].what.v == 77 &&
       a.rowEvents[2].slot == 1 && a.rowEvents[2].what.grid == LandGrid::Step && a.rowEvents[2].pad == 0 && a.rowEvents[2].what.flags == 0,
       "changes: out-of-row and unstorable go, order comes back, a later build's kind is kept as it is");
    memcpy(&b, &a, sizeof a);
    sanitize(a, registryParams);
    ok(!memcmp(&a, &b, sizeof a), "sanitize is idempotent on the row");
    ok(load(save(a), b) && !memcmp(&a, &b, sizeof a), "and the kept kind survives a save and a load");
    app::rowSeek(cur, 0);
    got.clear();
    for (uint32_t s = 0; s < 16; ++s) play(s);
    ok(got == std::vector<int>{(int)LandKind::MuteSet * 1000 + 1}, "the kind this build lacks plays nothing");

    // the record sizes are in the file, so a later build can append fields
    f = save(a);
    const long at = findSection(f, kTagRow);
    ok(at >= 0 && f[at + 12 + 2] == 4 && f[at + 12 + 3 + 2 * 4 + 2] == 8, "the slot's and the change's record sizes are stored");

    // MuteSet lands as a state (app/Landings.h)
    makeTypical(a);
    Project& pjx = a;
    app::Transport tp;
    pjx.sounds[3].mute = 0; tp.muteFlips[3] = 5; tp.muteLanded[3] = 4;   // (a hand's flip still waiting)
    ok(app::muteSetLands(tp, mute) && app::laneMuted(pjx, tp, 3) && pjx.sounds[3].mute == 0 && app::mutePending(tp, 3), "MuteSet mutes, writes no mute in the project, and leaves a hand's waiting flip pending");
    ok(app::muteSetLands(tp, mute) && app::laneMuted(pjx, tp, 3), "again: still muted (a state, not a flip)");
    ok(!app::muteSetLands(tp, Landing{LandKind::MuteSet, LandGrid::Step, 99, 0, 1}), "a lane that is not there: dropped");
}

// The factory phrases (F04 #310, app/FactoryPhrases.h): each unpacks valid and whole, a held note and a ratchet read as written, all of
// them fit the bank, and a project that keeps one saves and loads it byte for byte.
// Knob moves in the song (app/SongMoves.h): the list, a take's turns thinned into it, what a knob is at a step, the file section AUTO.
static void testMoves() {
    using namespace app;
    makeTypical(a);
    const int lane = 2;
    int sampler = -1, engine = -1;
    for (int l = 0; l < cap::kLanes; ++l) {
        if (a.sounds[l].engine == core::unit::Sampler) sampler = l;
        else if (a.sounds[l].engine != core::kNoUnit && engine < 0) engine = l;
    }
    ok(engine >= 0, "a lane with an engine");
    for (int s = 0; s < 3; ++s) rowSlotInsert(a, s, 0);
    a.grounds[0].bars = 2;
    a.grounds[0].worlds[1].type = core::unit::Sandpile;
    sanitize(a, registryParams);
    const size_t plain = save(a).size();
    ok(findSection(save(a), kTagMoves) < 0, "no knob moves: no AUTO");

    // a knob's name and its place are each other's inverse, over every byte of the project
    int named = 0;
    bool back = true;
    for (size_t off = 0; off < sizeof(Project); ++off) {
        SongKnob k;
        if (!knobAt(a, 0, off, k)) continue;
        const KnobSpot p = knobSpot(a, k, 0);
        const size_t at = p.at ? (size_t)((uint8_t*)p.at - (uint8_t*)&a) : ~(size_t)0;
        back = back && (at == off || (p.wide == 2 && at + 1 == off));
        if (at == off) ++named;
    }
    ok(back && named > 300, "every knob a song keeps is found again by its name");
    SongKnob k;
    const auto offOf = [&](const void* p) { return (size_t)((const uint8_t*)p - (const uint8_t*)&a); };
    ok(knobAt(a, 0, offOf(&a.fx.reverb[0]), k), "REVERB SIZE is one, as it is a step's (#297)");
    ok(!knobAt(a, 0, offOf(&a.master), k) && !knobAt(a, 0, offOf(&a.key), k) && !knobAt(a, 0, offOf(&a.bpm), k) && !knobAt(a, 0, offOf(&a.sounds[1].engine), k) &&
       !knobAt(a, 0, offOf(&a.fx.reverb[kFxModel]), k) && !knobAt(a, 0, offOf(&a.sounds[1].mute), k) && !knobAt(a, 0, offOf(&a.grounds[1].rest), k),
       "not the master, the key, the tempo, an engine, a MODEL, a mute, or another Ground");
    if (sampler >= 0) ok(!knobAt(a, 0, offOf(&a.sounds[sampler].params[0]), k), "nor the sample a lane plays");

    const SongKnob pan{core::unit::Colour, MoveKind::Colour, engines::colour::PAN, (uint8_t)lane}, sand{core::unit::Sandpile, MoveKind::World, 0, 1}, energy{core::kNoUnit, MoveKind::Energy, 0, 0}, thin{core::kNoUnit, MoveKind::Thin, 0, 9};
    ok(knobSpot(a, thin, 1).at == &a.grounds[1].lanes[9].rests && knobAt(a, 1, offOf(&a.grounds[1].lanes[9].rests), k) && k == thin && !knobAt(a, 0, offOf(&a.grounds[1].lanes[9].rests), k), "THIN is a lane's, in the Ground that plays");
    ok(!knobAt(a, 0, offOf(&a.grounds[0].lanes[9].len), k), "and nothing else of the lane is");
    ok(knobSpot(a, sand, 0).at == &a.grounds[0].worlds[1].knobs[0] && !knobSpot(a, sand, 1).at, "a world's knob is there while the Ground has the world");

    // a take: a straight sweep over a bar is its two ends; a rest is held; the way back is another line
    static MoveTake take;
    take.clear();
    for (int s = 4; s <= 20; ++s) take.turned(0, (uint32_t)s, pan, 400 + (s - 4) * 20);
    for (int s = 40; s <= 44; ++s) take.turned(0, (uint32_t)s, pan, 720 - (s - 39) * 100);
    take.turned(0, 8, energy, 3);
    ok(take.write(a, a.moves, registryParams) == 0 && !take.count(), "a take goes in");
    std::vector<int> got;
    for (int i = 0; i < a.moves.n; ++i) if (a.moves.v[i].kind == MoveKind::Colour) { got.push_back(a.moves.v[i].step); got.push_back(a.moves.v[i].value); }
    ok(got == std::vector<int>({4, 400, 20, 720, 39, 720, 44, 220}), "a sweep, a rest and a sweep back are four moves");
    const auto at = [&](int slot, const SongKnob& kn, uint32_t step, bool jumps = false) { return knobNow(a.moves, slot, kn, step, jumps); };
    ok(!at(0, pan, 3).moved && at(0, pan, 4).from == 400 && at(0, pan, 10).from == 520 && at(0, pan, 10).to == 540 && at(0, pan, 30).from == 720 && at(0, pan, 30).to == 720 && at(0, pan, 60).from == 220,
       "before it nothing, then the line, the rest, and the last value stays");
    ok(!at(0, energy, 7, true).moved && at(0, energy, 9, true).from == 3, "a choice jumps");
    int16_t v = 0;
    ok(!at(1, pan, 5).moved && knobBefore(a.moves, 1, pan, v) && v == 220 && !knobBefore(a.moves, 0, pan, v), "the next slot starts with what the one before left");

    // a random walk plays back within half a stop of what the hand did
    {
        std::vector<int> want;
        int x = 500; uint32_t rnd = 7;
        for (int s = 0; s < 32; ++s) { rnd = rnd * 1103515245u + 12345u; x = std::min(1000, std::max(0, x + (int)(rnd >> 16) % 121 - 60)); want.push_back(x); take.turned(2, (uint32_t)s, pan, x); }
        take.write(a, a.moves, registryParams);
        int worst = 0;
        for (int s = 0; s < 32; ++s) worst = std::max(worst, abs(at(2, pan, (uint32_t)s).from - want[(size_t)s]));
        ok(worst <= 8, "a thinned take is within half a stop of the hand");
    }
    // the hand over the song's own: up to the turn it is the song's, from there to the slot's end the hand's
    take.turned(0, 12, pan, 100);
    take.write(a, a.moves, registryParams);
    ok(at(0, pan, 10).from == 520 && at(0, pan, 11).from == 540 && at(0, pan, 12).from == 100 && at(0, pan, 60).from == 100, "a second take takes the knob from its first turn on");
    ok(at(0, energy, 9, true).from == 3 && at(2, pan, 0).moved, "and leaves the other knobs and slots");

    // slots come and go with their moves
    const int all = a.moves.n;
    memcpy(&b, &a, sizeof a);
    rowSlotInsert(a, 1, 0);
    ok(at(3, pan, 0).moved && !at(2, pan, 0).moved && a.moves.n == all, "a slot goes in: the later ones' moves go with them");
    rowSlotRemove(a, 1);
    ok(!memcmp(&a, &b, sizeof a), "and out again, byte for byte");
    rowSlotClear(a, 0);
    ok(movesFrom(a.moves, 1) == 0 && a.moves.n > 0 && a.moves.n < all, "a slot cleared of its changes loses its moves");
    memcpy(&a, &b, sizeof a);

    // the file
    sanitize(a, registryParams);
    ok(!memcmp(&a, &b, sizeof a), "a valid list comes out of sanitize byte for byte");
    std::vector<uint8_t> f = save(a);
    ok(findSection(f, kTagMoves) >= 0 && f.size() - plain == 12 + 4 + (size_t)all * 10, "AUTO: 12 B of frame, 10 B a move");
    ok(load(f, b) && !memcmp(&a, &b, sizeof a) && save(b) == f, "the moves round-trip byte for byte");
    // a move that jumps (TEMP let go in a take): the knob rests before it, and each move has a byte more in the file
    {
        const std::unique_ptr<Project> j(new Project(a)), back(new Project(a));
        take.turned(1, 2, pan, 900);
        take.turned(1, 9, pan, 500, 0, true);
        take.write(*j, j->moves, registryParams);
        const auto on = [&](uint32_t step) { return knobNow(j->moves, 1, pan, step, false); };
        ok(on(8).from == 900 && on(8).to == 500 && on(8).leaps && on(9).from == 500 && on(9).leapt && !on(7).leaps && on(7).to == 900, "a jump: at rest to the line, and there on it");
        const std::vector<uint8_t> g = save(*j);
        ok(load(g, *back) && !memcmp(j.get(), back.get(), sizeof(Project)) && g.size() - f.size() == (size_t)(j->moves.n * 11 - all * 10), "and it round-trips, 11 B a move");
    }
    // damage: out of order, twice on a step, in no slot, past the range; what this build lacks is kept
    a.moves.v[a.moves.n++] = moveOf(0, 2, SongKnob{4000, (MoveKind)77, 9, 9}, 12345);
    a.moves.v[a.moves.n++] = moveOf(0, 1, pan, 30000);
    a.moves.v[a.moves.n++] = moveOf(0, 1, pan, 5);
    a.moves.v[a.moves.n++] = moveOf(9, 1, pan, 5);
    sanitize(a, registryParams);
    ok(a.moves.n == all + 2 && at(0, pan, 1).from == 1000, "one move a step, inside the knob's range, none without a slot");
    bool order = true, kept = false;
    for (int i = 1; i < a.moves.n; ++i) order = order && moveKey(a.moves.v[i - 1]) < moveKey(a.moves.v[i]);
    for (int i = 0; i < a.moves.n; ++i) kept = kept || (a.moves.v[i].unit == 4000 && a.moves.v[i].value == 12345);
    ok(order && kept, "in order, and a later build's knob is kept as it is");
    ok(!knobSpot(a, SongKnob{4000, (MoveKind)77, 9, 9}, 0).at && !knobSpot(a, SongKnob{4000, MoveKind::Sound, 0, 0}, 0).at, "and it moves nothing here");
    // full
    for (int s = 0; moveSet(a.moves, moveOf(1, (uint32_t)s, energy, s % 3)); ++s) {}
    take.turned(2, 3, sand, 9);
    ok(a.moves.n == cap::kSongMoves && take.write(a, a.moves, registryParams) == 1 && a.moves.n == cap::kSongMoves, "a full list keeps what it has and says how many it lost");
}

static void testFactoryPhrases() {
    const int n = app::factoryPhraseCount();
    ok(n > 0 && n < cap::kPhraseBank, "the factory phrases, and room for the card's");
    static app::Phrase all[cap::kPhraseBank];
    bool valid = true, ids = true, hits = true;
    for (int i = 0; i < n; ++i) {
        app::Phrase& ph = all[i];
        valid &= app::factoryPhrase(i, ph);
        app::Phrase again = ph;
        sanitize(again);
        valid &= memcmp(&again, &ph, sizeof ph) == 0 && app::isPhraseKind(ph.kind) && ph.name[0];
        ids &= ph.id >= 1 && ph.id <= app::kFactoryPhraseIdMax;
        for (int j = 0; j < i; ++j) ids &= all[j].id != ph.id;
        int on = 0;
        for (int s = 0; s < ph.len; ++s) on += stepOn(ph.steps[s]);
        hits &= on > 0;
    }
    ok(valid && !app::factoryPhrase(n, all[n]) && !app::factoryPhrase(-1, all[n]), "each unpacks to a sanitized phrase of a phrase KIND; none past the end");
    ok(ids, "ids unique, in the factory's range");
    ok(hits, "each plays at least one hit");
    auto byName = [&](const char* name) -> const app::Phrase* {
        for (int i = 0; i < n; ++i)
            if (!strcmp(all[i].name, name)) return &all[i];
        return nullptr;
    };
    const app::Phrase* held = byName("LONG NOTE");
    ok(held && held->len == 32 && stepOn(held->steps[0]) && held->steps[0].gate == 120 && !stepOn(held->steps[1]),
       "_ holds a note: three more steps, a gate of 120");
    const app::Phrase* roll = byName("BURST ROLL");
    ok(roll && app::ratchet(roll->steps[8]) == 4 && app::ratchet(roll->steps[0]) == 1, "a digit is a ratchet of that many");
    const app::Phrase* late = byName("LATE SNARE");
    ok(late && late->steps[4].micro == 6 && late->steps[4].vel == 124 && late->steps[7].vel == 56, "micro per hit; X and o velocities");
    const app::Phrase* box = byName("WINDUP BOX");
    ok(box && box->kind == (uint8_t)app::Role::Lead && app::phraseNotch(box->steps[0]) == 7 && box->steps[0].gate == 12, "a lead carries its degrees and gate");
    const app::Phrase* turn = byName("PARADE");
    ok(turn && turn->len == 32 && turn->steps[31].cond == app::condAofB(4, 4) && turn->steps[29].cond == app::condAofB(2, 2) && !turn->steps[28].cond,
       "y plays every second time round, z every fourth, x always");

    static app::Phrase store[cap::kPhraseBank];
    app::PhraseBank bank;
    bank.init(store, cap::kPhraseBank);
    ok(app::addFactoryPhrases(bank) == n && app::addFactoryPhrases(bank) == 0, "all fit the bank, once");

    makeProject(a, registryParams);
    ok(keepPhrase(a, *box) == 0 && keepPhrase(a, *held) == 1, "kept into the project");
    setSource(a.grounds[0].lanes[3], SRC_PHRASE);
    a.grounds[0].lanes[3].phrase = box->id;
    sanitize(a, registryParams);
    std::vector<uint8_t> f = save(a);
    ok(load(f, b) && memcmp(&a.phrases, &b.phrases, sizeof a.phrases) == 0 && save(b) == f, "a kept factory phrase saves and loads byte for byte");

    // the card files (content/made/phrases, tools/phrases.py card): every phrase the firmware does not compile in, each as the table says
    int onCard = 0;
    bool same = true;
    for (int k = 1;; ++k) {
        char path[512];
        snprintf(path, sizeof path, "%s/FACTORY%d.PHR", DBOY_PHRASE_CARD, k);
        FILE* in = fopen(path, "rb");
        if (!in) break;
        std::vector<uint8_t> bytes;
        int ch;
        while ((ch = fgetc(in)) != EOF) bytes.push_back((uint8_t)ch);
        fclose(in);
        same &= load(bytes, b);
        for (const app::Phrase& ph : b.phrases) {
            if (!ph.id) continue;
            ++onCard;
            bool found = false;
            for (int i = 0; i < n; ++i) found |= all[i].id == ph.id && !memcmp(&all[i], &ph, sizeof ph);
            same &= found;
        }
    }
    ok(onCard > 0 && onCard < n && same, "the card files load, each phrase byte for byte the table's");
}

// A kit file (app/Kit.h, C07 #335): the KIT, FX and a name, no Ground; any project file reads as a kit; applying one swaps the sounds and
// effects and keeps the Grounds, the lanes' MIDI and mutes, and every lock but a changed engine's.
static Kit ka, kb;
static void testKits() {
    static_assert(sizeof(Kit) == 3842, "a kit moved: the bank is cap::kKitBank of them in SDRAM (core/Capacity.h says the size)");
    makeTypical(a);
    a.sounds[4].colour[engines::colour::PAN] = -300;
    a.fx.reverb[0] = 99;
    a.mixMovers[1] = app::moverOn(app::MSRC_LANE + 1, app::MIX_INTO, 350);
    sanitize(a, registryParams);
    kitOf(a, "PORCH LIGHT", ka);
    ok(ka.group == 0, "a kit from a song is in no group: the player's own");
    ka.group = 3;
    const std::vector<uint8_t> kf = save(ka);
    ok(!kf.empty(), "a kit writes");
    ok(findSection(kf, kTagGround) < 0 && findSection(kf, kTagKit) > 0 && findSection(kf, kTagFx) > 0, "a kit file has KIT and FX, no Ground");
    ok(kf.size() < 3 * 1024, "a kit file is under 3 KB");
    printf("  kit file: %zu bytes (in memory %zu)\n", kf.size(), sizeof(Kit));
    MemSource src(kf);
    memset(&kb, 0, sizeof kb);
    ok(readKit(src, c, kb, registryParams) && !memcmp(&ka, &kb, sizeof ka), "a kit loads back byte for byte");
    ok(save(kb) == kf, "kit: save-load-save is byte-identical");
    ok(kb.group == 3 && kf[kFileHeaderBytes - 1] == 3, "its group is the header's last byte");   // count-ok: the group given above
    std::vector<uint8_t> later = kf;
    later[kFileHeaderBytes - 1] = 250;
    MemSource ls(later);
    ok(readKit(ls, c, kb, registryParams) && kb.group == 0, "a group this build does not know is none: the kit still loads");
    const std::vector<uint8_t> pf = save(a);
    MemSource ps(pf);
    memset(&kb, 0, sizeof kb);
    ok(readKit(ps, c, kb, registryParams) && !memcmp(kb.sounds, a.sounds, sizeof kb.sounds) && !memcmp(&kb.fx, &a.fx, sizeof kb.fx) &&
           !strcmp(kb.name, "TYPICAL") && kb.group == 0, "a project file reads as a kit: its sounds, effects and name");
    std::vector<uint8_t> bad = kf;
    bad[bad.size() / 2] ^= 0x40;
    MemSource bs(bad);
    const Kit before = kb;
    ok(!readKit(bs, c, kb, registryParams) && !memcmp(&before, &kb, sizeof kb), "a damaged kit file is refused and the kit is untouched");

    // applying: lane 0 changes engine (its engine locks go, its COLOUR lock stays), lane 1 keeps its engine (its engine lock stays)
    makeTypical(b);
    sanitize(b, registryParams);
    b.sounds[0].midiCh = 5;
    b.sounds[0].mute = 1;
    for (int gi = 0; gi < 2; ++gi) {
        setLock(b.grounds[gi], stepPos(0, 1), 2, 40);
        setLock(b.grounds[gi], stepPos(0, 1), (uint8_t)(kLockColour + engines::colour::PAN), 100);
        setLock(b.grounds[gi], stepPos(1, 2), 2, 41);
    }
    const Ground g0 = b.grounds[0];
    ka.sounds[0].engine = b.sounds[0].engine == core::unit::Metal ? core::unit::Drum : core::unit::Metal;
    ka.sounds[0].midiCh = 9;
    ka.sounds[0].mute = 0;
    ka.sounds[1].engine = b.sounds[1].engine;
    applyKit(b, ka);
    ok(b.sounds[0].engine == ka.sounds[0].engine && b.sounds[0].midiCh == 5 && b.sounds[0].mute == 1, "a lane takes the kit's sound and keeps its MIDI and mute");
    ok(!memcmp(b.sounds[4].colour, ka.sounds[4].colour, sizeof ka.sounds[4].colour) && !memcmp(&b.fx, &ka.fx, sizeof b.fx), "COLOUR and the effects come with the kit");
    ok(b.mixMovers[1].target == app::MIX_INTO && b.mixMovers[1].depth == 350, "and what moves the mix");
    ka.mixMovers[1] = {};
    applyKit(b, ka);
    ok(b.mixMovers[1].source == app::MSRC_OFF, "one without movers leaves none of the last kit's");
    bool locks = true;
    for (int gi = 0; gi < 2; ++gi) {
        locks = locks && lockValue(b.grounds[gi], stepPos(0, 1), 2, -1) == -1;
        locks = locks && lockValue(b.grounds[gi], stepPos(0, 1), (uint8_t)(kLockColour + engines::colour::PAN), -1) == 100;
        locks = locks && lockValue(b.grounds[gi], stepPos(1, 2), 2, -1) == 41;
    }
    ok(locks, "a changed engine's locks go in every Ground; COLOUR's and an unchanged engine's stay");
    ok(!memcmp(b.grounds[0].steps, g0.steps, sizeof g0.steps) && b.grounds[0].bars == g0.bars, "the Grounds' steps stay");
}

static void testRegistryFits() {
    // X01 left this to X02: a sound holds every registered engine's parameters and COLOUR's
    for (int i = 0; i < engines::count(); ++i) ok(engines::at(i)->nParams <= cap::kSoundParams, "an engine's parameters fit a sound");
    ok(engines::colour::kParams <= cap::kColourParams, "COLOUR's parameters fit a sound");
}

// The project's own cards (app/Mint.h, section DECK): a project with none writes no section; a card minted from what TEMP holds comes back
// from a save and a load equal, with the hand that holds it; a load drops a move this build cannot make and a hand's id for a card that is gone.
static void testDeck() {
    using app::CardDo; using app::CardTarget; using app::MintedCard; using app::kMintBase;
    makeTypical(a);
    ok(findSection(save(a), kTagDeck) < 0, "a project with no card of its own writes no DECK");
    const size_t plain = save(a).size();
    app::TempLog log{};
    auto hold = [&](void* at, int wide, int to) {
        app::TempEdit& e = log.e[log.n];
        e = app::TempEdit{(uint32_t)((uint8_t*)at - (uint8_t*)&a), 0, (uint8_t)wide, 0};
        e.home = (int16_t)app::tempGet(a, e);
        app::tempPut(a, e, to);
        log.n = (uint8_t)(log.n + 1);
    };
    Ground& g = a.grounds[0];
    for (int l = 0; l < cap::kLanes; ++l) g.lanes[l].root = (uint8_t)(40 + l);   // lane 0 the lowest, lane 9 the highest
    g.worlds[0].type = core::unit::Fireflies;
    log.held = 1;
    hold(&a.sounds[0].colour[engines::colour::FILTER], 2, a.sounds[0].colour[engines::colour::FILTER] - 300);
    hold(&a.sounds[0].params[0], 2, a.sounds[0].params[0] + 5);   // an engine's own knob: no card makes it
    hold(&a.sounds[4].colour[engines::colour::DRIVE], 2, a.sounds[4].colour[engines::colour::DRIVE] + 120);
    hold(&g.lanes[9].root, 1, g.lanes[9].root + 7);
    hold(&g.worlds[0].knobs[1], 1, g.worlds[0].knobs[1] + 20);
    hold(&g.worlds[0].mischief, 1, g.worlds[0].mischief + 9);
    hold(&g.rest, 1, g.rest + 1);
    hold(&a.grounds[1].rest, 1, a.grounds[1].rest + 1);   // another Ground's: not this card's
    const app::CardCtx ctx{0, 0, nullptr};
    uint16_t id = 0;
    ok(app::mintCard(a, log, ctx, id) == app::Minted::Made && id == kMintBase + 1 && a.mints == 1, "TEMP's hold mints card 1");
    const MintedCard& m = a.minted[0];
    ok(m.id == id && m.nFx == 6 && m.slot == (uint8_t)app::CardSlot::What && !strcmp(m.name, "LOWEST 01"), "six moves, a What card, named by its first move and its number");
    ok(m.fx[0].what == (uint8_t)CardDo::Offset && m.fx[0].target == (uint8_t)CardTarget::Lowest && m.fx[0].index == engines::colour::FILTER && m.fx[0].by == -300,
       "the lowest lane's FILTER, by how far TEMP had it from home");
    ok(m.fx[1].target == (uint8_t)CardTarget::Lane && m.fx[1].arg == 4 && m.fx[1].by == 120, "a lane with no role is named itself");
    ok(m.fx[2].what == (uint8_t)CardDo::Pitch && m.fx[2].target == (uint8_t)CardTarget::Highest && m.fx[2].by == 7, "the highest lane's root");
    ok(m.fx[3].what == (uint8_t)CardDo::WorldKnob && m.fx[3].target == (uint8_t)CardTarget::WorldA && m.fx[3].index == 1 && m.fx[3].by == 20 &&
       m.fx[4].index == app::kKnobMischief && m.fx[4].by == 9, "world A's knob and its MISCHIEF");
    ok(m.fx[5].what == (uint8_t)CardDo::Rest && m.fx[5].by == 1, "the resting Energy");
    app::CardDef own;
    const app::CardDef* d = app::cardOf(a, id, own);
    ok(d && d->id == id && d->nFx == 6 && d->fx(0).by == -300 && d->fx(1).target == CardTarget::Lane && !strcmp(d->name, "LOWEST 01") && !app::deckCard(id),
       "the project knows its card; the deck does not");
    app::tempHome(a, log);
    log = app::TempLog{};
    uint16_t none = 7;
    ok(app::mintCard(a, log, ctx, none) == app::Minted::Nothing && none == 7 && a.mints == 1 && !a.minted[1].id, "TEMP holds nothing: nothing is minted");
    a.hand[3] = id;
    memcpy(&b, &a, sizeof a);
    sanitize(a, registryParams);
    ok(!memcmp(&a, &b, sizeof a), "a minted card comes out of sanitize byte for byte");
    std::vector<uint8_t> f = save(a);
    ok(findSection(f, kTagDeck) >= 0 && f.size() - plain == 12 + 3 + 2 + 4 + 1 + 12 + 2 + 6 * 8, "DECK: 12 B of frame, 3 B of counts, 21 B a card and 8 B a move");
    ok(app::rowSlotInsert(a, 0, 0) && app::rowEventAdd(a, 0, 4, core::Landing{core::LandKind::CardLand, core::LandGrid::Step, 0, 0, id}), "the song row plays it at a step");
    f = save(a);
    memset(&b, 0x5a, sizeof b);
    ok(load(f, b) && !memcmp(&a, &b, sizeof a) && save(b) == f, "mint, save, load: the same card, byte for byte");
    ok(b.rowEvents[0].what.v == id && app::cardOf(b, b.rowEvents[0].what.v, own) && own.nFx == 6, "and the row's change still names it");

    // a later build's move, a move past a table, a card twice, a hand holding a card that is gone
    memcpy(&b, &a, sizeof a);
    b.minted[0].fx[1].what = 200;
    b.minted[0].fx[3].index = 99;
    b.minted[1] = b.minted[0];
    b.minted[2] = b.minted[0]; b.minted[2].id = (uint16_t)(kMintBase + 9); b.minted[2].nFx = 1; b.minted[2].fx[0].target = 77;
    b.hand[4] = (uint16_t)(kMintBase + 9); b.hand[5] = (uint16_t)(kMintBase + 300); b.hand[6] = 999;
    sanitize(b, registryParams);
    ok(b.minted[0].nFx == 4 && b.minted[0].fx[1].what == (uint8_t)CardDo::Pitch && b.minted[0].fx[2].index == app::kKnobMischief && !b.minted[0].fx[4].by,
       "a move this build cannot make is dropped, the rest close up");
    ok(!b.minted[1].id && !b.minted[2].id && b.hand[3] == id && !b.hand[4] && !b.hand[5] && b.hand[6] == 999,
       "an id is one card; a card left with no move is gone, and the hand lets go of it (a deck id this build lacks stays)");
    // a dropped card in front of a good one: the good one moves up, as the file (which keeps no gaps) loads it back
    memcpy(&b, &a, sizeof a);
    b.minted[1] = b.minted[0]; b.minted[1].id = (uint16_t)(kMintBase + 2);
    b.minted[0].slot = 0xff;
    sanitize(b, registryParams);
    ok(b.minted[0].id == kMintBase + 2 && b.minted[0].nFx == 6 && !b.minted[1].id && !b.hand[3], "a dropped card leaves no gap, and its neighbour moves up");
    f = save(b);
    ok(load(f, c) && !memcmp(&b, &c, sizeof b), "so what is left round-trips");
    // more than six held: the six that travelled furthest across their range, in TEMP's order
    log = app::TempLog{};
    log.held = 1;
    for (int l = 0; l < 8; ++l) hold(&a.sounds[l].colour[engines::colour::DRIVE], 2, a.sounds[l].colour[engines::colour::DRIVE] + (l == 2 || l == 5 ? 10 : 100 + l));
    app::MintFx six[cap::kMintFx];
    ok(app::mintMoves(a, log, ctx, six) == 6 && six[0].by == 100 && six[1].by == 101 && six[2].by == 103 && six[3].by == 104 && six[4].by == 106 && six[5].by == 107,
       "eight held: the two smallest are left out");
    app::tempHome(a, log);
    log = app::TempLog{};
    for (int i = 1; i < cap::kMintedCards; ++i) { a.minted[i] = a.minted[0]; a.minted[i].id = (uint16_t)(kMintBase + 1 + i); }
    a.mints = cap::kMintedCards;
    log.held = 1;
    hold(&g.rest, 1, g.rest + 1);
    ok(app::mintCard(a, log, ctx, none) == app::Minted::Full && a.mints == cap::kMintedCards, "a full deck refuses, and uses no number");
    f = save(a);
    ok(load(f, b) && !memcmp(&a, &b, sizeof a), "a full deck round-trips");
}

// Room a song does not have: no file, and nothing written past it
static void testNoRoom() {
    ok(app::crc32("123456789", 9) == 0xCBF43926u, "the CRC is CRC-32");   // (CRC-32's own check value)
    app::finishedSong(a);
    const std::vector<uint8_t> f = save(a);
    printf("  finished song: %zu bytes\n", f.size());
    std::vector<uint8_t> m(f.size());
    for (size_t room : {(size_t)0, (size_t)1, (size_t)kFileHeaderBytes, (size_t)kFileHeaderBytes + 1, f.size() / 2, f.size() - 1}) {
        constexpr uint8_t kPast = 0xA5;
        std::fill(m.begin(), m.end(), kPast);
        ok(encodeProject(a, m.data(), (uint32_t)room, registryParams) == 0, "no room: no file");
        ok(std::all_of(m.begin() + (long)room, m.end(), [](uint8_t x) { return x == kPast; }), "nothing written past the room");
    }
}

// Every byte a hand can set comes back from the card. The first element of each array stands for the rest; each byte is changed to a value
// sanitize lets stand, saved and loaded. A field added to a struct and left out of the file fails here by its place: everything else compiles and
// passes without it, and the player's setting is gone at the next power-on.
struct Span { const char* what; size_t at, bytes; std::vector<uint8_t> holes = {}; };
// Which bytes of T the compiler put in to line fields up: 0. Asked of one record at a time: GCC 13 answers wrongly for a struct holding arrays of
// structs, as a Ground does. (A compiler without the builtin takes them for fields: name such a byte `pad` and add it to neverStored.)
template <class T> static std::vector<uint8_t> holes() {
    std::vector<uint8_t> out(sizeof(T), 0xFF);
#if defined(__has_builtin)
#if __has_builtin(__builtin_clear_padding)
    T t;
    memset((void*)&t, 0xFF, sizeof t);
    __builtin_clear_padding(&t);
    memcpy(out.data(), (const void*)&t, sizeof t);
#endif
#endif
    return out;
}
static bool neverStored(size_t at) {   // what lives only while the box is on, and padding
    const size_t world = offsetof(Project, grounds) + offsetof(Ground, worlds);
    const size_t amps = offsetof(Project, fx) + offsetof(app::FxSettings, amp);   // (an amp that is on is saved as an effect of its lane: app/OldAmp.h)
    if (at >= amps && at < amps + sizeof(a.fx.amp) && (at - amps) % sizeof(a.fx.amp[0]) < sizeof(int16_t)) return true;
    return (at >= offsetof(Project, idle) && at < offsetof(Project, ampHeld) + sizeof(a.ampHeld)) || (at >= world + offsetof(WorldSetup, pad) && at < world + offsetof(WorldSetup, seed));
}
static void testEveryByteIsSaved() {
#define IN_PROJECT(m) offsetof(Project, m)
#define IN_GROUND(m) (offsetof(Project, grounds) + offsetof(Ground, m))
    static const Span kSpans[] = {
        {"Project", 0, IN_PROJECT(sounds)}, {"Sound", IN_PROJECT(sounds), sizeof(Sound)}, {"FxSettings", IN_PROJECT(fx), sizeof(a.fx)},
        {"LaneHead", IN_GROUND(lanes), sizeof(LaneHead), holes<LaneHead>()}, {"WorldSetup", IN_GROUND(worlds), sizeof(WorldSetup), holes<WorldSetup>()}, {"Progression", IN_GROUND(prog), sizeof(Progression), holes<Progression>()},
        {"StepCore", IN_GROUND(steps), sizeof(StepCore), holes<StepCore>()}, {"Ground, bars to seed", IN_GROUND(bars), IN_GROUND(seed) + sizeof(uint32_t) - IN_GROUND(bars)},
        {"Ground.fxOff", IN_GROUND(fxOff), 1}, {"RowSlot", IN_PROJECT(row), sizeof(RowSlot), holes<RowSlot>()}, {"RowEvent", IN_PROJECT(rowEvents), sizeof(RowEvent), holes<RowEvent>()},
        {"Project, nRowEvents to kit", IN_PROJECT(nRowEvents), IN_PROJECT(kit) + 1 - IN_PROJECT(nRowEvents)}, {"Project, mints", IN_PROJECT(mints), IN_PROJECT(minted) - IN_PROJECT(mints)},
    };
#undef IN_PROJECT
#undef IN_GROUND
    app::finishedSong(a);
    memset(a.name, 'A', sizeof(a.name) - 1);   // (a letter past the name's end is not part of it)
    a.rowLen = 2;
    a.row[0].times = a.row[1].times = 2;
    a.rowEvents[0] = RowEvent{};
    a.rowEvents[0].what.kind = core::LandKind::MuteSet;
    a.nRowEvents = 1;
    sanitize(a, registryParams);
    static Project was;
    was = a;
    for (const Span& s : kSpans) {
        int kept = 0;
        for (size_t i = 0; i < s.bytes; ++i) {
            const size_t at = s.at + i;
            if (neverStored(at) || (!s.holes.empty() && !s.holes[i])) continue;
            for (int by : {1, 2, 0xFF}) {
                memcpy((void*)&a, (const void*)&was, sizeof a);
                uint8_t& byte = ((uint8_t*)&a)[at];
                const uint8_t set = byte = (uint8_t)(byte + by);
                sanitize(a, registryParams);
                if (byte != set) continue;   // not a value this byte may hold
                const bool back = load(save(a), b) && ((const uint8_t*)&b)[at] == set;
                kept += back;
                if (!back) printf("  %s, byte %zu: set to %d, loads as %d. Write its field at the end of its record in ProjectFile.cpp and read it last\n", s.what, i, set, ((const uint8_t*)&b)[at]);
                ok(back, "a setting is lost when the project is saved");
                break;
            }
        }
        printf("  %s: %d of %zu bytes set, saved and loaded\n", s.what, kept, s.bytes);
        ok(kept > 0, "something in every struct could be set");
    }
}

// The four movers of a sound (app/Mover.h): every field comes back, one a later build wrote is kept as it is, and what is out of range is clamped.
static void testMovers() {
    makeTypical(a);
    app::Mover* m = a.sounds[4].movers;
    m[0] = {app::moverWave(audio::Wave::Wander), app::MTGT_PITCH, (uint8_t)audio::WaveStart::Once, app::MFOL_PER_BAR, -321, -555, -750, 999, 2345};
    m[1] = {200, 201, 9, 9, 500, 48, 0, 0, 0};   // count-ok: ids no build has yet
    m[3] = app::moverOn(app::MSRC_VALUE, app::MTGT_PAN, -1000);
    sanitize(a, registryParams);
    ok(m[1].source == 200 && m[1].target == 201 && m[1].start == 9 && m[1].follow == 9, "a mover of a later build is kept");   // count-ok: the same ids
    ok(load(save(a), b) && !memcmp(&a, &b, sizeof a), "four movers come back as they were, in their places");
    m[0].depth = 1001; m[0].rate = -4001; m[0].skew = 1001; m[0].phase = 1000; m[0].fade = 10001;   // count-ok: one past each end
    sanitize(a, registryParams);
    ok(m[0].depth == 1000 && m[0].rate == -4000 && m[0].skew == 1000 && m[0].phase == 0 && m[0].fade == 10000, "what no knob can set is brought to the end it passed");   // count-ok: the ends
}

// The number of the preset a lane plays, in a song and in a kit: whole, up to the end of the factory's second range (app/PresetFile.h presetOwner).
static void testPresetNumbers() {
    makeTypical(a);
    const int kNumbers[] = {-1, 10, 899, 900, 1000, 32000, 32001, 32767};
    int l = 0;
    for (const int n : kNumbers) a.sounds[l++].preset = (int16_t)n;
    sanitize(a, registryParams);
    ok(load(save(a), b), "a song with every kind of preset number loads");
    kitOf(a, "NUMBERS", ka);
    const std::vector<uint8_t> kf = save(ka);
    MemSource src(kf);
    ok(readKit(src, c, kb, registryParams), "and so does a kit");
    bool song = true, kit = true;
    l = 0;
    for (const int n : kNumbers) { song = song && b.sounds[l].preset == n; kit = kit && kb.sounds[l++].preset == n; }
    ok(song, "the song keeps each number");
    ok(kit, "and so does the kit");
    a.sounds[0].preset = (int16_t)32768;   // count-ok: a number past them, as an int16 holds it
    sanitize(a, registryParams);
    ok(a.sounds[0].preset == -1, "one kept for a later range is no preset");
}

// A lane's own effects (fx/lane/Slots.h): values, places, an effect of a later build, and the most a song may run.
static void testLaneFx() {
    makeTypical(a);
    const size_t plain = save(a).size();
    fx::lane::Settings& s = a.sounds[4].slots;
    s.rec[0] = {core::unit::LaneDelay, {800, 1, 9, 300, 200, 100, 50, 25}};
    s.rec[2] = {250, {-7, 9000, 3}};   // count-ok: an id no build has yet
    s.swap(0, 2);
    sanitize(a, registryParams);
    ok(s.rec[2].effect == 250 && s.rec[2].v[1] == 9000 && s.places()[0] == 2 && s.places()[2] == 0, "an effect of a later build is kept, in its place");   // count-ok: the same id
    const std::vector<uint8_t> f = save(a);
    ok(load(f, b) && !memcmp(&a, &b, sizeof a), "a lane's effects come back as they were, in their order");
    ok(f.size() == plain + 2 + cap::kLaneFx * sizeof(fx::lane::Record), "and a lane without any takes one byte of the file");
    s.rec[0].v[0] = 2000; s.rec[0].v[1] = -5; s.order = 77; s.spare[0] = 9;   // count-ok: past each end
    sanitize(a, registryParams);
    ok(s.rec[0].v[0] == 1000 && s.rec[0].v[1] == 0 && s.order == 0 && s.spare[0] == 0, "what no knob can set is brought to the end it passed");

    // steps' locks on them: they name the effect in its record
    for (int k : {0, 2}) ok(setLock(a.grounds[0], stepPos(4, 3), app::slotLockKey(k, 3), 700), "a lock goes in");
    a.sounds[4].slots.rec[0] = {core::unit::LaneRoom, {500}};
    a.sounds[4].slots.rec[2] = {};
    sanitize(a, registryParams);
    ok(load(save(a), b) && lockValue(b.grounds[0], stepPos(4, 3), app::slotLockKey(0, 3), -1) == 700 && lockValue(b.grounds[0], stepPos(4, 3), app::slotLockKey(2, 3), -1) == -1,
       "a lock on an effect comes back, one on an empty record does not");
    b.grounds[1].laneFxOff = b.grounds[3].laneFxOff = app::laneFxBit(4, 0) | app::laneFxBit(4, 1);
    static Kit other;
    kitOf(a, "OTHER", other);
    other.sounds[4].slots.rec[0].effect = core::unit::LaneChorus;
    const int locks = b.grounds[0].nLocks;
    applyKit(b, other);
    ok(b.grounds[0].nLocks == locks - 1 && lockValue(b.grounds[0], stepPos(4, 3), app::slotLockKey(0, 3), -1) == -1, "a kit that brings another effect takes the old one's lock with it, and no other");
    ok(b.grounds[1].laneFxOff == app::laneFxBit(4, 1) && b.grounds[3].laneFxOff == app::laneFxBit(4, 1), "and its off marks, in every Ground");

    a.grounds[1].laneFxOff = app::laneFxBit(4, 0) | app::laneFxBit(4, 1);
    app::putLaneEffect(a, 4, 0, {core::unit::LaneRoom, {900}});
    ok(lockValue(a.grounds[0], stepPos(4, 3), app::slotLockKey(0, 3), -1) == 700 && a.grounds[1].laneFxOff == (app::laneFxBit(4, 0) | app::laneFxBit(4, 1)), "a preset of the same effect leaves its locks and marks");
    app::putLaneEffect(a, 4, 0, {core::unit::LaneCrush, {900}});
    ok(lockValue(a.grounds[0], stepPos(4, 3), app::slotLockKey(0, 3), -1) == -1 && a.grounds[1].laneFxOff == app::laneFxBit(4, 1), "another effect starts without the old one's");

    for (Sound& so : a.sounds) for (fx::lane::Record& r : so.slots.rec) r = {core::unit::LaneCrush, {500}};
    sanitize(a, registryParams);
    int held = 0;
    bool first = true;
    for (const Sound& so : a.sounds) for (const fx::lane::Record& r : so.slots.rec) {
        first = first && (r.effect != core::kNoUnit) == (held < cap::kLaneFxRunning && &r <= &a.sounds[(cap::kLaneFxRunning - 1) / cap::kLaneFx].slots.rec[(cap::kLaneFxRunning - 1) % cap::kLaneFx]);
        held += r.effect != core::kNoUnit;
    }
    ok(held == cap::kLaneFxRunning && first, "a song holds as many effects as it has lines for, the first lanes' first");

    static Kit k;
    kitOf(a, "OWN", k);
    makeTypical(b);
    applyKit(b, k);
    ok(!memcmp(&b.sounds[1].slots, &a.sounds[1].slots, sizeof(fx::lane::Settings)), "a kit brings its lanes' effects");
}

// every_field.nmpj was saved by main 113d3e47 (2026-12-26) with each field below at a value of its own. It loads as this function builds it today, so a
// field written anywhere but the end of its record fails here: a build with it would read the songs people have one field out. New fields load as a new
// project's and need nothing here. Never save the file again from a later build: it is what that day's build wrote.
static void makeEveryField(Project& pj) {
    makeTypical(pj);
    pj.key = 5; pj.scale = 3; pj.master = 91; pj.tempRelease = 1; pj.tempLand = 2; pj.kit = 7;
    Sound& s = pj.sounds[0];
    s.voices = 3; s.priority = 2; s.mute = 1; s.midiCh = 11; s.midiNote = 47; s.trim = -225; s.role = (uint8_t)app::Role::Lead;
    s.movers[1] = app::moverOn(app::moverWorld(1, 2), 1, 613, app::MFOL_PER_HIT);
    Ground& g = pj.grounds[0];
    g.bars = 3; g.swing = 17; g.bpm = 143; g.rampBars = 2; g.rest = 1; g.seed = 0x12345678u; g.fxOff = 5;
    LaneHead& h = g.lanes[2];
    h.over = 1; h.world = 1; h.follow = 4; h.channel = 2; h.combine = COMB_WORLD; h.energy = ER_BOTH; h.len = 13; h.euK = 7; h.euR = 6; h.root = 53; h.gate = 41;
    h.arp = {2, 3, 4, 77};
    h.pitch = 1; h.base = -9; h.range = 8; h.stray = 33; h.rotate = 21; h.rates = 1; h.lean = -4; h.accent = 62;
    h.phrase = 0x1234;
    WorldSetup& w = g.worlds[1];
    w.type = core::unit::Fireflies; w.mischief = 71; w.quantize = 64; w.cycle = 2; w.hear = 6; w.grid = QG_32; w.seed = 0x9abcdef0u;
    for (int i = 0; i < cap::kWorldKnobs; ++i) w.knobs[i] = (uint8_t)(101 + i);
    Progression& p = g.prog;
    p.length = 3; p.rate = 2; p.wander = 45; p.advance = ADV_WORLD; p.world = 1; p.channel = 3; p.turnaround = 1; p.stack = app::STACK_FLAT_NINTH; p.spread = 1;
   
    p.slots[1] = {4, kSlotBorrow};
    StepCore& st = stepAt(g, 2, 5);
    setStepOn(st, true); setStepNote(st, -7); st.vel = 99; st.gate = 57; st.prob = 83; st.micro = -3; st.energy = packEnergy(1, 2, 3); st.cond = condAofB(2, 5);
    pj.row[0] = {4, 3, 0, 9};
    pj.row[1] = {1, 2, 0, 0};
    pj.rowLen = 2; pj.rowLoop = 1;
    pj.rowEvents[0] = RowEvent{1, 0, 18, {core::LandKind::MuteSet, (core::LandGrid)0, 3, 0, 1}};   // (a stored change has no grid)
    pj.nRowEvents = 1;
    static Project same;
    same = pj;
    sanitize(pj, registryParams);
    ok(!memcmp(&same, &pj, sizeof pj), "every value makeEveryField sets is one a song may hold");
}
// What a lane sends (LaneOut) is the last of its sound: a song or a kit from before it ends earlier, and every lane then sends what it always did
static std::vector<uint8_t> beforeLaneOut(const std::vector<uint8_t>& f) {
    const size_t kit = (size_t)findSection(f, kTagKit);
    size_t at = kit + 12;
    std::vector<uint8_t> x(f.begin(), f.begin() + (long)at + 1);
    for (int n = f[at++]; n > 0; --n) {
        const size_t len = (size_t)(f[at] | f[at + 1] << 8), keep = len - sizeof(app::LaneOut);
        x.push_back((uint8_t)keep);
        x.push_back((uint8_t)(keep >> 8));
        x.insert(x.end(), f.begin() + (long)at + 2, f.begin() + (long)(at + 2 + keep));
        at += 2 + len;
    }
    const uint32_t len = (uint32_t)(x.size() - kit - 12);
    memcpy(&x[kit + 8], &len, 4);
    x.insert(x.end(), f.begin() + (long)at, f.end());
    restamp(x);
    return x;
}
static void testLaneOut() {
    makeTypical(a);
    app::putLaneEffect(a, 2, 0, {core::unit::LaneCrush, {900}});   // (a lane with effects of its own ends another way)
    for (int l = 0; l < cap::kLanes; ++l) a.sounds[l].out = {(uint8_t)(l + 1), (uint8_t)(128 - l), (uint8_t)(l % app::kLanePlays), (uint8_t)(l * 14)};
    sanitize(a, registryParams);
    const std::vector<uint8_t> f = save(a);
    ok(load(f, b) && !memcmp(&a, &b, sizeof a), "what each lane sends is saved with the song");
    Kit was, k;
    kitOf(a, "PORCH LIGHT", was);
    const std::vector<uint8_t> kf = save(was);
    const auto kitOpens = [&](const std::vector<uint8_t>& file) { MemSource src(file); memset(&k, 0, sizeof k); return readKit(src, c, k, registryParams); };
    ok(kitOpens(kf) && !memcmp(&was, &k, sizeof k), "and with a kit");
    for (Sound& s : a.sounds) s.out = {};
    ok(load(beforeLaneOut(f), b) && !memcmp(&a, &b, sizeof a), "an older song sends what it always did, and is the same in all else");
    for (Sound& s : was.sounds) s.out = {};
    ok(kitOpens(beforeLaneOut(kf)) && !memcmp(&was, &k, sizeof k), "and so does an older kit");
}

static void testFieldOrder() {
    std::vector<uint8_t> f;
    if (FILE* in = fopen(DBOY_STORAGE_FIXTURES "/every_field.nmpj", "rb")) {
        int ch;
        while ((ch = fgetc(in)) != EOF) f.push_back((uint8_t)ch);
        fclose(in);
    }
    makeEveryField(a);
    for (app::LoopFit& l : a.loops) l.wantIn = 0;   // younger than the file
    ok(!f.empty() && load(f, b), "every_field.nmpj loads");
    size_t at = 0;
    while (at < sizeof a && ((const uint8_t*)&a)[at] == ((const uint8_t*)&b)[at]) ++at;
    const size_t lanes = offsetof(Project, grounds) + offsetof(Ground, lanes), worlds = offsetof(Project, grounds) + offsetof(Ground, worlds), end = offsetof(Project, grounds) + sizeof(Ground);
    if (at < sizeof a)
        printf("  first byte that differs: %zu of the Project (%s)\n", at, at >= lanes && at < worlds ? "a LaneHead of the first Ground" : at >= worlds && at < end ? "the first Ground, from its worlds on" : "outside the first Ground's lanes");
    ok(at == sizeof a, "a song saved on 2026-12-26 loads field for field (a new field goes at the END of its record in ProjectFile.cpp, and is read last)");
}

// before_ninth_knobs.nmpj was saved by main 0fa1fefe (2026-12-27), six lane effects on a lane each as their pages put them there, before PR 2099 gave
// them a knob more (RESONATOR's DETUNE, the one not in it, rests at 0). Each new knob loads where it leaves the sound as it was, never at the 0 the old file holds in its place: as a song and as a kit
// (a kept song is a song file, read by the same reader). A knob appended after that build is found missing by kNoValue, which the last part plants.
static void testLaneFxGrown() {
    std::vector<uint8_t> f;
    if (FILE* in = fopen(DBOY_STORAGE_FIXTURES "/before_ninth_knobs.nmpj", "rb")) {
        int ch;
        while ((ch = fgetc(in)) != EOF) f.push_back((uint8_t)ch);
        fclose(in);
    }
    struct New { UnitId unit; const char* name; };
    static const New kNew[] = {{core::unit::LaneDelay, "SPREAD"}, {core::unit::LaneDelay, "SMEAR"}, {core::unit::LaneRoom, "DIFFUSION"}, {core::unit::LaneCrush, "DRIFT"},
                               {core::unit::LaneCrush, "COMPAND"}, {core::unit::LanePhaser, "STAGES"}, {core::unit::LaneStutter, "LUCK"},
                               {core::unit::LaneIce, "TONE"}};
    const auto rests = [&](const Sound* sounds, const char* as) {
        for (const New& k : kNew) {
            int n = 0, seen = 0, at = 0;
            const core::ParamDef* d = registryParams(k.unit, &n);
            while (at < n && strcmp(d[at].name, k.name)) ++at;
            bool good = at < n;
            for (int l = 0; l < cap::kLanes && good; ++l) for (const fx::lane::Record& r : sounds[l].slots.rec) if (r.effect == k.unit) ++seen, good = good && r.v[at] == d[at].def;
            ok(good && seen, (std::string(as) + " from before it had " + k.name + " loads with it at rest").c_str());
        }
    };
    ok(!f.empty() && load(f, b), "before_ninth_knobs.nmpj loads");
    rests(b.sounds, "a song");
    static Kit k;
    MemSource src(f);
    ok(readKit(src, c, k, registryParams), "and reads as a kit");
    rests(k.sounds, "a kit");

    // the next one: a file of today, whose reader knows an effect with a value more
    makeTypical(a);
    a.sounds[4].slots.rec[0] = {core::unit::LaneChorus, {500}};   // count-ok: any lane
    sanitize(a, registryParams);
    static int had;
    registryParams(core::unit::LaneChorus, &had);
    const auto grown = [](UnitId unit, int* count) -> const core::ParamDef* {
        const core::ParamDef* d = registryParams(unit, count);
        if (unit != core::unit::LaneChorus) return d;
        static core::ParamDef more[cap::kFxValues];
        std::copy(d, d + *count, more);
        more[had] = {"NEXT", 0, 1000, 700, core::Display::Permille, 0, nullptr};
        ++*count;
        return more;
    };
    MemSource today(f = save(a));
    ok(had < cap::kFxValues && readProject(today, c, b, grown) && b.sounds[4].slots.rec[0].v[had] == 700 && b.sounds[4].slots.rec[0].v[0] == 500, "a knob an effect gets tomorrow loads from today's file at its start");
}

int main() {
    testLaneFxGrown();
    testFieldOrder();
    testLaneOut();
    testEveryByteIsSaved();
    testNoRoom();
    testPhrases();
    testRow();
    testMoves();
    testDeck();
    testTake();
    testFactoryPhrases();
    testHarmony();
    testRoundTrip();
    testLocksAreParamIds();
    testUnknowns();
    testFxLocks();
    testOlderIsRefused();
    testFxModels();
    testDamage();
    testRegistryFits();
    testMovers();
    testPresetNumbers();
    testLaneFx();
    testKits();
    return done();
}
