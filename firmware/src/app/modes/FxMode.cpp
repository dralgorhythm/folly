#include "app/modes/FxMode.h"

#include "app/Fmt.h"
#include "app/FxParams.h"
#include "app/KnobTravel.h"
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

bool FxMode::describeBand(const Bind& b, Cell& c) const {
    if (!describe(b, c)) return false;
    c.label.clear();
    c.label.add("ALL ").add(fxDef(FX_PUNCH, kPunchModel).list[clampi(p_.project().fx.punch[kPunchModel], 0, kPunchModels - 1)]);
    return true;
}

bool FxMode::describe(const Bind& bd, Cell& c) const {
    if (bd.id == LaneColour) {
        const core::ParamDef& d = engines::colour::kParamDefs[bd.arg];
        const int s = p_.curSound(), v = laneColour(bd.arg);
        const bool send = bd.arg == engines::colour::DELAY || bd.arg == engines::colour::REVERB;   // (named by what its slot holds)
        c.label.add(send ? sendName(p_.project(), bd.arg == engines::colour::REVERB) : d.name).ch(' ').num(s + 1);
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
    if (view == FX_PUNCH && idx == kPunchAmount && punchAmount(v) == 0) c.value.add("OFF");   // (the centre: 63 and 64 read 0, app/FxParams.h)
    else if (view == FX_PUNCH && idx == kPunchWidth && mixWidth(v) == 1.0f) c.value.add("100%");   // (likewise: exactly as it came in)
    else formatFxValue(c.value, pj.fx, view, idx, v);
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
    if (n) p_.say(Toast::StepsKeep, fxLabel(fx, view, idx), n);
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
