#include "app/modes/FxMode.h"

#include "app/Fmt.h"
#include "app/FxParams.h"
#include "app/KnobTravel.h"
#include "app/KnobWords.h"
#include "app/Panel.h"
#include "app/Toasts.h"
#include "app/modes/SoundMode.h"
#include "engines/ColourParams.h"

namespace app {

static_assert((int)SLOT_DELAY == (int)FX_DELAY && (int)SLOT_REVERB == (int)FX_REVERB && (int)SLOT_CHORUS == (int)FX_CHORUS, "a slot's effect is its FX view");
static_assert(kFxValues <= FxMode::kArgStride && kCompValues <= FxMode::kArgStride && FxMode::pack(FX_SLOTS, kSlotValues - 1) <= 127 && FX_SLOTS == FX_VIEWS - 1, "a packed knob fits Bind::arg");

int16_t& FxMode::song(int arg) const { return fxValues(p_.project().fx, viewOf(arg), 0)[indexOf(arg)]; }

// A knob's key in the Ground's lock pool: every effect value that is not setup (app/ParamIds.h kFxLocks); -1 for the rest
int FxMode::lockKey(int arg) const {
    const int k = fxLockKey(viewOf(arg), indexOf(arg));
    return k < 0 ? -1 : p_.lockKeyFor(app::lockPage((uint8_t)k), app::lockParam((uint8_t)k));
}

// Whether some lane dips: its sound's DUCK, or one of its steps'.
bool FxMode::anyDuck() const {
    constexpr int kLaneDuck = kLockColour + engines::colour::DUCK;
    const Project& pj = p_.project();
    const Ground& g = p_.pattern();
    for (int s = 0; s < kSounds; ++s) if (s != pj.fx.comp[kFxDuckSource] && pj.sounds[s].colour[engines::colour::DUCK] > 0) return true;
    for (int i = 0; i < g.nLocks; ++i) if (g.locks[i].key == kLaneDuck && g.locks[i].value > 0) return true;
    return false;
}

bool FxMode::stepsBring(int key) const {
    const Ground& g = p_.pattern();
    for (int i = 0; i < g.nLocks; ++i) if (g.locks[i].key == key) return true;
    return false;
}

int FxMode::laneColour(int param) const {
    const int key = kLockColour + param;
    return p_.lockHas(key) ? lockValue(p_.pattern(), p_.lockPos(), (uint8_t)key, 0) : p_.project().sounds[p_.curSound()].colour[param];
}

void FxMode::bindBand(Bind b[kKnobs]) {
    setBind(b, 0, BD::Tempo);
    setBind(b, 1, FxParam, pack(FX_PUNCH, kPunchAmount));
    setBind(b, 2, BD::Energy);
    setBind(b, 3, BD::Master);
}
void FxMode::bindBandBehind(Bind b[kKnobs]) {
    setBind(b, 0, BD::Swing);
    setBind(b, 1, FxParam, pack(FX_PUNCH, kPunchReso));
    setBind(b, 2, FxParam, pack(FX_COMP, kFxDuckDepth));
    setBind(b, 3, FxParam, pack(FX_PUNCH, kPunchWidth));
}

// A RESO behind a FILTER that is off is not heard: the lane's, or everything's
bool FxMode::needsFilter(const Bind& b) const {
    const Sound& so = p_.sound();
    if (b.id == LaneColour) return !engines::colour::filterOpen(so.colour[engines::colour::FILTER]) && !moved(so.movers, cap::kMovers, MTGT_FILTER);
    return b.id == FxParam && b.arg == pack(FX_PUNCH, kPunchReso) && !punchAmount(p_.project().fx.punch[kPunchAmount]);
}

bool FxMode::describeBand(const Bind& b, Cell& c) const {
    if (!describe(b, c)) return false;
    c.idle = c.idle || needsFilter(b);
    if (b.id == LaneColour || b.arg == pack(FX_PUNCH, kPunchWidth)) return true;
    const bool pump = b.arg == pack(FX_COMP, kFxDuckDepth);
    if (pump) c.idle = !anyDuck();
    c.label.clear();
    c.label.add("ALL ").add(pump ? "PUMP" : b.arg == pack(FX_PUNCH, kPunchReso) ? "RESO" : fxLabel(p_.project().fx, FX_PUNCH, kPunchAmount));
    return true;
}

bool FxMode::applyBand(const Bind& b, int d) {
    if (!apply(b, d)) return false;
    if (needsFilter(b)) p_.say(Toast::TurnFirst, engines::colour::kParamDefs[engines::colour::FILTER].name);
    return true;
}

bool FxMode::describe(const Bind& bd, Cell& c) const {
    if (bd.id == LaneColour) {
        const core::ParamDef& d = engines::colour::kParamDefs[bd.arg];
        const int s = p_.curSound(), v = laneColour(bd.arg);
        c.label.add(colourLabel(p_.project(), bd.arg)).ch(' ').num(s + 1);
        formatDisplay(c.value, d, v);
        c.bar = travelOf(d, d.hi, v);
        c.col = kPartHex[s];
        c.lock = p_.lockHas(kLockColour + bd.arg);
        c.idle = bd.arg == engines::colour::DUCK && s == p_.project().fx.comp[kFxDuckSource];   // the source never ducks itself
        return true;
    }
    if (bd.id != FxParam) return false;
    const Project& pj = p_.project();
    const int view = viewOf(bd.arg), idx = indexOf(bd.arg), lkey = lockKey(bd.arg), v = shown(bd.arg);
    c.label.add(fxLabel(pj.fx, view, idx));
    formatFxValue(c.value, pj.fx, view, idx, v);
    c.bar = fxPlace(pj.fx, view, idx, v);
    c.lock = p_.lockHas(lkey);
    if (p_.lockPos() >= 0 && lkey < 0) {   // setup does not lock
        c.dis = true;
        c.why = Toast::SetupNotLockable;
    }
    if (fxIgnored(pj.fx, view, idx)) { c.dis = true; c.why = Toast::NotUsedByModel; }
    return true;
}

bool FxMode::apply(const Bind& bd, int d) {
    if (bd.id == LaneColour) {
        const core::ParamDef& def = engines::colour::kParamDefs[bd.arg];
        const int v = turnedParam(def, def.hi, laneColour(bd.arg), d);
        if (p_.lockPos() >= 0) p_.lockTo(kLockColour + bd.arg, v);
        else p_.project().sounds[p_.curSound()].colour[bd.arg] = (int16_t)v;
        return true;
    }
    if (bd.id != FxParam) return false;
    const int lkey = lockKey(bd.arg);
    if (p_.lockPos() >= 0 && lkey < 0) return true;
    put(bd.arg, fxTurned(p_.project().fx, viewOf(bd.arg), indexOf(bd.arg), shown(bd.arg), d));
    return true;
}

void FxMode::stepsKeep(int arg) {   // (the kick's steps may hold DUCK DEPTH: the knob turns and nothing is heard)
    const int view = viewOf(arg), idx = indexOf(arg), key = lockKey(arg);
    if (key < 0) return;
    const FxSettings& fx = p_.project().fx;
    const Ground& g = p_.pattern();
    int n = 0;
    for (int i = 0; i < g.nLocks; ++i) n += g.locks[i].key == key;
    if (n) {
        const char *const page = fxPage(view, idx), *const name = fxLabel(fx, view, idx);
        Str<40> what;
        if (strcmp(page, name)) what.add(page).ch(' ');
        p_.say(Toast::StepsKeep, what.add(name).c_str(), n);
    }
    else if (view == FX_COMP && idx >= kFxDuckDepth && idx != kFxMost && !anyDuck()) p_.say(Toast::NoLaneDucks);   // (nor the rest of PUMP, with every lane's own DUCK at 0)
}

int FxMode::shown(int arg) const {
    const int key = lockKey(arg);
    return p_.lockHas(key) ? Panel::fromLock(key, lockValue(p_.pattern(), p_.lockPos(), (uint8_t)key, 0)) : song(arg);
}

void FxMode::put(int arg, int v) {
    const int key = lockKey(arg);
    if (p_.lockPos() >= 0) { if (key >= 0) p_.lockTo(key, Panel::toLock(key, v)); return; }   // the step's own: held for the step, then the project's value is back
    song(arg) = (int16_t)v;
    stepsKeep(arg);
}

bool FxMode::gap(const Bind& bd, float& g) const {
    if (bd.id == LaneColour) { g = 0.0f; return true; }   // (it glides)
    if (bd.id != FxParam) return false;
    const int n = fxStops(p_.project().fx, viewOf(bd.arg), indexOf(bd.arg));
    g = n > 1 ? 1.0f / (float)(n - 1) : 0.0f;
    return true;
}

// The bar describe() sets, without building the cell (Ui::knobPlace)
float FxMode::bar(const Bind& bd) const {
    if (bd.id == LaneColour) { const core::ParamDef& d = engines::colour::kParamDefs[bd.arg]; return travelOf(d, d.hi, laneColour(bd.arg)); }
    return bd.id == FxParam ? fxPlace(p_.project().fx, viewOf(bd.arg), indexOf(bd.arg), shown(bd.arg)) : -1.0f;
}

void FxMode::switchOff(int fx, const char* name) {
    Ground& g = p_.pattern();
    const uint8_t bit = (uint8_t)(1u << fx);
    Str<24> lab;
    lab.add(name).add(g.fxOff & bit ? " ON" : " OFF");
    p_.undoing().name(lab.c_str());
    g.fxOff ^= bit;   // (one byte: the audio reads it whole)
    p_.dirty();   // (the page says it: its title, and the light)
}

}  // namespace app
