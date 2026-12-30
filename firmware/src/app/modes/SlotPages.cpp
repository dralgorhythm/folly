#include "app/modes/SlotPages.h"

#include <string.h>

#include "app/FxParams.h"
#include "app/KnobTravel.h"
#include "app/Panel.h"
#include "app/Toasts.h"
#include "app/modes/SoundMode.h"
#include "core/capacity/Voices.h"
#include "fx/lane/VoiceTune.h"

namespace app {

using namespace fx::lane;

namespace {
constexpr uint32_t kRestMs = 300;
constexpr int kKnobs = cap::kPageKnobs;
// 0 is EMPTY
int placeOf(UnitId effect) {
    for (int i = 0; i < count(); ++i)
        if (at(i)->id == effect) return i + 1;
    return 0;
}
const EffectDesc* atPlace(int place) { return place > 0 ? at(place - 1) : nullptr; }
bool visits(int16_t id) {
    return id == SlotPages::Effect || id == SlotPages::Model || id == SlotPages::Preset || id == SlotPages::Place;
}
void nameLanes(Text& t, uint16_t lanes) {
    t.add(lanes & (lanes - 1) ? "LANES" : "LANE");
    for (int l = 0; l < cap::kLanes; ++l) {
        if (!(lanes >> l & 1)) continue;
        t.ch(' ').num(l + 1);
        const int from = l;
        while (l + 1 < cap::kLanes && lanes >> (l + 1) & 1) ++l;
        if (l > from) t.ch('-').num(l + 1);
    }
}
int models(const EffectDesc& d) { return d.params[MODEL].hi - d.params[MODEL].lo + 1; }
}   // namespace

SlotPages::Settings& SlotPages::slots(int lane) const { return p_.project().sounds[lane].slots; }
SlotPages::Record& SlotPages::at(int lane, int place) const {
    Settings& s = slots(lane);
    return s.rec[s.places()[place]];
}
SlotPages::Record& SlotPages::record() { return at(p_.ps.sel, place_); }
const SlotPages::Record& SlotPages::record() const { return at(p_.ps.sel, place_); }
const EffectDesc* SlotPages::inPlace(int place) const { return find(at(p_.ps.sel, place).effect); }
// A new effect is heard in every Ground, and the steps' locks named the old one's values.
void SlotPages::put(const Record& r) {
    if (r.effect != record().effect) p_.undoing().wide();
    const AudioHold hold(p_.engine());
    putLaneEffect(p_.project(), p_.ps.sel, recordAt(), r);
}

// No step holds the effect, its MODEL or its place.
int SlotPages::lockKey(int value) const { return slotLockKey(recordAt(), value); }
int SlotPages::shown(int value) const {
    const int key = lockKey(value);
    return p_.lockHas(key) ? lockValue(p_.pattern(), p_.lockPos(), (uint8_t)key, 0) : record().v[value];
}
void SlotPages::shown(int16_t* v) const {
    if (dark_) {
        const Record r = as(dark_);
        memcpy(v, r.v, sizeof r.v);
        return;
    }
    for (int i = 0; i < cap::kFxValues; ++i) v[i] = (int16_t)shown(i);
}

int SlotPages::slotIndex(const Bind& b) const {
    return desc() && b.id >= Value && b.id < kTagEnd ? recordAt() * kSlotStride + b.id - Value : -1;
}
int SlotPages::recordAt() const { return slots(p_.ps.sel).places()[place_]; }
bool SlotPages::offHere() const { return desc() && p_.pattern().laneFxOff & laneFxBit(p_.ps.sel, recordAt()); }
bool SlotPages::rests(int place) const {
    return inPlace(place) && p_.status().slotsResting(p_.ps.sel) >> slots(p_.ps.sel).places()[place] & 1;
}
uint16_t SlotPages::offIn() const {
    static_assert(cap::kGrounds <= 16, "a bit a Ground");
    uint16_t all = 0;
    for (int g = 0; g < cap::kGrounds; ++g)
        all |= (uint16_t)((p_.project().grounds[g].laneFxOff & laneFxBit(p_.ps.sel, recordAt()) ? 1 : 0) << g);
    return all;
}
void SlotPages::setOffIn(uint16_t grounds) {
    const uint32_t bit = laneFxBit(p_.ps.sel, recordAt());
    for (int g = 0; g < cap::kGrounds; ++g) {
        uint32_t& off = p_.project().grounds[g].laneFxOff;
        off = grounds >> g & 1 ? off | bit : off & ~bit;
    }
}

SlotPages::Held SlotPages::held() const {
    Held h{record(), offIn()};
    const Mover* const m = p_.project().sounds[p_.ps.sel].movers;
    for (int i = 0; i < cap::kMovers; ++i)
        if (isSlotTarget(m[i].target) && slotRecord(m[i].target) == recordAt()) h.movers[i] = m[i];
    return h;
}

void SlotPages::keepLocks(int effect) {
    p_.heldLocks().keep(p_.project(), (LockLoss)laneFxBit(p_.ps.sel, recordAt()) << 16, (int8_t)effect);
}

void SlotPages::giveBack(int effect, const Held& h) {
    setOffIn(h.offIn);
    const bool all = p_.heldLocks().giveBack(p_.project(), p_.engine(), (int8_t)effect);
    if (!all) p_.say(Toast::PatternLocksFull);
    const AudioHold hold(p_.engine());
    Mover* const m = p_.project().sounds[p_.ps.sel].movers;
    // choosing makes none, so its slot is free
    for (int i = 0; i < cap::kMovers; ++i)
        if (h.movers[i].source != MSRC_OFF && m[i].source == MSRC_OFF) m[i] = h.movers[i];
}

void SlotPages::switchOff() {
    const EffectDesc* const d = desc();
    if (!d) {
        p_.say(Toast::NoEffectInPlace);
        return;
    }
    Ground& g = p_.pattern();
    Str<24> lab;
    lab.add(d->name).add(offHere() ? " ON" : " OFF");
    p_.undoing().name(lab.c_str());
    g.laneFxOff ^= laneFxBit(p_.ps.sel, recordAt());   // one word: the audio reads it whole
    p_.dirty();
}

void SlotPages::entered() {
    lane_ = -1;
    leave();
    settle();
    wait_ = false;
}

// The place a lane was left on, else its first that holds something.
void SlotPages::settle() {
    const int now = p_.ps.sel;
    if (lane_ == now) return;
    leave();
    if (lane_ >= 0) {
        last_[lane_] = place_;
        seen_[lane_] = true;
        wait_ = true;
    }
    const bool chose = up_ && lane_ >= 0;
    lane_ = (int8_t)now;
    place_ = seen_[now] ? last_[now] : (int8_t)0;
    for (int i = 0; !seen_[now] && i < cap::kLaneFx; ++i)
        if (inPlace(i)) {
            place_ = (int8_t)i;
            break;
        }
    up_ = chose;
    choice_ = Effect;
    p_.dirty();
}

void SlotPages::tick() {
    const bool here = p_.ps.mode == Mode::Fx;
    if (pick_.on()) {
        const UnitId now = record().effect;
        if (!here) leave();
        else if (now != picked_) {
            leave();
            p_.uncovers(placeOf(now) > placeOf(picked_) ? 1 : -1);
        } else if (pick_.due(p_.clock().nowMs())) rest();
    }
    if (here && choosing()) open();
    if (!here) return;
    const uint8_t now = p_.status().slotsResting(p_.ps.sel);   // stopped, no other change draws the page again
    if (now != rested_) {
        rested_ = now;
        p_.dirty();
    }
    // sung to while PLAY is off, or turned: its page moves, then comes to rest
    constexpr uint32_t kMovesMs = 1700, kTurnMs = 1500;
    const uint32_t ms = p_.clock().nowMs();
    if (record().effect != core::unit::LaneVoiceTune) return;
    if (p_.status().slotLevel(p_.ps.sel, recordAt(), fx::lane::kTuneHeard) > 0.0f || ms - turnedAt_ < kTurnMs)
        sungAt_ = ms;
    if (ms - sungAt_ < kMovesMs) p_.dirty();
}

void SlotPages::open() {
    if (pick_.on()) return;
    pick_.begin(placeOf(record().effect), held());
    p_.heldLocks().clear();
    picked_ = record().effect;
}

uint32_t SlotPages::visit(const Bind& b) const { return visits(b.id) ? pick_.visit() : 0; }

int SlotPages::shownAt() const { return dark_ ? dark_ : placeOf(record().effect); }

ToastMsg SlotPages::why(int effect) const {
    const EffectDesc* const d = atPlace(effect);
    if (!d || d->id == record().effect) return {};
    const auto held = [&](uint16_t lanes) {
        on_.clear();
        nameLanes(on_, lanes);
        return on_.c_str();
    };
    if (!laneEffectFits(p_.project(), p_.ps.sel, recordAt())) {
        uint16_t lanes = 0;
        for (int l = 0; l < cap::kLanes; ++l)
            for (int i = 0; i < cap::kLaneFx; ++i)
                if (at(l, i).effect != core::kNoUnit) lanes |= (uint16_t)(1u << l);
        return {Toast::EffectsAllTaken, cap::kLaneFxRunning, 0, held(lanes)};
    }
    if (!d->usesAmp) return {};
    int amps = 0;
    uint16_t lanes = 0;
    for (int l = 0; l < cap::kLanes; ++l) {
        const int before = amps;
        amps += p_.project().fx.amp[l][0] != 0;
        for (int i = 0; i < cap::kLaneFx; ++i) {
            const EffectDesc* const has = find(at(l, i).effect);
            amps += has && has->usesAmp && !(l == p_.ps.sel && i == place_);
        }
        if (amps > before) lanes |= (uint16_t)(1u << l);
    }
    return amps < cap::kAmpSlots ? ToastMsg{} : ToastMsg{Toast::AmpsTaken, 0, 0, held(lanes)};
}

void SlotPages::setPlace(int place) {
    rest();
    const int was = place_;
    place_ = (int8_t)clampi(place, 0, cap::kLaneFx - 1);
    if (lane_ >= 0) {
        last_[lane_] = place_;
        seen_[lane_] = true;
    }
    leave();
    choice_ = Effect;
    if (place_ != was) p_.uncovers(place_ == (was + 1) % cap::kLaneFx ? 1 : -1);
}

uint16_t SlotPages::holders() const {
    uint16_t all = 0;
    for (int l = 0; desc() && l < cap::kLanes; ++l)
        for (int i = 0; i < cap::kLaneFx; ++i)
            if (at(l, i).effect == record().effect) all |= (uint16_t)(1u << l);
    return all;
}

int SlotPages::presetOf(const Record& r) {
    const EffectDesc* const d = find(r.effect);
    for (int i = 0; d && i < d->nPresets; ++i)
        if (!memcmp(d->presets[i].v + MODEL, r.v + MODEL, sizeof(int16_t) * (d->nParams - MODEL))) return i;
    return -1;
}

// The audio interrupt can land a song or a kit, and so another effect, between two reads: keep to its own table.
static const char* word(const EffectDesc& d, int k, int i) {
    const core::ParamDef& p = d.params[k];
    return p.list && i >= p.lo && i <= p.hi ? p.list[i] : "";
}
static const char* presetName(const EffectDesc& d, int i) { return i >= 0 && i < d.nPresets ? d.presets[i].name : ""; }

void SlotPages::title(Text& t) const {
    const EffectDesc* const d = desc();
    if (!d) {
        t.add(record().effect == core::kNoUnit ? "EMPTY" : "UNKNOWN EFFECT");
        return;
    }
    t.add(d->name);
    if (const char* const m = word(*d, MODEL, record().v[MODEL]); models(*d) > 1 && strcmp(d->name, m))
        t.add(GLYPH_DOT).add(m);
    if (offHere()) t.add(GLYPH_DOT "OFF IN G").num((int)(&p_.pattern() - p_.project().grounds) + 1);
    else if (rests(place_)) t.add(GLYPH_DOT "RESTING");
    else if (const int at = preset(); at >= 0) t.add(GLYPH_DOT).add(presetName(*d, at));
}

SlotPages::Presets SlotPages::presets() const {
    const Record now = coming();
    const EffectDesc* const d = find(now.effect);
    if (!d) return {0, -1, false};
    const Held* const first = pick_.came(placeOf(d->id)) ? pick_.first() : nullptr;
    const bool own = first && presetOf(first->r) < 0;
    const int at = presetOf(now);
    return {d->nPresets + own,
            at >= 0                                                                                         ? at + own
                : own && !memcmp(first->r.v + MODEL, now.v + MODEL, sizeof(int16_t) * (d->nParams - MODEL)) ? 0
                                                                                                            : -1,
            own};
}

Choices SlotPages::choices() const {
    Choices c;
    const Record now = coming();
    const EffectDesc* const d = find(now.effect);
    const Held* const first = d && pick_.came(placeOf(d->id)) ? pick_.first() : nullptr;
    if (choice_ == Preset) {
        const Presets s = presets();
        c = {s.n, s.at, first ? s.own ? 0 : presetOf(first->r) : -1};
    } else if (choice_ == Model && d) c = {models(*d), now.v[MODEL], first ? first->r.v[MODEL] : -1};
    else {
        c = {count() + 1, pick_.at(shownAt()), -1};
        for (int i = 0; i < c.n; ++i)
            if (pick_.came(i)) c.came = i;
    }
    return c;
}
const char* SlotPages::choiceName(int i) const {
    const EffectDesc* const d = find(coming().effect);
    if (choice_ == Model && d) return word(*d, MODEL, i);
    if (choice_ != Preset || !d) return i > 0 && i <= count() ? fx::lane::at(i - 1)->name : "EMPTY";
    const bool own = presets().own;
    return own && !i ? "YOUR OWN" : presetName(*d, i - own);
}

const uint8_t* SlotPages::knobs() const {
    const EffectDesc* const d = desc();
    return d ? d->pages[clampi(record().v[MODEL], 0, d->nModels - 1)] : nullptr;
}

void SlotPages::bindings(Bind b[8]) const {
    const uint8_t* const k = knobs();
    const bool up = choosing();
    if (up) {
        setBind(b, 0, Effect);
        setBind(b, 1, Model);
        setBind(b, 2, Preset);
        setBind(b, 3, Place);
    }
    // the lower row stays while choosing
    for (int i = up ? kChoosers : 0; k && !dark_ && i < kKnobs; ++i)
        if (k[i] != kNoValue) setBind(b, i, (int16_t)(Value + k[i]), p_.ps.sel);
}

void SlotPages::formatValue(Text& out, const EffectDesc& d, const int16_t* own, int k) {
    int16_t v[cap::kFxValues];
    for (int i = 0; i < d.nParams; ++i) v[i] = (int16_t)clampi(own[i], d.params[i].lo, d.params[i].hi);
    const Real r = d.real ? d.real(v, k) : Real{};
    if (r.in == In::None) formatDisplay(out, d.params[k], v[k]);
    else formatReal(out, r.in == In::Hz ? FxUnit::Hz : r.in == In::Ms ? FxUnit::Ms : FxUnit::Sec, r.x);
}

bool SlotPages::describe(const Bind& b, int, Cell& c) const {
    const EffectDesc* const d = desc();
    if (b.id >= Value && b.id < kTagEnd) {
        if (!d || b.id - Value >= d->nParams) return false;
        const core::ParamDef& def = d->params[b.id - Value];
        c.label.add(def.name);
        int16_t v[cap::kFxValues];
        shown(v);
        formatValue(c.value, *d, v, b.id - Value);
        c.bar = bar(b);
        c.idle = needs(b.id - Value);
        c.lock = p_.lockHas(lockKey(b.id - Value));
        return true;
    }
    const Record soon = coming();   // the names go ahead of the place and its sound
    const EffectDesc* const n = find(soon.effect);
    const ToastMsg no = why(placeOf(soon.effect));
    const Toast none = !n ? Toast::NoEffectInPlace : no.id;
    switch (b.id) {
        case Effect:
            c.label.add("EFFECT");
            c.value.add(n ? n->name : soon.effect == core::kNoUnit ? "EMPTY" : "UNKNOWN");
            if (n) countTag(c.tag, placeOf(n->id), count());
            break;
        case Model:
            c.label.add("MODEL");
            if (n) c.value.add(word(*n, MODEL, soon.v[MODEL]));
            else c.value.add("-");
            if (n && models(*n) > 1) countTag(c.tag, soon.v[MODEL] + 1, models(*n));
            else {
                c.dis = true;
                c.why = n ? Toast::OnlyOneSetting : none;
            }
            break;
        case Preset: {
            c.label.add("PRESET");
            if (!n) {
                c.value.add("-");
                break;
            }
            const Presets s = presets();
            c.value.add(s.at >= s.own ? presetName(*n, s.at - s.own) : "YOUR OWN");
            if (s.at >= 0) countTag(c.tag, s.at + 1, s.n);
            break;
        }
        case Place:
            c.label.add("PLACE");
            c.value.num(place_ + 1).add(" OF ").num(cap::kLaneFx);
            break;
        default: return false;
    }
    if (none != Toast::None && (b.id == Model || b.id == Preset)) {
        c.dis = true;
        c.why = none;
    }
    c.bar = c.dis ? 0.0f : bar(b);
    if (!c.dis && p_.lockOpen()) {
        c.dis = true;
        c.why = Toast::SetupNotLockable;
    }
    return true;
}

const char* SlotPages::needs(int k) const {
    const EffectDesc* const d = desc();
    if (!d || !d->needs || k < 0 || k >= d->nParams) return nullptr;
    int16_t v[cap::kFxValues];
    shown(v);
    for (int i = 0; i < d->nParams; ++i) v[i] = (int16_t)clampi(v[i], d->params[i].lo, d->params[i].hi);
    return d->needs(v, k);
}

const char* SlotPages::waitsFor(int knob) const {
    const uint8_t* const on = knob >= 0 && knob < cap::kPageKnobs && !choosing() ? knobs() : nullptr;
    return on ? needs(on[knob]) : nullptr;
}

float SlotPages::bar(const Bind& b) const {
    const EffectDesc* const d = desc();
    if (b.id >= Value && b.id < kTagEnd)
        return d && b.id - Value < d->nParams
            ? travelOf(d->params[b.id - Value], d->params[b.id - Value].hi, shown(b.id - Value))
            : -1.0f;
    int value, lo, hi;
    return place(b, value, lo, hi) && hi > lo ? (float)(value - lo) / (float)(hi - lo) : 0.0f;
}

bool SlotPages::place(const Bind& b, int& value, int& lo, int& hi) const {
    const EffectDesc* const d = desc();
    lo = 0;
    switch (b.id) {
        case Effect:
            value = pick_.at(shownAt());
            hi = count();
            return true;
        case Model:
            value = d ? record().v[MODEL] : 0;
            hi = d ? models(*d) - 1 : 0;
            return d && !dark_;
        case Preset: {
            const Presets s = presets();
            value = s.at < 0 ? 0 : s.at;
            hi = s.n - 1;
            return s.n && !dark_;
        }
        case Place:
            value = place_;
            hi = cap::kLaneFx - 1;
            return true;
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
    // the effect in place, not one still on its way; on another held lane, the same effect
    if (b.id >= Value && b.id < kTagEnd) {
        const EffectDesc* const e = desc();
        if (!e || b.id - Value >= e->nParams) return true;
        const int i = b.id - Value, lane = b.arg;
        if (p_.lockOpen()) {
            p_.lockTo(lockKey(i), (int16_t)turnedParam(e->params[i], e->params[i].hi, shown(i), d));
            return true;
        }
        Record* r = nullptr;
        if (lane == p_.ps.sel) r = &record();
        else
            for (int k = cap::kLaneFx - 1; k >= 0; --k)
                if (Record& has = at(lane, k); has.effect == e->id) r = &has;
        if (r) r->v[i] = (int16_t)turnedParam(e->params[i], e->params[i].hi, r->v[i], d);
        return true;
    }
    if (p_.lockOpen()) return true;
    if (visits(b.id)) {
        open();
        // UNDO takes back the whole visit
        if (b.id == Effect || (b.id != Place && !pick_.came(placeOf(record().effect)))) p_.undoing().name("EFFECT");
    }
    if (b.id != Effect) rest();
    if (dark_ && b.id != Effect) return true;   // not the one on show
    const EffectDesc* const e = desc();
    const int by = d > 0 ? 1 : -1;
    if (b.id == Effect || e) choice_ = b.id;
    switch (b.id) {
        case Effect: turnEffect(by); return true;
        case Model:
            if (e)
                record().v[MODEL] = (int16_t)clampi(record().v[MODEL] + by, e->params[MODEL].lo, e->params[MODEL].hi);
            return true;
        case Preset: {
            const Presets has = presets();
            if (!has.n) return true;
            if (has.n - has.own > e->nPresets) return true;
            const int to = has.at < 0 ? (d > 0 ? 0 : has.n - 1) : clampi(has.at + by, 0, has.n - 1);
            Record r = record();   // no preset moves WET
            memcpy(r.v + MODEL, (has.own && !to ? pick_.first()->r.v : e->presets[to - has.own].v) + MODEL,
                   sizeof(int16_t) * (e->nParams - MODEL));
            put(r);
            return true;
        }
        case Place: movePlace(clampi(place_ + by, 0, cap::kLaneFx - 1)); return true;
        default: return false;
    }
}

void SlotPages::turnEffect(int by) {
    const int from = pick_.at(shownAt()), to = clampi(from + by, 0, count());
    if (to == from) return;
    pick_.turn(to, p_.clock().nowMs());
    up_ = true;   // an empty place goes on choosing once it holds something
}

Record SlotPages::as(int to) const {
    if (to == placeOf(record().effect)) return record();
    if (const Held* const k = pick_.kept(to)) return k->r;
    Record r;
    fill(r, to ? fx::lane::at(to - 1)->id : core::kNoUnit);
    return r;
}

void SlotPages::rest() {
    if (!pick_.turning()) return;
    const int from = shownAt(), to = pick_.land();
    p_.dirty();
    if (to == from) return;
    p_.uncovers(to > from ? 1 : -1);
    dark_ = why(to) ? (int8_t)to : (int8_t)0;
    // what can't be had leaves the place as the hand found it
    const int lands = dark_ ? pick_.cameTo() : to;
    const Record next = as(lands);
    if (next.effect == record().effect) return;
    const int was = placeOf(record().effect);
    pick_.keep(was, held());
    keepLocks(was);
    put(next);
    if (const Held* const k = pick_.kept(lands)) giveBack(lands, *k);
    picked_ = next.effect;
    p_.undoing().more();
}

void SlotPages::fill(Record& r, UnitId effect) {
    r = Record{};
    r.effect = effect;
    const EffectDesc* const d = find(effect);
    if (!d) return;
    defaults(*d, r.v);
    if (d->nPresets) memcpy(r.v, d->presets[0].v, sizeof(int16_t) * d->nParams);
}

void SlotPages::movePlace(int to) {
    if (to == place_) return;
    slots(p_.ps.sel).swap(place_, to);
    place_ = last_[lane_] = (int8_t)to;
    seen_[lane_] = true;
}

void SlotPages::close() {
    if (dark_) {
        p_.say(why(dark_));
        p_.uncovers(placeOf(record().effect) > dark_ ? 1 : -1);
    } else if (!desc()) p_.say(Toast::NoEffectInPlace);
    up_ = false;
    leave();
    p_.dirty();
}

void SlotPages::level(bool on) {
    settle();
    rest();
    if (on) {
        up_ = true;
        choice_ = Effect;
        open();
        p_.dirty();
    } else if (desc() || dark_) close();   // an empty place goes on choosing
}

bool SlotPages::key(Key k) {
    settle();
    rest();
    const EffectDesc* const d = desc();
    switch (k) {
        case Key::Ok:
            if (choosing()) close();
            else switchOff();
            return true;
        case Key::Left:
        case Key::Right: setPlace((place_ + (k == Key::Right ? 1 : cap::kLaneFx - 1)) % cap::kLaneFx); return true;
        case Key::Clear: {
            if (p_.ps.lockOn) return false;
            if (!d) {
                p_.say(Toast::NoEffectInPlace);
                return true;
            }
            Record to;
            fill(to, d->id);
            const int16_t model = record().v[MODEL];
            for (int i = d->nPresets - 1; i >= 0; --i)
                if (d->presets[i].v[MODEL] == model) memcpy(to.v, d->presets[i].v, sizeof(int16_t) * d->nParams);
            to.v[MODEL] = model;
            if (!memcmp(to.v, record().v, sizeof to.v)) {
                p_.say(Toast::AlreadyDefaults);
                return true;
            }
            put(to);
            p_.say(Toast::FxReset, d->name);
            return true;
        }
        case Key::Copy:
            if (!d) {
                p_.say(Toast::NoEffectInPlace);
                return true;
            }
            copy_ = record();
            p_.say(Toast::EffectCopied, d->name);
            return true;
        case Key::Paste: {
            const EffectDesc* const has = find(copy_.effect);
            if (!has) {
                p_.say(Toast::NoEffectCopied);
                return true;
            }
            if (const ToastMsg no = why(placeOf(has->id)); no) {
                p_.say(no);
                return true;
            }
            leave();
            put(copy_);
            up_ = false;
            p_.say(Toast::EffectPasted, has->name, p_.ps.sel + 1);
            return true;
        }
        case Key::SongK: {   // a dark effect goes away, and with it what the visit did
            if (!dark_ || p_.ps.shift) return false;
            p_.uncovers(placeOf(record().effect) > dark_ ? 1 : -1);
            dark_ = 0;
            const Held now = held(), &was = *pick_.first();
            return !memcmp(&now.r, &was.r, sizeof now.r) && now.offIn == was.offIn;
        }
        default: return false;
    }
}

}   // namespace app
