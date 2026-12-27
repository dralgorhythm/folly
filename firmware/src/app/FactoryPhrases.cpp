// The factory phrases (F04 #310): unpacking one. The data and its rules are app/FactoryPhrases.h and tools/phrases.py.
#include "app/FactoryPhrases.h"

#include <string.h>

#include "app/PhraseBank.h"

namespace app {
namespace {

#ifdef DBOY_ALL_PHRASES
#include "app/PhraseTableAll.inc"   // every factory phrase: the host's (tests/app/phrase_card.cpp bakes the card files from it)
#else
#include "app/PhraseTable.inc"      // the builtin few and the Starters': the rest are card files (/FOLLY/PHRASES), read by board::Card::readPhrases
#endif

constexpr int kPhraseCount = (int)(sizeof(kFactoryPhrases) / sizeof(kFactoryPhrases[0]));
constexpr uint8_t kVelAccent = 124, kVelHit = 100, kVelGhost = 56;   // X, x and a ratchet, o: as a Starter's hits (app/Starters.cpp)
constexpr int kNewGate = 20;                                         // a new lane's (freshLane)
constexpr int kHoldTrim = 8;                                         // a held note lets go a quarter step before the next step

}  // namespace

int factoryPhraseCount() { return kPhraseCount; }

bool factoryPhrase(int i, Phrase& out) {
    if (i < 0 || i >= kPhraseCount) return false;
    const FactoryPhraseDef& d = kFactoryPhrases[i];
    memset(&out, 0, sizeof(out));
    out.id = d.id;
    out.kind = (uint8_t)d.kind;
    strncpy(out.name, d.name, kPhraseName - 1);
    const int len = (int)strlen(d.hits);
    out.len = (uint8_t)(len < cap::kPhraseSteps ? len : cap::kPhraseSteps);
    const int gate = d.gate ? d.gate : kNewGate;
    StepCore* held = nullptr;   // the hit a '_' holds
    int steps = 0;              // the steps it covers so far
    for (int s = 0, hit = 0; s < out.len; ++s) {
        StepCore& st = out.steps[s];
        freshStep(st, gate);
        const char c = d.hits[s];
        if (c == '_') {
            if (held) held->gate = gateOf(++steps * kGatePerStep - kHoldTrim);
            continue;
        }
        held = nullptr;
        if (c == '.') continue;
        setStepOn(st, true);
        st.vel = c == 'X' ? kVelAccent : c == 'o' ? kVelGhost : kVelHit;
        if (c >= '2' && c <= '4') st.energy = packEnergy(energyLo(st), energyHi(st), c - '0');
        if (c >= 'y') st.cond = c == 'y' ? condAofB(2, 2) : condAofB(4, 4);   // a turnaround: every 2nd time round, or every 4th
        if (d.nNotes) setPhraseNotch(st, kPhraseNotes[d.note0 + hit % d.nNotes]);
        if (d.nMicro) st.micro = kPhraseMicro[d.micro0 + hit % d.nMicro];
        if (d.nProb) st.prob = kPhraseProb[d.prob0 + hit % d.nProb];
        ++hit;
        held = &st;
        steps = 1;
    }
    sanitize(out);
    return true;
}

bool factoryPhraseById(uint16_t id, Phrase& out) {
    for (int i = 0; i < kPhraseCount; ++i)
        if (kFactoryPhrases[i].id == id) return factoryPhrase(i, out);
    return false;
}

int addFactoryPhrases(PhraseBank& bank) {
    int n = 0;
    Phrase ph;
    for (int i = 0; i < kPhraseCount; ++i) n += factoryPhrase(i, ph) && bank.add(ph);
    return n;
}

}  // namespace app
