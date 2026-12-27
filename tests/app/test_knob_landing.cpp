// A sound knob turned while a song or a kit lands. The knob reads the range of the lane's engine, then writes the
// value; a landing in the audio interrupt between the two puts another engine's sound on the lane, and the write gave
// that engine a value of the old one's range, which an engine trusts. So the write looks at the lane's engine again
// under one hold of the audio (Panel::soundValueTo, lockTo). Here the landing comes at every instruction of the turn
// (AtEveryInstruction.h), as the board's interrupt can: no value of the lane's sound and no lock on its steps is left
// outside its knob's range.
#include <stdio.h>
#include <string.h>

#include <memory>
#include <string>

#include "AtEveryInstruction.h"
#include "HostServices.h"
#include "app/Kit.h"
#include "app/Model.h"
#include "app/SampleLib.h"
#include "app/Ui.h"
#include "engines/Registry.h"

using namespace app;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) {
        ++fails;
        printf("FAIL %s\n", m.c_str());
    }
}

struct Rig {
    std::unique_ptr<Project> pj{new Project};
    Transport tp;
    std::unique_ptr<SampleLib> lib{new SampleLib};
    HostServices sv;
    std::unique_ptr<Ui> ui;
    Rig() {
        makeNewProject(*pj);
        ui.reset(new Ui(*pj, tp, *lib, sv));
    }
};

static Rig* gR;
static const int kLane = 2;
static int gEnc = 0;
static Sound gNext;
static bool gWaits = false;

// The landing, as the interrupt does it: the lane's sound whole, and the engine locks of a lane whose engine changed
// (app/KitSwap.h)
static void land() {
    gR->pj->sounds[kLane] = gNext;
    gR->tp.kit.landed = gR->tp.kit.landed + 1;
    clearEngineLocks(gR->pj->grounds[gR->tp.pat], (LockLoss)1u << kLane);
}
static void interrupt() {
    if (gR->sv.held) gWaits = true;
    else land();
}   // (held: it comes when the hold ends)

static bool inRange(const Sound& s, int key, int v) {
    int n = 0;
    const core::ParamDef* d = engines::paramsOf(s.engine, &n);
    return !d || key >= n || (v >= d[key].lo && v <= d[key].hi);
}
static bool whole() {
    const Sound& s = gR->pj->sounds[kLane];
    for (int i = 0; i < cap::kSoundParams; ++i)
        if (!inRange(s, i, s.params[i])) return false;
    const Ground& g = gR->pj->grounds[gR->tp.pat];
    for (int i = 0; i < g.nLocks; ++i)
        if (g.locks[i].pos >= stepPos(kLane, 0) && g.locks[i].pos < stepPos(kLane + 1, 0) &&
            g.locks[i].key < kLockColour && !inRange(s, g.locks[i].key, g.locks[i].value))
            return false;
    return true;
}

static void startSound(Sound& s, UnitId engine) {
    int n = 0;
    const core::ParamDef* d = engines::paramsOf(engine, &n);
    s.engine = engine;
    memset(s.params, 0, sizeof s.params);
    for (int i = 0; i < n; ++i) s.params[i] = d[i].def;
}

// The knob of `from` that stands furthest over `to`'s at the same place, near its top; `locked`: turned on a step, so
// the value is the step's own
static void turned(UnitId fromId, UnitId toId, bool locked) {
    const engines::EngineDesc *from = engines::find(fromId), *to = engines::find(toId);
    const std::string what =
        std::string(from->name) + (locked ? "'s knob on a step as " : "'s knob as ") + to->name + " lands";
    int at = -1, over = 0;
    for (int i = 0; i < from->nParams && i < to->nParams; ++i)
        if (from->params[i].hi - to->params[i].hi > over) {
            over = from->params[i].hi - to->params[i].hi;
            at = i;
        }
    ok(at >= 0, what + ": a value of the one that the other's knob cannot hold");
    if (at < 0) return;
    Rig r;
    gR = &r;
    Sound& s = r.pj->sounds[kLane];
    startSound(s, fromId);
    s.params[at] = (int16_t)(from->params[at].hi - (from->params[at].hi - from->params[at].lo) / 8);
    gNext = s;
    startSound(gNext, toId);
    r.ui->ps.sel = kLane;
    r.sv.onHold = [](bool h) {
        if (!h && gWaits) {
            gWaits = false;
            land();
        }
    };
    int face = -1;
    for (Place p : {Place::Excite, Place::Body})
        for (int i = 0; i < facesOf(p, fromId) && face < 0; ++i)
            for (int e = 0; e < cap::kPageKnobs && face < 0; ++e) {
                r.ui->ps.mode = Mode::Sound;
                r.ui->ps.page = faceOf(p, fromId, i).page;
                const int16_t was = s.params[at];
                r.ui->turn(e, -1);
                if (s.params[at] != was) {
                    face = r.ui->ps.page;
                    gEnc = e;
                }
                s.params[at] = was;
            }
    ok(face >= 0, what + ": the knob is on a page");
    if (face < 0) return;
    r.ui->ps.page = face;
    if (locked) r.ui->ps.openLock(r.tp.pat, kLane, 3);
    gWaits = false;
    const every_instruction::Result res =
        every_instruction::atEveryInstruction([] { gR->ui->turn(gEnc, -1); }, interrupt, whole);
    ok(res.places > 1000, what + ": the turn was stepped (" + std::to_string(res.places) + " instructions)");
    ok(res.broken == 0,
       what + ": a landing at any instruction of the turn leaves every value in its knob's range (" +
           std::to_string(res.broken) + " of " + std::to_string(res.places) +
           " places do not, the first after instruction " + std::to_string(res.first) + ")");
    if (locked) {   // and with no landing the step holds the value, as before
        r.ui->turn(gEnc, -1);
        ok(r.pj->grounds[r.tp.pat].nLocks > 0, what + ": with no landing the step takes the lock");
    }
}

// A take kept onto a lane as another sound lands: the sound that landed, or that one with the take kept on it after
static Sound gKept;
static bool landedOrKept() {
    const Sound& s = gR->pj->sounds[kLane];
    return !memcmp(&s, &gNext, sizeof s) || !memcmp(&s, &gKept, sizeof s);
}
static void readyToKeep(Rig& r, const Sound& on, int bars) {
    gR = &r;
    r.lib->count = 8;
    r.pj->sounds[kLane] = on;
    r.ui->ps.sel = kLane;
    r.ui->ps.mode = Mode::Record;
    r.sv.recOn = true;
    r.sv.recNow.state = REC_DONE;
    r.sv.recNow.bars = (uint8_t)bars;
    r.sv.onHold = [](bool h) {
        if (!h && gWaits) {
            gWaits = false;
            land();
        }
    };
    gWaits = false;
    r.ui->keyDown(Key::Ok);
}
static void taken(UnitId toId, int bars) {
    const std::string what = "a take of " + std::to_string(bars) + " bars kept on a lane as " +
        (toId == core::unit::Sampler ? "a sampler" : engines::find(toId)->name) + " lands";
    Sound from;
    makeSound(from, core::unit::Metal, engines::paramsOf);
    makeSound(gNext, toId, engines::paramsOf);
    // (another sample, at another place)
    if (toId == core::unit::Sampler)
        for (int i = 0; i < 6; ++i) gNext.params[i] = 5;
    {
        Rig r;
        readyToKeep(r, gNext, bars);
        r.ui->keyUp(Key::Ok);
        gKept = r.pj->sounds[kLane];
    }
    ok(gKept.engine == core::unit::Sampler && gKept.params[Panel::kSampleKey] == 3,
       what + ": with no landing the lane plays the take");
    Rig r;
    readyToKeep(r, from, bars);
    const every_instruction::Result res =
        every_instruction::atEveryInstruction([] { gR->ui->keyUp(Key::Ok); }, interrupt, landedOrKept);
    ok(res.places > 1000, what + ": the keep was stepped (" + std::to_string(res.places) + " instructions)");
    ok(res.broken == 0,
       what + ": the lane is one or the other, whole (" + std::to_string(res.broken) + " of " +
           std::to_string(res.places) + " places are not, the first after instruction " + std::to_string(res.first) +
           ")");
}

int main() {
    if (!every_instruction::kCanStep) {
        printf("knob_landing: the landing at every instruction was NOT run (it needs x86-64 Linux)\n");
        return 0;
    }
    // (METAL's decay as MODAL's DAMP: the lane that never sounded again)
    turned(core::unit::Metal, core::unit::Modal, false);
    turned(core::unit::Metal, core::unit::Modal, true);
    turned(core::unit::Bow, core::unit::Drum, false);
    for (const UnitId to : {core::unit::Modal, core::unit::Sampler})
        for (const int bars : {0, 2}) taken(to, bars);
    printf("knob_landing: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
