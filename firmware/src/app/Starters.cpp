// The twelve Starters (C03 #164): dealing one. The data and its rules are app/Starters.h and tools/starters.py.
#include "app/Starters.h"

#include <string.h>

#include "app/FxParams.h"
#include "app/Params.h"
#include "app/PresetFile.h"
#include "engines/Drum.h"
#include "engines/Fm.h"
#include "engines/Metal.h"
#include "engines/Modal.h"
#include "engines/Prism.h"
#include "engines/Registry.h"
#include "engines/String.h"

namespace app {
namespace {

// The engine's own preset `name`: its values (nParams of them), or nullptr.
const int16_t* presetValues(core::UnitId engine, const char* name) {
    using namespace engines;
    switch (engine) {
        case core::unit::Drum: { const drum::Preset* p = drum::findPreset(name); return p ? p->v : nullptr; }
        case core::unit::Metal: { const metal::Preset* p = metal::findPreset(name); return p ? p->v : nullptr; }
        case core::unit::Fm: { const fm::Preset* p = fm::findPreset(name); return p ? p->v : nullptr; }
        case core::unit::Modal: { const modal::Preset* p = modal::findPreset(name); return p ? p->v : nullptr; }
        case core::unit::String: { const string::Preset* p = string::findPreset(name); return p ? p->v : nullptr; }
        case core::unit::Prism: { const prism::Preset* p = prism::findPreset(name); return p ? p->v : nullptr; }
        default: return nullptr;
    }
}

// The built-in preset id the same preset has on the list (BROWSE, the role), or -1: PRISM's are not on it yet.
int16_t builtinId(core::UnitId engine, const char* name) {
    for (int id = kPresetBuiltinFirst; id < kPresetFirstUser; ++id)
        if (presetEngine(id) == engine && strcmp(presetName(id), name) == 0) return (int16_t)id;
    return -1;
}

void dealSound(Project& pj, int lane, const StarterLane& d, const FxSettings& fresh) {
    Sound& s = pj.sounds[lane];
    const uint8_t ch = s.midiCh, note = s.midiNote;   // the lane's MIDI stays the player's
    setEngine(pj, lane, d.engine, engines::paramsOf);  // (clears its engine locks in every Ground: they named the old engine's values)
    makeSound(s, d.engine, engines::paramsOf);
    s.midiCh = ch;
    s.midiNote = note;
    s.voices = d.voices;
    s.mute = d.mute;
    int n = 0;
    engines::paramsOf(d.engine, &n);
    if (const int16_t* v = presetValues(d.engine, d.preset)) memcpy(s.params, v, sizeof(int16_t) * (size_t)n);
    s.preset = builtinId(d.engine, d.preset);
    for (int i = 0; i < d.nSets; ++i) {
        const StarterSet& set = kStarterSets[d.set0 + i];
        if (set.key >= kSetColour) s.colour[set.key - kSetColour] = set.value;
        else s.params[set.key] = set.value;
    }
    memcpy(pj.fx.amp[lane], fresh.amp[lane], sizeof fresh.amp[0]);
    memcpy(pj.fx.send[lane], fresh.send[lane], sizeof fresh.send[0]);
}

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
        FxSettings fresh;
        defaultFx(fresh);
        for (int l = 0; l < cap::kLanes; ++l) {
            if (l < s->nLanes) dealSound(pj, l, kStarterLanes[s->lane0 + l], fresh);
            else { setEngine(pj, l, core::kNoUnit, engines::paramsOf); pj.sounds[l].mute = 0; }   // an empty lane: silent until the player gives it a sound
        }
        pj.key = s->key;
        pj.scale = s->scale;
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
