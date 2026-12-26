// The field-binding descriptor table (firmware/src/app/Binding.h, Bindings.cpp) on the host: for every row, that the knob reads and writes the
// field it names through the right-sized access (the Fld tag <-> field-type guard that REF now enforces at compile time), and that bindApply
// does the clamp / wrap / fine-vs-single-step / mul / Bool / hiFn edit the table rows describe.
// Run: ctest --test-dir tests/build
#include <stdio.h>

#include <memory>
#include <string>

#include "app/Binding.h"
#include "app/KnobTravel.h"
#include "app/Model.h"
#include "app/Theory.h"
#include "engines/ColourParams.h"
#include "engines/Registry.h"

using namespace app;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}

// A scratch project + the view-state a BindCtx needs: lane 1 of the first Ground, its first step and that step's extras; arg picks the sound for
// the per-sound knobs.
struct Scratch {
    std::unique_ptr<Project> pj{new Project};
    RecSettings rec;
    StepEx ex;
    Scratch() { makeDefaultProject(*pj); }
    BindCtx ctx(int arg = 0) {
        Ground& g = pj->grounds[0];
        return BindCtx{*pj, g, g.lanes[0], stepAt(g, 0, 0), ex, rec, 0, 0, arg};
    }
};
static bool sampler(const Project& pj, int s) { return pj.sounds[s].engine == core::unit::Sampler; }

// Read / write the field a row points at, through the row's own Fld tag: the test's independent copy of Bindings.cpp's load/store, so a wrong tag
// (or a wrong-sized access) shows up as a mismatch here.
static int readVal(const BindDesc& e, const BindCtx& x) {
    const void* p = e.ref(x);
    switch (e.type) {
        case Fld::I8: return *(const int8_t*)p;
        case Fld::U16: return *(const uint16_t*)p;
        case Fld::I16: return *(const int16_t*)p;
        case Fld::Bool: return *(const uint8_t*)p ? 1 : 0;
        default: return *(const uint8_t*)p;
    }
}
static void writeVal(const BindDesc& e, const BindCtx& x, int v) {
    void* p = e.ref(x);
    switch (e.type) {
        case Fld::I8: *(int8_t*)p = (int8_t)v; break;
        case Fld::U16: *(uint16_t*)p = (uint16_t)v; break;
        case Fld::I16: *(int16_t*)p = (int16_t)v; break;
        default: *(uint8_t*)p = (uint8_t)v; break;
    }
}

// Every row: the ref reaches a live field, a value written through the tag reads back unchanged (store/load roundtrip), and bindApply keeps the
// value inside [lo, hi] and does the right thing at each end (Bool -> set by sign, wrap -> round to the far end, else -> clamp).
static void everyRow() {
    Scratch s;
    for (int i = 0; i < (int)BD::Count; ++i) {
        const BD bd = (BD)i;
        const BindDesc& e = bindDesc(bd);
        BindCtx x = s.ctx();
        const std::string tag = "BD " + std::to_string(i);

        void* p = e.ref(x);
        ok(p != nullptr, tag + ": ref reaches a field");
        if (!p) continue;

        const int lo = e.lo, hi = bindHi(e, x);
        ok(hi >= lo, tag + ": hi >= lo");

        // store/load roundtrip through the tag: the low end, the high end and a midpoint come back as themselves.
        for (int v : {lo, hi, (lo + hi) / 2}) {
            writeVal(e, x, v);
            ok(readVal(e, x) == v, tag + ": store/load roundtrip at " + std::to_string(v));
        }

        if (e.type == Fld::Bool) {
            writeVal(e, x, 0);
            bindApply(e, x, +1);
            ok(readVal(e, x) == 1, tag + ": Bool, a turn right is on");
            bindApply(e, x, -1);
            ok(readVal(e, x) == 0, tag + ": Bool, a turn left is off");
            continue;
        }

        // the top end
        writeVal(e, x, hi);
        bindApply(e, x, +1);
        if (e.flags & BF_WRAP) ok(readVal(e, x) == lo, tag + ": past the top it wraps to the bottom");
        else ok(readVal(e, x) == hi, tag + ": held at the top");

        // the bottom end
        writeVal(e, x, lo);
        bindApply(e, x, -1);
        if (e.flags & BF_WRAP) ok(readVal(e, x) == hi, tag + ": past the bottom it wraps to the top");
        else ok(readVal(e, x) == lo, tag + ": held at the bottom");

        // a single detent from a midpoint moves by one step (mul), and never leaves the range
        const int mid = clampi((lo + hi) / 2, lo, hi);
        writeVal(e, x, mid);
        bindApply(e, x, +1);
        const int after = readVal(e, x);
        ok(after >= lo && after <= hi, tag + ": a turn stays inside the limits");
        if (e.flags & BF_RATIO) {   // (a frequency: a detent is a share of where it stands)
            ok(after > mid && after < mid + mid / 16, tag + ": one detent up is a small step by ratio");
            continue;
        }
        const int step = (e.flags & BF_WRAP) ? lo + mod(mid + e.mul - lo, hi - lo + 1)
                                             : clampi(mid + e.mul, lo, hi);
        ok(after == step, tag + ": one detent up moves by mul");
    }
}

// BF_FINE: a turn is the detents it was given. Without it: one step each way, however far the knob is turned.
static void fineVsSingleStep() {
    Scratch s;
    BindCtx x = s.ctx();

    // Tempo is fine (mul 1): +5 detents is +5.
    const BindDesc& tempo = bindDesc(BD::Tempo);
    ok(tempo.flags & BF_FINE, "Tempo is a fine knob");
    writeVal(tempo, x, 100);
    bindApply(tempo, x, +5);
    ok(readVal(tempo, x) == 105, "fine: +5 detents is +5");
    writeVal(tempo, x, 100);
    bindApply(tempo, x, -3);
    ok(readVal(tempo, x) == 97, "fine: -3 detents is -3");

    {   // TEMPO and SWING turn what is heard: a Ground with its own is turned itself and the project's is left; one that follows turns the project's
        Project& pj = *s.pj;
        Ground& g = pj.grounds[0];
        const BindDesc& swing = bindDesc(BD::Swing);
        pj.bpm = 100; pj.swing = 10;
        g.bpm = 130; g.swing = 20;
        bindApply(tempo, x, +4);
        bindApply(swing, x, +3);
        ok(g.bpm == 134 && pj.bpm == 100 && readVal(tempo, x) == 134, "TEMPO on a Ground with its own tempo turns the Ground's");
        ok(g.swing == 23 && pj.swing == 10 && readVal(swing, x) == 23, "SWING on a Ground with its own swing turns the Ground's");
        g.bpm = kFollowBpm; g.swing = kFollowSwing;
        bindApply(tempo, x, +4);
        bindApply(swing, x, +3);
        ok(g.bpm == kFollowBpm && pj.bpm == 104, "TEMPO on a Ground that follows turns the project's");
        ok(g.swing == kFollowSwing && pj.swing == 13, "SWING on a Ground that follows turns the project's");
        bindApply(tempo, x, -1000);
        ok(pj.bpm == lim::kBpm.lo && g.bpm == kFollowBpm, "the clamp holds: a turn never makes a Ground follow or stop following");
    }

    // Pitch is a single-step knob (mul 1): any size of turn is one step.
    const BindDesc& pitch = bindDesc(BD::Pitch);
    ok(!(pitch.flags & BF_FINE), "Pitch is a single-step knob");
    writeVal(pitch, x, 0);
    bindApply(pitch, x, +5);
    ok(readVal(pitch, x) == 1, "single-step: a +5 turn is one step up");
    writeVal(pitch, x, 0);
    bindApply(pitch, x, -5);
    ok(readVal(pitch, x) == -1, "single-step: a -5 turn is one step down");
}

// mul: Strum's units are 4 ms per detent, and it is a single-step knob, so each turn is +/- 4.
static void mulStep() {
    Scratch s;
    BindCtx x = s.ctx();
    const BindDesc& strum = bindDesc(BD::Strum);
    ok(strum.mul == 4 && !(strum.flags & BF_FINE), "Strum is single-step with mul 4");
    writeVal(strum, x, 0);
    bindApply(strum, x, +1);
    ok(readVal(strum, x) == 4, "mul: one detent is +4");
    bindApply(strum, x, +1);
    ok(readVal(strum, x) == 8, "mul: the next detent is +4 again");
    // and it still clamps at the top (120)
    writeVal(strum, x, 120);
    bindApply(strum, x, +1);
    ok(readVal(strum, x) == 120, "mul: held at the top (not 124)");
}

// BF_WRAP at the two rows that have it: Rotate (0..n-1, lane length dependent) and Key (0..11).
static void wrap() {
    Scratch s;
    BindCtx x = s.ctx();

    const BindDesc& key = bindDesc(BD::Key);
    ok(key.flags & BF_WRAP, "Key wraps");
    writeVal(key, x, 11);
    bindApply(key, x, +1);
    ok(readVal(key, x) == 0, "Key: 11 -> 0");
    writeVal(key, x, 0);
    bindApply(key, x, -1);
    ok(readVal(key, x) == 11, "Key: 0 -> 11");

    const BindDesc& rot = bindDesc(BD::Rotate);
    ok(rot.flags & BF_WRAP, "Rotate wraps");
    const int hi = bindHi(rot, x);   // lane length - 1
    writeVal(rot, x, hi);
    bindApply(rot, x, +1);
    ok(readVal(rot, x) == 0, "Rotate: top -> 0");
    writeVal(rot, x, 0);
    bindApply(rot, x, -1);
    ok(readVal(rot, x) == hi, "Rotate: 0 -> top");
}

// Bool: the value is set by the direction of the turn, not nudged.
static void boolTurn() {
    Scratch s;
    BindCtx x = s.ctx();
    for (BD bd : {BD::Voicing, BD::RecCapture}) {
        const BindDesc& e = bindDesc(bd);
        ok(e.type == Fld::Bool, "a Bool row");
        writeVal(e, x, 1);
        bindApply(e, x, -1);
        ok(readVal(e, x) == 0, "Bool: a left turn is off even from on");
        bindApply(e, x, +1);
        ok(readVal(e, x) == 1, "Bool: a right turn is on");
        bindApply(e, x, +9);   // already on, stays on
        ok(readVal(e, x) == 1, "Bool: a bigger right turn is still just on");
    }
}

// hiFn: PartVoices' upper limit is the state's, not the row's: a sampler sound has 8 voices, a synth 5.
static void hiFnVoices() {
    Scratch s;
    const BindDesc& voices = bindDesc(BD::PartVoices);
    ok(voices.hiFn != nullptr, "PartVoices has a state-dependent limit");

    // sound 0 is a synth in the default project: 5.
    BindCtx synth = s.ctx(0);
    ok(!sampler(*s.pj, 0), "sound 0 is a synth");
    ok(bindHi(voices, synth) == 5, "a synth part's limit is 5");
    writeVal(voices, synth, 5);
    bindApply(voices, synth, +1);
    ok(readVal(voices, synth) == 5, "a synth part holds at 5 voices");

    // the first sampler sound: 8.
    int si = 0;
    while (si < kSounds - 1 && !sampler(*s.pj, si)) ++si;
    BindCtx smp = s.ctx(si);
    ok(sampler(*s.pj, si), "the default project has a sampler sound");
    ok(bindHi(voices, smp) == 8, "a sampler part's limit is 8");
    writeVal(voices, smp, 7);
    bindApply(voices, smp, +1);
    ok(readVal(voices, smp) == 8, "a sampler part turns up to 8 voices");
    bindApply(voices, smp, +1);
    ok(readVal(voices, smp) == 8, "and holds at 8");
}

// The level row turns the sound's COLOUR LEVEL (0.1 dB): half a dB a detent, -60 dB (off) to +6 dB.
static void levelInColour() {
    Scratch s;
    BindCtx x = s.ctx(0);
    const BindDesc& lane = bindDesc(BD::PartLevel);
    ok(lane.type == Fld::I16 && lane.ref(x) == &x.pj.sounds[0].colour[engines::colour::LEVEL], "a lane's level is its sound's COLOUR LEVEL");
    writeVal(lane, x, 0);
    bindApply(lane, x, -3);
    ok(readVal(lane, x) == -15, "three detents down is -1.5 dB");
    writeVal(lane, x, -600);
    Cell c;
    bindDescribe(lane, x, c);
    ok(std::string(c.value.c_str()) == "OFF", "the floor shows OFF");
}

static void knobTravel() {   // a time, a frequency or an amount that does not travel evenly (app/KnobTravel.h): every engine's and COLOUR's, from end to end and back
    std::string bad, two, ends;
    const auto walk = [&](const char* who, const core::ParamDef* defs, int n) {
        for (int i = 0; i < n; ++i) {
            const core::ParamDef& d = defs[i];
            const int way = d.flags & core::kTravel;
            if (way == core::kOffAtTop && (d.show != core::Display::Hz || d.lo != 0 || d.hi <= kDarkest)) ends += std::string(" ") + who + "." + d.name;
            if (way == core::kDown && d.hi - d.lo < 2) ends += std::string(" ") + who + "." + d.name;
            if (way & (way - 1)) two += std::string(" ") + who + "." + d.name;
            if (travelsEvenly(d)) continue;
            const bool off = d.flags & core::kOffAtTop;   // (its ends: the darkest, and OFF)
            const bool down = d.flags & core::kDown;        // (its ends: the top, and one over the bottom)
            const int bottom = off ? kDarkest : down ? d.hi : d.lo, end = off ? 0 : down ? d.lo + 1 : d.hi;
            int v = bottom, turns = 0;
            for (float at = -1.0f; v != end && turns <= 2 * kKnobTurn; ++turns) {
                const float now = travelOf(d, d.hi, v);
                if (now <= at) break;   // (a detent that moves nothing, or back)
                at = now;
                v = travelStep(d, d.hi, v, 1);
            }
            const bool up = v == end && travelOf(d, d.hi, bottom) == 0.0f && fabsf(travelOf(d, d.hi, end) - 1.0f) < 1e-5f;
            const int top = v;
            v = travelStep(d, d.hi, v, -2 * kKnobTurn);
            if (!up || v != bottom || turns > 2 * kKnobTurn) bad += std::string(" ") + who + "." + d.name + " (" + std::to_string(turns) + " turns to " + std::to_string(top) + ")";
        }
    };
    walk("COLOUR", engines::colour::kParamDefs, engines::colour::kParams);
    for (int u = 0; u < 256; ++u) {
        int n = 0;
        const core::ParamDef* defs = engines::paramsOf((core::UnitId)u, &n);
        const engines::EngineDesc* e = engines::find((core::UnitId)u);
        if (defs && e) walk(e->name, defs, n);
    }
    ok(bad.empty(), "a knob that travels unevenly reaches both ends, and every detent moves it:" + bad);
    ok(two.empty(), "a knob travels one way (core::kTravel):" + two);
    ok(ends.empty(), "OFF at the top is a frequency from 0 to over the darkest, and one that counts down has three values or more:" + ends);
    const core::ParamDef bits = {"BITS", 0, 16, 16, core::Display::Bits, core::kDown, nullptr};
    ok(travelRank(bits, 16, 0) == 16 && travelRank(bits, 16, 1) == 1 && travelStep(bits, 16, 0, 1) == 15 && travelStep(bits, 16, 1, 1) == 1 && travelStep(bits, 16, 16, -1) == 16, "BITS at an older sound's 0 is as clean as at its top, and turns from there");
    const core::ParamDef level = {"LEVEL", 0, 1000, 800, core::Display::Permille, core::kLowFine, nullptr}, pass = {"LOW CUT", 0, 1350, 0, core::Display::Pitch, core::kHighFine, nullptr};
    ok(travelAt(level, 1000, 0.5f) == 250 && travelAt(pass, 1350, 0.5f) == 1013, "a level's middle is a quarter, a high-pass's middle three quarters of the way");
    const core::ParamDef cut = {"HI CUT", 0, 20000, 0, core::Display::Hz, core::kOffAtTop, nullptr};
    ok(travelStep(cut, cut.hi, 0, 1) == 0 && travelStep(cut, cut.hi, 0, -1) == 20000 && travelStep(cut, cut.hi, 20000, 1) == 0 && travelStep(cut, cut.hi, 20000, -1) > 18000, "a low-pass turned down from OFF starts to close, and is OFF again one detent past its top");
    ok(travelStep(cut, cut.hi, 60, -1) == 60 && travelStep(cut, cut.hi, 60, 1) > 100, "an older song's darker value stays until it is turned up");
    const core::ParamDef decay = {"DECAY", 5, 8000, 300, core::Display::Ms, 0, nullptr};
    ok(travelStep(decay, decay.hi, 300, 1) - 300 < 30 && travelStep(decay, decay.hi, 4000, 1) - 4000 > 100, "one detent is a little at 300 ms and a lot at 4 s");
}

int main() {
    everyRow();
    fineVsSingleStep();
    mulStep();
    wrap();
    boolTurn();
    hiFnVoices();
    levelInColour();
    knobTravel();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
