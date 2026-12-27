#include "app/modes/StepMode.h"

#include "app/Fmt.h"
#include "app/Panel.h"
#include "app/Slides.h"
#include "app/StepNote.h"
#include "app/Toasts.h"
#include "app/modes/Views.h"
#include "engines/ColourParams.h"

// The hands on STEPS and NOTES, one house (gfx/pages/House.cpp draws it). On STEPS the lane keys 1-8 are eight steps and the arrows go eight back or on;
// on NOTES the keys play the lane (app/PlayKeys.h) and the arrows go from hit to hit, picking each. While the song plays the page goes with it; the first
// thing a hand does to a step stops the page there, and nine dots + the page's key takes it back to the music.
namespace app {

namespace {
constexpr uint32_t kReachMs = 200;    // a hand reaches for the note it heard this long ago, not for the one that sounds as it lands; and for the bar it saw then
constexpr int kHalf = 8, kHalves = cap::kStepsPerBar / kHalf;   // the lane keys that are steps, and how many times they fill a bar
constexpr int kSlideKey = kLockColour + engines::colour::SLIDE;
float inBar(float at) { return at - (float)((int)at / cap::kStepsPerBar * cap::kStepsPerBar); }
bool barIsNew(float at, float ms) { return inBar(at) * ms < (float)kReachMs; }   // the page has just gone on: a key is still meant for the bar before
int lastHalf(const LaneHead& ln) { return ln.len ? (ln.len - 1) / kHalf : 0; }
}  // namespace

bool StepMode::house() const { return PanelState::modeIsHouse(p_.ps.mode); }
int StepMode::sub() const { return p_.ps.mode == Mode::Notes; }
bool StepMode::stepKnobs() const {
    const PanelState::Hold& h = p_.ps.held;
    return house() && (picked_ || (h.on && (h.lng || h.edited || h.note)));
}
void StepMode::pick(int idx) {
    park();
    picked_ = true;
    p_.ps.cursor = idx;
    p_.ps.stepPage = idx / kHalf;
    p_.dirty();
}
void StepMode::unpick() { if (picked_) { picked_ = false; p_.dirty(); } }
bool StepMode::onMusic() const { return house() && p_.transport().playing && !away_; }
void StepMode::fix() {
    keep();
    if (house()) p_.ps.closeLock();   // (a step's lock is open on the pages of its sound; here the step is held or picked)
}
void StepMode::touch(const Bind& bd) {
    const bool edits = bd.id == B::Table ? (bindDesc(bd.bd).flags & BF_STEP_EDIT) != 0   // a field knob that edits the step says so in its row
                                         : bd.id == B::StepSample || bd.id == StepSlice || (bd.id >= StepNudge && bd.id <= StepPlays);
    if (edits && !stepPlays(p_.pattern(), p_.ps.sel, p_.ps.cursor, false)) p_.flip(p_.ps.cursor);   // a turn on an empty step is heard: the note drawn there goes on
}
bool StepMode::isDown(int idx) const {
    for (const Down& d : down_) if (d.on && d.idx == idx) return true;
    return false;
}
bool StepMode::anyDown() const {
    for (const Down& d : down_) if (d.on) return true;
    return false;
}
void StepMode::before(int enc) {
    if (house() && p_.ps.held.on) p_.ps.held.markLong();
    if (!stepKnobs()) laneKnobs_.before(enc);
}
void StepMode::usedDown() { for (Down& d : down_) d.used = true; }

float StepMode::soundsAt() const {
    const Transport& tp = p_.transport();
    const LaneHead& ln = p_.lane();
    if (!tp.playing || tp.shownStep < 0 || !ln.len) return -1.0f;
    const float gone = (float)(p_.clock().nowMs() - shownAt_) / stepMs(p_.project(), p_.pattern(), p_.ps.sel);
    return stepSounding(ln, (float)tp.shownStep + (gone < 1.0f ? gone : 0.99f), tp.shownPass, p_.pattern().bars * cap::kStepsPerBar);
}

// The step the ear has just had: the lane's last one, at least as old as a hand takes to get there. -1: it has none
int StepMode::heard() const {
    const LaneHead& ln = p_.lane();
    const float at = soundsAt();
    if (at < 0.0f || !playsOwnSteps(ln)) return -1;
    const float old = (float)kReachMs / stepMs(p_.project(), p_.pattern(), p_.ps.sel);
    int i = (int)(at - old + (float)ln.len) % ln.len;
    for (int n = 0; n < ln.len; ++n, i = i ? i - 1 : ln.len - 1)
        if (stepPlays(p_.pattern(), p_.ps.sel, i, p_.transport().fill)) return i;
    return -1;
}

// The page goes with the music: its bar, and the picked step
void StepMode::follow() {
    if (const int shown = p_.transport().shownStep; shown != shown_) { shown_ = shown; shownAt_ = p_.clock().nowMs(); }
    PanelState& ps = p_.ps;
    if (!onMusic()) half_ = ps.stepPage % kHalves;
    if (!onMusic() || anyDown()) return;
    const float at = soundsAt();
    if (at < 0.0f) return;
    if (!barIsNew(at, stepMs(p_.project(), p_.pattern(), ps.sel))) before_ = -1;
    int page = (int)at / cap::kStepsPerBar * kHalves + half_;
    if (page > lastHalf(p_.lane())) page = lastHalf(p_.lane());
    if (page != ps.stepPage) { before_ = ps.stepPage; ps.stepPage = page; p_.dirty(); }
    const int i = heard();
    if (i >= 0 && i != ps.cursor) { ps.cursor = i; p_.dirty(); }
}

void StepMode::park() { if (onMusic()) away_ = true; }

// While the page follows, a key that takes something away or writes over it only stops on the note just heard: the next press acts
bool StepMode::caught() {
    if (!onMusic() || anyDown()) return false;
    follow();
    away_ = true;
    p_.ps.stepPage = p_.ps.cursor / kHalf;
    p_.say(Toast::StepYours);
    return true;
}

void StepMode::starts() {
    away_ = false;
    before_ = -1;
    from_ = {p_.ps.stepPage, p_.ps.cursor, p_.ps.sel, p_.transport().pat, p_.undoing().opened()};
}
// Stopped with nothing touched since PLAY: the bar PLAY was pressed on
void StepMode::stops() {
    if (!onMusic() || from_.lane != p_.ps.sel || from_.pat != p_.transport().pat || from_.opened != p_.undoing().opened()) return;
    p_.ps.stepPage = from_.page;
    p_.ps.cursor = from_.cursor;
}

// The lane's own steps, or the player hears what else plays it and how it becomes steps
bool StepMode::mine() {
    if (ownsSteps(p_.lane())) return true;
    const uint8_t src = p_.lane().under;
    p_.say(Toast::DotKeeps, src == SRC_PHRASE ? "A PHRASE" : "A LANE");
    return false;
}

void StepMode::press(int i) {
    PanelState& ps = p_.ps;
    if (i >= kHalf) { p_.say(Toast::EightAreSteps); return; }
    if (!mine()) return;
    picked_ = false;
    const float at = soundsAt();
    const bool late = onMusic() && before_ >= 0 && at >= 0.0f && barIsNew(at, stepMs(p_.project(), p_.pattern(), ps.sel));
    const int page = late ? before_ : ps.stepPage, idx = page * kHalf + i;
    if (idx >= p_.lane().len) { p_.say(Toast::LaneEndsAt, p_.lane().len); return; }
    park();
    ps.stepPage = page;
    ps.cursor = idx;
    ps.held.start(i, idx, p_.clock().nowMs());
    down_[i] = {true, false, (uint8_t)idx, (uint8_t)ps.sel, (uint8_t)p_.transport().pat, p_.clock().nowMs()};
    p_.dirty();
}

// The key is up. The step it switches, -1: none. A step held, for its knobs or only to be looked at, stays picked
int StepMode::lift(int i) {
    const Down d = down_[i];
    down_[i].on = false;
    PanelState::Hold& h = p_.ps.held;
    const uint32_t now = p_.clock().nowMs();
    if (h.on && h.i == i) h.off();
    for (int k = 0; !h.on && k < kHalf; ++k) {
        const Down& o = down_[k];
        if (!o.on) continue;
        h.start(k, o.idx, o.at);   // (another is still held: the knobs are its own)
        h.edited = o.used;
        h.lng = now - o.at >= kHoldMs;
        p_.ps.cursor = o.idx;
    }
    if (!d.used && now - d.at < kHoldMs) return d.idx;
    if (!anyDown() && stepPlays(p_.pattern(), p_.ps.sel, d.idx, false)) pick(d.idx);
    return -1;
}

bool StepMode::along(int to) {
    park();
    unpick();
    if (to < 0 || to > lastHalf(p_.lane())) { p_.say(to < 0 ? Toast::LaneStart : Toast::LaneEnd); return true; }
    p_.ps.stepPage = to;
    p_.ps.cursor = to * kHalf;
    p_.dirty();
    return true;
}

// NOTES: the lane's hits, one after another and round
bool StepMode::hit(int dir) {
    if (!mine()) return true;
    const int n = p_.lane().len;
    const bool on = picked_;
    for (int k = on ? 1 : 0; k < n; ++k) {
        const int at = p_.ps.cursor + dir * k;
        if (on && (at < 0 || at >= n)) break;   // (its first hit, or its last)
        const int i = (at + n) % n;
        if (stepPlays(p_.pattern(), p_.ps.sel, i, false)) { pick(i); return true; }
    }
    p_.say(!on ? Toast::NoStepsYet : dir < 0 ? Toast::LineStart : Toast::LineEnd);
    return true;
}

// Every held step (a note just written is one), or the framed one
template <class F>
void StepMode::eachPicked(F&& f) {
    bool any = false;
    for (const Down& d : down_) if (d.on && d.idx < p_.lane().len) { f((int)d.idx); any = true; }
    if (!any) f(p_.ps.held.on ? p_.ps.held.idx : p_.ps.cursor);
    usedDown();
    if (p_.ps.held.on) p_.ps.held.markEdited();
}

// On a sliced lane, four slices up or down; a step's own slice goes down to AUTO, below the first
bool StepMode::fourSlices(int dir) {
    const int sel = p_.ps.sel;
    if (!p_.isSamplerPart(sel) || p_.soundValue(sel, PG_SLC, SLC_MODE) == SLICE_OFF) return false;
    const uint8_t key = (uint8_t)p_.lockKeyFor(PG_SLC, SLC_SLICE);
    const Ground& g = p_.pattern();
    // the one it plays, as the page draws it, counted from 1; where it goes (0: AUTO, -1: nowhere)
    const auto to = [&](int i, int& count) {
        const int pos = stepPos(sel, i);
        const SliceMap* m = findSlices(p_.project(), lockValue(g, pos, Panel::kSampleKey, (int16_t)p_.laneSample(sel)));
        count = m ? m->count : 0;
        const int own = lockValue(g, pos, key, p_.soundValue(sel, PG_SLC, SLC_SLICE));
        const int next = (own > 0 ? own - 1 : i) % (count ? count : 1) + 1 + dir * 4;   // count-ok: a beat of sixteenths
        return !count || next > count ? -1 : next > 0 ? next : lockValue(g, pos, key, 0) > 0 ? 0 : -1;
    };
    bool any = false, fits = true, room = true;
    eachPicked([&](int i) { int n = 0; const int v = to(i, n); any = any || n; fits = fits && v >= 0; });
    if (!any) return false;
    if (!fits) { p_.say(dir > 0 ? Toast::NoHigher : Toast::NoLower); return true; }
    eachPicked([&](int i) {
        int n = 0;
        const int v = to(i, n);
        const AudioHold hold(p_.engine());   // (the pool shifts under the sequencer)
        if (v == 0) { removeLock(p_.pattern(), stepPos(sel, i), key); return; }
        if (setLock(p_.pattern(), stepPos(sel, i), key, (int16_t)v)) put(i, true);
        else room = false;
    });
    if (!room) p_.say(Panel::lockRefusal(p_.pattern(), stepPos(sel, p_.ps.cursor)));
    p_.dirty();
    return true;
}

void StepMode::octave(int dir) {
    if (fourSlices(dir)) return;
    const int by = dir * notesAnOctave();
    bool fits = true;
    const auto notch = [&](int i) { return stepNotch(p_.project(), p_.pattern(), p_.ps.sel, p_.step(p_.ps.sel, i)); };   // (the position it sits on: an octave is counted in those)
    eachPicked([&](int i) { const int n = notch(i) + by; fits = fits && n >= lim::kNote.lo && n <= lim::kNote.hi; });
    if (!fits) { p_.say(dir > 0 ? Toast::NoHigher : Toast::NoLower); return; }
    eachPicked([&](int i) { setStepNotch(p_.project(), p_.pattern(), p_.ps.sel, i, notch(i) + by); put(i, true); });
    p_.dirty();
}

// Every held step a step longer or shorter
void StepMode::longer(int dir) {
    PanelState::Hold& h = p_.ps.held;
    if (!anyDown()) { lengthen(dir); put(h.idx, true); return; }   // (NOTES: the note just written)
    eachPicked([&](int i) {
        StepCore& s = p_.step(p_.ps.sel, i);
        s.gate = gateOf(clampi((gateLen(s.gate) + kGatePerStep - 1) / kGatePerStep + dir, 1, p_.lane().len) * kGatePerStep);
        put(i, true);
    });
    p_.dirty();
}

// Whether a step sounds, over a rhythm or not
void StepMode::put(int idx, bool on) {
    if (stepPlays(p_.pattern(), p_.ps.sel, idx, false) != on) p_.flip(idx);
}

void StepMode::wipe(int idx) {
    const AudioHold hold(p_.engine());   // (its locks, the extras with them: the pool shifts under the sequencer)
    freshStep(p_.step(p_.ps.sel, idx), p_.lane().gate);
    clearLocks(p_.pattern(), stepPos(p_.ps.sel, idx));
    put(idx, false);
}

bool StepMode::marked() const { return !onMusic() || picked_ || p_.ps.held.on || anyDown(); }
bool StepMode::verb(Key k) {
    if (k != Key::Clear && !marked()) { p_.say(sub() ? Toast::PickAHit : Toast::PickAStep); return true; }   // (never the step that happens to sound)
    if (!mine() || (k != Key::Copy && caught())) return true;
    park();
    const int first = p_.ps.held.on ? p_.ps.held.idx : p_.ps.cursor, sel = p_.ps.sel;
    Clipboard& clip = p_.clipboard();
    Str<40> lab;
    lab.add("STEP ").num(first + 1);
    if (k == Key::Copy) {
        if (!stepPlays(p_.pattern(), sel, first, false)) { p_.say(Toast::StepEmpty, first + 1); return true; }
        clip.putStep(p_.clean(), p_.transport().pat, sel, first);
        usedDown();
        p_.say(Toast::StepCopied, first + 1);
        return true;
    }
    if (k == Key::Paste && !clip.hasStep()) { p_.say(clip.hasLane() ? Toast::LaneIsCopied : Toast::NoStepCopied); return true; }
    int did = 0;
    bool all = true;
    eachPicked([&](int i) {
        const bool on = stepPlays(p_.pattern(), sel, i, false);
        if (k == Key::Clear && !on) return;
        ++did;
        if (k == Key::Ok) { p_.flip(i); return; }
        wipe(i);
        if (k != Key::Paste) return;
        const AudioHold hold(p_.engine());
        all = pasteStep(p_.project(), p_.pattern(), stepPos(sel, i), clip.step(), p_.sound()) && all;
        put(i, true);
    });
    if (!did) { p_.say(Toast::StepEmpty, first + 1); return true; }
    const bool on = stepPlays(p_.pattern(), sel, first, false);
    lab.add(k == Key::Clear ? " REMOVED" : k == Key::Paste ? " PASTED" : on ? " ON" : " OFF");
    p_.undoing().name(lab.c_str());
    if (!all) p_.say(Toast::PastedLocksLost);
    else if (did > 1) p_.say(k == Key::Clear ? Toast::StepsRemoved : k == Key::Paste ? Toast::StepsPasted : Toast::StepsSwitched, did);
    else p_.say(k == Key::Clear ? Toast::StepRemoved : k == Key::Paste ? Toast::StepPasted : on ? Toast::StepOn : Toast::StepOff, first + 1);
    p_.dirty();
    return true;
}

bool StepMode::houseKey(Key k) {
    PanelState& ps = p_.ps;
    const bool held = ps.held.on;
    const int dir = k == Key::Right || k == Key::Up ? 1 : -1;
    switch (k) {
        case Key::Sub: case Key::Osc2:   // the page's own key: the whole lane's knobs again (none picked: it goes back, as every page's does)
            if (ps.shift && k == Key::Osc2) return false;
            if (ps.shift) {
                if (!p_.transport().playing) p_.say(Toast::PressPlayFirst);
                else if (!away_) p_.say(Toast::AlreadyFollows);
                else { unpick(); away_ = false; before_ = -1; follow(); p_.say(Toast::WithTheMusic); }
                return true;
            }
            if (!picked_ || (k == Key::Osc2) != (sub() == 1)) return false;
            unpick();
            return true;
        case Key::Left: case Key::Right:
            if (held && !ps.shift) { if (mine()) longer(dir); return true; }
            if (!ps.shift) return sub() ? hit(dir) : along(ps.stepPage + dir);
            park();
            return false;   // SHIFT: a step at a time (StepMode::key)
        case Key::Up: case Key::Down:
            if (ps.shift) {   // a bar on or back
                return along((ps.stepPage / kHalves + dir) * kHalves);
            }
            if (!held) { letGo(); return false; }   // (the lane above or below)
            if (mine()) octave(dir);
            return true;
        case Key::Ok: return !ps.shift && verb(k);
        case Key::Copy: case Key::Paste: case Key::Clear: return !ps.shift && verb(k);
        default: return false;
    }
}

void StepMode::letGo() {
    for (Down& d : down_) d.on = false;
    p_.ps.held.off();
}
// A key goes up long after it went down: by then the page may be on another lane, and the step under it is not the one that was held
void StepMode::keep() {
    const PanelState& ps = p_.ps;
    const int pat = p_.transport().pat;
    if (picked_ && (!house() || lane_ != ps.sel || pat_ != pat || ps.cursor >= p_.lane().len || !ownsSteps(p_.lane()))) unpick();
    if (lane_ != ps.sel || pat_ != pat) { before_ = -1; if (lane_ != ps.sel) openedAt_ = p_.clock().nowMs(); lane_ = ps.sel; pat_ = pat; }
    for (const Down& d : down_)
        if (d.on && (!house() || d.lane != ps.sel || d.pat != pat || d.idx >= p_.lane().len || !ownsSteps(p_.lane()))) { letGo(); return; }
}

// The small ring held and a knob turned: what a new step has there, or a new lane
bool StepMode::knobHome(const Bind& b) {
    PanelState& ps = p_.ps;
    LaneHead& ln = p_.lane();
    static constexpr Arp kStart = {0, 1, 1, 60};   // (as a new lane's: Model.cpp)
    if (b.id == B::Table) switch (b.bd) {
        case BD::ArpMode: ln.arp.mode = kStart.mode; return true;
        case BD::ArpRate: ln.arp.rate = kStart.rate; return true;
        case BD::ArpOct: ln.arp.oct = kStart.oct; return true;
        case BD::ArpGate: ln.arp.gate = kStart.gate; return true;
        default: break;
    }
    if (b.id == StepSlide && !stepKnobs()) { p_.project().sounds[ps.sel].colour[engines::colour::SLIDE] = 0; return true; }
    if (!stepKnobs()) return false;
    if (!mine()) return true;
    bool known = true;
    eachPicked([&](int i) {
        StepCore& s = p_.step(ps.sel, i);
        const int pos = stepPos(ps.sel, i);
        StepCore fresh;
        freshStep(fresh, ln.gate);
        const auto extra = [&](int key) { const AudioHold hold(p_.engine()); removeLock(p_.pattern(), pos, (uint8_t)key); };
        switch (b.id) {
            case StepNudge: s.micro = 0; return;
            case StepRatchet: s.energy = packEnergy(energyLo(s), energyHi(s), 1); return;
            case StepWindow: s.energy = packEnergy(EN_BREAK, EN_PEAK, ratchet(s)); return;
            case StepPlays: s.cond = fresh.cond; return;
            case StepSlide: extra(kSlideKey); return;
            case StepSlice: extra(p_.lockKeyFor(PG_SLC, SLC_SLICE)); return;
            case B::StepSample: extra(Panel::kSampleKey); return;
            case B::Table: break;
            default: known = false; return;
        }
        switch (b.bd) {
            case BD::Note: case BD::Pitch: setStepNotch(p_.project(), p_.pattern(), ps.sel, i, 0); break;   // (the lane's resting position, as a step placed by hand has it)
            case BD::Velocity: s.vel = fresh.vel; break;
            case BD::Gate: s.gate = fresh.gate; break;
            case BD::Prob: s.prob = fresh.prob; break;
            case BD::Chord: extra(lockKeyOfStep(LS_CHORD)); break;
            case BD::Inversion: extra(lockKeyOfStep(LS_INV)); break;
            case BD::Voicing: extra(lockKeyOfStep(LS_SPREAD)); break;
            case BD::Strum: extra(lockKeyOfStep(LS_STRUM)); break;
            default: known = false; break;
        }
    });
    return known;
}

}  // namespace app
