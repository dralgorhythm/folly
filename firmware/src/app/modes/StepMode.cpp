#include "app/modes/StepMode.h"

#include "app/KnobTravel.h"
#include "app/Lean.h"
#include "app/Panel.h"
#include "app/StepNote.h"
#include "app/Slides.h"
#include "app/Toasts.h"
#include "app/modes/SoundMode.h"   // turnedParam
#include "engines/ColourParams.h"
#include "engines/Registry.h"

namespace app {

bool StepMode::trackerOn() const { return p_.ps.mode == Mode::Step && sub_ == 2; }
bool StepMode::follows() const { return Harmony::followOf(p_.lane(), p_.project().sounds[p_.ps.sel].role) != Follow::Free; }
bool StepMode::inScaleNow() const { return follows() || (scale_ && p_.project().scale > 0 && !p_.isSamplerPart(p_.ps.sel)); }

// What a step's number counts in an octave: a KEY lane's degrees, a CHORD lane's tones, else semitones
int StepMode::notesAnOctave() const {
    const Follow f = Harmony::followOf(p_.lane(), p_.project().sounds[p_.ps.sel].role);
    return f == Follow::Key ? scaleSteps(p_.project().scale) : f == Follow::Chord ? kTriad : 12;
}

namespace {
// The ENERGY knob's stops: every window a step can hold, from only the lowest level through every level to only the highest.
struct Window { uint8_t lo, hi; };
constexpr Window kWindows[] = {{EN_BREAK, EN_BREAK}, {EN_BREAK, EN_GROUND}, {EN_GROUND, EN_GROUND}, {EN_GROUND, EN_LIFT}, {EN_LIFT, EN_LIFT},
                               {EN_BREAK, EN_LIFT}, {EN_BREAK, EN_PEAK}, {EN_GROUND, EN_PEAK}, {EN_LIFT, EN_PEAK}, {EN_PEAK, EN_PEAK}};
constexpr int kWindowStops = sizeof(kWindows) / sizeof(kWindows[0]);
static_assert(kWindowStops == cap::kRanks * (cap::kRanks + 1) / 2, "a stop for each window");
int windowStop(const StepCore& s) {
    for (int i = 0; i < kWindowStops; ++i) if (kWindows[i].lo == energyLo(s) && kWindows[i].hi == energyHi(s)) return i;
    return 0;
}

// The PLAYS knob's stops: the basic conditions as Cond has them, then 1 OF 2, 2 OF 2, 1 OF 3 and so on.
constexpr int kCondStops = kCondBasic + cap::kCondCycle * (cap::kCondCycle + 1) / 2 - 1;
int condStop(uint8_t c) { return c < kCondAofB ? c : kCondBasic + condB(c) * (condB(c) - 1) / 2 - 1 + condA(c) - 1; }
uint8_t condAt(int stop) {
    if (stop < kCondBasic) return (uint8_t)stop;
    int a = stop - kCondBasic, b = 2;   // count-ok: the shortest cycle
    while (a >= b) a -= b++;
    return condAofB(a + 1, b);
}

constexpr int kSlideKey = kLockColour + engines::colour::SLIDE;
const core::ParamDef& slideDef() { return engines::colour::kParamDefs[engines::colour::SLIDE]; }
}  // namespace

int StepMode::slidePos() const { return p_.ps.held.on ? stepPos(p_.ps.sel, p_.ps.held.idx) : p_.lockPos(); }
int StepMode::slideMs() const {
    const int pos = slidePos(), own = p_.project().sounds[p_.ps.sel].colour[engines::colour::SLIDE];
    return pos < 0 ? own : lockValue(p_.pattern(), pos, (uint8_t)kSlideKey, (int16_t)own);
}

void StepMode::bindings(Bind b[8]) const {
    const bool smp = p_.isSamplerPart(p_.ps.sel);
    const bool sliced = smp && p_.soundValue(p_.ps.sel, PG_SLC, SLC_MODE) != SLICE_OFF;
    if (sub_ == 2) {
        setBind(b, 0, BD::Velocity); setBind(b, 1, BD::Gate); setBind(b, 2, BD::Prob);
        setBind(b, 4, TrNote); setBind(b, 5, TrOctave);
        if (!smp) { setBind(b, 3, TrInScale); setBind(b, 6, BD::Chord); setBind(b, 7, BD::Inversion); }
        else {
            setBind(b, 6, B::StepSample);
            if (sliced) setBind(b, 7, StepSlice);
        }
    } else if (sub_ == 1 && smp) {
        // a drum lane's second view: the sample per step (a sample lock, SMP:0)
        setBind(b, 0, B::Root, 1); setBind(b, 4, B::StepSample); setBind(b, 5, BD::Pitch); setBind(b, 6, BD::Velocity); setBind(b, 7, BD::Prob);
        if (sliced) setBind(b, 1, StepSlice);
    } else if (sub_ == 1) {
        setBind(b, 0, BD::ArpMode); setBind(b, 1, BD::ArpRate); setBind(b, 2, BD::ArpOct); setBind(b, 3, BD::ArpGate);
        setBind(b, 4, BD::Chord); setBind(b, 5, BD::Inversion); setBind(b, 6, BD::Voicing);
        // the last knob is how the step's notes follow: a chord's one after another, or one note into the next
        if (p_.stepEx(p_.ps.sel, p_.ps.cursor).chord && !p_.lane().arp.mode) setBind(b, 7, BD::Strum); else setBind(b, 7, StepSlide);
    } else {
        setBind(b, 0, StepNudge); setBind(b, 1, StepRatchet); setBind(b, 2, StepWindow); setBind(b, 3, StepPlays);
        setBind(b, 4, BD::Note); setBind(b, 5, BD::Velocity); setBind(b, 6, BD::Gate); setBind(b, 7, BD::Prob);
    }
}

bool StepMode::describe(const Bind& bd, int, Cell& c) const {
    const Project& pj = p_.project();
    const LaneHead& ln = p_.lane();
    const int pos = stepPos(p_.ps.sel, p_.ps.cursor);
    const bool smp = p_.isSamplerPart(p_.ps.sel), follows = this->follows();
    switch (bd.id) {
        case TrNote: {
            const int n = note();
            c.label.add(smp && !follows ? "PITCH" : "NOTE");
            c.warn = stop_ != 0;
            if (stepDegree(pj, ln, p_.project().sounds[p_.ps.sel].role, n, c.value)) {
                const int m = smp ? -1 : stepPitch(pj, ln, p_.project().sounds[p_.ps.sel].role, n);
                if (m >= 0) noteName(c.dest, m, pj);
                return true;
            }
            c.value.sgn(n);
            if (smp) c.value.add(" st");
            else noteName(c.dest, clampi(scaleNote(ln.root + n, pj.key, pj.scale), 0, 127), pj);   // (what plays: a high root and +24 run out of notes)
            return true;
        }
        case TrOctave: {
            const int n = note();
            c.label.add("OCTAVE");
            const int m = smp ? -1 : stepPitch(pj, ln, p_.project().sounds[p_.ps.sel].role, n);
            if (follows && m < 0) c.value.sgn(floorDiv(ln.base + n, notesAnOctave()));
            else if (smp) c.value.sgn(n / 12);
            else c.value.num(floorDiv(m, 12) - 1);
            c.warn = stop_ != 0;
            return true;
        }
        case TrInScale: c.label.add("IN SCALE"); c.value.add(inScaleNow() ? "ON" : "OFF"); c.idleExempt = true; c.dis = pj.scale == 0 || follows; if (c.dis) c.why = follows ? Toast::AlwaysInKey : Toast::NeedsScale; return true;   // a lane setting: lit even on an empty step
        case StepNudge: {   // how far off its line it plays, in percent of a step
            const int m = p_.step(p_.ps.sel, p_.ps.cursor).micro;
            c.label.add("NUDGE");
            nudgeWords(c, m);
            return true;
        }
        case StepRatchet: {
            c.label.add("RATCHET");
            const int n = ratchet(p_.step(p_.ps.sel, p_.ps.cursor));
            c.value.num(n).add(n == 1 ? " HIT" : " HITS");
            c.dis = ln.arp.mode > 0;
            if (c.dis) c.why = Toast::ArpSplitsStep;
            return true;
        }
        case StepWindow: {
            const StepCore& s = p_.step(p_.ps.sel, p_.ps.cursor);
            c.label.add("ENERGY");
            windowName(c.value, energyLo(s), energyHi(s));
            return true;
        }
        case StepPlays: c.label.add("PLAYS"); condName(c.value, p_.step(p_.ps.sel, p_.ps.cursor).cond); return true;
        case B::StepSample:
            p_.browser().cell(p_.pickFor(Panel::PickStep), c);
            c.col = kPartHex[p_.ps.sel];
            return true;
        case StepSlice: {
            const int own = lockValue(p_.pattern(), pos, (uint8_t)p_.lockKeyFor(PG_SLC, SLC_SLICE), 0);
            c.label.add("STEP SLICE");
            if (own > 0) c.value.num(own); else c.value.add("AUTO");
            c.lock = own > 0;
            c.col = kPartHex[p_.ps.sel];
            return true;
        }
        case StepSlide: {
            const int v = slideMs(), pos = slidePos();
            int first = 0;
            const int n = pos < 0 ? 0 : findLocks(p_.pattern(), pos, &first);
            c.label.add("SLIDE");
            if (v) c.value.num(v).add(" ms"); else c.value.add("OFF");
            c.bar = travelOf(slideDef(), slideDef().hi, v);
            for (int i = 0; i < n; ++i) c.lock |= p_.pattern().locks[first + i].key == kSlideKey;
            c.col = kPartHex[p_.ps.sel];
            const engines::EngineDesc* d = engines::find(pj.sounds[p_.ps.sel].engine);
            c.dis = !d || !(d->flags & engines::kBends);
            if (c.dis) c.why = Toast::AlwaysStruck;
            return true;
        }
        default: return false;
    }
}

bool StepMode::apply(const Bind& bd, int d) {
    const int pos = stepPos(p_.ps.sel, p_.ps.cursor);
    Ground& g = p_.pattern();
    const int sg = signOf(d);
    switch (bd.id) {
        case TrNote: move(d, false); return true;
        case TrOctave: move(sg, true); return true;
        case TrInScale: scale_ = d > 0; return true;
        case StepNudge: { StepCore& s = p_.step(p_.ps.sel, p_.ps.cursor); s.micro = (int8_t)clampi(s.micro + d, lim::kMicro.lo, lim::kMicro.hi); return true; }
        case StepRatchet: {
            StepCore& s = p_.step(p_.ps.sel, p_.ps.cursor);
            s.energy = packEnergy(energyLo(s), energyHi(s), clampi(ratchet(s) + sg, 1, cap::kRatchets));
            return true;
        }
        case StepWindow: {
            StepCore& s = p_.step(p_.ps.sel, p_.ps.cursor);
            const Window& w = kWindows[clampi(windowStop(s) + sg, 0, kWindowStops - 1)];
            s.energy = packEnergy(w.lo, w.hi, ratchet(s));
            return true;
        }
        case StepPlays: { StepCore& s = p_.step(p_.ps.sel, p_.ps.cursor); s.cond = condAt(clampi(condStop(s.cond) + sg, 0, kCondStops - 1)); return true; }
        case B::StepSample: p_.pickTurn(p_.pickFor(Panel::PickStep), sg); return true;
        case StepSlice: {
            const uint8_t key = (uint8_t)p_.lockKeyFor(PG_SLC, SLC_SLICE);
            const SliceMap* m = findSlices(p_.project(), lockValue(g, pos, Panel::kSampleKey, (int16_t)p_.laneSample(p_.ps.sel)));
            const int v = clampi(lockValue(g, pos, key, 0) + sg, 0, m ? m->count : kSlices);
            bool ok = true;
            {
                const AudioHold hold(p_.engine());   // (the pool shifts under the sequencer)
                if (v == 0) removeLock(g, pos, key);
                else ok = setLock(g, pos, key, (int16_t)v);
            }
            if (!ok) p_.say(Panel::lockRefusal(g, pos));
            else if (v && m) p_.previewer().auditionSlice(m->sample, v - 1);
            p_.ps.markLockEdited();
            return true;
        }
        case StepSlide: {
            const int v = turnedParam(slideDef(), slideDef().hi, slideMs(), d), at = slidePos();
            if (at < 0) { p_.project().sounds[p_.ps.sel].colour[engines::colour::SLIDE] = (int16_t)v; return true; }
            bool ok;
            {
                const AudioHold hold(p_.engine());   // (the pool shifts under the sequencer)
                ok = setLock(g, at, (uint8_t)kSlideKey, (int16_t)v);
            }
            if (!ok) p_.say(Panel::lockRefusal(g, at));
            p_.ps.markLockEdited();
            return true;
        }
        default: return false;
    }
}

bool StepMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    const int pos = stepPos(p_.ps.sel, p_.ps.cursor);
    const Ground& g = p_.pattern();
    switch (bd.id) {
        case TrNote: case TrOctave: value = note(); lo = lim::kNote.lo; hi = lim::kNote.hi; return true;
        case StepNudge: value = stepAt(g, p_.ps.sel, p_.ps.cursor).micro; lo = lim::kMicro.lo; hi = lim::kMicro.hi; return true;
        case StepRatchet: value = ratchet(stepAt(g, p_.ps.sel, p_.ps.cursor)); lo = 1; hi = cap::kRatchets; return true;
        case StepWindow: value = windowStop(stepAt(g, p_.ps.sel, p_.ps.cursor)); lo = 0; hi = kWindowStops - 1; return true;
        case StepPlays: value = condStop(stepAt(g, p_.ps.sel, p_.ps.cursor).cond); lo = 0; hi = kCondStops - 1; return true;
        case TrInScale: value = scale_ ? 1 : 0; lo = 0; hi = 1; return true;
        case StepSlice: {
            const SliceMap* m = findSlices(p_.project(), lockValue(g, pos, Panel::kSampleKey, (int16_t)p_.laneSample(p_.ps.sel)));
            value = lockValue(g, pos, (uint8_t)p_.lockKeyFor(PG_SLC, SLC_SLICE), 0); lo = 0; hi = m ? m->count : kSlices;
            return true;
        }
        default: return false;
    }
}

bool StepMode::gap(const Bind& bd, float& g) const {
    switch (bd.id) {
        case TrOctave: g = 0.25f; return true;   // (twelve of the 48)
        case StepSlide: g = 0.0f; return true;   // (it glides)
        case B::StepSample: {
            const int s = p_.samples().catSize(p_.browser().folder(p_.pickFor(Panel::PickStep)));
            g = s > 1 ? 1.0f / (float)(s - 1) : 0.0f;   // stops at 1/(s-1), as the same browser knob elsewhere (Ui B::Root, SoundMode B::Param/Sample)
            return true;
        }
        default: return false;
    }
}

// The bar describe() sets on the STEP SAMPLE knob, without building the cell (Ui::knobPlace). The tracker's note/slice knobs have no bar (they use place()).
float StepMode::bar(const Bind& bd) const {
    if (bd.id == StepSlide) return travelOf(slideDef(), slideDef().hi, slideMs());
    return bd.id == B::StepSample ? p_.browser().bar(p_.pickFor(Panel::PickStep)) : -1.0f;
}

// A step's key held and an arrow: its note a step longer or shorter, to the end of a step.
void StepMode::lengthen(int dir) {
    PanelState::Hold& h = p_.ps.held;
    StepCore& s = p_.step(p_.ps.sel, h.idx);
    const int was = h.note && !h.edited ? 1 : (gateLen(s.gate) + kGatePerStep - 1) / kGatePerStep;   // (a note just written: it is on one step)
    const int steps = clampi(was + dir, 1, p_.lane().len);
    s.gate = gateOf(steps * kGatePerStep);
    s.flags |= kStepOn;
    h.steps = (uint8_t)steps;
    h.markEdited();
    p_.ps.cursor = h.idx;
    p_.dirty();
}

// the tracker's keys first (there UP and DOWN are rows); then OK toggles the cursor's step, SHIFT + an arrow moves the cursor. The arrows alone are the faces (Ui::stepFace)
bool StepMode::key(Key k) {
    if (trackerOn() && trackerKey(k)) return true;
    switch (k) {
        case Key::Ok: p_.step(p_.ps.sel, p_.ps.cursor).flags ^= kStepOn; p_.dirty(); return true;   // (the tracker's OK is trackerKey's)
        case Key::Left: case Key::Right: {   // SHIFT + an arrow: the cursor along the lane's steps (the arrows alone are the faces)
            if (p_.ps.held.on && !p_.ps.shift && !p_.ps.lockOn) { lengthen(k == Key::Right ? 1 : -1); return true; }
            if (!p_.ps.shift) return false;
            const int n = p_.lane().len;
            const bool past = k == Key::Right && p_.ps.wrote.is(p_.ps.sel, p_.transport().pat, p_.ps.cursor);   // (a note just written: past its end)
            p_.ps.cursor = (p_.ps.cursor + (k == Key::Left ? n - 1 : past ? p_.ps.wrote.steps : 1)) % n;
            p_.ps.wrote.lane = -1;
            p_.ps.stepPage = p_.ps.cursor / 8;
            p_.dirty();
            return true;
        }
        default: return false;
    }
}

// The faces in the panel map's order (Views.cpp): STEPS, TRACKER, CHORD (a sampler lane: SAMPLES). sub_ keeps its old numbers (the web state reads them).
void StepMode::setFace(int f) {
    sub_ = f == 0 ? 0 : f == 1 ? 2 : 1;
    if (sub_ == 2) enter();
    p_.dirty();
}

}  // namespace app
