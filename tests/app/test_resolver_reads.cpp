// The main loop reads what the audio interrupt writes: Resolver::moved() (Instrument::watch(), once a pass) while a sound goes on trial, comes off
// or moves to another lane (Instrument::takeTrial -> Resolver::lay, in a block). The interrupt is tried at every instruction of moved()
// (AtEveryInstruction.h). K20 stopped on the board here: a trial ended between moved()'s read of the trial's lane and its read of the trial's pointer.
#include <stdio.h>
#include <string.h>

#include <string>

#include "AtEveryInstruction.h"
#include "app/Model.h"
#include "audio/Resolver.h"

static int bad = 0, checks = 0;
static void check(bool good, const std::string& what) {
    ++checks;
    if (!good) { ++bad; printf("FAILED: %s\n", what.c_str()); }
}

static app::Project pj;
static app::Sound trial[2];   // count-ok: Instrument's two trial places
static audio::Resolver res;
static int gTo = audio::Resolver::kNoSound, gAs = 0;
static volatile uint32_t gMoved;

int main() {
    using audio::Resolver;
    using every_instruction::atEveryInstruction;
    for (int s = 0; s < Resolver::kSounds; ++s) pj.sounds[s].trim = (uint8_t)(s + 1);
    for (int k = 0; k < 2; ++k) { trial[k] = pj.sounds[0]; trial[k].trim = (uint8_t)(100 + k); }   // count-ok: two
    res.bind(pj);
    res.recompose();

    // what a trial is, as before: the lane plays the trial, and the project's again when it ends
    res.lay(3, &trial[0], pj.fx);
    res.recompose();
    check(res.eff(3).trim == trial[0].trim && res.eff(2).trim == pj.sounds[2].trim, "a lane on trial plays the trial, the others their own");
    res.lay(5, &trial[1], pj.fx);
    res.recompose();
    check(res.eff(5).trim == trial[1].trim && res.eff(3).trim == pj.sounds[3].trim, "the trial moves to another lane: the first plays its own again");
    res.lay(Resolver::kNoSound, nullptr, pj.fx);
    res.recompose();
    check(res.eff(5).trim == pj.sounds[5].trim && !res.moved(), "the trial ends: the project's again, and nothing left to look at");

    if (!every_instruction::kCanStep) {
        printf("resolver_reads: the interrupt at every instruction was NOT run (it needs x86-64 Linux)\n");
    } else {
        const auto interrupt = [] { if (gTo == Resolver::kNoSound) res.lay(gTo, nullptr, pj.fx); else res.lay(gTo, &trial[gAs], pj.fx); };
        const auto run = [&](int from, int to, const std::string& what) {
            res.lay(Resolver::kNoSound, nullptr, pj.fx);
            if (from != Resolver::kNoSound) res.lay(from, &trial[0], pj.fx);
            res.recompose();
            gTo = to;
            gAs = 1;
            const every_instruction::Result r = atEveryInstruction([] { gMoved = res.moved(); }, interrupt);
            check(r.places > 100, what + ": moved() was stepped (" + std::to_string(r.places) + " instructions)");   // count-ok: ten sounds of some eighty words
            check(r.broken == 0, what + ": the interrupt at any instruction of moved() leaves it whole (" + std::to_string(r.broken) + " of " + std::to_string(r.places) +
                                     " places stop it, the first after instruction " + std::to_string(r.first) + ")");
        };
        for (const int lane : {0, 4, 9}) {   // count-ok: the first sound moved() looks at, one in the middle, the last
            const std::string l = "lane " + std::to_string(lane + 1);
            run(lane, Resolver::kNoSound, l + "'s trial ends");
            run(Resolver::kNoSound, lane, l + " goes on trial");
            run(lane, lane == 9 ? 2 : lane + 1, l + "'s trial moves to another lane");   // count-ok: lanes
        }
    }
    printf("resolver_reads: %d checks, %d failed\n", checks, bad);
    return bad != 0;
}
