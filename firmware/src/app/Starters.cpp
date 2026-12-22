// The twelve Starters (C03 #164): dealing one. The data and its rules are app/Starters.h and tools/starters.py.
#include "app/Starters.h"

#include <string.h>

#include "app/FxParams.h"
#include "app/Kit.h"
#include "engines/ColourParams.h"

namespace app {
namespace {

void dealLane(Ground& g, int lane, const StarterLane& d) {
    LaneHead& h = g.lanes[lane];
    h.source = d.source;
    h.world = d.world;
    h.channel = d.channel;
    h.combine = d.combine;
    h.len = d.len;
    h.root = d.root;
    h.gate = d.gate;
    h.pitch = d.pitch;
    h.base = d.base;
    h.range = d.range;
    h.energy = defaultResponse(d.role);
    const int n = (int)strlen(d.hits);
    for (int i = 0, hit = 0; n && i < d.len; ++i) {
        const char c = d.hits[i % n];
        if (c == '.') continue;
        StepCore& st = stepAt(g, lane, i);
        st.flags |= kStepOn;
        st.vel = c == 'X' ? 124 : c == 'o' ? 56 : 100;
        st.gate = d.gate;
        st.micro = d.micro;
        st.prob = d.prob;
        if (c == 'y') st.cond = condAofB(2, 2);
        if (c == 'z') st.cond = condAofB(4, 4);
        if (c >= '2' && c <= '4') st.energy = packEnergy(energyLo(st), energyHi(st), c - '0');
        if (d.nNotes) st.note = kStarterNotes[d.note0 + hit++ % d.nNotes];
        if (d.chord) setLock(g, stepPos(lane, i), lockKeyOfStep(LS_CHORD), d.chord);
    }
}

}  // namespace

const StarterDef* starterByCard(uint16_t card) {
    for (const StarterDef& s : kStarters)
        if (s.card == card) return &s;
    return nullptr;
}

bool dealStarter(Project& pj, uint16_t card, int ground, bool kit) {
    const StarterDef* s = starterByCard(card);
    if (!s || ground < 0 || ground >= cap::kGrounds) return false;
    if (kit) {
        const FactoryKitDef* k = factoryKit(s->kit);
        if (!k) return false;
        Sound snd;
        for (int l = 0; l < cap::kLanes; ++l) {
            factoryKitSound(*k, l, snd);
            applyKitSound(pj, l, snd);
            if (l < s->nLanes) pj.sounds[l].colour[engines::colour::LEVEL] = s->level;   // (the lane's mix, so another sound on it keeps the balance)
            pj.sounds[l].mute = l < s->nLanes ? kStarterLanes[s->lane0 + l].mute : 0;
        }
        defaultFx(pj.fx);
        pj.kit = k->id;
        pj.key = s->key;
        pj.scale = s->scale;
        static_assert(sizeof pj.hand == sizeof s->hand, "a Starter's hand fills the project's");
        memcpy(pj.hand, s->hand, sizeof pj.hand);
    }
    Ground& g = pj.grounds[ground];
    makeGround(g);
    g.bars = s->bars;
    g.bpm = s->bpm;
    g.swing = s->swing;
    g.rest = s->rest;
    for (int i = 0; i < s->nChords; ++i) g.prog.slots[i] = s->prog[i];
    g.prog.length = s->nChords;
    g.prog.rate = s->rate;
    g.prog.stack = s->stack;
    g.prog.spread = s->spread;
    g.prog.wander = s->wander;
    for (int w = 0; w < cap::kWorldSlots; ++w) {
        const StarterWorld& d = s->worlds[w];
        WorldSetup& ws = g.worlds[w];
        ws.type = d.type;
        memcpy(ws.knobs, d.knobs, sizeof ws.knobs);
        ws.mischief = d.mischief;
        ws.quantize = d.quantize;
        ws.cycle = d.cycle;
        ws.hear = d.hear;
        ws.seed = d.seed;
    }
    for (int l = 0; l < s->nLanes; ++l) dealLane(g, l, kStarterLanes[s->lane0 + l]);
    refreshIdle(pj);
    return true;
}

}  // namespace app
