#include "app/Cards.h"
#include "app/Performers.h"
#include "app/Staged.h"
#include "app/Ui.h"

// Where a knob stands, and where its mark goes while a card or the song holds its value: worked out for every frame a page draws, with the values
// put home for a moment and the audio held. So this file stays in flash, where the rest of the panel is packed (firmware/platform/packed_more.ld).
namespace app {

// The controller of the mode on screen: its row's in FOLLY_MODES (app/PanelState.h), but for the second face of INFO (the list) and of DECK
// (the song).
ModeController& Ui::controller() {
    if (ps.mode == Mode::Info && harmonyMode_.face() == HarmonyMode::LIST) return projectMode_;
    if (onKnock()) return knockMode_;
#if DBOY_FINDS
    if (onFinds()) return findsMode_;
#endif
    if (onSong()) return rowMode_;
    switch (ps.mode) {
#define X(mode, name, place, controller, draw, accent) case Mode::mode: return controller;
        FOLLY_MODES(X)
#undef X
        case Mode::Count: break;
    }
    return playMode_;
}

const ModeController& Ui::controller() const { return const_cast<Ui*>(this)->controller(); }

// What a field binding can reach (Binding.h)
// (const, because describe() reads through it while drawing. One context serves describe and apply: the Project it reaches is the Ui's by
// reference anyway, and the REC settings are cast back for the same reason. A read-only BindCtx would drop the cast.) The step's extras are locks in
// the model: they are loaded into ex_ here, and apply() writes them back (storeStepEx).
BindCtx Ui::bindCtx(const Bind& bd) const {
    Ground& g = pj_.grounds[tp_.pat];
    ex_ = stepEx(ps.sel, ps.cursor);
    ex_.note = (int8_t)clampi(stepNotch(pj_, g, ps.sel, stepAt(g, ps.sel, ps.cursor)), lim::kNote.lo, lim::kNote.hi);
    return BindCtx{pj_, g, g.lanes[ps.sel], stepAt(g, ps.sel, ps.cursor), ex_, const_cast<RecSettings&>(recSess_.settings()), ps.sel, projectMode_.midiLane(), bd.arg};
}

// The knob's bar without building the whole cell, the same value describe() would put on c.bar: B::Table from its row, this mode's bespoke knobs from
// their controller, and the knobs Ui's own switch owns (ROOT, FOLDER, LENGTH, HITS) here. < 0: no bar (knobPlace then uses the place() path).
float Ui::knobBar(const Bind& bd) const {
    if (bd.id == B::Table) return bindBar(bindDesc(bd.bd), bindCtx(bd));
    const float b = controller().bar(bd);
    if (b >= 0.0f) return b;
    const LaneHead& ln = lane();
    switch (bd.id) {
        case B::Folder: {
            if (!lib_.count) return -1.0f;
            int at = 0;
            const int n = lib_.catsInUse(browser_.folder(pickFor(bd.arg)), at);
            return n > 1 ? (float)at / (float)(n - 1) : 0.0f;
        }
        case B::Length: return ln.len / (float)kLenMax;
        case B::Hits: return ln.len ? (float)laneHits(pattern(), ps.sel) / ln.len : 0.0f;
        case B::Root: return isSamplerPart(ps.sel) ? browser_.bar(pickFor(PickLane)) : -1.0f;   // a synth root has no bar: knobPlace's own switch places it
        default: return -1.0f;
    }
}

float Ui::placeOf(const Bind& b, float* stop) const {
    float gap = 0.0f;
    const LaneHead& ln = lane();
    const int arg = b.arg;
    const ModeController& mc = controller();
    const float bar = knobBar(b);
    if (bar >= 0.0f) {
        if (b.id == B::Table) bindGap(bindDesc(b.bd), bindCtx(b), gap);
        else if (!mc.gap(b, gap)) switch (b.id) {
            case B::Hits: gap = ln.len ? 1.0f / (float)ln.len : 0.0f; break;
            case B::Length: gap = 1.0f / (float)kLenMax; break;
            // the sample knobs: their place is in the folder, so the next stop is the folder's next sample (a step's knob has LANE at its left stop)
            case B::Folder: { int at = 0; const int folders = lib_.catsInUse(browser_.folder(pickFor(arg)), at); gap = folders > 1 ? 1.0f / (float)(folders - 1) : 0.0f; break; }
            case B::Root: { const int s = lib_.catSize(browser_.folder(pickFor(PickLane))); gap = s > 1 ? 1.0f / (float)(s - 1) : 0.0f; break; }
            default: break;
        }
        if (stop) *stop = gap;
        return bar;
    }
    const auto at = [&](int v, int lo, int hi) { if (stop && hi > lo) *stop = 1.0f / (float)(hi - lo); return hi > lo ? (float)(v - lo) / (float)(hi - lo) : 0.0f; };
    int v = 0, lo = 0, hi = 0;
    if (b.id == B::Table) {
        if (!bindPlace(bindDesc(b.bd), bindCtx(b), v, lo, hi)) return -1.0f;
        return at(v, lo, hi);
    }
    if (mc.place(b, v, lo, hi)) {
        const float p = at(v, lo, hi);
        float g = 0.0f;
        if (stop && mc.gap(b, g)) *stop = g;   // (what the limits do not say: an octave is twelve of the 48)
        return p;
    }
    switch (b.id) {   // the limits are apply()'s
        case B::Root: {
            if (isSamplerPart(ps.sel)) return -1.0f;   // (a sample knob's place is its cell's bar: below 0 here means no samples)
            const float p = at(ln.root, lim::kRoot.lo, lim::kRoot.hi);
            if (stop && noteLane()) *stop *= (float)kOctave;
            return p;
        }
        default: return -1.0f;
    }
}

// The two below hold the audio while they look, once a picture: a sample knob is left out, and BROWSE, whose knobs move a list. No card moves a sample and no
// song holds one (knobAt), and its place takes walks of the whole sample list: milliseconds, with a full card.
void Ui::songHomes(const Bind b[8], float home[8]) const {   // count-ok: the eight knobs
    if (!tp_.knobs.n || ps.mode == Mode::Browse) return;
    float now[8];   // count-ok: the eight knobs
    const AudioHold hold(engine_);   // (the values are put back before the audio goes on)
    const KnobLog& log = tp_.knobs;
    for (int i = 0; i < log.n; ++i) wasHeld_[i] = log.k[i].home;
    for (int atHome = 0; atHome < 2; ++atHome) {   // count-ok: as it is, then at home; after each the two change places
        for (int i = 0; i < 8; ++i) {   // count-ok: the eight knobs
            const float at = sampleKnob(b[i]) < 0 ? knobBar(b[i]) : -1.0f;
            if (!atHome) now[i] = at;
            else if (at >= 0.0f && at != now[i] && home[i] < 0.0f) home[i] = at < 1.0f ? at : 1.0f;
        }
        for (int i = 0; i < log.n; ++i) {
            void* at = heldAt(pj_, log.k[i]);
            const int v = valueAt(at, log.k[i].wide);
            putAt(at, log.k[i].wide, wasHeld_[i]);
            wasHeld_[i] = (int16_t)v;
        }
    }
}

// Where each knob goes when the cards that hold its value lift; -1: none does. (An open lock shows the step's value, which no card moves.)
void Ui::cardHomes(const Bind* b, float* out) const {
    for (int i = 0; i < 8; ++i) out[i] = -1.0f;   // count-ok: the eight knobs
    if (ps.lockOn || ps.mode == Mode::Browse || !tp_.cards.any()) return;
    float now[8];   // count-ok: the same
    for (int i = 0; i < 8; ++i) now[i] = sampleKnob(b[i]) < 0 ? placeOf(b[i], nullptr) : -1.0f;   // count-ok: the same
    {
        const AudioHold hold(engine_);
        tp_.cards.beneath(pj_, [&] { for (int i = 0; i < 8; ++i) if (now[i] >= 0.0f) out[i] = placeOf(b[i], nullptr); });   // count-ok: the same
    }
    for (int i = 0; i < 8; ++i) if (now[i] < 0.0f || fabsf(out[i] - now[i]) < 1e-4f) out[i] = -1.0f;   // count-ok: the same
}

}  // namespace app
