#include "app/KeysTrial.h"
#include "app/Toasts.h"
#include "app/Ui.h"

// The trial of other shift keys (app/KeysTrial.h).
#if DBOY_KEYS_TRIAL
namespace app {

void Ui::setKeys(uint8_t trial) {
    ps.keys = trial & keytrial::kNew ? trial : 0;
    ps.knobKey = false;
    trial_ = KeysTrial{};
    handDown_ = deckDown_ = false;
    dirty();
}

// The page on show has a level above its knobs: which effect, which World
bool Ui::levelAbove() const {
    return ps.keys && !(ps.lockOn && ps.mode != Mode::World) && (ps.mode == Mode::World || ps.mode == Mode::Fx || (ps.mode == Mode::Mixer && mixPages().page() != MixPages::Theatre && mixPages().models()));
}
bool Ui::levelOpen() const { return ps.mode == Mode::World ? worldMode_.choosing() : ps.mode == Mode::Fx ? slotPages_.choosing() : mixPages().choosing(); }
void Ui::openLevel(bool on) {
    if (ps.mode == Mode::World) worldMode_.level(on);
    else if (ps.mode == Mode::Fx) slotPages_.level(on);
    else mixerMode_.level(on);
    dirty();
}
int Ui::levelPage() const { return (int)ps.mode << 8 | face(); }

// The knob key down: the level above is there at once, and nobody waits to see whether it was a tap.
void Ui::knobKeyDown() {
    ps.knobKey = true;
    trial_.knobAt = clock_.nowMs();
    trial_.used = ps.shift;
    trial_.opened = levelAbove() && !levelOpen();
    trial_.page = levelPage();
    if (trial_.opened) openLevel(true);
    layers();
    dirty();
}

// Up: a tap leaves the level open, or closes one that was; a hold gives back what it opened. MIX's gold layer and the big steps are only ever held:
// a tap by accident must not turn the whole mix.
void Ui::knobKeyUp() {
    if (!ps.knobKey) return;
    ps.knobKey = false;
    const bool tap = !trial_.used && clock_.nowMs() - trial_.knobAt < keytrial::kTapMs && !(ps.keys & keytrial::kBarsUp);
    if (levelAbove() && trial_.page == levelPage() && levelOpen() && trial_.opened != tap) openLevel(false);
    layers();
    dirty();
}

bool Ui::groundsHeld() const { return trial_.grounds && (trial_.homeWaits || clock_.nowMs() - trial_.groundsAt >= keytrial::kGroundsMs); }

// L: HOME on the press, as ever; held on, the lane keys are the Grounds, and one of them brings the page back. On DECK's song HOME waits for the
// release, as the song's slots are typed there.
void Ui::homeKeyDown() {
    trial_.grounds = true;
    trial_.rolled = -1;
    laneDown_ = false;   // (held, it is the Grounds, however long)
    trial_.groundsAt = clock_.nowMs();
    trial_.shown = false;
    trial_.homeWaits = onSong();
    trial_.typed = false;
    trial_.mode = ps.mode;
    trial_.soundPage = ps.page;
    if (!trial_.homeWaits) pressKey(Key::Lane);
    dirty();
}
void Ui::homeKeyUp() {
    if (!trial_.grounds) return;
    trial_.grounds = false;
    const int rolled = trial_.rolled;
    trial_.rolled = -1;
    dirty();
    if (rolled >= 0) { layerDown(rolled); return; }   // L was a tap, and the next key came early: HOME, and that lane
    if (trial_.homeWaits && !trial_.typed && onSong()) pressKey(Key::Lane);
}
// A lane key within the quarter second after L: a Ground if it comes up first (or L is held on), the lane if L does
void Ui::rolledDown(int i) {
    if (trial_.rolled >= 0) groundKey(trial_.rolled);   // (two of them: L is held)
    trial_.rolled = (int8_t)i;
}
void Ui::groundKey(int i) {
    if (!trial_.typed && !trial_.homeWaits && ps.mode == Mode::Play && trial_.mode != Mode::Play && trial_.mode != Mode::Save && trial_.mode != Mode::Record)
        setMode(trial_.mode, trial_.soundPage);
    trial_.typed = true;
    if (tp_.playing || onSong()) rowKey(i);   // (stopped on the song: typed into it; while the song plays it says why not)
    else selectPattern(i);
}

// How many values a knob has: 0, one a click whatever the hand does; kGlide, it has no stops
float Ui::valuesOf(int enc) const {
    if (modDown_ && !temp_.byHand()) return keytrial::kMover;
    Bind all[8];   // count-ok: the eight knobs
    bindings(all);
    const Bind& b = all[enc];
    const auto is = [&](Mode m, int id) { return ps.mode == m && b.id == id; };
    if (ps.knobKey && (b.id == B::Folder || is(Mode::ProjectM, ProjectMode::CardSlot) || is(Mode::Source, SourceMode::Pick))) return 0.0f;   // (the next folder, the next shelf, a phrase now)
    if (is(Mode::Browse, BrowseMode::Bright) || is(Mode::Browse, BrowseMode::Length)) return 0.0f;   // (the next sound that way)
    // knobs that go round, or that do not say how many they have
    if (is(Mode::Source, SourceMode::EuRotate)) return (float)lane().len;
    if (is(Mode::Source, SourceMode::Rotate)) return (float)cap::kPhraseSteps;
    if (is(Mode::Source, SourceMode::Pick) || is(Mode::World, WorldMode::Seed)) return keytrial::kGlide;
    if (is(Mode::ProjectM, ProjectMode::NameChar) || is(Mode::Save, SaveMode::SvChar) || (is(Mode::Browse, BrowseMode::BrowseLane) && browseMode_.naming())) return keytrial::kLetters;
    float stop = 0.0f;
    if (placeOf(b, &stop) < 0.0f) return 0.0f;
    if (stop > 0.0f) return 1.0f / stop;
    int v = 0, lo = 0, hi = 0;
    if (controller().place(b, v, lo, hi) && (float)(hi - lo) < keytrial::kGlide) return (float)(hi - lo);
    if (ps.mode == Mode::Movers) return (float)(hi - lo) / (float)MoversMode::kDetent;
    if (b.id == B::Table) { const BindDesc& e = bindDesc(b.bd); return (float)(bindHi(e, bindCtx(b)) - e.lo) / (float)e.mul; }
    return keytrial::kGlide;
}
// Knobs that take only which way they are turned: a click worth several is that many of them. (The rest take the turn whole: SOURCE's LEAN and LILT
// stop in the middle of one, and DECK's ROUND deals once.)
bool Ui::stepped(int enc) const {
    Bind all[8];   // count-ok: the eight knobs
    bindings(all);
    const Bind& b = all[enc];
    switch (b.id) {
        case B::Length: case B::Hits: return true;
        case B::Root: return isSamplerPart(ps.sel);
        case B::Table: return !(bindDesc(b.bd).flags & BF_FINE) || b.bd == BD::Note;
        default: break;
    }
    switch (ps.mode) {
        case Mode::Browse: return b.id == BrowseMode::Scroll || b.id == BrowseMode::Scroll3;
        case Mode::Source: return b.id == SourceMode::Rotate || b.id == SourceMode::EuRotate || b.id == SourceMode::Pick;
        case Mode::Step: return b.id == StepMode::StepPlays || b.id == StepMode::StepSlice || b.id == B::StepSample;
        case Mode::Song: return deckFace_ == kDeckTable ? b.id == TableMode::HandCard : b.id == RowMode::StarterPick || b.id == RowMode::SlotKit;
        case Mode::ProjectM: return b.id == ProjectMode::CardSlot;
        case Mode::Sound: { float stop = 0.0f; placeOf(b, &stop); return stop > 0.0f; }
        default: return false;
    }
}
float Ui::bigStep(int enc) const {
    const float w = valuesOf(enc) / keytrial::kTurnSteps;
    return w <= 1.0f ? 1.0f : w > keytrial::kMostStep ? keytrial::kMostStep : w;
}
float Ui::quickStep(int enc) const {
    const float w = bigStep(enc);
    if (!tp_.playing || modDown_ || w <= keytrial::kPlayingTempo) return w;
    Bind all[8];   // count-ok: the eight knobs
    bindings(all);
    return all[enc].id == B::Table && all[enc].bd == BD::Tempo ? keytrial::kPlayingTempo : w;
}

void Ui::keysTick() {
    if (ps.knobKey && trial_.page != levelPage()) {   // held onto another page: up a level there too
        trial_.page = levelPage();
        trial_.used = true;
        trial_.opened = levelAbove() && !levelOpen();
        if (trial_.opened) openLevel(true);
        dirty();
    }
    if (trial_.rolled >= 0 && trial_.verb != Key::Count) {
        if (clock_.nowMs() - trial_.verbAt >= keytrial::kGroundsMs) { const int i = trial_.rolled; trial_.rolled = -1; verbLane(i); }
    } else if (trial_.rolled >= 0 && groundsHeld()) { const int i = trial_.rolled; trial_.rolled = -1; groundKey(i); }
    if (groundsHeld() != trial_.shown) { trial_.shown = !trial_.shown; dirty(); }
}

// ---- a page as it was, and back to it
Ui::Spot Ui::spot() const {
    Spot s;
    s.mode = ps.mode; s.page = ps.page; s.face = face(); s.cursor = ps.cursor; s.stepPage = ps.stepPage; s.sel = ps.sel;
    s.lock = ps.lockOn; s.lockPat = ps.lockPat; s.lockIdx = ps.lockIdx;
    return s;
}
void Ui::goTo(const Spot& s) {
    const Mode m = s.mode == Mode::Save || s.mode == Mode::Record || s.mode == Mode::Browse ? Mode::Play : s.mode;   // (what was half done there is over)
    soundMode_.endEdit();
    if (m == Mode::Fx) slotPages_.entered();
    if (m == Mode::World) worldMode_.entered();
    if (m == Mode::Song) setDeckFace(s.face);
    setMode(m, s.page);
    if (m == Mode::Step) stepMode_.setFace(s.face);
    else if (m == Mode::Fx) slotPages_.setPlace(s.face);
    else if (m == Mode::Mixer) mixerMode_.setFace(s.face);
    else if (m == Mode::Info) harmonyMode_.setFace(s.face);
    else if (m == Mode::Source) sourceMode_.setFace(s.face);
    else if (m == Mode::Movers) moversMode_.setFace(s.face);
    ensurePage();
    turnEnc_ = -1;   // (the capsule that lit was the other page's)
    if (ps.sel == s.sel) { ps.cursor = s.cursor; ps.stepPage = s.stepPage; }
    fixPage();
    if (s.lock && ps.sel == s.sel && tp_.pat == s.lockPat && PanelState::modeHoldsLock(m)) ps.openLock(s.lockPat, s.sel, s.lockIdx);
    dirty();
}

// A key of the three upper rows opens its page on the press. Something used on it while it is held: it was only borrowed, and letting go brings back
// the page under it. PROJECTS and SOUNDS are not lent: a song or a sound loaded there belongs to no page that was before.
bool Ui::borrowKeyDown(Key k) {
    const ViewRow* v = viewOfKey(k);
    if (!v || (v->place != Place::Mix && v->place != Place::World && v->place != Place::Source && v->place != Place::Step && v->place != Place::Excite && v->place != Place::Body && v->place != Place::Colour)) return false;
    const Spot under = spot(), back = trial_.back;
    const Place was = place();
    pressKey(k);
    if (was == v->place || place() != v->place) return true;
    trial_.borrow = k;
    trial_.borrowUsed = false;
    trial_.borrowAt = clock_.nowMs();
    trial_.from = under;
    trial_.fromBack = back;
    return true;
}
void Ui::borrowKeyUp(Key k) {
    if (k != trial_.borrow) return;
    trial_.borrow = Key::Count;
    const ViewRow* v = viewOfKey(k);
    if (!trial_.borrowUsed || !v || place() != v->place) return;   // (another page was opened from it)
    const uint32_t now = clock_.nowMs();
    trial_.spent = now - turnAt_ < keytrial::kSpentMs ? turnEnc_ : (int8_t)-1;
    trial_.spentAt = now;
    goTo(trial_.from);
    trial_.back = trial_.fromBack;
}
// The hand still turns as the page goes: what is left of that turn was not meant for the page that comes back.
bool Ui::turnSpent(int enc) {
    if (trial_.spent != enc) return false;
    const uint32_t now = clock_.nowMs();
    if (now - trial_.spentAt >= keytrial::kSpentMs) { trial_.spent = -1; return false; }
    trial_.spentAt = now;
    return true;
}

// ---- C, P, the small ring and the dot: a tap works on the lane picked, held they work on the lanes whose keys are pressed
bool Ui::verbHere(Key k) const {
    if (!ps.keys || ps.shift || ps.held.on || popover() || peek_ != Key::Count) return false;
    if (ps.mode == Mode::Song || ps.mode == Mode::Browse || ps.mode == Mode::ProjectM || ps.mode == Mode::Save || ps.mode == Mode::Record) return false;   // (these keys have their own things there)
    if (k == Key::Add && temp_.byHand()) return false;   // (TEMP held: it keeps the turns, now)
    return !(k == Key::Clear && ps.lockOn);
}
const char* Ui::verbName() const {
    switch (trial_.verb) {
        case Key::Copy: return "COPY";
        case Key::Paste: return "PASTE";
        case Key::Clear: return "CLEAR";
        case Key::Add: return "PRINT";
        default: return nullptr;
    }
}
void Ui::verbKeyDown(Key k) {
    if (trial_.rolled >= 0 && trial_.verb != Key::Count) verbLane(trial_.rolled);
    trial_.rolled = -1;
    trial_.verbDid = false;
    trial_.verbAt = clock_.nowMs();
    trial_.verb = k;   // (the last one pressed has the lane keys; another still held does nothing more)
    trial_.verbUsed = false;
    trial_.homed = 0;
    if (k == Key::Copy) pressKey(k);   // (it takes nothing away: at once)
    dirty();
}
void Ui::verbKeyUp(Key k) {
    if (k != trial_.verb) return;
    trial_.verb = Key::Count;
    const int rolled = trial_.rolled;
    trial_.rolled = -1;
    dirty();
    if (!trial_.verbUsed && k != Key::Copy && clock_.nowMs() - trial_.verbAt < keytrial::kThoughtMs) verbTap(k);
    if (rolled >= 0) layerDown(rolled);   // the verb was a tap, and the lane key came early: that lane, after it
}
void Ui::verbTap(Key k) {
    if (k == Key::Clear) {
        if (trial_.clearLane != ps.sel) hasClearPress_ = false;
        trial_.clearLane = (int8_t)ps.sel;
    }
    pressKey(k);
    clearDown_ = false;   // (held, it empties no Ground: nine dots and it do)
}
// A lane key right after the verb: as with L, which of the two comes up first says what was meant
void Ui::verbPress(int i) {
    if (!trial_.verbDid && trial_.rolled < 0 && clock_.nowMs() - trial_.verbAt < keytrial::kGroundsMs) {
        trial_.rolled = (int8_t)i;
        trial_.verbUsed = false;
        return;
    }
    if (trial_.rolled >= 0) verbLane(trial_.rolled);   // (two of them: it is held)
    trial_.rolled = -1;
    verbLane(i);
}
void Ui::verbLane(int i) {
    const Key k = trial_.verb;
    trial_.verbDid = true;
    trial_.verbUsed = true;
    const int sel = ps.sel;
    const bool fx = ps.mode == Mode::Fx && k != Key::Add;
    const int at = fx ? slotPages_.place() : 0;
    ps.sel = i;
    trial_.onLane = true;
    if (fx) { slotPages_.setPlace(at); slotPages_.key(k); }   // the effect on show, in the same place of that lane
    else if (k == Key::Copy) copyKey();
    else if (k == Key::Paste) pasteKey();
    else if (k == Key::Add) addKey();
    else {
        if (trial_.clearLane != i) hasClearPress_ = false;   // (twice is twice on one lane)
        trial_.clearLane = (int8_t)i;
        clearKey();
        clearDown_ = false;
    }
    trial_.onLane = false;
    ps.sel = sel;
    if (fx) slotPages_.setPlace(at);
    fixPage();
    dirty();
}

// Nine dots and the small ring, twice: the Ground is emptied, as nine dots and C or P take the whole of it
void Ui::emptyGroundKey() {
    const uint32_t now = clock_.nowMs();
    if (!trial_.groundAsked || now - trial_.groundAt >= keytrial::kAgainMs || clearFrom_ != tp_.pat) {
        trial_.groundAsked = true;
        trial_.groundAt = now;
        clearFrom_ = tp_.pat;
        Str<16> what;
        what.add("GROUND ").num(tp_.pat + 1);
        say(Toast::DeleteAgain, what.c_str());
        return;
    }
    trial_.groundAsked = clearTook_ = false;
    emptyPattern();
}

// The small ring held and a knob turned: the knob goes to the value a new sound, effect or World starts with. Its further clicks wait until the ring is up.
void Ui::knobHome(int enc, const Bind& b, const char* name) {
    if (trial_.homed >> enc & 1) return;
    trial_.homed |= (uint8_t)(1u << enc);
    const int g = tp_.pat < kGrounds ? tp_.pat : 0;
    const KnobRef k = ps.lockOn || ps.mode == Mode::Step ? KnobRef{} : knobOf(b, 1, name);
    LearnedSpot s;
    int to = 0;
    bool known = k.kind && knobSpot(pj_, g, k, s);
    if (known) {
        ParamDesc d;
        if (s.def) to = s.def->def;
        else if (k.kind == KnobRef::Master) to = s.hi;
        else if (s.world) to = s.world->knob[s.knob].def;
        else if (k.kind == KnobRef::Value && k.unit == core::unit::Sampler) to = pageDef(kLanePageIds[k.index / kParamsPerPage]).p[k.index % kParamsPerPage].def;
        else if (k.kind == KnobRef::Value && paramDesc(ParamId{k.unit, k.index}, d)) to = d.def;
        else if (k.kind != KnobRef::Listen) known = false;   // (MISCHIEF and a listen depth start at none)
    }
    if (!known) { say(Toast::NoStart, name); return; }
    undo_.begin(clock_.nowMs());
    undo_.name(name);
    {
        const AudioHold hold(engine_);
        TempEdit t{(uint32_t)((uint8_t*)s.at - (uint8_t*)&pj_), 0, (uint8_t)s.wide, 0};
        tempPut(pj_, t, to);
    }
    say(Toast::FxReset, name);
    dirty();
}

// ---- a knob with one name keeps one place (the trial turns the pages' own order round here; row by row: which of the page's knobs stands in each place)
void Ui::knobPlaces(Bind b[8]) const {   // count-ok: the eight knobs
    struct Row { uint8_t from[8]; };   // count-ok: the eight knobs
    static constexpr Row kTracker = {{5, 6, 7, 3, 4, 0, 1, 2}}, kSamples = {{0, 4, 1, 3, 5, 6, 2, 7}}, kNotes = {{0, 1, 2, 3, 6, 5, 7, 4}},
        kPrismFilter2 = {{1, 2, 3, 5, 0, 4, 6, 7}}, kSamplerFilter = {{1, 2, 4, 6, 0, 3, 5, 7}}, kSamplerGrit = {{0, 2, 1, 6, 3, 5, 4, 7}}, kModal = {{1, 3, 4, 5, 0, 2, 6, 7}},
        kDelay = {{0, 1, 2, 6, 4, 5, 3, 7}}, kRoom = {{0, 1, 2, 3, 4, 6, 5, 7}}, kCrush = {{0, 1, 2, 3, 6, 5, 4, 7}};
    const Row* r = nullptr;
    const UnitId e = sound().engine;
    const Place p = place();
    if (p == Place::Step) r = tracker() ? &kTracker : face() == 2 && isSamplerPart(ps.sel) ? &kSamples : nullptr;
    else if (p == Place::Source && face() == 1) r = &kNotes;
    else if (p == Place::Body && e == core::unit::Prism && face() == 2) r = &kPrismFilter2;
    else if (p == Place::Body && isSamplerPart(ps.sel) && face() == 0) r = &kSamplerFilter;
    else if (p == Place::Colour && isSamplerPart(ps.sel) && face() == 1) r = &kSamplerGrit;
    else if (p == Place::Body && e == core::unit::Modal) r = &kModal;
    else if (p == Place::Fx && slotPages_.desc() && !slotPages_.choosing()) {
        const UnitId fx = slotPages_.desc()->id;
        r = fx == core::unit::LaneDelay ? &kDelay : fx == core::unit::LaneRoom ? &kRoom : fx == core::unit::LaneCrush ? &kCrush : nullptr;
    } else if (p == Place::Mix && !mixPages().choosing() && (mixPages().page() == MixPages::SendA || mixPages().page() == MixPages::SendB)) r = &kRoom;
    if (!r) return;
    Bind was[8];   // count-ok: the eight knobs
    for (int i = 0; i < 8; ++i) was[i] = b[i];   // count-ok: the eight knobs
    for (int i = 0; i < 8; ++i) b[i] = was[r->from[i]];   // count-ok: the eight knobs
}

}  // namespace app
#endif
