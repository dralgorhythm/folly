// Dealing a Starter (app/Starters.h, tools/starters.py).
#include "app/Starters.h"

#include <string.h>

#include "app/FactoryPhrases.h"
#include "app/Kit.h"
#include "app/Spelling.h"
#include "engines/ColourParams.h"
#include "engines/Registry.h"

namespace app {
namespace {

// A `when` mark (StarterLane) as the levels its hit plays at.
struct Window {
    char mark;
    uint8_t lo, hi;
};
constexpr Window kWindows[] = {{'-', EN_GROUND, EN_PEAK},
                               {'+', EN_LIFT, EN_PEAK},
                               {'!', EN_PEAK, EN_PEAK},
                               {'b', EN_BREAK, EN_BREAK},
                               {'g', EN_BREAK, EN_GROUND}};

constexpr uint8_t kPhraseChord = 1;   // MAJ: the triad of the chord that sounds (Sequencer phraseHits)

// Lane `lane` plays factory phrase `id`, kept in the project's table. With windows of its own (`when`) or no room
// there, the lane holds the same steps itself.
void dealPhrase(Project& pj, Ground& g, int lane, uint16_t id, const char* when) {
    Phrase ph;
    if (!factoryPhraseById(id, ph)) return;
    LaneHead& h = g.lanes[lane];
    h.len = ph.len;
    if (!*when && keepPhrase(pj, ph) >= 0) {
        h.under = SRC_PHRASE;
        h.phrase = id;
        return;
    }
    for (int i = 0; i < ph.len; ++i) {
        stepAt(g, lane, i) = ph.steps[i];
        // a position: set the lane's ROOT and PITCH first
        setStepNotch(pj, g, lane, i, phraseNotch(ph.steps[i]), phraseAbove(ph.steps[i]));
        if (ph.kind == (uint8_t)Role::Chord && stepOn(ph.steps[i]))
            setLock(g, stepPos(lane, i), lockKeyOfStep(LS_CHORD), kPhraseChord);
    }
    dealWindows(g, lane, ph.len, when);
}

void dealLane(Project& pj, Ground& g, int lane, const StarterLane& d) {
    LaneHead& h = g.lanes[lane];
    h.under = d.source == SRC_WORLD ? (uint8_t)SRC_STEPS : d.source;
    if (d.source == SRC_WORLD) {
        intoWorld(h, d.world, d.channel, d.combine);
    } else if (d.source == SRC_FOLLOW) {
        h.follow = d.world;
    } else if (d.phrase) {
        h.rotate = d.world;
        h.rates = d.combine;   // setStepRate below keeps it
    } else if (d.combine) {
        h.arp.mode = d.combine & 7;
        h.arp.rate = d.combine >> 3 & 7;
        h.arp.oct = (uint8_t)((d.combine >> 6) + 1);
    }
    if (d.source == SRC_EUCLID) {
        h.euK = d.world;
        h.euR = d.channel;
    }
    h.len = d.len;
    h.root = d.root;
    h.gate = d.gate;
    h.pitch = d.pitch;
    h.base = d.base;
    h.range = d.range;
    h.lean = d.lean;
    h.accent = d.accent;
    h.rests = d.thin;
    setStepRate(h, d.rate);
    h.energy = defaultResponse(d.role);
    if (d.phrase) {
        dealPhrase(pj, g, lane, d.phrase, d.when);
        return;
    }
    for (int i = 0; d.source == SRC_EUCLID && i < d.len; ++i) {
        StepCore& st = stepAt(g, lane, i);
        st.gate = d.gate;
        st.prob = d.prob;
        const int v = d.nNotes ? kStarterNotes[d.note0 + i % d.nNotes] : 0;
        // a position: ROOT, PITCH and BASE must be set above
        setStepNotch(pj, g, lane, i, starterNotch(v), starterAbove(v));
    }
    const int n = (int)strlen(d.hits);
    StepCore* held = nullptr;   // the hit a '_' holds, for `steps` so far
    for (int i = 0, hit = 0, steps = 1; n && i < d.len; ++i) {
        const char c = d.hits[i % n];
        if (c == '_') {
            if (held) held->gate = gateOf(++steps * kGatePerStep);
            continue;
        }
        if (c == '.') continue;
        StepCore& st = stepAt(g, lane, i);
        held = &st;
        steps = 1;
        if (d.nNotes) {
            const int v = kStarterNotes[d.note0 + hit++ % d.nNotes];
            setStepNotch(pj, g, lane, i, starterNotch(v), starterAbove(v));
        }
        placeStep(pj, g, lane, i);   // no note of its own: the resting position
        st.vel = c == 'X' ? 124 : c == 'o' ? 56 : 100;
        st.gate = d.gate;
        st.prob = d.prob;
        if (c == 'y') st.cond = condAofB(2, 2);
        if (c == 'z') st.cond = condAofB(4, 4);
        if (c >= '2' && c <= '4') st.energy = packEnergy(energyLo(st), energyHi(st), c - '0');
        if (d.chord) setLock(g, stepPos(lane, i), lockKeyOfStep(LS_CHORD), d.chord);
        if (d.chord && d.source == SRC_STEPS && d.world) setLock(g, stepPos(lane, i), lockKeyOfStep(LS_STRUM), d.world);
    }
    dealWindows(g, lane, d.len, d.when);
}

// The Ground that `s` makes, or its part `part`, on the sounds there. `kit`: it starts a song.
void layGround(Project& pj, const StarterDef& s, const StarterPart* part, int ground, bool kit) {
    Ground& g = pj.grounds[ground];
    makeGround(g);
    g.bars = s.bars;
    if (!kit) {
        g.bpm = s.bpm;
        g.swing = s.swing;
    }   // a new song's Grounds follow the project's
    g.rest = part ? part->rest : s.rest;
    const StarterChords& c = part ? part->chords : s.chords;
    for (int i = 0; i < c.n; ++i) g.prog.slots[i] = c.prog[i];
    for (int i = 0; c.own && i < c.n; ++i) g.prog.own[i] = kStarterOwns[c.own + i];
    g.prog.length = c.n;
    g.prog.rate = c.rate;
    g.prog.stack = c.stack;
    g.prog.spread = c.spread;
    g.prog.wander = c.wander;
    for (int w = 0; w < cap::kWorldSlots; ++w) {
        const StarterWorld& d = s.worlds[w];
        WorldSetup& ws = g.worlds[w];
        ws.type = d.type;
        memcpy(ws.knobs, d.knobs, sizeof ws.knobs);
        ws.mischief = d.mischief;
        ws.quantize = d.quantize;
        ws.cycle = d.cycle;
        ws.hear = d.hear;
        ws.seed = d.seed;
    }
    for (int l = 0; l < s.nLanes; ++l) {
        const StarterLane* plays = &kStarterLanes[s.lane0 + l];
        for (int i = 0; part && i < part->nChanges; ++i)
            if (kStarterChanges[part->change0 + i].lane == l) plays = &kStarterChanges[part->change0 + i].plays;
        dealLane(pj, g, l, *plays);
    }
    if (kit && s.cardKit) {   // undo a sound's TUNE
        for (int l = 0; l < s.nLanes; ++l) {
            LaneHead& h = g.lanes[l];
            if (!saysOwnNotes((Follow)h.pitch))
                h.root = (uint8_t)(h.root - tunedBy(pj.sounds[l].engine, pj.sounds[l].params, engines::paramsOf));
        }
    }
    g.fitted = groundFit(pj, g) == g.bars ? g.bars : 0;   // but for a Starter that cuts its lanes on purpose
}

// `plays`: lanes a Starter has a line on. One past the sounds it was written for stays silent.
bool putFactoryKit(Project& pj, int id, int plays) {
    const FactoryKitDef* k = factoryKit(id);
    if (!k) return false;
    Sound snd;
    for (int l = 0; l < cap::kLanes; ++l) {
        factoryKitSound(*k, l < k->nStarter || l >= plays ? l : cap::kLanes, snd);
        applyKitSound(pj, l, snd);
    }
    factoryKitFx(*k, pj.fx);
    for (Mover& m : pj.mixMovers) m = Mover{};
    pj.kit = k->id;
    return true;
}

}   // namespace

// Ticks a new song's lanes play late: the kick and hats hold the beat.
int8_t looseLean(Role r) {
    switch (r) {
        case Role::Snare:
        case Role::Chord:
        case Role::Lead: return 2;
        case Role::Perc:
        case Role::Tom:
        case Role::Bass: return 1;
        default: return 0;
    }
}

void emptySong(Project& pj) {
    putFactoryKit(pj, kEmptySongKit, 0);
    for (Ground& g : pj.grounds) {
        makeGround(g);
        for (int l = 0; l < cap::kLanes; ++l) {
            const Sound& s = pj.sounds[l];
            g.lanes[l].root = (uint8_t)homeRoot(s.role, s.engine, s.params, engines::paramsOf);
            g.lanes[l].energy = defaultResponse((Role)s.role);
            g.lanes[l].lean = looseLean((Role)s.role);
        }
    }
    refreshIdle(pj);
}

void dealWindows(Ground& g, int lane, int len, const char* when) {
    const int n = (int)strlen(when);
    for (int i = 0; n && i < len; ++i) {
        StepCore& st = stepAt(g, lane, i);
        if (!stepOn(st)) continue;
        for (const Window& w : kWindows)
            if (w.mark == when[i % n]) st.energy = packEnergy(w.lo, w.hi, ratchet(st));
    }
}

const StarterDef* starterByCard(uint16_t card) {
    for (const StarterDef& s : kStarters)
        if (s.card == card) return &s;
    return nullptr;
}

bool dealStarter(Project& pj, uint16_t card, int ground, bool kit, const KitBank* kits) {
    const StarterDef* s = starterByCard(card);
    if (!s || ground < 0 || ground >= cap::kGrounds) return false;
    if (kit) {
        const int onCard = s->cardKit && kits ? kits->find(s->cardKit) : -1;
        if (onCard >= 0) {
            const Kit& k = kits->at(onCard);
            for (int l = 0; l < cap::kLanes; ++l) applyKitSound(pj, l, k.sounds[l]);
            copyMix(pj, k);
            pj.kit = k.kit;
        } else {
            if (!putFactoryKit(pj, s->kit, s->nLanes)) return false;
        }
        for (int l = 0; l < cap::kLanes; ++l) {
            // a sound's trim is its role's, so another one keeps the mix
            if (l < s->nLanes)
                pj.sounds[l].colour[engines::colour::LEVEL] =
                    onCard >= 0 ? kStarterLanes[s->lane0 + l].level : kStarterLanes[s->lane0 + l].bare;
            // 0.1 %; none said: the kit's
            if (l < s->nLanes && onCard >= 0 && kStarterLanes[s->lane0 + l].pan)
                pj.sounds[l].colour[engines::colour::PAN] = (int16_t)(10 * kStarterLanes[s->lane0 + l].pan);
            pj.sounds[l].mute = l < s->nLanes ? kStarterLanes[s->lane0 + l].mute : 0;
        }
        pj.key = s->key;
        pj.scale = s->scale;
        pj.bpm = s->bpm;
        pj.swing = s->swing;
        pj.loud = s->loud;
        static_assert(sizeof pj.hand == sizeof s->hand, "a Starter's hand fills the project's");
        memcpy(pj.hand, s->hand, sizeof pj.hand);
    }
    layGround(pj, *s, nullptr, ground, kit);
    for (int i = 0; kit && i < s->nParts && ground + 1 + i < cap::kGrounds; ++i)
        layGround(pj, *s, &kStarterParts[s->part0 + i], ground + 1 + i, kit);
    refreshIdle(pj);
    return true;
}

}   // namespace app
