#include "app/modes/SlotPages.h"

#include <string.h>

#include "app/KnobTravel.h"
#include "app/Panel.h"
#include "app/Toasts.h"
#include "app/modes/SoundMode.h"

namespace app {

using namespace fx::lane;

namespace {
constexpr uint32_t kRestMs = 300;   // a hand that has let go of a knob
constexpr uint32_t kLandsMs = 150;  // after the last click of EFFECT: what is passed on the way never starts
constexpr int kKnobs = cap::kPageKnobs;
constexpr int kTop = 4;             // count-ok: the top row, which choosing takes
// The effects as EFFECT goes through them: 0 is EMPTY, then the registry's
int placeOf(UnitId effect) {
    for (int i = 0; i < count(); ++i) if (at(i)->id == effect) return i + 1;
    return 0;
}
int models(const EffectDesc& d) { return d.params[MODEL].hi - d.params[MODEL].lo + 1; }
}  // namespace

SlotPages::Settings& SlotPages::slots(int lane) const { return p_.project().sounds[lane].slots; }
SlotPages::Record& SlotPages::at(int lane, int place) const {
    Settings& s = slots(lane);
    return s.rec[s.places()[place]];
}
SlotPages::Record& SlotPages::record() { return at(p_.ps.sel, place_); }
const SlotPages::Record& SlotPages::record() const { return at(p_.ps.sel, place_); }
const EffectDesc* SlotPages::inPlace(int place) const { return find(at(p_.ps.sel, place).effect); }
// (another effect is heard in every Ground, and the steps' locks named values of the old one)
void SlotPages::put(const Record& r) {
    const AudioHold hold(p_.engine());   // (an effect and its values change together)
    putLaneEffect(p_.project(), p_.ps.sel, recordAt(), r);
}

// A value's key in the Ground's lock pool. Which effect it is, its MODEL and its place are the lane's: no step holds them.
int SlotPages::lockKey(int value) const { return slotLockKey(recordAt(), value); }
int SlotPages::shown(int value) const {
    const int key = lockKey(value);
    return p_.lockHas(key) ? lockValue(p_.pattern(), p_.lockPos(), (uint8_t)key, 0) : record().v[value];
}
void SlotPages::shown(int16_t* v) const {
    for (int i = 0; i < cap::kFxValues; ++i) v[i] = (int16_t)shown(i);
}

int SlotPages::recordAt() const { return slots(p_.ps.sel).places()[place_]; }
bool SlotPages::offHere() const { return desc() && p_.pattern().laneFxOff & laneFxBit(p_.ps.sel, recordAt()); }
uint16_t SlotPages::offIn() const {
    static_assert(cap::kGrounds <= 16, "a bit a Ground");   // count-ok: the bits of the word
    uint16_t all = 0;
    for (int g = 0; g < cap::kGrounds; ++g) all |= (uint16_t)((p_.project().grounds[g].laneFxOff & laneFxBit(p_.ps.sel, recordAt()) ? 1 : 0) << g);
    return all;
}
void SlotPages::setOffIn(uint16_t grounds) {
    const uint32_t bit = laneFxBit(p_.ps.sel, recordAt());
    for (int g = 0; g < cap::kGrounds; ++g) {
        uint32_t& off = p_.project().grounds[g].laneFxOff;
        off = grounds >> g & 1 ? off | bit : off & ~bit;
    }
}

void SlotPages::switchOff() {
    const EffectDesc* const d = desc();
    if (!d) { p_.say(Toast::NoEffectInPlace); return; }
    Ground& g = p_.pattern();
    Str<24> lab;
    lab.add(d->name).add(offHere() ? " ON" : " OFF");
    p_.undoing().name(lab.c_str());
    g.laneFxOff ^= laneFxBit(p_.ps.sel, recordAt());   // (one word: the audio reads it whole)
    p_.say(offHere() ? Toast::OffHere : Toast::OnHere, d->name, (int)(&g - p_.project().grounds) + 1);
    p_.dirty();
}

void SlotPages::entered() {
    lane_ = -1;
    settle();
    wait_ = false;
}

// The place a lane was left on, else its first that holds something, else the first.
void SlotPages::settle() {
    const int now = p_.ps.sel;
    if (lane_ == now) {
        if (want_ >= 0 && p_.clock().nowMs() - pickedAt_ >= kLandsMs) land();
        return;
    }
    if (lane_ >= 0) land();
    if (lane_ >= 0) { last_[lane_] = place_; seen_[lane_] = true; wait_ = true; }
    const bool chose = up_ && lane_ >= 0;
    lane_ = (int8_t)now;
    place_ = seen_[now] ? last_[now] : (int8_t)0;
    for (int i = 0; !seen_[now] && i < cap::kLaneFx; ++i) if (inPlace(i)) { place_ = (int8_t)i; break; }
    up_ = chose;   // (choosing goes on, on the new lane's place)
    choice_ = Effect;
    kept_ = false;
    p_.dirty();
}

void SlotPages::setPlace(int place) {
    land();
    place_ = (int8_t)clampi(place, 0, cap::kLaneFx - 1);
    if (lane_ >= 0) { last_[lane_] = place_; seen_[lane_] = true; }
    kept_ = false;
    choice_ = Effect;
    p_.dirty();
}

int SlotPages::others(int lane, int place) const {
    int n = 0;
    for (int l = 0; l < cap::kLanes; ++l)
        for (int i = 0; i < cap::kLaneFx; ++i) n += (l != lane || i != place) && at(l, i).effect != core::kNoUnit;
    return n;
}

uint16_t SlotPages::holders() const {
    uint16_t all = 0;
    for (int l = 0; desc() && l < cap::kLanes; ++l)
        for (int i = 0; i < cap::kLaneFx; ++i) if (at(l, i).effect == record().effect) all |= (uint16_t)(1u << l);
    return all;
}

int SlotPages::presetOf(const Record& r) {
    const EffectDesc* const d = find(r.effect);
    for (int i = 0; d && i < d->nPresets; ++i) if (!memcmp(d->presets[i].v, r.v, sizeof(int16_t) * d->nParams)) return i;
    return -1;
}

void SlotPages::title(Text& t) const {
    const EffectDesc* const d = desc();
    if (!d) { t.add(record().effect == core::kNoUnit ? "EMPTY" : "UNKNOWN EFFECT"); return; }
    t.add(d->name);
    if (models(*d) > 1 && strcmp(d->name, d->params[MODEL].list[record().v[MODEL]])) t.add(GLYPH_DOT).add(d->params[MODEL].list[record().v[MODEL]]);
    if (const int at = preset(); at >= 0) t.add(GLYPH_DOT).add(d->presets[at].name);
}

int SlotPages::choices() const {
    int value, lo, hi;
    return place({choice_, 0}, value, lo, hi) ? hi + 1 : 0;
}
int SlotPages::choice() const {
    int value, lo, hi;
    return place({choice_, 0}, value, lo, hi) && !(choice_ == Preset && preset() < 0) ? value : -1;
}
const char* SlotPages::choiceName(int i) const {
    const EffectDesc* const d = desc();
    switch (choice_) {
        case Model: return d ? d->params[MODEL].list[i] : "";
        case Preset: return d ? d->presets[i].name : "";
        case Place: return inPlace(i) ? inPlace(i)->name : "EMPTY";
        default: return i ? fx::lane::at(i - 1)->name : "EMPTY";
    }
}

const uint8_t* SlotPages::knobs() const {
    const EffectDesc* const d = desc();
    return d ? d->pages[clampi(record().v[MODEL], 0, d->nModels - 1)] : nullptr;
}

void SlotPages::bindings(Bind b[8]) const {   // count-ok: ModeController::bindings signature
    const uint8_t* const k = knobs();
    const bool up = choosing();
    if (up) { setBind(b, 0, Effect); setBind(b, 1, Model); setBind(b, 2, Preset); setBind(b, 3, Place); }
    for (int i = up ? kKnobs - 1 : 0; k && i < kKnobs; ++i) if (k[i] != kNoValue) setBind(b, i, (int16_t)(Value + k[i]), p_.ps.sel);   // (WET stays while choosing)
}

bool SlotPages::describe(const Bind& b, int, Cell& c) const {
    const EffectDesc* const d = desc();
    if (b.id >= Value && b.id < kTagEnd) {
        if (!d) return false;
        const core::ParamDef& def = d->params[b.id - Value];
        c.label.add(def.name);
        formatDisplay(c.value, def, shown(b.id - Value));
        c.bar = bar(b);
        c.lock = p_.lockHas(lockKey(b.id - Value));
        return true;
    }
    const Record soon = coming();   // while EFFECT turns, the three names go ahead of the place and its sound, together
    const EffectDesc* const n = find(soon.effect);
    switch (b.id) {
        case Effect:
            c.label.add("EFFECT");
            c.value.add(n ? n->name : soon.effect == core::kNoUnit ? "EMPTY" : "UNKNOWN");
            break;
        case Model:
            c.label.add("MODEL");
            if (n) c.value.add(n->params[MODEL].list[soon.v[MODEL]]); else c.value.add("-");
            if (!n || models(*n) < 2) { c.dis = true; c.why = n ? Toast::OnlyOneSetting : Toast::NoEffectInPlace; }   // count-ok: one model is no choice
            break;
        case Preset:
            c.label.add("PRESET");
            if (!n) { c.value.add("-"); c.dis = true; c.why = Toast::NoEffectInPlace; }
            else c.value.add(presetOf(soon) >= 0 ? n->presets[presetOf(soon)].name : "YOUR OWN");
            break;
        case Place: c.label.add("PLACE"); c.value.num(place_ + 1).add(" OF ").num(cap::kLaneFx); break;
        default: return false;
    }
    c.bar = c.dis ? 0.0f : bar(b);
    if (!c.dis && p_.lockOpen()) { c.dis = true; c.why = Toast::SetupNotLockable; }
    return true;
}

float SlotPages::bar(const Bind& b) const {
    const EffectDesc* const d = desc();
    if (b.id >= Value && b.id < kTagEnd) return d ? travelOf(d->params[b.id - Value], d->params[b.id - Value].hi, shown(b.id - Value)) : -1.0f;
    int value, lo, hi;
    return place(b, value, lo, hi) && hi > lo ? (float)(value - lo) / (float)(hi - lo) : 0.0f;
}

bool SlotPages::place(const Bind& b, int& value, int& lo, int& hi) const {
    const EffectDesc* const d = desc();
    lo = 0;
    switch (b.id) {
        case Effect: value = want_ >= 0 ? want_ : placeOf(record().effect); hi = count(); return true;
        case Model: value = d ? record().v[MODEL] : 0; hi = d ? models(*d) - 1 : 0; return d != nullptr;
        case Preset: value = preset() < 0 ? 0 : preset(); hi = d ? d->nPresets - 1 : 0; return d != nullptr;
        case Place: value = place_; hi = cap::kLaneFx - 1; return true;
        default: return false;
    }
}

bool SlotPages::gap(const Bind& b, float& g) const {
    int value, lo, hi;
    if (!place(b, value, lo, hi) || hi <= lo) return false;
    g = 1.0f / (float)(hi - lo);
    return true;
}

bool SlotPages::resting(uint32_t now) {
    const bool still = now - turnedAt_ < kRestMs;
    turnedAt_ = now;
    if (wait_ && still) return true;
    wait_ = false;
    return false;
}

bool SlotPages::apply(const Bind& b, int d) {
    settle();
    if (resting(p_.clock().nowMs())) return true;
    if (b.id >= Value && b.id < kTagEnd) {   // (its knobs are the effect's that is in place: not one still on its way) the lane on show, or another held with it: the same effect there, wherever it stands
        const EffectDesc* const e = desc();
        if (!e) return true;
        const int i = b.id - Value, lane = b.arg;
        if (p_.lockOpen()) { p_.lockTo(lockKey(i), (int16_t)turnedParam(e->params[i], e->params[i].hi, shown(i), d)); return true; }
        Record* r = nullptr;
        if (lane == p_.ps.sel) r = &record();
        else for (int k = cap::kLaneFx - 1; k >= 0; --k) if (Record& has = at(lane, k); has.effect == e->id) r = &has;
        if (r) r->v[i] = (int16_t)turnedParam(e->params[i], e->params[i].hi, r->v[i], d);
        return true;
    }
    if (p_.lockOpen()) return true;
    if (b.id != Effect) land();
    const EffectDesc* const e = desc();
    const int by = d > 0 ? 1 : -1;
    if (b.id == Effect || e) choice_ = b.id;
    switch (b.id) {
        case Effect: turnEffect(by); return true;
        case Model: if (e) record().v[MODEL] = (int16_t)clampi(record().v[MODEL] + by, e->params[MODEL].lo, e->params[MODEL].hi); return true;
        case Preset: {
            if (!e || !e->nPresets) return true;
            const int now = preset(), to = now < 0 ? (d > 0 ? 0 : e->nPresets - 1) : clampi(now + by, 0, e->nPresets - 1);
            Record r = record();
            memcpy(r.v, e->presets[to].v, sizeof(int16_t) * e->nParams);
            put(r);
            return true;
        }
        case Place: movePlace(clampi(place_ + by, 0, cap::kLaneFx - 1)); return true;
        default: return false;
    }
}

void SlotPages::turnEffect(int by) {
    const int from = want_ >= 0 ? want_ : placeOf(record().effect), to = clampi(from + by, 0, count());
    if (to == from) return;
    if (to && record().effect == core::kNoUnit && others(p_.ps.sel, place_) >= cap::kLaneFxRunning) { p_.say(Toast::EffectsAllTaken, cap::kLaneFxRunning); return; }
    want_ = (int8_t)to;
    pickedAt_ = p_.clock().nowMs();
    up_ = true;   // (an empty place goes on choosing once it holds something)
}

Record SlotPages::coming() const {
    Record r = record();
    const UnitId to = want_ < 0 ? r.effect : want_ ? fx::lane::at(want_ - 1)->id : core::kNoUnit;
    if (to == r.effect) return r;
    if (kept_ && to == came_.effect) return came_;
    fill(r, to);
    return r;
}

void SlotPages::land() {
    if (want_ < 0) return;
    const Record to = coming();
    want_ = -1;
    p_.dirty();
    if (record().effect == to.effect) return;
    if (!kept_) { came_ = record(); cameOff_ = offIn(); kept_ = true; }
    put(to);
    if (to.effect == came_.effect) setOffIn(cameOff_);
}

// An effect as it is when it is chosen: on its first preset
void SlotPages::fill(Record& r, UnitId effect) {
    r = Record{};
    r.effect = effect;
    const EffectDesc* const d = find(effect);
    if (!d) return;
    defaults(*d, r.v);
    if (d->nPresets) memcpy(r.v, d->presets[0].v, sizeof(int16_t) * d->nParams);
}

// The effect changes places with the one there; the page goes with it.
void SlotPages::movePlace(int to) {
    if (to == place_) return;
    slots(p_.ps.sel).swap(place_, to);
    place_ = last_[lane_] = (int8_t)to;
    seen_[lane_] = true;
}

void SlotPages::close() {
    up_ = kept_ = false;
    if (!desc()) p_.say(Toast::NoEffectInPlace);
    p_.dirty();
}

bool SlotPages::key(Key k) {
    settle();
    land();
    const EffectDesc* const d = desc();
    switch (k) {
        case Key::Ok:
            if (p_.ps.shift) switchOff();
            else if (choosing()) close();
            else { up_ = true; choice_ = Effect; p_.dirty(); }
            return true;
        case Key::Left: case Key::Right:
            if (p_.ps.shift) return false;
            setPlace((place_ + (k == Key::Right ? 1 : cap::kLaneFx - 1)) % cap::kLaneFx);
            return true;
        case Key::Clear: {   // the effect on show on the first preset of its model
            if (p_.ps.shift || p_.ps.lockOn) return false;
            if (!d) { p_.say(Toast::NoEffectInPlace); return true; }
            Record to;
            fill(to, d->id);
            const int16_t model = record().v[MODEL];
            for (int i = d->nPresets - 1; i >= 0; --i) if (d->presets[i].v[MODEL] == model) memcpy(to.v, d->presets[i].v, sizeof(int16_t) * d->nParams);
            to.v[MODEL] = model;
            if (!memcmp(to.v, record().v, sizeof to.v)) { p_.say(Toast::AlreadyDefaults); return true; }
            put(to);
            p_.say(Toast::FxReset, d->name);
            return true;
        }
        case Key::Copy:
            if (p_.ps.shift) return false;
            if (!d) { p_.say(Toast::NoEffectInPlace); return true; }
            copy_ = record();
            p_.say(Toast::EffectCopied, d->name);
            return true;
        case Key::Paste: {
            if (p_.ps.shift) return false;
            const EffectDesc* const has = find(copy_.effect);
            if (!has) { p_.say(Toast::NoEffectCopied); return true; }
            if (record().effect == core::kNoUnit && others(p_.ps.sel, place_) >= cap::kLaneFxRunning) { p_.say(Toast::EffectsAllTaken, cap::kLaneFxRunning); return true; }
            put(copy_);
            up_ = kept_ = false;
            p_.say(Toast::EffectPasted, has->name, p_.ps.sel + 1);
            return true;
        }
        default: return false;
    }
}

}  // namespace app
