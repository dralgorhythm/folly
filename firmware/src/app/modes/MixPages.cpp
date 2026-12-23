#include "app/modes/MixPages.h"

#include <string.h>

#include "app/FxKinds.h"
#include "app/FxPresets.h"
#include "app/Panel.h"
#include "app/Picker.h"
#include "app/Toasts.h"
#include "app/modes/FxMode.h"
#include "app/modes/MixerMode.h"

namespace app {

// A place on a page: whose knob it is, which, and what the page calls it (null: as it calls itself).
struct MixPages::Knob {
    int16_t id;   // B::None: nothing here; B::Table: a row of the shared field table, `arg` is the BD, of the lane on show
    int8_t arg;
    const char* label;
};

namespace {
constexpr int kTop = 4;                  // count-ok: the top row, which the level above takes
constexpr int kReturn = kFxParams - 1;   // a send's last value
constexpr int8_t at(int view, int i) { return (int8_t)FxMode::pack(view, i); }
constexpr int8_t delay(int i) { return at(FX_DELAY, i); }
constexpr int8_t reverb(int i) { return at(FX_REVERB, i); }
constexpr int8_t chorus(int i) { return at(FX_CHORUS, i); }
constexpr int8_t comp(int i) { return at(FX_COMP, i); }
constexpr int8_t punch(int i) { return at(FX_PUNCH, i); }
}  // namespace

const MixPages::Knob* MixPages::knobs() const {
    constexpr int16_t F = FxMode::FxParam, M = Model, L = B::Table;
    constexpr Knob none = {B::None, 0, nullptr};
    static constexpr Knob kNone[FxMode::kKnobs] = {none, none, none, none, none, none, none, none};
    static constexpr Knob kFilter[2][FxMode::kKnobs] = {   // count-ok: the page, and the level above it (so do the sends)
        {{F, punch(kPunchAmount), nullptr}, {F, punch(kPunchReso), nullptr}, none, none, {F, punch(kPunchDrive), nullptr}, {F, punch(kPunchBits), nullptr}, {F, punch(kPunchRate), nullptr}, none},
        {{M, 0, nullptr}, none, none, none, none, none, none, none}};
    static constexpr Knob kEq[] = {{L, (int8_t)BD::LaneLow, nullptr}, {L, (int8_t)BD::LaneMid, nullptr}, {L, (int8_t)BD::LaneHigh, nullptr}, none, {F, punch(kPunchLow), nullptr}, {F, punch(kPunchMid), nullptr}, {F, punch(kPunchHigh), nullptr}, none};   // the lane's, and under them everything's
    static constexpr Knob kComp[] = {{F, comp(1), nullptr}, {F, comp(2), nullptr}, {F, comp(3), nullptr}, {F, comp(4), nullptr},
                                     {F, comp(7), "LOW CUT"}, {F, comp(5), "MAKE-UP"}, none, {MixerMode::MixComp, 0, nullptr}};
    static constexpr Knob kPump[] = {{F, comp(kFxDuckSource), "PUSHED BY"}, {F, comp(kFxDuckRelease), "LENGTH"}, {F, comp(kFxFollow), nullptr}, {F, comp(kFxDuckDepth), "DEPTH"},
                                     none, none, none, {L, (int8_t)BD::LanePump, nullptr}};
    constexpr Knob share = {L, (int8_t)BD::SendA, nullptr};   // the lane's send into this slot (bindings() names the slot)
    constexpr Knob named = {Preset, 0, nullptr};
    static constexpr Knob kSend[SLOT_EFFECTS][2][FxMode::kKnobs] = {   // count-ok: as above
        {{{Time, 0, nullptr}, {F, delay(2), nullptr}, {F, delay(3), nullptr}, {F, delay(4), nullptr}, {F, delay(5), nullptr}, {F, delay(6), "LOW CUT"}, {F, delay(kFxCharacter), nullptr}, share},
         {{M, 0, nullptr}, named, none, {F, delay(kReturn), nullptr}, none, none, none, none}},
        {{{F, reverb(0), nullptr}, {F, reverb(1), nullptr}, {F, reverb(2), nullptr}, {F, reverb(3), nullptr}, {F, reverb(5), nullptr}, {F, reverb(6), nullptr}, {F, reverb(kFxCharacter), nullptr}, share},
         {{M, 0, nullptr}, named, {F, reverb(4), nullptr}, {F, reverb(kReturn), nullptr}, none, none, none, none}},
        {{{F, chorus(0), nullptr}, {F, chorus(1), nullptr}, {F, chorus(2), nullptr}, {F, chorus(3), nullptr}, {F, chorus(4), nullptr}, {F, chorus(5), nullptr}, {F, chorus(6), "LOW CUT"}, share},
         {{M, 0, nullptr}, named, none, {F, chorus(kReturn), nullptr}, none, none, none, none}}};
    static_assert(sizeof(kEq) == sizeof(kNone) && sizeof(kComp) == sizeof(kNone) && sizeof(kPump) == sizeof(kNone), "eight knobs a page");
    switch (page_) {
        case Filter: return kFilter[up_];
        case Eq: return kEq;
        case Comp: return kComp;
        case Pump: return kPump;
        case SendA: case SendB: return kSend[view()][up_];
        default: return kNone;
    }
}

int MixPages::view() const {
    switch (page_) {
        case Comp: case Pump: return FX_COMP;
        case SendA: case SendB: return clampi(p_.project().fx.slots[slot()], 0, SLOT_EFFECTS - 1);
        default: return FX_PUNCH;
    }
}

int MixPages::off() const { return page_ == SendA || page_ == SendB ? view() : page_ == Pump ? (int)OFF_DUCK : page_ == Filter ? (int)OFF_PUNCH : -1; }

const char* MixPages::name() const {
    static const char* const kNames[PAGES] = {"MIX", "FILTER", "EQ", "COMP", "PUMP", "", ""};
    return page_ == SendA || page_ == SendB ? fxViewName(view()) : kNames[page_];
}

void MixPages::title(Text& t) const {
    if (page_ == Pump && p_.curSound() == p_.project().fx.comp[kFxDuckSource]) {   // (it pushes the others, and has no PUMP itself)
        t.add("LANE ").num(p_.curSound() + 1).add(" PUMPS OTHERS");
        return;
    }
    t.add(name());
    if (models()) if (const char* const m = modelName(model()); strcmp(m, name())) t.add(GLYPH_DOT).add(m);
    if (const Ground& g = p_.pattern(); off() >= 0 && g.fxOff >> off() & 1) { t.add(GLYPH_DOT "OFF IN G").num((int)(&g - p_.project().grounds) + 1); return; }
    if (page_ == Eq) return;   // its upper row is the lane's
    t.add(page_ == SendA || page_ == SendB ? GLYPH_DOT "EVERY LANE" : GLYPH_DOT "EVERYTHING");
}

int MixPages::models() const { return page_ == Filter ? kPunchModels : page_ == SendA || page_ == SendB ? fxKinds(p_.project().fx, slot()) : 0; }
int MixPages::model() const { return page_ == Filter ? clampi(p_.project().fx.punch[kPunchModel], 0, kPunchModels - 1) : fxKindNow(p_.project().fx, slot()); }
const char* MixPages::modelName(int i) const { return page_ == Filter ? fxDef(FX_PUNCH, kPunchModel).list[i] : fxKindName(fxKindAt(p_.project().fx, slot(), i)); }

int MixPages::presets() const { return page_ == SendA || page_ == SendB ? fxPresets(view()) : 0; }
int MixPages::preset() const { return fxPresetNow(p_.project().fx, view()); }
const char* MixPages::choiceName(int i) const { return presets_ ? fxPresetName(view(), i) : modelName(i); }

const char* MixPages::waitsFor(int knob) const {
    constexpr int kReso = 1, kDepth = 3, kAmount = FxMode::kKnobs - 1;   // count-ok: where knobs() has them
    const FxSettings& fx = p_.project().fx;
    if (up_) return nullptr;
    switch (page_) {
        case Filter: return knob == kReso && !fx.punch[kPunchModel] && !punchAmount(fx.punch[kPunchAmount]) ? "TURN FILTER TO HEAR RESO" : nullptr;
        case Comp: return knob != kAmount && !fx.comp[0] ? "TURN COMP TO HEAR THIS" : nullptr;   // (its ACTIVE)
        case Pump: return knob != kDepth && !fx.comp[kFxDuckDepth] ? "TURN DEPTH TO HEAR THIS" : nullptr;
        default: return nullptr;
    }
}

bool MixPages::laneKnob(Page page, int i) { return page == Theatre ? i < kTop : page == Eq ? i < kTop - 1 : i == FxMode::kKnobs - 1 && (page == Pump || page == SendA || page == SendB); }

void MixPages::open(int page) {
    const Page was = page_;
    page_ = (Page)clampi(page, 0, PAGES - 1);
    if (page_ != was && p_.ps.mode == Mode::Mixer) p_.uncovers(page_ == (was + 1) % PAGES ? 1 : -1);
    up_ = presets_ = false;
    p_.dirty();
}

void MixPages::bindings(Bind b[8]) const {   // count-ok: ModeController::bindings signature
    const Knob* const k = knobs();
    for (int i = 0; i < FxMode::kKnobs; ++i) {
        if (k[i].id == B::None) continue;
        if (k[i].id == B::Table) { const BD bd = (BD)k[i].arg; setBind(b, i, bd == BD::SendA && slot() ? BD::SendB : bd, p_.curSound()); continue; }
        if (k[i].id == FxMode::FxParam && fxIgnored(p_.project().fx, FxMode::viewOf(k[i].arg), FxMode::indexOf(k[i].arg))) continue;   // (its model does not hear it)
        setBind(b, i, k[i].id, k[i].id == Model ? slot() : k[i].arg);
    }
}

// DELAY's TIME as it is heard: a step lock's, else the song's
static DelayTime timeNow(const FxMode& fx) { return {(int16_t)fx.shown(delay(0)), (int16_t)fx.shown(delay(1))}; }

bool MixPages::describe(const Bind& b, int i, Cell& c) const {
    c.col = kEverything;
    if (b.id == Model) {
        c.label.add("MODEL");
        c.value.add(modelName(model()));
        countTag(c.tag, model() + 1, models());
        c.bar = bar(b);
        return true;
    }
    if (b.id == Preset) {
        c.label.add("PRESET");
        c.value.add(preset() < 0 ? "YOUR OWN" : fxPresetName(view(), preset()));
        if (preset() >= 0) countTag(c.tag, preset() + 1, presets());
        c.bar = bar(b);
        return true;
    }
    if (b.id == Time) {
        const DelayTime t = timeNow(fx_);
        c.label.add("TIME");
        if (t.mode) formatFx(c.value, fxDef(FX_DELAY, 0), t.mode);
        else formatFx(c.value, fxDef(FX_DELAY, 1), t.time);
        c.bar = delayTimeBar(t);
        return true;
    }
    if (!fx_.describe(b, c)) return false;
    const char* own = knobs()[i].label;
    if (b.arg == punch(kPunchAmount)) own = modelName(model());   // the knob is what it does: FILTER, REPEAT, TAPE
    if (own) { c.label.clear(); c.label.add(own); }
    return true;
}

bool MixPages::apply(const Bind& b, int d) {
    if (b.id == Model) { turnModel(d); return true; }
    if (b.id == Preset) { turnPreset(d); return true; }
    if (b.id == Time) { turnTime(d); return true; }
    return fx_.apply(b, d);
}

void MixPages::turnModel(int d) {
    presets_ = false;
    FxSettings& fx = p_.project().fx;
    const int now = model(), to = clampi(now + (d > 0 ? 1 : -1), 0, models() - 1);
    if (to == now) return;
    if (page_ == Filter) { fx.punch[kPunchModel] = (int16_t)to; p_.dirty(); return; }
    const AudioHold hold(p_.engine());
    setFxKind(fx, slot(), fxKindAt(fx, slot(), to));
    p_.uncovers(to > now ? 1 : -1);   // (and the knobs follow it)
}

// From knobs of the player's own, the first turn takes the nearest end: right the mildest, left the wildest
void MixPages::turnPreset(int d) {
    presets_ = true;
    p_.dirty();
    const int now = preset(), last = presets() - 1, to = now < 0 ? (d > 0 ? 0 : last) : clampi(now + (d > 0 ? 1 : -1), 0, last);
    if (to == now) return;
    const AudioHold hold(p_.engine());
    setFxPreset(p_.project().fx, view(), to);
}

void MixPages::turnTime(int d) {
    const DelayTime was = timeNow(fx_), to = delayTimeTurned(was, d);
    if (to.time != was.time) fx_.put(delay(1), to.time);
    if (to.mode != was.mode) fx_.put(delay(0), to.mode);
}

bool MixPages::gap(const Bind& b, float& g) const {
    if (b.id == Preset) { g = 1.0f / (float)(presets() - 1); return true; }
    if (b.id == Model) { g = 1.0f / (float)(models() - 1); return true; }
    if (b.id == Time) {
        const DelayTime t = timeNow(fx_);
        g = delayTimeBar(delayTimeTurned(t, 1)) - delayTimeBar(t);
        if (g <= 0.0f) g = delayTimeBar(t) - delayTimeBar(delayTimeTurned(t, -1));
        return true;
    }
    return fx_.gap(b, g);
}

float MixPages::bar(const Bind& b) const {
    if (b.id == Model) return (float)model() / (float)(models() - 1);
    if (b.id == Preset) return preset() < 0 ? 0.0f : (float)preset() / (float)(presets() - 1);
    if (b.id == Time) return delayTimeBar(timeNow(fx_));
    return fx_.bar(b);
}

bool MixPages::key(Key k) {
    if (page_ == Theatre) return false;
    switch (k) {
        case Key::Ok:
            if (p_.ps.shift) {
                if (off() >= 0) fx_.switchOff(off(), name());
                else p_.say(Toast::NothingToSave);
            } else if (models()) { up_ = !up_; presets_ = false; p_.dirty(); }
            else p_.say(Toast::NothingToPick);
            return true;
        case Key::Clear:
            if (p_.ps.shift) return false;   // (SHIFT + CLEAR says where UNDO is)
            reset();
            return true;
        default: return false;
    }
}

// CLEAR: what the title names, as a new song has it, but for its MODEL. The lane's own share stays: it is the lane's.
void MixPages::reset() {
    static constexpr struct { uint8_t from, n, from2, n2; } kOf[PAGES] = {   // count-ok: the page's one or two stretches of its effect's values
        {0, 0, 0, 0},
        {kPunchAmount, 2, kPunchDrive, 3},   // count-ok: AMOUNT and RESO; DRIVE, BITS and RATE
        {kPunchLow, 3, 0, 0},                // count-ok: LOW, MID, HIGH
        {0, kFxParams, 0, 0},
        {kFxDuckDepth, kCompValues - kFxDuckDepth, 0, 0},
        {0, kFxParams, 0, 0},
        {0, kFxParams, 0, 0}};
    const int v = view(), count = fxValueCount(v);
    const auto& of = kOf[page_];
    int16_t to[kPunchValues > kCompValues ? kPunchValues : kCompValues];
    FxSettings def;
    defaultFx(def);
    def.comp[kFxFollow] = (int16_t)fxMax(fxDef(FX_COMP, kFxFollow));   // (as a new song: app/FactoryProjects.cpp)
    int16_t* const now = fxValues(p_.project().fx, v, 0);
    const int16_t* const fresh = fxValues(def, v, 0);
    for (int i = 0; i < count; ++i) to[i] = (i >= of.from && i < of.from + of.n) || (i >= of.from2 && i < of.from2 + of.n2) ? fresh[i] : now[i];
    if (v == FX_DELAY || v == FX_REVERB) to[kFxCharacter] = (int16_t)fxCharacterDefault(v, now[kFxModel]);
    if (!memcmp(now, to, sizeof(int16_t) * (size_t)count)) { p_.say(Toast::AlreadyDefaults); return; }
    Str<40> lab;
    lab.add(name()).add(" RESET");
    p_.undoing().name(lab.c_str());
    {
        const AudioHold hold(p_.engine());   // (all of them change together)
        memcpy(now, to, sizeof(int16_t) * (size_t)count);
    }
    p_.say(Toast::FxReset, name());
}

}  // namespace app
