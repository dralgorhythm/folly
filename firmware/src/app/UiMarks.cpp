#include "app/Cards.h"
#include "app/Performers.h"
#include "app/Ui.h"

// Where a knob stands, and where its mark goes while a card or the song holds its value. Worked out for every frame a
// page draws, with the audio held, so this file runs from flash; the rest of the panel runs from SDRAM.
namespace app {

// The row in FOLLY_MODES (app/PanelState.h), but for the other faces of Mode::Info and Mode::Song.
ModeController& Ui::controller() {
    if (onWires()) return projectMode_;
    if (onKnock()) return knockMode_;
    if (onFinds()) return findsMode_;
    if (onCredits()) return creditsMode_;
    if (onSong()) return rowMode_;
    switch (ps.mode) {
#define X(mode, name, place, controller, draw, accent) \
    case Mode::mode: return controller;
        FOLLY_MODES(X)
#undef X
        case Mode::Count: break;
    }
    return playMode_;
}

const ModeController& Ui::controller() const { return const_cast<Ui*>(this)->controller(); }

// What a field binding can reach (Binding.h). Const, as describe() reads through it while drawing; one context serves
// apply() too, hence the cast. The step's extras are locks: loaded into ex_ here, and apply() must write them back
// (putStepEx).
BindCtx Ui::bindCtx(const Bind& bd) const {
    Ground& g = pj_.grounds[tp_.pat];
    ex_ = stepEx(ps.sel, ps.cursor);
    ex_.note = (int8_t)clampi(stepNotch(pj_, g, ps.sel, stepAt(g, ps.sel, ps.cursor)), lim::kNote.lo, lim::kNote.hi);
    return BindCtx{pj_,
                   g,
                   g.lanes[ps.sel],
                   stepAt(g, ps.sel, ps.cursor),
                   ex_,
                   const_cast<RecSettings&>(recSess_.settings()),
                   ps.sel,
                   ps.sel,
                   bd.arg};
}

// Must be what describe() would put on c.bar, without building the whole cell. < 0: no bar.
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
        // a synth's root has no bar: placeOf places it
        case B::Root: return isSamplerPart(ps.sel) ? browser_.bar(pickFor(PickLane)) : -1.0f;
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
                // the next stop is the folder's next sample
                case B::Folder: {
                    int at = 0;
                    const int folders = lib_.catsInUse(browser_.folder(pickFor(arg)), at);
                    gap = folders > 1 ? 1.0f / (float)(folders - 1) : 0.0f;
                    break;
                }
                case B::Root: {
                    const int s = lib_.catSize(browser_.folder(pickFor(PickLane)));
                    gap = s > 1 ? 1.0f / (float)(s - 1) : 0.0f;
                    break;
                }
                default: break;
            }
        if (stop) *stop = gap;
        return bar;
    }
    const auto at = [&](int v, int lo, int hi) {
        if (stop && hi > lo) *stop = 1.0f / (float)(hi - lo);
        return hi > lo ? (float)(v - lo) / (float)(hi - lo) : 0.0f;
    };
    int v = 0, lo = 0, hi = 0;
    if (b.id == B::Table) {
        if (!bindPlace(bindDesc(b.bd), bindCtx(b), v, lo, hi)) return -1.0f;
        return at(v, lo, hi);
    }
    if (mc.place(b, v, lo, hi)) {
        const float p = at(v, lo, hi);
        float g = 0.0f;
        if (stop && mc.gap(b, g)) *stop = g;   // what the limits do not say: an octave is twelve of the 48
        return p;
    }
    switch (b.id) {   // the limits are apply()'s
        case B::Root: {
            // a sample knob's place is its cell's bar: below 0 here means no samples
            if (isSamplerPart(ps.sel)) return -1.0f;
            const float p = at(ln.root, lim::kRoot.lo, lim::kRoot.hi);
            if (stop && noteLane()) *stop *= (float)kOctave;
            return p;
        }
        default: return -1.0f;
    }
}

// songHomes and cardHomes hold the audio while they look, once a picture. Sample knobs and BROWSE are left out: no card
// or song moves a sample, and its place walks the whole list, milliseconds with a full card.
void Ui::songHomes(const Bind b[8], float home[8]) const {
    if (!tp_.knobs.n || ps.mode == Mode::Browse) return;
    float now[8];
    const AudioHold hold(engine_);   // the values are put back before the audio goes on
    const KnobLog& log = tp_.knobs;
    for (int i = 0; i < log.n; ++i) wasHeld_[i] = log.k[i].home;
    for (int atHome = 0; atHome < 2; ++atHome) {   // as it is, then at home; after each the two change places
        for (int i = 0; i < 8; ++i) {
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

// -1: no card moves it. An open lock shows the step's value, which no card moves.
void Ui::cardHomes(const Bind* b, float* out) const {
    for (int i = 0; i < 8; ++i) out[i] = -1.0f;
    if (ps.lockOn || ps.mode == Mode::Browse || !tp_.cards.any()) return;
    float now[8];
    for (int i = 0; i < 8; ++i) now[i] = sampleKnob(b[i]) < 0 ? placeOf(b[i], nullptr) : -1.0f;
    {
        const AudioHold hold(engine_);
        tp_.cards.beneath(pj_, [&] {
            for (int i = 0; i < 8; ++i)
                if (now[i] >= 0.0f) out[i] = placeOf(b[i], nullptr);
        });
    }
    for (int i = 0; i < 8; ++i)
        if (now[i] < 0.0f || fabsf(out[i] - now[i]) < 1e-4f) out[i] = -1.0f;
}

}   // namespace app
