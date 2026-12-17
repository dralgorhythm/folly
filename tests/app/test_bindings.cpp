// The field-binding descriptor table (firmware/src/app/Binding.h, Bindings.cpp) on the host: for every row, that the knob reads and writes the
// field it names through the right-sized access (the Fld tag <-> field-type guard that REF now enforces at compile time), and that bindApply
// does the clamp / wrap / fine-vs-single-step / mul / Bool / hiFn edit the table rows describe.
// Run: ctest --test-dir tests/build
#include <stdio.h>

#include <memory>
#include <string>

#include "app/Binding.h"
#include "app/Model.h"
#include "app/Theory.h"

using namespace app;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}

// A scratch project + the view-state a BindCtx needs. nRows > 0 so the SONG rows have a row to turn; arg picks the part for the per-part knobs.
struct Scratch {
    std::unique_ptr<Project> pj{new Project};
    RecSettings rec;
    Scratch() {
        makeDefaultProject(*pj);
        pj->songs[0].nRows = 4;
    }
    BindCtx ctx(int arg = 0) {
        Lane& ln = pj->patterns[0].lanes[0];
        return BindCtx{*pj, ln, ln.st[0], pj->songs[0], rec, ln, 0, 0, arg};
    }
};

// Read / write the field a row points at, through the row's own Fld tag: the test's independent copy of Bindings.cpp's load/store, so a wrong tag
// (or a wrong-sized access) shows up as a mismatch here.
static int readVal(const BindDesc& e, const BindCtx& x) {
    const void* p = e.ref(x);
    switch (e.type) {
        case Fld::I8: return *(const int8_t*)p;
        case Fld::U16: return *(const uint16_t*)p;
        case Fld::Bool: return *(const uint8_t*)p ? 1 : 0;
        default: return *(const uint8_t*)p;
    }
}
static void writeVal(const BindDesc& e, const BindCtx& x, int v) {
    void* p = e.ref(x);
    switch (e.type) {
        case Fld::I8: *(int8_t*)p = (int8_t)v; break;
        case Fld::U16: *(uint16_t*)p = (uint16_t)v; break;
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

// hiFn: PartVoices' upper limit is the state's, not the row's: a sampler part has 8 voices, a synth 5.
static void hiFnVoices() {
    Scratch s;
    const BindDesc& voices = bindDesc(BD::PartVoices);
    ok(voices.hiFn != nullptr, "PartVoices has a state-dependent limit");

    // part 0 is a synth in the default project: 5.
    BindCtx synth = s.ctx(0);
    ok(!isSampler(*s.pj, 0), "part 0 is a synth");
    ok(bindHi(voices, synth) == 5, "a synth part's limit is 5");
    writeVal(voices, synth, 5);
    bindApply(voices, synth, +1);
    ok(readVal(voices, synth) == 5, "a synth part holds at 5 voices");

    // part 2 is the sampler: 8.
    BindCtx smp = s.ctx(2);
    ok(isSampler(*s.pj, 2), "part 2 is the sampler");
    ok(bindHi(voices, smp) == 8, "a sampler part's limit is 8");
    writeVal(voices, smp, 7);
    bindApply(voices, smp, +1);
    ok(readVal(voices, smp) == 8, "a sampler part turns up to 8 voices");
    bindApply(voices, smp, +1);
    ok(readVal(voices, smp) == 8, "and holds at 8");
}

// The SONG rows turn nothing on an empty song (ref returns null): bindApply must do nothing, not dereference it.
static void emptySong() {
    Scratch s;
    s.pj->songs[0].nRows = 0;
    BindCtx x = s.ctx();
    for (BD bd : {BD::SongPat, BD::SongRep}) {
        const BindDesc& e = bindDesc(bd);
        ok(e.ref(x) == nullptr, "a SONG row turns nothing on an empty song");
        bindApply(e, x, +1);   // must be a no-op, not a crash
    }
    ok(true, "bindApply on an empty song is a safe no-op");
}

int main() {
    everyRow();
    fineVsSingleStep();
    mulStep();
    wrap();
    boolTurn();
    hiFnVoices();
    emptySong();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
