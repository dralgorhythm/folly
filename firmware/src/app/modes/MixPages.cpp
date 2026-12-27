#include "app/modes/MixPages.h"

#include <string.h>

#include "app/CostBridge.h"
#include "app/FxKinds.h"
#include "app/FxParams.h"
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

const MixPages::Knob* MixPages::knobs(bool up) const {
    constexpr int16_t F = FxMode::FxParam, M = Model, L = B::Table;
    constexpr Knob none = {B::None, 0, nullptr};
    static constexpr Knob kNone[FxMode::kKnobs] = {none, none, none, none, none, none, none, none};
    static constexpr Knob kFilter[FxMode::kKnobs] = {{F, punch(kPunchAmount), nullptr}, {F, punch(kPunchReso), nullptr}, {M, 0, nullptr}, {F, punch(kPunchKeepLow), nullptr},
                                                     {F, punch(kPunchDrive), nullptr}, {F, punch(kPunchBits), nullptr}, {F, punch(kPunchRate), nullptr}, {F, punch(kPunchGritMix), nullptr}};
    static constexpr Knob kEq[2][FxMode::kKnobs] = {   // the lane's, and everything's: the same places, and a frequency under its level
        {{L, (int8_t)BD::LaneLow, nullptr}, {L, (int8_t)BD::LaneMid, nullptr}, {L, (int8_t)BD::LaneHigh, nullptr}, {L, (int8_t)BD::LaneTilt, nullptr},
         {L, (int8_t)BD::LaneLowFreq, nullptr}, {L, (int8_t)BD::LaneLowCut, nullptr}, {L, (int8_t)BD::LaneHighFreq, nullptr}, {L, (int8_t)BD::LaneWidth, nullptr}},
        {{F, punch(kPunchLow), nullptr}, {F, punch(kPunchMid), nullptr}, {F, punch(kPunchHigh), nullptr}, {F, punch(kPunchTilt), nullptr},
         {F, punch(kPunchLowFreq), nullptr}, {F, punch(kPunchLowCut), nullptr}, {F, punch(kPunchHighFreq), nullptr}, {F, punch(kPunchMonoLow), nullptr}}};
    static constexpr Knob kComp[] = {{F, comp(1), nullptr}, {F, comp(2), nullptr}, {F, comp(3), nullptr}, {F, comp(4), nullptr},
                                     {F, comp(7), nullptr}, {F, comp(5), nullptr}, {F, comp(kFxMost), nullptr}, {MixerMode::MixComp, 0, nullptr}};
    static constexpr Knob kPump[] = {{F, comp(kFxDuckSource), "PUSHED BY"}, {F, comp(kFxDuckRelease), "LENGTH"}, {F, comp(kFxFollow), nullptr}, {F, comp(kFxDuckDepth), "DEPTH"},
                                     {F, comp(kFxDuckAttack), "ATTACK"}, {F, comp(kFxDuckHold), "HOLD"}, {F, comp(kFxDuckTails), nullptr}, {L, (int8_t)BD::LanePump, nullptr}};
    constexpr Knob share = {L, (int8_t)BD::SendA, nullptr};   // the lane's send into this slot (bindings() names the slot)
    constexpr Knob named = {Preset, 0, nullptr};
    static constexpr Knob kSend[SLOT_EFFECTS][2][FxMode::kKnobs] = {   // count-ok: the page, and the upper row of the level above it (the lower one stays)
        {{{Time, 0, nullptr}, {F, delay(2), nullptr}, {F, delay(3), nullptr}, {F, delay(4), nullptr}, {F, delay(5), nullptr}, {F, delay(6), nullptr}, {F, delay(kFxCharacter), nullptr}, share},
         {{M, 0, nullptr}, named, none, {F, delay(kReturn), nullptr}, none, none, none, none}},
        {{{F, reverb(0), nullptr}, {F, reverb(1), nullptr}, {F, reverb(2), nullptr}, {F, reverb(3), nullptr}, {F, reverb(5), nullptr}, {F, reverb(6), nullptr}, {F, reverb(kFxCharacter), nullptr}, share},
         {{M, 0, nullptr}, named, {F, reverb(4), nullptr}, {F, reverb(kReturn), nullptr}, none, none, none, none}},
        {{{F, chorus(0), nullptr}, {F, chorus(1), nullptr}, {F, chorus(2), nullptr}, {F, chorus(3), nullptr}, {F, chorus(4), nullptr}, {F, chorus(5), nullptr}, {F, chorus(6), nullptr}, share},
         {{M, 0, nullptr}, named, none, {F, chorus(kReturn), nullptr}, none, none, none, none}}};
    static_assert(sizeof(kComp) == sizeof(kNone) && sizeof(kPump) == sizeof(kNone), "eight knobs a page");
    switch (page_) {
        case Filter: return kFilter;
        case LaneEq: case Eq: return kEq[(page_ == Eq) != over_];
        case Comp: return kComp;
        case Pump: return kPump;
        case SendA: case SendB: return kSend[view()][up];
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

int MixPages::off() const { return page_ == SendA || page_ == SendB ? view() : page_ == Pump ? (int)OFF_DUCK : page_ == Filter ? (int)OFF_PUNCH : page_ == Comp ? (int)OFF_COMP : (int)OFF_EQ; }

const char* MixPages::name() const {
    static const char* const kNames[PAGES] = {"MIX", "SCOPE", "EQ", "FILTER", "", "", "MIX", "EQ", "COMP", "PUMP"};
    return page_ == SendA || page_ == SendB ? fxViewName(view()) : kNames[page_];
}

void MixPages::title(Text& t) const {
    const Ground& g = p_.pattern();
    const bool dark = g.fxOff >> off() & 1;
    if (page_ == Pump && !dark && p_.curSound() == p_.project().fx.comp[kFxDuckSource]) {   // (it pushes the others, and has no PUMP itself)
        t.add("LANE ").num(p_.curSound() + 1).add(" PUMPS OTHERS");
        return;
    }
    t.add(name());
    if (models()) if (const char* const m = modelName(model()); strcmp(m, name())) t.add(GLYPH_DOT).add(m);
    if (dark) { t.add(GLYPH_DOT "OFF IN G").num((int)(&g - p_.project().grounds) + 1); return; }
    if (page_ == LaneEq) { t.add(GLYPH_DOT "LANE ").num(p_.curSound() + 1); return; }
    t.add(page_ == SendA || page_ == SendB ? GLYPH_DOT "EVERY LANE" : GLYPH_DOT "EVERYTHING");
}

int MixPages::models() const { return page_ == Filter ? kPunchModels : page_ == SendA || page_ == SendB ? fxKinds(p_.project().fx, slot()) : 0; }
int MixPages::model() const { return page_ == Filter ? clampi(p_.project().fx.punch[kPunchModel], 0, kPunchModels - 1) : fxKindNow(p_.project().fx, slot()); }
const char* MixPages::modelName(int i) const { return page_ == Filter ? fxDef(FX_PUNCH, kPunchModel).list[i] : fxKindName(fxKindAt(p_.project().fx, slot(), i)); }

int MixPages::presets() const { return page_ == SendA || page_ == SendB ? fxPresets(view()) : 0; }
int MixPages::preset() const { return fxPresetNow(p_.project().fx, view()); }
const char* MixPages::choiceName(int i) const { return presets_ ? fxPresetName(view(), i) : modelName(i); }

// Whether something goes into the send slot on show: a lane's send, a step's or a mover's, or DELAY through INTO REVERB
bool MixPages::fed() const {
    static_assert(cost::kFxDelay == 1 << SLOT_DELAY && cost::kFxReverb == 1 << SLOT_REVERB && cost::kFxChorus == 1 << SLOT_CHORUS, "an effect's bit is its place");
    const Project& pj = p_.project();
    return fxMaskOf(pj, 0) >> view() & 1 || fx_.stepsBring(kLockColour + (slot() ? engines::colour::REVERB : engines::colour::DELAY));
}

// The knob just turned is not heard while another stands at rest: name that one. (No lane with PUMP: FxMode says that)
void MixPages::whyNot(const Bind& b) const {
    constexpr int kDepth = 3;   // count-ok: its place in knobs()
    const FxSettings& fx = p_.project().fx;
    const auto rests = [&](int arg) { return !fx_.stepsBring(fx_.lockKey(arg)); };
    switch (page_) {
        case LaneEq: case Eq: {   // a corner is heard where the levels on its two sides differ
            const bool low = b.id == B::Table ? b.bd == BD::LaneLowFreq : b.arg == punch(kPunchLowFreq);
            if (!low && !(b.id == B::Table ? b.bd == BD::LaneHighFreq : b.arg == punch(kPunchHighFreq))) break;
            const Sound& so = p_.project().sounds[p_.curSound()];
            const int side = low ? 0 : 2;   // count-ok: LOW and HIGH, of LOW, MID, HIGH
            const auto level = [&](int k) { return page_ == Eq ? toneDb(fx.punch[kPunchLow + k]) : (float)so.colour[engines::colour::LOW + k]; };
            const auto still = [&](int k) { return page_ == Eq ? rests(punch(kPunchLow + k)) : !fx_.stepsBring(kLockColour + engines::colour::LOW + k) && !moved(so.movers, cap::kMovers, (uint8_t)(MTGT_LOW + k)); };
            if (level(side) == level(1) && still(side) && still(1)) p_.say(Toast::TurnFirst, low ? "LOW" : "HIGH");
            break;
        }
        case Filter:
            if ((b.arg == punch(kPunchReso) || b.arg == punch(kPunchKeepLow)) && !punchAmount(fx.punch[kPunchAmount]) && rests(punch(kPunchAmount))) p_.say(Toast::TurnFirst, name());
            else if (b.arg == punch(kPunchGritMix) && !fx.punch[kPunchDrive] && !fx.punch[kPunchBits] && !fx.punch[kPunchRate] && rests(punch(kPunchDrive)) && rests(punch(kPunchBits)) && rests(punch(kPunchRate))) p_.say(Toast::TurnFirst, fxDef(FX_PUNCH, kPunchDrive).name);
            break;
        case Comp:
            if (!fx.comp[0]) p_.say(Toast::TurnFirst, name());
            break;
        case Pump:
            if (b.arg != comp(kFxDuckDepth) && !fx.comp[kFxDuckDepth] && rests(comp(kFxDuckDepth))) p_.say(Toast::TurnFirst, knobs(false)[kDepth].label);
            break;
        case SendA: case SendB:
            if (!fed()) p_.say(Toast::NoLaneSends);
            break;
        default: break;
    }
}

bool MixPages::laneKnob(Page page, int i) { return page == Theatre || page == Scope || page == LaneEq || (i == FxMode::kKnobs - 1 && (page == Pump || page == SendA || page == SendB)); }

MixPages::Run MixPages::runOf(int page) {
    static constexpr Run kRuns[] = {{Theatre, 3, Place::Mix}, {Filter, 1, Place::Colour}, {SendA, 2, Place::Fx}, {Whole, 4, Place::Mix}};   // count-ok: the pages of each
    static_assert(kRuns[3].first + kRuns[3].n == PAGES, "every page is behind a key");
    const Run* r = kRuns;
    while (page >= r->first + r->n) ++r;
    return *r;
}

int MixPages::wholeOf(Place key) { return key == Place::Colour ? Filter : key == Place::Fx ? SendA : key == Place::Mix ? Whole : -1; }

void MixPages::open(int page) { open(page, page < page_ ? -1 : 1); }
void MixPages::open(int page, int way) {
    const Page was = page_;
    page_ = (Page)clampi(page, 0, PAGES - 1);
    if (page_ != was && p_.ps.mode == Mode::Mixer) p_.uncovers(way);
    up_ = presets_ = over_ = false;
    p_.dirty();
}

// The shared DELAY and REVERB keep LOW CUT where a lane's effects have it (a knob with one name keeps one place)
const uint8_t* MixPages::order() const {
    static constexpr uint8_t kSendOrder[FxMode::kKnobs] = {0, 1, 2, 3, 4, 6, 5, 7};
    return (page_ == SendA || page_ == SendB) ? kSendOrder : nullptr;
}

void MixPages::bindings(Bind b[8]) const {   // count-ok: ModeController::bindings signature
    const Knob* k = knobs(up_);
    for (int i = 0; i < FxMode::kKnobs; ++i) {
        if (i == kTop) k = knobs(false);
        if (k[i].id == B::None) continue;
        if (k[i].id == B::Table) { const BD bd = (BD)k[i].arg; setBind(b, i, bd == BD::SendA && slot() ? BD::SendB : bd, p_.curSound()); continue; }
        if (k[i].id == FxMode::FxParam && fxIgnored(p_.project().fx, FxMode::viewOf(k[i].arg), FxMode::indexOf(k[i].arg))) continue;   // (its model does not hear it)
        setBind(b, i, k[i].id, k[i].id == Model ? slot() : k[i].arg);
    }
}

// DELAY's TIME as it is heard: a step lock's, else the song's
int MixPages::tempo() const { return bpmOf(p_.project(), p_.pattern()); }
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
        c.bar = delayTimeBar(t, tempo());
        return true;
    }
    if (!fx_.describe(b, c)) return false;
    const char* own = knobs(up_ && i < kTop)[i].label;
    if (b.arg == punch(kPunchAmount)) own = modelName(model());   // the knob is what it does: FILTER, REPEAT, TAPE
    if (own) { c.label.clear(); c.label.add(own); }
    return true;
}

bool MixPages::apply(const Bind& b, int d) {
    bool took = true;
    if (b.id == Model) turnModel(d);
    else if (b.id == Preset) turnPreset(d);
    else if (b.id == Time) turnTime(d);
    else took = fx_.apply(b, d);
    if (took) whyNot(b);
    return took;
}

void MixPages::turnModel(int d) {
    presets_ = false;
    FxSettings& fx = p_.project().fx;
    const int now = model(), to = clampi(now + (d > 0 ? 1 : -1), 0, models() - 1);
    if (to == now) return;
    const AudioHold hold(p_.engine());
    if (page_ == Filter) setPunchModel(fx, to);
    else setFxKind(fx, slot(), fxKindAt(fx, slot(), to));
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
    const DelayTime was = timeNow(fx_), to = delayTimeTurned(was, d, tempo());
    if (to.time != was.time) fx_.put(delay(1), to.time);
    if (to.mode != was.mode) fx_.put(delay(0), to.mode);
}

bool MixPages::gap(const Bind& b, float& g) const {
    if (b.id == Preset) { g = 1.0f / (float)(presets() - 1); return true; }
    if (b.id == Model) { g = 1.0f / (float)(models() - 1); return true; }
    if (b.id == Time) {
        const DelayTime t = timeNow(fx_);
        g = delayTimeBar(delayTimeTurned(t, 1, tempo()), tempo()) - delayTimeBar(t, tempo());
        if (g <= 0.0f) g = delayTimeBar(t, tempo()) - delayTimeBar(delayTimeTurned(t, -1, tempo()), tempo());
        return true;
    }
    return fx_.gap(b, g);
}

float MixPages::bar(const Bind& b) const {
    if (b.id == Model) return (float)model() / (float)(models() - 1);
    if (b.id == Preset) return preset() < 0 ? 0.0f : (float)preset() / (float)(presets() - 1);
    if (b.id == Time) return delayTimeBar(timeNow(fx_), tempo());
    return fx_.bar(b);
}

const void* MixPages::value(const Bind& b) const { return fx_.value(b.id == Time ? Bind::of(FxMode::FxParam, delay(1)) : b); }   // (TIME in the MODE it is in)

bool MixPages::key(Key k) {
    if (!beside()) return false;
    switch (k) {
        case Key::Ok:
            if (p_.ps.shift) fx_.switchOff(off(), name());
            else if (level()) { up_ = !up_; presets_ = false; p_.dirty(); }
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
    if (page_ == LaneEq) {
        namespace colour = engines::colour;
        constexpr uint8_t kOwn[] = {colour::LOW, colour::MID, colour::HIGH, colour::LOW_FREQ, colour::HIGH_FREQ, colour::LOW_CUT, colour::TILT, colour::WIDTH};
        int16_t* const own = p_.project().sounds[p_.curSound()].colour;
        bool fresh = true;
        for (const uint8_t i : kOwn) fresh = fresh && own[i] == colour::kParamDefs[i].def;
        if (fresh) { p_.say(Toast::AlreadyDefaults); return; }
        p_.undoing().name("EQ RESET");
        {
            const AudioHold hold(p_.engine());
            for (const uint8_t i : kOwn) own[i] = colour::kParamDefs[i].def;
        }
        p_.say(Toast::FxReset, name());
        return;
    }
    static constexpr struct { uint8_t from, n, from2, n2, from3, n3; } kOf[PAGES] = {   // count-ok: the page's stretches of its effect's values
        {0, 0, 0, 0, 0, 0},
        {0, 0, 0, 0, 0, 0},
        {0, 0, 0, 0, 0, 0},
        {kPunchAmount, 2, kPunchDrive, 3, kPunchKeepLow, 2},   // count-ok: AMOUNT and RESO; DRIVE, BITS and RATE; KEEP LOW and GRIT MIX
        {0, kFxParams, 0, 0, 0, 0},
        {0, kFxParams, 0, 0, 0, 0},
        {0, 0, 0, 0, 0, 0},
        {kPunchLow, 3, kPunchLowFreq, 5, 0, 0},   // count-ok: LOW, MID, HIGH; the two corners, LOW CUT, TILT and MONO LOW
        {0, kFxParams, kFxMost, 1, 0, 0},
        {kFxDuckDepth, kFxMost - kFxDuckDepth, kFxDuckAttack, 3, 0, 0}};   // count-ok: ATTACK, HOLD, TAILS
    const int v = view(), count = fxValueCount(v);
    const auto& of = kOf[page_];
    int16_t to[kPunchValues > kCompValues ? kPunchValues : kCompValues];
    FxSettings def;
    defaultFx(def);
    def.comp[kFxFollow] = (int16_t)fxMax(fxDef(FX_COMP, kFxFollow));   // (as a new song: app/FactoryProjects.cpp)
    int16_t* const now = fxValues(p_.project().fx, v, 0);
    const int16_t* const fresh = fxValues(def, v, 0);
    for (int i = 0; i < count; ++i) to[i] = (i >= of.from && i < of.from + of.n) || (i >= of.from2 && i < of.from2 + of.n2) || (i >= of.from3 && i < of.from3 + of.n3) ? fresh[i] : now[i];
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
