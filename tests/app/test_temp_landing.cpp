// TEMP held, and a kit lands inside what the hand does at that moment (a knob's turn, or TEMP let go): one chosen from
// SOUNDS, on its bar, or a song slot's own, as the slot comes. A turn under TEMP copies TEMP's scope, works without a
// hold and then takes what differs for its own (app/Temp.h, edit); a kit landing in between once made the whole kit
// "the turn's", and "the log is full: the turn is undone" put the old kit's values back on the new kit's engines. Here
// the landing's block runs at every instruction (AtEveryInstruction.h), then TEMP is let go and its release lands: the
// sounds and the effects are what the landing first and the hand after it leave, but the one value the hand turned,
// which stays in its knob's range.
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include <string>

#include "AtEveryInstruction.h"
#include "ScreenStates.h"
#include "app/Row.h"

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) {
        ++fails;
        printf("FAIL %s\n", m.c_str());
    }
}

namespace {

struct Kept {   // what a kit brings and TEMP may move
    Sound sounds[kSounds];
    FxSettings fx;
};
Rig* gR;
bool gWaits = false, gLetGo = false;
Kept gPlain;
constexpr int kKnob = 2;   // the knob the hand turns on the lane's first page, and its value in the sound
int16_t* turned(Sound* s) { return &s[0].params[kKnob]; }

void oneBlock() { gR->seq->process(32, gR->sv.now); }
void interrupt() {
    if (gR->sv.held) gWaits = true;
    else oneBlock();
}   // (held: it comes when the hold ends)
uint32_t landings() {
    return (uint32_t)gR->tp.songKit.moved * 65536u + (uint32_t)gR->tp.kit.landed * 256u + gR->tp.temp.landed;
}

void hand() {
    if (gLetGo) gR->ui->keyUp(Key::StepK);
    else gR->ui->turn(kKnob, -1);
}
// TEMP let go, and its release landed
Kept ends() {
    Rig& r = *gR;
    r.ui->keyUp(Key::StepK);
    for (int b = 0; b < 20000 && (tempPending(r.tp.temp) || r.tp.temp.gliding); ++b) oneBlock();
    Kept k;
    memcpy(k.sounds, r.pj->sounds, sizeof k.sounds);
    k.fx = r.pj->fx;
    return k;
}
bool good() {
    Rig& r = *gR;
    if (gWaits) return false;
    Kept k = ends();
    if (tempPending(r.tp.temp) || tempAway(r.tp.temp)) return false;
    int n = 0;
    const core::ParamDef* d = engines::paramsOf(k.sounds[0].engine, &n);
    if (!d || kKnob >= n || *turned(k.sounds) < d[kKnob].lo || *turned(k.sounds) > d[kKnob].hi) return false;
    *turned(k.sounds) = *turned(gPlain.sounds);
    return !memcmp(k.sounds, gPlain.sounds, sizeof k.sounds) && !memcmp(&k.fx, &gPlain.fx, sizeof k.fx);
}

// What fn answers in a copy of the process, which goes on from here and is gone afterwards
template <class T, class Fn>
T inACopy(Fn&& fn) {
    int p[2];
    T out{};
    if (pipe(p)) return out;
    fflush(stdout);
    const pid_t pid = fork();
    if (pid == 0) {
        const T got = fn();
        const char* at = (const char*)&got;
        for (size_t left = sizeof got; left;) {
            const ssize_t w = write(p[1], at, left);
            if (w <= 0) break;
            at += w;
            left -= (size_t)w;
        }
        _exit(0);
    }
    close(p[1]);
    char* at = (char*)&out;
    for (size_t left = sizeof out; left;) {
        const ssize_t g = read(p[0], at, left);
        if (g <= 0) break;
        at += g;
        left -= (size_t)g;
    }
    close(p[0]);
    waitpid(pid, nullptr, 0);
    return out;
}

template <class Run>
void chooseKit(Run&& run) {   // from SOUNDS: it comes on its bar
    Rig& r = *gR;
    r.key(Key::PartK);
    for (int i = 0; i < 30 && !r.ui->browseKits(); ++i) r.ui->turn(0, -1);   // PAGE: KITS
    for (int i = 0; i < kFactoryKitCount && r.ui->browse().kitAt(r.ui->browseIdx()) != 2; ++i) r.key(Key::Right);
    run(60);
    r.ui->keyDown(Key::Ok);
    run(40);
    r.ui->keyUp(Key::Ok);
}

void kitLands(bool letGo, bool slots) {
    const std::string what = std::string(slots ? "a song slot's own kit comes as " : "a kit lands as ") +
        (letGo ? "TEMP is let go" : "a knob turns under TEMP");
    Rig r;
    gR = &r;
    gWaits = false;
    gLetGo = letGo;
    // (a kit chosen while playing waits in one for its bar, and the song's own sounds in the other while a slot's kit
    // plays: app/KitSwap.h)
    static Kit staged, home;
    r.tp.kit.staged = &staged;
    r.tp.songKit.home = &home;
    dealDemo(*r.pj);
    r.sv.readsWork = false;
    handDeal(r);
    r.sv.saveSlot(0, *r.pj);
    r.ui->startedOn({(int16_t)0, false});
    r.ui->keyDown(Key::Shift);
    r.ui->layerDown(0);
    r.ui->layerUp(0);
    r.ui->keyUp(Key::Shift);
    r.sv.onHold = [](bool h) {
        if (!h && gWaits) {
            gWaits = false;
            oneBlock();
        }
    };
    const auto run = [&](int n) {
        for (int b = 0; b < n; ++b) {
            oneBlock();
            if (b % 3 == 2) r.ui->tick();
        }
    };
    if (slots) {   // two slots, the second on a kit of its own
        Project& pj = *r.pj;
        pj.rowLen = pj.nRowEvents = 0;
        for (int i = 0; i < 2; ++i) rowSlotInsert(pj, i, 1 - i);
        pj.row[1].kit = 3;
        pj.grounds[1].bars = 1;
        r.play(0);
        r.tp.startRow = 0;
        r.tp.songPlaying = 1;
        run(200);
    } else {
        r.play(8);
        run(600);
        chooseKit(run);
    }
    r.key(Key::Flt1);
    run(9);
    r.ui->keyDown(Key::StepK);
    run(9);
    if (letGo) {
        r.ui->turn(kKnob, -2);
        run(6);
    }   // (a value of a sound in the log)
    const uint32_t was = landings();
    const int away = inACopy<int>([&] {
        int k = 0;
        for (; k < 40000 && landings() == was; ++k) oneBlock();
        return landings() == was ? -1 : k;
    });
    ok(away > 1, what + ": the kit is on its way (" + std::to_string(away) + " blocks)");
    if (away <= 1) return;
    for (int b = 0; b < away - 1; ++b) oneBlock();
    Sound before[kSounds];
    memcpy(before, r.pj->sounds, sizeof before);
    gPlain = inACopy<Kept>([] {
        oneBlock();
        hand();
        return ends();
    });
    ok(memcmp(before, gPlain.sounds, sizeof before) != 0 && (slots || before[2].engine != gPlain.sounds[2].engine),
       what + ": (the next block lands a kit, of other engines where a hand chose it)");
    const every_instruction::Result res = every_instruction::atEveryInstruction([] { hand(); }, interrupt, good);
    ok(res.places > 100, what + ": the hand's move was stepped (" + std::to_string(res.places) + " instructions)");
    ok(res.broken == 0,
       what + ": wherever the landing falls the kit's sounds are the kit's, and TEMP's release leaves them so (" +
           std::to_string(res.broken) + " of " + std::to_string(res.places) +
           " places do not, the first after instruction " + std::to_string(res.first) + ")");
}

// A pedal holds TEMP with a send of four lanes in MORPH, and the hand turns a fifth lane's as a kit lands: the pedal
// still takes the four all the way. `ground`: the same with the THIN of four lanes, as the next Ground comes, on which
// they are elsewhere.
constexpr int kMorphed = 4;
TempEdit gAway[kMorphed];   // where each is, and in `put` how far the pedal takes it
void pedal(int cc) {
    gR->ui->midiIn({midi::Type::ControlChange, 0, (uint8_t)midi::ControlMap::kMorphCC, (uint8_t)cc});
    gR->ui->midiKnobs();
}
bool pedalHasThem() {
    if (gWaits) return false;
    gR->ui->tick();
    pedal(127);
    for (int l = 0; l < kMorphed; ++l)
        if (tempGet(*gR->pj, gAway[l]) != gAway[l].put) return false;
    return true;
}
void pedalHolds(bool ground) {
    const std::string what =
        std::string(ground ? "the Ground changes" : "a kit lands") + " as a knob turns under the pedal";
    Rig r;
    gR = &r;
    gWaits = gLetGo = false;
    static Kit staged, home;
    r.tp.kit.staged = &staged;
    r.tp.songKit.home = &home;
    dealDemo(*r.pj);
    if (ground) {
        r.pj->grounds[1] = r.pj->grounds[0];
        for (int l = 0; l < kMorphed; ++l) {
            r.pj->grounds[0].lanes[l].rests = 0;
            r.pj->grounds[1].lanes[l].rests = (uint8_t)(3 + l);
        }
    }
    r.sv.readsWork = false;
    r.sv.onHold = [](bool h) {
        if (!h && gWaits) {
            gWaits = false;
            oneBlock();
        }
    };
    const auto run = [&](int n) {
        for (int b = 0; b < n; ++b) {
            oneBlock();
            if (b % 3 == 2) r.ui->tick();
        }
    };
    r.play(8);
    run(600);
    r.mixPage(MixPages::SendA);
    r.ui->keyDown(Key::StepK);
    if (ground)
        r.ui->temp().edit(*r.pj, 0, [&] {
            for (int l = 0; l < kMorphed; ++l) r.pj->grounds[0].lanes[l].rests = (uint8_t)(40 + l);
        });
    else
        for (int l = 0; l < kMorphed; ++l) r.ui->turn(l, 9 + l);
    ok(r.tp.temp.n == kMorphed, what + ": (TEMP has four values)");
    memcpy(gAway, r.tp.temp.e, sizeof gAway);
    if (ground)
        for (TempEdit& e : gAway) e.off += (uint32_t)sizeof(Ground);
    r.ui->keyUp(Key::StepK);
    for (int b = 0; b < 20000 && (tempPending(r.tp.temp) || r.tp.temp.gliding); ++b) oneBlock();
    run(9);
    if (ground) {
        ok(r.tp.pat == 0, what + ": (on the first)");
        r.tp.nextPat = 1;
    } else chooseKit(run);
    r.mixPage(MixPages::SendA);
    pedal(64);
    run(9);
    ok(r.tp.temp.held && r.tp.temp.pedal, what + ": (the pedal holds TEMP)");
    const auto count = [&] { return ground ? (uint32_t)r.tp.pat : (uint32_t)r.tp.kit.landed; };
    const uint32_t was = count();
    const int away = inACopy<int>([&] {
        int k = 0;
        for (; k < 40000 && count() == was; ++k) oneBlock();
        return count() == was ? -1 : k;
    });
    ok(away > 1, what + ": it is on its way (" + std::to_string(away) + " blocks)");
    if (away <= 1) return;
    for (int b = 0; b < away - 1; ++b) oneBlock();
    const every_instruction::Result res =
        every_instruction::atEveryInstruction([] { gR->ui->turn(kMorphed, -1); }, interrupt, pedalHasThem);
    ok(res.places > 100, what + ": the turn was stepped (" + std::to_string(res.places) + " instructions)");
    ok(res.broken == 0,
       what + ": wherever the landing falls the pedal still moves what the hand did not (" +
           std::to_string(res.broken) + " of " + std::to_string(res.places) +
           " places do not, the first after instruction " + std::to_string(res.first) + ")");
}

}   // namespace

int main() {
    if (!every_instruction::kCanStep) {
        printf("temp_landing: the landing at every instruction was NOT run (it needs x86-64 Linux)\n");
        return 0;
    }
    kitLands(false, false);
    kitLands(true, false);
    kitLands(false, true);
    pedalHolds(false);
    pedalHolds(true);
    printf("temp_landing: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
