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
    dirty();
    if (trial_.homeWaits && !trial_.typed && onSong()) pressKey(Key::Lane);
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
    if (groundsHeld() != trial_.shown) { trial_.shown = !trial_.shown; dirty(); }
}

}  // namespace app
#endif
