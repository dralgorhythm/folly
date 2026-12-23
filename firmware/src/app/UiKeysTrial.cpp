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
    return ps.keys && (ps.mode == Mode::World || ps.mode == Mode::Fx || (ps.mode == Mode::Mixer && mixPages().page() != MixPages::Theatre && mixPages().models()));
}
bool Ui::levelOpen() const { return ps.mode == Mode::World ? worldMode_.choosing() : ps.mode == Mode::Fx ? slotPages_.choosing() : mixPages().choosing(); }
void Ui::openLevel(bool on) {
    if (ps.mode == Mode::World) worldMode_.level(on);
    else if (ps.mode == Mode::Fx) slotPages_.level(on);
    else mixerMode_.level(on);
    dirty();
}
int Ui::levelPage() const { return (int)ps.mode << 8 | (ps.mode == Mode::Mixer ? (int)mixPages().page() : 0); }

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
    if (trial_.homeWaits && !trial_.typed) pressKey(Key::Lane);
}
void Ui::groundKey(int i) {
    if (!trial_.typed && !trial_.homeWaits && ps.mode == Mode::Play && trial_.mode != Mode::Play && trial_.mode != Mode::Save && trial_.mode != Mode::Record)
        setMode(trial_.mode, trial_.soundPage);
    trial_.typed = true;
    if (tp_.playing || onSong()) rowKey(i);   // (stopped on the song: typed into it; while the song plays it says why not)
    else selectPattern(i);
}

// How many values a knob has: 0, nobody knows; kGlide, it has no stops
float Ui::valuesOf(int enc, bool& stops) const {
    if (modDown_ && !temp_.byHand()) { stops = false; return keytrial::kMover; }
    Bind all[8];   // count-ok: the eight knobs
    bindings(all);
    const Bind& b = all[enc];
    float stop = 0.0f;
    stops = true;
    if (placeOf(b, &stop) < 0.0f) return 0.0f;
    if (ps.mode == Mode::Browse && (b.id == BrowseMode::Bright || b.id == BrowseMode::Length)) return 0.0f;   // (the next sound that way)
    if (stop > 0.0f) return 1.0f / stop;
    int v = 0, lo = 0, hi = 0;
    if (controller().place(b, v, lo, hi) && (float)(hi - lo) < keytrial::kGlide) return (float)(hi - lo);
    stops = false;
    if (ps.mode == Mode::Movers) return (float)(hi - lo) / (float)MoversMode::kDetent;
    if (b.id == B::Table) { const BindDesc& e = bindDesc(b.bd); return (float)(bindHi(e, bindCtx(b)) - e.lo) / (float)e.mul; }
    return keytrial::kGlide;
}
bool Ui::stepped(int enc) const { bool stops; valuesOf(enc, stops); return stops; }
float Ui::bigStep(int enc) const {
    bool stops;
    const float w = valuesOf(enc, stops) / keytrial::kTurnSteps;
    return w <= 1.0f ? 1.0f : w > keytrial::kMostStep ? keytrial::kMostStep : w;
}

void Ui::keysTick() {
    if (groundsHeld() != trial_.shown) { trial_.shown = !trial_.shown; dirty(); }
}

}  // namespace app
#endif
