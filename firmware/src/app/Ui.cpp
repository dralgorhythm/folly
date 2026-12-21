#include "app/Ui.h"

#include "app/KitSwap.h"

#include "app/Cards.h"
#include "app/Fmt.h"
#include "app/KitSwap.h"
#include "app/Looper.h"
#include "app/Print.h"
#include "app/MidiMap.h"
#include "app/Slicer.h"
#include "app/WaveLib.h"
#include "audio/Sounds.h"

namespace app {


constexpr uint32_t kTurnLitMs = 600;   // a knob's capsule stays lit this long after its last detent
constexpr uint32_t kShiftMapMs = 350;  // SHIFT held this long alone draws the panel map (a quick SHIFT + gesture never flashes it)
constexpr uint32_t kHomeHoldMs = 600, kHoldMs = 350, kDoubleClearMs = 650, kClearHoldMs = 1000, kDeleteAskMs = 4000, kBusyHoldMs = 10000;

// ---------------------------------------------------------------------------------------------------------------------------------
// small helpers

const Ladder& Ui::ladder() const {
    // the mockup rebuilds its ladder when the cost-relevant settings change (a JSON signature of the part descriptions)
    uint32_t h = 2166136261u;
    auto mix = [&](uint32_t v) { h = (h ^ v) * 16777619u; };
    for (int i = 0; i < kSounds; ++i) {
        const cost::PartDesc d = partDesc(pj_, i);
        mix(d.voices); mix(d.priority); mix(d.sampler);
        for (int s = 0; s < 2; ++s) { mix((uint32_t)d.voice.slot[s].audible); mix(d.voice.slot[s].unison); mix((uint32_t)d.voice.slot[s].kind); }
        mix((uint32_t)d.voice.f1); mix((uint32_t)d.voice.f2); mix(d.voice.f2On); mix((uint32_t)d.voice.route);
        mix(d.voice.drive > 0); mix(d.voice.ring > 0); mix(d.voice.sync > 0); mix(d.voice.width > 0); mix(d.voice.companding > 0);
        mix(d.voice.pd1); mix(d.voice.pd2); mix(d.voice.sub); mix(d.voice.noise); mix(d.voice.hpf); mix(d.voice.clip);
        mix(d.amp);
    }
    mix(fxDesc(pj_).fx);   // the shared effects in use: the same signature as the Instrument's, so the MIXER shows the ladder the governor walks
    mix(pj_.idle);
    if (h != ladderSig_ || ladder_.count == 0) {
        ladderSig_ = h;
        buildLadder(pj_, ladder_);
    }
    return ladder_;
}

// Everything the UI points at, made valid for the model as it is now: the sound on screen may have changed engine, the Ground may have
// switched under it (a queued switch), a lane may have got shorter. Called before every input and every frame, so no handler and no drawing ever
// reads past what exists.
void Ui::settle() {
    browseMode_.fix();
    ensurePage();
    fixPage();
    stepMode_.fix();
    if (ps.held.on && ps.held.idx >= lane().len) ps.held.off();
    if (ps.lockOn && (ps.lockPat != tp_.pat || ps.lockIdx >= pattern().lanes[ps.lockLane].len)) ps.closeLock();
    if (ps.mode == Mode::ProjectM && projectMode_.sub() == 0) cardSlots_.ensureRead();   // the slot list draws from the card as last read
}

// ---------------------------------------------------------------------------------------------------------------------------------
// bindings: what the eight knobs do in this mode

// The controller of the mode on screen: the one place that says which controller each mode has (a new mode is one more line here)
ModeController& Ui::controller() {
    switch (ps.mode) {
        case Mode::Play: return playMode_;
        case Mode::ProjectM: return projectMode_;
        case Mode::Info: return harmonyMode_.face() == HarmonyMode::LIST ? (ModeController&)projectMode_ : harmonyMode_;   // INFO: HARMONY, then the list
        case Mode::Step: return stepMode_;
        case Mode::Sound: return soundMode_;
        case Mode::Mixer: return mixerMode_;
        case Mode::Browse: return browseMode_;
        case Mode::Save: return saveMode_;
        case Mode::Fx: return fxMode_;
        case Mode::Record: return recordMode_;
        case Mode::World: return worldMode_;
        case Mode::Listen: return listenMode_;
    }
    return playMode_;
}

const ModeController& Ui::controller() const { return const_cast<Ui*>(this)->controller(); }

void Ui::bindings(Bind b[8]) const {
    for (int i = 0; i < 8; ++i) b[i] = Bind();
    controller().bindings(b);
    if (!ps.shift) return;
    const bool smp = isSamplerPart(ps.sel);
    for (int i = 0; i < 8; ++i) {   // SHIFT is the panel's coarse turn: on a sample knob that is a folder
        const int knob = b[i].id == B::Root && smp ? PickLane : b[i].id == B::StepSample ? PickStep : b[i].id == B::Param && ps.page == PG_SMP && b[i].arg == 0 ? PickPage : -1;
        if (knob >= 0) { b[i].id = B::Folder; b[i].arg = (int8_t)knob; }
    }
}

// What a field binding can reach (Binding.h)
// (const, because describe() reads through it while drawing. One context serves describe and apply: the Project it reaches is the Ui's by
// reference anyway, and the REC settings are cast back for the same reason. A read-only BindCtx would drop the cast.) The step's extras are locks in
// the model: they are loaded into ex_ here, and apply() writes them back (storeStepEx).
BindCtx Ui::bindCtx(const Bind& bd) const {
    Ground& g = pj_.grounds[tp_.pat];
    ex_ = stepEx(ps.sel, ps.cursor);
    return BindCtx{pj_, g, g.lanes[ps.sel], stepAt(g, ps.sel, ps.cursor), ex_, const_cast<RecSettings&>(recSess_.settings()), ps.sel, projectMode_.midiLane(), bd.arg};
}

// The four rows that turn a step's extras: what they turned goes back into the Ground's locks
static bool stepExRow(BD bd) { return bd == BD::Chord || bd == BD::Inversion || bd == BD::Voicing || bd == BD::Strum; }

void Ui::describe(const Bind& bd, int i, Cell& c) const {
    c = Cell();
    if (bd.id == B::Table) { bindDescribe(bindDesc(bd.bd), bindCtx(bd), c); finishCell(i, c); return; }
    if (controller().describe(bd, i, c)) { finishCell(i, c); return; }
    const LaneHead& ln = lane();
    const bool smp = isSamplerPart(ps.sel);
    const int arg = bd.arg;
    switch (bd.id) {
        case B::None: c.dis = true; c.disabledMsg = "NOTHING ON THIS KNOB"; break;
        case B::Root:
            if (smp) browser_.cell(pickFor(PickLane), c);
            else { c.label.add(arg ? "LANE SMP" : "ROOT"); noteName(c.value, ln.root); }
            break;
        case B::Folder: {
            c.label.add("FOLDER");
            if (!lib_.count) { c.value.add("?"); c.dis = true; c.disabledMsg = "NO SAMPLES ON THE CARD"; break; }
            const int cat = browser_.folder(pickFor(arg));
            int at = 0;
            const int n = lib_.catsInUse(cat, at);
            c.value.add(lib_.cats[cat]);
            c.tag.num(at + 1).ch('/').num(n);
            c.bar = n > 1 ? (float)at / (float)(n - 1) : 0.0f;
            break;
        }
        case B::Length: c.label.add("LENGTH"); c.value.num(ln.len); c.bar = ln.len / (float)kLenMax; break;
        case B::Hits: c.label.add("HITS"); c.value.num(ln.euK); c.bar = ln.len ? (float)ln.euK / ln.len : 0; break;
        default: break;
    }
    finishCell(i, c);
}

// what every cell gets, whoever filled it
void Ui::finishCell(int i, Cell& c) const {
    if (tracker() && !c.idleExempt && !stepPlays(pattern(), ps.sel, ps.cursor, false)) c.idle = true;   // an empty step's knobs: the first turn puts the last note on it
    // the corner tag: INFO on a read-only cell, LOCK on a locked one, a cost badge, else the knob's name
    if (c.ro) { c.tag.clear(); c.tag.add("INFO"); c.costTag = false; }
    else if (c.lock) { c.tag.clear(); c.tag.add("LOCK"); c.costTag = false; }
    else if (c.tag.empty() && ps.shift && !c.dis) { c.tag.add("FAST"); c.costTag = false; }   // SHIFT held: every knob turns six times as far
    else if (c.tag.empty()) { c.tag.ch(i < 4 ? 'T' : 'B').num(i % 4 + 1); c.costTag = false; }
}

void Ui::cells(Cell out[8]) const {   // (as the model is now: the caller settle()s first, as drawing does)
    Bind b[8];
    bindings(b);
    for (int i = 0; i < 8; ++i) describe(b[i], i, out[i]);
}

bool Ui::worldView(worlds::SlotView& out, int& slot, uint8_t& channel) const {
    slot = worldMode_.slot();
    channel = worldMode_.laneTaps() ? lane().channel : worlds::kNoChannel;
    bool ok;
    {
        const AudioHold hold(engine_);   // the slot is the audio interrupt's: 128 bytes, copied whole and nothing more
        ok = status_.worldView(slot, out);
    }
    if (ok) worlds::settle(out);
    return ok;
}

const WorldSetup& Ui::worldSetup(int slot) const { return pattern().worlds[slot < 0 ? 0 : slot < cap::kWorldSlots ? slot : cap::kWorldSlots - 1]; }

void Ui::frame(UiFrameState& f) const {
    f.tp.playing = tp_.playing;
    f.tp.songPlaying = tp_.songPlaying;
    f.tp.pat = tp_.pat;
    f.tp.nextPat = tp_.nextPat;
    f.tp.fill = tp_.fill;
    f.tp.songIdx = tp_.songIdx;
    f.tp.playRow = tp_.playRow;
    f.tp.repLeft = tp_.repLeft;
    f.tp.shownStep = tp_.shownStep;
    cells(f.cells);
    for (int i = 0; i < kSounds; ++i) f.voices[i] = activeVoices(i);
    if (ps.mode == Mode::Listen)
        for (int i = 0; i < cap::kListenPoints; ++i) f.listen[i] = status_.listenOut(curSound(), i);
    f.degradeLevel = degradeLevel();
    f.active = turnEnc_ >= 0 && clock_.nowMs() - turnAt_ < kTurnLitMs ? turnEnc_ : -1;
    f.shiftMap = shiftMap();
    f.hand = handDown_;
}

bool Ui::shiftMap() const { return ps.shift && !shiftUsed_ && clock_.nowMs() - shiftAt_ >= kShiftMapMs; }

// The knob's bar without building the whole cell, the same value describe() would put on c.bar: B::Table from its row, this mode's bespoke knobs from
// their controller, and the knobs Ui's own switch owns (ROOT, FOLDER, LENGTH, HITS) here. < 0: no bar (knobPlace then uses the place() path).
float Ui::knobBar(const Bind& bd) {
    if (bd.id == B::Table) return bindBar(bindDesc(bd.bd), bindCtx(bd));
    const float b = controller().bar(bd);
    if (b >= 0.0f) return b;
    LaneHead& ln = lane();
    switch (bd.id) {
        case B::Folder: {
            if (!lib_.count) return -1.0f;
            int at = 0;
            const int n = lib_.catsInUse(browser_.folder(pickFor(bd.arg)), at);
            return n > 1 ? (float)at / (float)(n - 1) : 0.0f;
        }
        case B::Length: return ln.len / (float)kLenMax;
        case B::Hits: return ln.len ? (float)ln.euK / ln.len : 0.0f;
        case B::Root: return isSamplerPart(ps.sel) ? browser_.bar(pickFor(PickLane)) : -1.0f;   // a synth root has no bar: knobPlace's own switch places it
        default: return -1.0f;
    }
}

float Ui::knobPlace(int enc, float* stop) {
    float gap = 0.0f;
    if (stop) *stop = 0.0f;
    if (enc < 0 || enc >= 8) return -1.0f;
    Bind b[8];
    bindings(b);
    LaneHead& ln = lane();
    const int arg = b[enc].arg;
    const ModeController& mc = controller();
    const float bar = knobBar(b[enc]);
    if (bar >= 0.0f) {
        if (b[enc].id == B::Table) bindGap(bindDesc(b[enc].bd), bindCtx(b[enc]), gap);
        else if (!mc.gap(b[enc], gap)) switch (b[enc].id) {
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
    if (b[enc].id == B::Table) {
        if (!bindPlace(bindDesc(b[enc].bd), bindCtx(b[enc]), v, lo, hi)) return -1.0f;
        return at(v, lo, hi);
    }
    if (mc.place(b[enc], v, lo, hi)) {
        const float p = at(v, lo, hi);
        float g = 0.0f;
        if (stop && mc.gap(b[enc], g)) *stop = g;   // (what the limits do not say: an octave is twelve of the 48)
        return p;
    }
    switch (b[enc].id) {   // the limits are apply()'s
        case B::Root: return isSamplerPart(ps.sel) ? -1.0f : at(ln.root, lim::kRoot.lo, lim::kRoot.hi);   // (a sample knob's place is its cell's bar: below 0 here means no samples)
        default: return -1.0f;
    }
}

void Ui::apply(const Bind& bd, int d) {
    LaneHead& ln = lane();
    const int sg = signOf(d);
    const int arg = bd.arg;
    if (bd.id == B::Table) {
        const BindDesc& e = bindDesc(bd.bd);
        bindApply(e, bindCtx(bd), d);
        if (stepExRow(bd.bd) && !putStepEx(ps.sel, ps.cursor, ex_)) say(lockRefusal(pattern(), stepPos(ps.sel, ps.cursor)));
        if (e.flags & BF_RELISTEN) recSess_.listen(true);
        return;
    }
    if (controller().apply(bd, d)) return;
    switch (bd.id) {
        case B::Root:
            if (isSamplerPart(ps.sel)) pickTurn(pickFor(PickLane), sg);
            else ln.root = (uint8_t)clampi(ln.root + d, lim::kRoot.lo, lim::kRoot.hi);
            break;
        case B::Folder: pickFolderTurn(pickFor(arg), sg); break;
        case B::Length:
        {
            const int n = clampi(ln.len + sg, 1, kLenMax);
            if (ln.euK > n) ln.euK = (uint8_t)n;
            ln.euR = (uint8_t)(ln.euR % n);
            ln.len = (uint8_t)n;
            fixPage();
        }
            break;
        case B::Hits:
            ln.euK = (uint8_t)clampi(ln.euK + sg, 0, ln.len);
            if (ln.euK) ln.source = SRC_EUCLID;   // an emptied lane: hits bring the rhythm back
            break;
        default: break;
    }
}

void Ui::turn(int enc, int detents) {
    if (enc < 0 || enc >= 8 || detents == 0 || exportSess_.running()) return;
    shiftUse();
    turnEnc_ = (int8_t)enc;   // its capsule lights while it turns (design 5)
    turnAt_ = clock_.nowMs();
    settle();
    stepMode_.noTap();
    clearDown_ = false;
    deleteAsked_ = -1;
    Bind b[8];
    bindings(b);
    Cell c;
    describe(b[enc], enc, c);
    if (c.dis) {
        // the disabling controller's describe() put the reason on the cell; whoever set c.dis owns the message
        if (c.disabledMsg) say(c.disabledMsg);
        return;
    }
    if (c.ro) {
        Text t;
        if (c.value == "IN PROJECT") t.add("MIDI CHANNELS ARE PER LANE: PROJECT > MIDI");   // the part's old MIDI CH
        else t.add(c.label.c_str()).add(": INFORMATION ONLY, NOT A SETTING");
        say(t.c_str());
        return;
    }
    if (ps.mode == Mode::Save) saveMode_.touch();
    const int coarse = ps.shift ? 6 : 1;
    // hold + turn: edits the held step, never toggles it; an open lock moves to it first, so the turn goes into the held step's lock
    if (ps.held.on && (ps.mode == Mode::Step || (PanelState::modeLocksOnPages(ps.mode) && ps.lockOn))) {
        if (!ps.held.edited) {
            ps.cursor = ps.held.idx;
            if (ps.lockOn) ps.moveLock(tp_.pat, ps.sel, ps.held.idx);
        }
        ps.held.markEdited();
    }
    if (tracker()) stepMode_.touch(b[enc]);
    // held TEMP keeps what the turn moved, to put it back on release (a setup move, tempo or a MODEL, is not TEMP's: it stays)
    if (temp_.edit(pj_, tp_.pat < kGrounds ? tp_.pat : 0, [&] { apply(b[enc], detents * coarse); }) == Temp::Full) say("TEMP IS FULL");
    dirty();
}

// ---------------------------------------------------------------------------------------------------------------------------------
// navigation

void Ui::setMode(Mode m, int page) {
    if (ps.mode == Mode::Record && m != Mode::Record) recordMode_.leave();
    ps.enterMode(m, page);
    dirty();
}

void Ui::goBack() {
    if (ps.mode == Mode::Play) { say("ALREADY ON THE MAIN SCREEN"); return; }
    int bp = 0;
    const Mode bm = ps.backTarget(bp);
    if (ps.mode == Mode::Record && bm != Mode::Record) recordMode_.leave();
    ps.goBack(bm, bp);
    if (ps.mode == Mode::Record) {   // back on the REC screen: its input was closed on the way out
        recSess_.open();
    }
    dirty();
}

void Ui::selectLane(int i) {
    if (ps.lockOn && ps.lockLane != i) ps.closeLock();
    ps.sel = i;
    fixPage();
    dirty();
}

void Ui::fixPage() {
    const LaneHead& l = lane();
    const int pages = (l.len + 7) / 8 > 1 ? (l.len + 7) / 8 : 1;
    if (ps.stepPage > pages - 1) ps.stepPage = pages - 1;
    if (ps.cursor > l.len - 1) ps.cursor = l.len - 1;
}

void Ui::ensurePage() {   // a sound page the lane's engine has not got: the same place's first face
    if (ps.mode != Mode::Sound) return;
    const UnitId e = sound().engine;
    if (placeOfSoundPage(ps.page, e) != Place::Count) return;
    Place p = placeOfAnyPage(ps.page);
    if (p == Place::Count) p = Place::Excite;
    ps.page = faceOf(p, e, 0).page;
}

Place Ui::place() const {
    switch (ps.mode) {
        case Mode::Play: return Place::Home;
        case Mode::Step: return Place::Step;
        case Mode::Sound: {
            const Place p = placeOfSoundPage(ps.page, sound().engine);
            return p == Place::Count ? Place::Excite : p;
        }
        case Mode::Fx: return Place::Fx;
        case Mode::Mixer: return Place::Mix;
        case Mode::Browse: return Place::File;
        case Mode::ProjectM: return Place::Memory;
        case Mode::Info: return Place::Info;
        case Mode::Record: return Place::Rec;
        case Mode::World: return Place::World;
        case Mode::Listen: return Place::Listen;
        default: return Place::Count;   // SAVE: no key opens it
    }
}

int Ui::face() const {
    const Place p = place();
    if (p == Place::Step) return stepMode_.sub() == 0 ? 0 : stepMode_.sub() == 2 ? 1 : 2;
    if (p == Place::World) return worldMode_.slot();   // its faces are the two slots, A and B
    if (p == Place::Fx) return fxMode_.face();         // DESK, SLOTS
    if (p == Place::Info) return harmonyMode_.face();  // HARMONY, SETUP
    if (p == Place::Excite || p == Place::Body || p == Place::Colour) {
        const UnitId e = sound().engine;
        for (int i = 0, n = facesOf(p, e); i < n; ++i)
            if (faceOf(p, e, i).page == ps.page) return i;
    }
    return 0;
}

int Ui::faces() const {
    const Place p = place();
    return p == Place::Count ? 1 : facesOf(p, sound().engine);
}

// The arrows move the faces of the page on screen (design 11.2). False: it has one face, and the arrows are the lanes there.
bool Ui::stepFace(int dir) {
    const int n = faces();
    if (n < 2) return false;
    const int f = (face() + dir + n) % n;
    const Place p = place();
    soundMode_.endEdit();
    if (p == Place::Step) stepMode_.setFace(f);
    else if (p == Place::Fx) fxMode_.setFace(f);
    else if (p == Place::Info) harmonyMode_.setFace(f);
    else setMode(Mode::Sound, faceOf(p, sound().engine, f).page);
    say(faceOf(p, sound().engine, f).name);
    return true;
}

// A key of the panel map: its page, or home when it is the page on screen (back to the page that holds an open step lock).
void Ui::openPlace(const ViewRow& v) {
    if (!v.built) {
        Text t;
        t.add("NO ").add(v.name).add(" YET");
        say(t.c_str());
        return;
    }
    soundMode_.endEdit();
    if (place() == v.place) {
        if (ps.lockOn && v.place != Place::Step) goBack();
        else setMode(Mode::Play);
        return;
    }
    switch (v.place) {
        case Place::Excite: case Place::Body: case Place::Colour:
            setMode(Mode::Sound, faceOf(v.place, sound().engine, 0).page);
            break;
        case Place::Fx: setMode(Mode::Fx); fxMode_.entered(); break;
        case Place::File: browseMode_.open(); setMode(Mode::Browse); break;
        case Place::World: worldMode_.entered(); setMode(Mode::World); break;
        case Place::Info: harmonyMode_.setFace(HarmonyMode::HARMONY); setMode(Mode::Info); break;   // face one first (design 11.2)
        default: setMode(v.mode); break;
    }
}

void Ui::selectPattern(int p) {
    p = clampi(p, 0, kGrounds - 1);
    ps.closeLock();
    if (tp_.playing) {
        tp_.nextPat = (int8_t)(p == tp_.pat ? -1 : p);
        Text t;
        if (tp_.nextPat < 0) t.add("STAYING ON P").num(tp_.pat + 1);
        else t.ch('P').num(p + 1).add(" NEXT" GLYPH_DOT "AT THE END OF P").num(tp_.pat + 1);
        say(t.c_str());
    } else {
        tp_.pat = (uint8_t)p;
        tp_.nextPat = -1;
        tp_.pstep = 0;
    }
    fixPage();
    dirty();
}

void Ui::openSaveMode() { saveMode_.open(); }

// ---------------------------------------------------------------------------------------------------------------------------------
// transport

void Ui::start() {
    if (tp_.playing) return;
    if (tp_.clockExt) say(audio::sounds::clockSource(pj_) == 1 ? "WAITING FOR THE MIDI CLOCK" : "WAITING FOR THE SYNC INPUT");
    tp_.pstep = 0;
    tp_.songPlaying = 0;   // (no SONG key since L11: PLAY plays the pattern on screen)
    tp_.gstep = -1;
    tp_.shownStep = -1;
    tp_.playGen = tp_.playGen + 1;
    tp_.playing = 1;   // last: the sequencer starts on this
    dirty();
}

void Ui::stop() {
    tp_.playing = 0;
    tp_.gstep = -1;
    tp_.pstep = 0;
    tp_.nextPat = -1;
    tp_.songPlaying = 0;
    tp_.jumpTo = -1;
    dirty();
}

// ---------------------------------------------------------------------------------------------------------------------------------
// keys

void Ui::keyDown(Key k) {
    if (exportSess_.running()) {              // the whole instrument is busy: STOP, or wait
        if (k == Key::Stop) exportSess_.cancel();
        return;
    }
    settle();
    stepMode_.noTap();
    clearDown_ = false;
    if (k != Key::Clear) deleteAsked_ = -1;
    if (k == Key::Lane) { laneDown_ = true; laneDownAt_ = clock_.nowMs(); }
    if (k != Key::Shift) shiftUse();
    switch (k) {
        case Key::Shift: ps.shift = true; shiftAt_ = clock_.nowMs(); shiftUsed_ = false; dirty(); return;
        case Key::Fill:   // momentary: Energy lifts to the bar line while held; SHIFT + FILL drains it (app/Energy.h)
            tp_.fill = ps.shift ? 0 : 1;
            postFill(ps.shift ? FH_DRAIN : FH_FILL);
            say(ps.shift ? "DRAIN TO THE BAR" : "FILL TO THE BAR");
            return;
        case Key::StepK:
            if (kitPending(tp_.kit)) { say("A KIT IS LANDING" GLYPH_DOT "TEMP AFTER THE BAR"); return; }   // (TEMP's home values would be the old kit's)
            temp_.press(); say("TEMP"); dirty(); return;   // TEMP (design L12): held, the knobs' turns go home when it is let go
        case Key::Rec:
            if (ps.mode == Mode::Record) { recordMode_.key(k); return; }
            // design L9: held, REC writes what the lane keys play; REC + PLAY latches it; a tap with nothing played opens the recorder (keyUp)
            if (recLatched_) { recLatched_ = false; say("REC OFF"); dirty(); return; }
            recHeld_ = true;
            recUsed_ = false;
            dirty();
            return;
        case Key::Spare: handDown_ = true; dirty(); return;   // HAND: held, the lane keys are the hand's cards (handKey)
        case Key::Info:   // INFO: opens on its release, unless a lane key played a chord while held
            infoDown_ = true;
            infoUsed_ = false;
            dirty();
            return;
        case Key::ModK:   // FX: opens on its release, unless it threw a lane while held
            fxDown_ = true;
            fxThrew_ = false;
            return;
        case Key::Count: return;
        default: pressKey(k); return;
    }
}

void Ui::openRecorder() {
    if (!recorder_.recAvailable()) { say("RECORDING IS ON THE DRUMBOY ITSELF"); return; }
    setMode(Mode::Record);
    recSess_.open();
    say("REC STARTS, OK KEEPS, " GLYPH_RING " DROPS");
}

void Ui::keyUp(Key k) {
    if (k == Key::Rec && recHeld_) {
        recHeld_ = false;
        dirty();
        if (!recUsed_) openRecorder();
    }
    if (k == Key::Lane) laneDown_ = false;
    if (k == Key::Ok) stepMode_.okUp();
    if (k == Key::Clear) clearDown_ = false;
    if (k == Key::Shift) { ps.shift = false; dirty(); }
    if (k == Key::Fill && fillHold_ != FH_NONE) { tp_.fill = 0; postFill(FH_NONE); dirty(); }
    if (k == Key::StepK && temp_.held()) tempUp();
    if (k == Key::Spare && handDown_) { handDown_ = false; dirty(); }
    if (k == Key::Info && infoDown_) {
        infoDown_ = false;
        dirty();
        if (!infoUsed_) pressKey(Key::Info);
    }
    if (k == Key::ModK && fxDown_) {
        fxDown_ = false;
        for (uint32_t& t : throwTapped_) t = 0;
        if (!fxThrew_) pressKey(Key::ModK);
    }
}

// THROW (design 12.2, T24; latch: research/effects-multifx-borrow.md B5). The lane's send on the slot goes full while held (fx::FxSection::setThrow).
void Ui::throwKey(int lane) {
    const int s = ps.shift ? 1 : 0;
    const uint32_t bit = 1u << lane;
    fxThrew_ = true;
    Text t;
    t.add("LANE ").num(lane + 1);
    if (throwLatch_[s] & bit) {   // latched: this press lets it go
        throwLatch_[s] &= ~bit;
        throwHeld_[s] &= ~bit;
        throwSet(lane, s, false);
        t.add(" THROW OFF");
    } else if (throwTapped_[s] & bit) {   // again in the same hold: it stays thrown
        throwLatch_[s] |= bit;
        throwSet(lane, s, true);
        t.add(" THROW LATCHED");
    } else {
        throwHeld_[s] |= bit;
        throwTapped_[s] |= bit;
        throwSet(lane, s, true);
        t.add(" THROWN TO ").ch(s ? 'B' : 'A');
    }
    say(t.c_str());
}

// HAND + a lane key (design L15): the card in that slot of the hand lands on the table, covering the card of its type (When, What, Where), or
// lifts if it is the one there, bringing back what it covered. Playing, it goes through the landing queue: on the bar line, SHIFT on the next
// step (Sequencer::cardLand, which latches its roles against the last bar's hits). Stopped, it lands here and now, roles against no hits.
void Ui::handKey(int slot) {
    const uint16_t id = pj_.hand[slot];
    const CardDef* d = cardById(id);
    Text t;
    if (!d) { say(t.add("NO CARD ON KEY ").num(slot + 1).c_str()); return; }
    if (d->slot == CardSlot::None) { say("STARTERS MAKE GROUNDS"); return; }   // (a Starter is not a table card: the DECK page plays it)
    const bool lift = tp_.cards.idAt(d->slot) == id;
    t.add(d->name);
    if (!tp_.playing) {
        const uint16_t none[kLanes] = {};
        bool done;
        {
            const AudioHold hold(engine_);   // (the interrupt sees the card down, or not yet)
            const CardCtx ctx{(uint8_t)(tp_.pat < kGrounds ? tp_.pat : 0), (uint8_t)ps.sel, none};
            done = lift ? tp_.cards.lift(pj_, d->slot, CardCtx{ctx.ground, tp_.cards.slot(d->slot).coveredSel, none})
                        : tp_.cards.land(pj_, id, ctx);
        }
        say(t.add(!done ? " DOES NOTHING HERE" : lift ? " LIFTED" : " DOWN").c_str());
        dirty();
        return;
    }
    const core::LandGrid grid = ps.shift ? core::LandGrid::Step : core::LandGrid::Bar;
    const core::Landing l = lift ? core::Landing{core::LandKind::CardLift, grid, (uint8_t)d->slot, 0, 0}
                                 : core::Landing{core::LandKind::CardLand, grid, (uint8_t)ps.sel, 0, id};
    if (!tp_.landings.push(l)) { say("TOO MANY CHANGES WAITING"); return; }
    if (grid == core::LandGrid::Step) t.add(lift ? " LIFTS NOW" : " NOW");
    else t.add(lift ? " LIFTS AT THE BAR" : " AT THE BAR");
    say(t.c_str());
}

// HARMONY held (H04b, design 14.5): lane keys 1-7 are the scale's chords I-VII, 8 the last one again, 9 and 10 the key a fifth down and up.
// Playing, a chord lands on the next bar line (SHIFT: now) in place of the progression's, and with REC it is written into the slot it
// replaced. Stopped, it is written at HARMONY's slot cursor, which moves on.
void Ui::chordKey(int key) {
    constexpr int kDegrees = lim::kChordDegree.hi + 1, kAgain = kDegrees, kFifthDown = kDegrees + 1, kFifth = 7;
    infoUsed_ = true;
    Text t;
    if (key > kAgain) {
        pj_.key = (uint8_t)mod(pj_.key + (key == kFifthDown ? -kFifth : kFifth), 12);
        say(t.add("KEY ").add(kNoteNames[pj_.key]).c_str());
        return;
    }
    const int degree = key < kDegrees ? key : lastChord_;
    lastChord_ = (uint8_t)degree;
    static const char* const kNumerals[kDegrees] = {"I", "II", "III", "IV", "V", "VI", "VII"};
    t.add(kNumerals[degree]);
    if (!tp_.playing) {
        harmonyMode_.writeSlot(degree);
        say(t.add(" WRITTEN").c_str());
        return;
    }
    const bool rec = recHeld_ || recLatched_;
    if (recHeld_) recUsed_ = true;
    const core::LandGrid grid = ps.shift ? core::LandGrid::Step : core::LandGrid::Bar;
    if (!tp_.landings.push(core::Landing{core::LandKind::Chord, grid, (uint8_t)degree, 0, (uint16_t)(rec ? 1 : 0)})) { say("TOO MANY CHANGES WAITING"); return; }
    say(t.add(grid == core::LandGrid::Step ? " NOW" : " AT THE BAR").add(rec ? ", WRITTEN" : "").c_str());
}

void Ui::throwSet(int lane, int slot, bool on) {
    engine_.throwSend(lane, slot, on);
    dirty();
}

// TEMP let go: everything it moved goes home on the project's TEMP LAND line (the audio interrupt lands it, app/Temp.h). Stopped, or with the
// landing queue full, it goes home here and now.
void Ui::tempUp() {
    core::Landing l;
    if (!temp_.release(pj_, l)) { dirty(); return; }
    if (!tp_.playing || !tp_.landings.push(l)) {
        const AudioHold hold(engine_);   // (the interrupt sees all of it home, or none)
        tp_.temp.landed = tp_.temp.posted;   // (posted, and spent here: nothing waits)
        temp_.home(pj_);
    }
    dirty();
}

void Ui::pressKey(Key k) {
    if (controller().key(k)) return;   // the mode's own keys; the rest do the same in every mode
    switch (k) {
        case Key::Play: {
            if (recHeld_) {   // REC + PLAY: recording stays on until REC again (both hands free for the lane keys)
                recUsed_ = true;
                recLatched_ = true;
                say("REC ON");
                if (!tp_.playing) start();
                break;
            }
            if (tp_.playing) { stop(); break; }
            start();
            bool any = false;
            for (int l = 0; l < kLanes; ++l) any = any || laneHasContent(l);
            if (!any) say("NOTHING TO PLAY YET" GLYPH_DOT GLYPH_DISC " WRITES A RHYTHM" GLYPH_DOT "I HAS THE FACTORY PROJECTS");
            break;
        }
        case Key::Stop: stop(); tp_.shownStep = -1; dirty(); break;
        case Key::Lane: setMode(Mode::Play); break;   // HOME (design 11.3)
        case Key::SongK: undo(); break;                // UNDO (SHIFT + CLEAR stays)
        case Key::Left: case Key::Right:   // the faces of the page; on a page of one face, the lanes
            if (ps.shift && ps.mode == Mode::Play) {   // SHIFT + ◁ ▷ on HOME: the Ground before or after (until DECK holds them: design L9)
                const int from = tp_.nextPat >= 0 ? tp_.nextPat : tp_.pat;
                selectPattern(clampi(from + (k == Key::Right ? 1 : -1), 0, kGrounds - 1));
                break;
            }
            if (!stepFace(k == Key::Right ? 1 : -1)) selectLane((ps.sel + (k == Key::Right ? 1 : kLanes - 1)) % kLanes);
            break;
        // on a screen with a list (SONG rows, BROWSE, FX views, PROJECT card slots) the mode takes up/down; elsewhere they pick a lane
        case Key::Up: selectLane((ps.sel + 9) % kLanes); break;
        case Key::Down: selectLane((ps.sel + 1) % kLanes); break;
        case Key::Add: addKey(); break;
        case Key::Mute: muteKey(); break;
        case Key::Copy: copyKey(); break;
        case Key::Paste: pasteKey(); break;
        case Key::Clear: clearKey(); break;
        default:
            if (const ViewRow* v = viewOfKey(k)) openPlace(*v);
            break;
    }
}

void Ui::debugSetVoices(int part, int n) {
    if (part < 0 || part >= kSounds || isSamplerPart(part)) return;
    pj_.sounds[part].voices = (uint8_t)clampi(n, 1, 8);   // past the knob's lim::voicesMax(false) on purpose: a bench loads the engine beyond what a player can
    dirty();
}

bool Ui::debugLoadPreset(int part, int id) {
    if (part < 0 || part >= kSounds || isSamplerPart(part)) return false;
    selectLane(part);   // (a lane owns its sound)
    setMode(Mode::Browse);   // (the typed transition: REC left, the back key and the lock as any switch leaves them)
    browseMode_.setCat(0);
    settle();
    int row = -1;
    for (int k = 0, n = browseMode_.count(); k < n; ++k)
        if (browseMode_.item(k) == id) { row = k; break; }
    if (row < 0) return false;
    browseMode_.setIdx(row);
    browseMode_.key(Key::Ok);
    previewPending_ = -1;   // selecting a row in BROWSE auditions it (three notes at once): not wanted when a script loads presets
    return true;
}

// The FILL key reaches the sequencer through the landing queue, at the next step line, so a tap shorter than a step still counts. A full queue
// keeps the hold to post again each tick: a lost release would hold a fill on for ever.
void Ui::postFill(uint8_t hold) {
    fillHold_ = hold;
    fillRepost_ = !tp_.landings.push(core::Landing{core::LandKind::Fill, core::LandGrid::Step, hold, 0, 0});
}

// MUTE lands on the bar line, SHIFT + MUTE at the next step (design: "everything lands on the bar line; SHIFT means now"). The audio
// interrupt flips it on its step line (core/Landing.h); stopped, it flips here and now.
void Ui::muteKey() {
    const int l = ps.sel;
    Sound& so = sound();
    Text t;
    t.add("LANE ").num(l + 1);
    if (!tp_.playing) {
        so.mute = !so.mute;
        say(t.add(so.mute ? " MUTED" : " ON").c_str());
        return;
    }
    const uint8_t n = (uint8_t)(tp_.muteFlips[l] + 1);
    const core::LandGrid grid = ps.shift ? core::LandGrid::Step : core::LandGrid::Bar;
    tp_.muteFlips[l] = n;   // (counted first, so the flip is never landed and not yet counted)
    if (!tp_.landings.push(core::Landing{core::LandKind::MuteFlip, grid, (uint8_t)l, 0, n})) {
        tp_.muteFlips[l] = (uint8_t)(n - 1);
        say("TOO MANY CHANGES WAITING");
        return;
    }
    bool muted, pending;
    {
        const AudioHold hold(engine_);   // the mute and the count of landed flips, from the same moment
        muted = so.mute != 0;
        pending = mutePending(tp_, l);
    }
    const bool will = muted != pending;   // what the lane is once what waits has landed
    if (!pending) t.add(muted ? " STAYS MUTED" : " STAYS ON");
    else if (grid == core::LandGrid::Step) t.add(will ? " MUTED" : " ON");
    else t.add(will ? " MUTES AT THE BAR" : " BACK AT THE BAR");
    say(t.c_str());
}

// ● is PRINT ("keep", design L14): the selected lane's last pass, as the hit ring kept it, becomes its steps. One undo.
void Ui::addKey() {
    if (temp_.held()) {   // TEMP + PRINT keeps the tweak only (design section 6): what TEMP moved stays when it is let go
        say(temp_.keep() ? "TWEAK KEPT" : "NOTHING TO KEEP");
        return;
    }
    const HitRing* ring = status_.hitRing();
    const int gi = tp_.pat < kGrounds ? tp_.pat : 0, li = ps.sel;
    Ground& g = pj_.grounds[gi];
    PrintPlan plan;
    {
        const AudioHold hold(engine_);   // the ring is the audio interrupt's: read it whole
        if (ring) planPrint(*ring, gi, li, g.bars * cap::kStepsPerBar, g.lanes[li].gate, plan);
        else plan.hits = 0;
    }
    Text t;
    if (!plan.hits) {
        t.add("NOTHING PLAYED ON LANE ").num(li + 1).add(" TO PRINT");
        say(t.c_str());
        return;
    }
    Str<40> lab;
    lab.add("PRINT LANE ").num(li + 1);
    undo_.laneSnap(lab.c_str(), gi, li, sound(), g);
    int nOld = 0;
    const StepLock* old = undo_.laneSnapLocks(&nOld);
    int lost;
    {
        const AudioHold hold(engine_);   // the sequencer reads the lane's steps and locks: it sees all of it, or none
        lost = applyPrint(g, li, plan, old, nOld);
        tp_.reread = (uint16_t)(tp_.reread | 1u << li);   // (the step before read its next step as it was, #456)
    }
    t.add("LANE ").num(li + 1).add(" PRINTED" GLYPH_DOT);
    if (plan.cut) t.add("FIRST ").num(plan.len).add(" OF ").num(plan.window).add(" STEPS");   // (a Ground longer than a lane: its first pass)
    else t.num(plan.len).add(" STEPS");
    if (lost) t.add(GLYPH_DOT).num(lost).add(" LOCKS DID NOT FIT");
    else t.add(GLYPH_DOT "SHIFT + " GLYPH_RING " UNDOES");
    say(t.c_str());
    dirty();
}

void Ui::copyKey() {
    Text t;
    if (ps.shift) {   // SHIFT + C: the whole pattern
        clip_.putPattern(pattern());
        t.add("PATTERN P").num(tp_.pat + 1).add(" COPIED");
    } else {
        clip_.putLane(pattern(), ps.sel, sound().engine);
        t.add("LANE ").num(ps.sel + 1).add(" COPIED");
    }
    say(t.c_str());
}

void Ui::pasteKey() {
    Text t;
    Str<40> lab;
    if (ps.shift) {   // SHIFT + P: the whole pattern (also into another project)
        if (!clip_.hasPattern()) { say("NO PATTERN COPIED" GLYPH_DOT "SHIFT + C COPIES ONE"); return; }
        const int i = tp_.pat;
        lab.add("PASTE ON P").num(i + 1);
        undo_.groundSnap(lab.c_str(), i, pj_.grounds[i]);
        {
            const AudioHold hold(engine_);   // the sequencer reads the steps and their locks: it sees all of the Ground, or none
            pj_.grounds[i] = clip_.pattern();
        }
        t.add("PASTED TO P").num(i + 1).add(GLYPH_DOT "SHIFT + " GLYPH_RING " UNDOES");
        say(t.c_str());
        return;
    }
    if (!clip_.hasLane()) { say("NOTHING COPIED"); return; }
    lab.add("PASTE ON LANE ").num(ps.sel + 1);
    undo_.laneSnap(lab.c_str(), tp_.pat, ps.sel, sound(), pattern());
    bool all;
    {
        const AudioHold hold(engine_);   // (as above: the lane whole; its sound stays the lane's)
        all = pasteLane(pattern(), ps.sel, clip_.lane(), sound().engine);
    }
    t.add("PASTED TO LANE ").num(ps.sel + 1);
    if (!all) t.add(GLYPH_DOT "SOME LOCKS DID NOT FIT");
    t.add(GLYPH_DOT "SHIFT + " GLYPH_RING " UNDOES");
    say(t.c_str());
}

void Ui::clearKey() {
    if (ps.shift) { undo(); return; }   // SHIFT + CLEAR = undo
    Text t;
    if (ps.lockOn) {
        const int pos = lockPos();
        if (pos < 0) { ps.closeLock(); return; }   // the sequencer switched pattern since settle(): the lock went with it (#57)
        int first = 0;
        const int n = findLocks(pattern(), pos, &first);
        {
            const AudioHold hold(engine_);   // (the pool shifts under the sequencer)
            clearLocks(pattern(), pos);
        }
        if (n) t.add("STEP ").num(ps.lockIdx + 1).add(": ").num(n).add(n > 1 ? " LOCKS CLEARED" : " LOCK CLEARED");
        else t.add("NO LOCKS ON THIS STEP");
        say(t.c_str());
        return;
    }
    if (tracker()) { stepMode_.clear(); return; }
    LaneHead& ln = lane();
    const uint32_t now = clock_.nowMs();
    clearDown_ = (ps.mode == Mode::Play || ps.mode == Mode::Step) && !ps.held.on && !laneDown_;   // the hold: where the lanes are on show, with no other key down
    clearDownAt_ = now;
    clearFrom_.kind = UndoStack::Kind::None;
    clearFrom_.ground = (uint8_t)tp_.pat;
    if (!laneHasContent(ps.sel)) {   // nothing to take, so the undo stays: after a hold it is the whole pattern
        t.add("LANE ").num(ps.sel + 1).add(" IS EMPTY");
        say(t.c_str());
        return;
    }
    const bool sameLane = undo_.laneClearOf(tp_.pat, ps.sel);
    const bool second = hasClearPress_ && now - lastClear_ < kDoubleClearMs;
    // one undo must bring back what was there before the FIRST press of a double press
    if (!(second && sameLane)) undo_.laneClear(tp_.pat, ps.sel, pattern());
    Str<40> label;
    if (second) {
        label.add("LANE ").num(ps.sel + 1).add(" EMPTIED");
        ln.source = SRC_STEPS;
        for (int i = 0; i < kMaxSteps; ++i) step(ps.sel, i).flags &= (uint8_t)~kStepOn;
        t.add("LANE ").num(ps.sel + 1).add(" EMPTY" GLYPH_DOT "SHIFT + " GLYPH_RING " UNDOES");
    } else {
        label.add("EDITS CLEARED");
        for (int i = 0; i < kMaxSteps; ++i) step(ps.sel, i).flags &= (uint8_t)~kStepOn;
        t.add("EDITS CLEARED" GLYPH_DOT "CLEAR AGAIN EMPTIES THE LANE");
    }
    lastClear_ = now;
    hasClearPress_ = true;
    undo_.relabel(label.c_str());
    clearFrom_ = undo_.entry();
    say(t.c_str());
}

// CLEAR held: every lane loses its rhythm, its tapped steps and whatever the steps held. The lanes keep their sounds, levels and mutes.
void Ui::emptyPattern() {
    if (clearFrom_.ground != tp_.pat) { say("THE PATTERN CHANGED" GLYPH_DOT "NOTHING EMPTIED"); return; }
    Ground& p = pattern();
    bool any = clearFrom_.kind == UndoStack::Kind::LaneClear;
    for (int l = 0; l < kLanes; ++l) any = any || p.lanes[l].euK || laneHasContent(l);
    Text t;
    t.add("P").num(tp_.pat + 1);
    if (!any) {   // the undo stays: a second hold must not lose what the first one took
        t.add(" IS EMPTY");
        say(t.c_str());
        return;
    }
    Str<40> lab;
    lab.add("P").num(tp_.pat + 1).add(" EMPTIED");
    undo_.groundSnap(lab.c_str(), tp_.pat, p, &clearFrom_);   // (a press that cleared a lane: one undo must bring back what was there before it)
    {
        const AudioHold hold(engine_);   // (its locks go: the pool shifts under the sequencer)
        for (int l = 0; l < kLanes; ++l) emptyLane(l);
    }
    t.add(" EMPTY" GLYPH_DOT "SHIFT + " GLYPH_RING " UNDOES");
    say(t.c_str());
}

// ---------------------------------------------------------------------------------------------------------------------------------
// the card

void Ui::loadSlot() {
    const int i = slot_;
    SlotInfo si;
    Text t;
    if (i >= 0 && !cardSlots_.info(i, si)) {
        t.add("SLOT ").num(i + 1).add(" IS EMPTY" GLYPH_DOT "SHIFT + OK SAVES HERE");
        say(t.c_str());
        return;
    }
    if (tp_.playing) stop();
    Project* keep = undo_.projectBuffer();
    if (!keep) { say("NO MEMORY FOR UNDO" GLYPH_DOT "NOT LOADED"); return; }
    int missing = 0;
    if (i == kNewSlot) {                      // a new song, dealt from the Starter STARTER shows; the next NEW deals the one after it
        const CardDef& c = starterCard(starter_);
        *keep = pj_;
        Str<40> lab;
        lab.add("NEW SONG FROM ").add(c.name);
        undo_.projectSnap(lab.c_str(), loadedSlot_);
        card_.loadStarter(c.id, pj_);
        Str<sizeof(pj_.name)> name;   // the song is called after its Starter until it is renamed (a saved copy keeps it)
        name.upper(c.name);
        memset(pj_.name, 0, sizeof(pj_.name));
        memcpy(pj_.name, name.c_str(), (size_t)name.size());
        loadedSlot_ = kNewSlot;
        starter_ = (starter_ + 1) % starterCount();
        loaded();
        t.add(pj_.name).add(" DEALT" GLYPH_DOT "SHIFT + " GLYPH_RING " UNDOES");
        say(t.c_str());
        return;
    }
    if (i < 0) {                              // (the firmware's own: nothing can go wrong with it)
        *keep = pj_;
        Str<40> lab;
        lab.add("LOAD OF ").add(factoryProjectName(i + kFactoryProjects));
        undo_.projectSnap(lab.c_str(), loadedSlot_);
        card_.loadFactory(i + kFactoryProjects, pj_);
        loadedSlot_ = i;
        loaded();
        t.add(pj_.name).add(" LOADED" GLYPH_DOT "SHIFT + " GLYPH_RING " UNDOES");
        say(t.c_str());
        return;
    }
    // read first: a slot that cannot be read costs neither the project in memory nor the undo waiting on the copy
    card_.busy("LOADING" GLYPH_ELLIPSIS);
    if (!card_.peekSlot(i, missing)) {
        t.add("SLOT ").num(i + 1).add(" COULD NOT BE READ");
        say(t.c_str());
        return;
    }
    *keep = pj_;
    card_.takePeek(pj_);
    Str<40> lab;
    lab.add("LOAD OF SLOT ").num(i + 1);
    undo_.projectSnap(lab.c_str(), loadedSlot_);
    loadedSlot_ = i;
    loaded();
    t.add(pj_.name).add(" LOADED");
    if (card_.loadFellBack()) t.add(GLYPH_DOT "LATEST SAVE DAMAGED" GLYPH_DOT "THE ONE BEFORE IT");
    if (missing) t.add(GLYPH_DOT).num(missing).add(missing == 1 ? " SAMPLE MISSING" : " SAMPLES MISSING");
    t.add(GLYPH_DOT "SHIFT + " GLYPH_RING " UNDOES");
    say(t.c_str());
}

// A Ground (EXPORT's PATTERN knob; songs left the model at the flip) to files: the work goes on in tick(), a slice at a time
void Ui::exportSong() {
    if (tp_.playing && exportSess_.kind() != EXPORT_MIDI) stop();   // (a MIDI file is worked out to the side, and what plays plays on)
    if (!exportSess_.start()) {
        say(exportSess_.note());
        return;
    }
    dirty();
}

// What a project that has just arrived needs
void Ui::loaded() {
    temp_.drop();   // (its log named the old project's values)
    syncLoaded();
    browser_.forget();
    engine_.stopAllSound();
    tp_.nextPat = -1;
    ps.closeLock();
    ensurePage();
    fixPage();
}

void Ui::saveSlot() {
    const int i = slot_;
    if (i == kNewSlot) { say("NEW DEALS A SONG" GLYPH_DOT "PICK A CARD SLOT TO SAVE IT"); return; }
    if (i < 0) { say("A FACTORY PROJECT STAYS AS IT IS" GLYPH_DOT "PICK A CARD SLOT"); return; }
    if (temp_.held() || tempPending(tp_.temp)) {   // a save never keeps a held TEMP (design L17): it goes home first, and the hold ends
        const AudioHold hold(engine_);
        if (tempPending(tp_.temp)) tp_.temp.cancelled = tp_.temp.posted;   // (the landing that waits finds nothing to do)
        tp_.temp.landed = tp_.temp.posted;
        temp_.home(pj_);
        tp_.temp.held = 0;
    }
    SlotInfo prev;
    const bool had = cardSlots_.info(i, prev);
    Str<16> name;
    if (had) name.add(prev.name);
    else if (loadedSlot_ < 0 && loadedSlot_ != kNoSlot) name.add(pj_.name);   // a factory project keeps its name in its first slot
    else name.add("PROJECT ").num(i + 1);
    memset(pj_.name, 0, sizeof(pj_.name));
    memcpy(pj_.name, name.c_str(), name.size() < (int)sizeof(pj_.name) - 1 ? (size_t)name.size() : sizeof(pj_.name) - 1);
    Text t;
    if (!card_.saveSlot(i, pj_)) {
        const char* why = card_.cardProblem();
        t.add("NOT SAVED").add(GLYPH_DOT).add(why ? why : "CARD WRITE FAILED");
        say(t.c_str());
        return;
    }
    loadedSlot_ = i;
    cardSlots_.refresh(i);
    Str<40> lab;
    lab.add("SAVE TO SLOT ").num(i + 1);
    undo_.cardSave(lab.c_str(), i);
    t.add(had ? "OVERWROTE" : "SAVED TO").add(" SLOT ").num(i + 1).add(GLYPH_DOT).add(name.c_str());
    if (had) t.add(GLYPH_DOT "SHIFT + " GLYPH_RING " UNDOES");
    say(t.c_str());
}

// CLEAR on a slot asks, and again deletes. What was there stays in memory for one undo: the card keeps no copy, because a rename is the two directory writes the
// saves stay away from. The copy takes the undo's place only once the slot has gone, so a refused delete leaves the undo that was waiting.
void Ui::deleteSlot() {
    if (projectMode_.sub() != 0) { say("PICK A SLOT FIRST"); return; }
    const int i = slot_;
    if (i == kNewSlot) { say("PICK A CARD SLOT TO DELETE"); return; }
    if (i < 0) { say("A FACTORY PROJECT CANNOT BE DELETED"); return; }
    SlotInfo si;
    Text t;
    const uint32_t now = clock_.nowMs();
    if (!cardSlots_.info(i, si)) {
        if (now - deleteAskedAt_ < 400) return;   // a bounce of the press that deleted: what that said stays
        t.add("SLOT ").num(i + 1).add(" IS EMPTY");
        say(t.c_str());
        return;
    }
    if (deleteAsked_ != i || now - deleteAskedAt_ >= kDeleteAskMs) {
        deleteAsked_ = i;
        deleteAskedAt_ = now;
        deleteUnread_ = false;
        t.add(GLYPH_RING " AGAIN DELETES ").add(si.name);
        say(t.c_str());
        dirty();
        return;
    }
    if (now - deleteAskedAt_ < 400) return;   // a bounce of the press that asked
    card_.busy("DELETING" GLYPH_ELLIPSIS);
    int missing = 0;
    const Project* copy = deleteUnread_ ? nullptr : card_.peekSlot(i, missing);
    if (!copy && !deleteUnread_) {            // no copy, no undo: one more press, knowing that
        deleteUnread_ = true;
        deleteAskedAt_ = now;
        t.add("SLOT ").num(i + 1).add(" CANNOT BE READ" GLYPH_DOT GLYPH_RING " AGAIN DELETES IT FOR GOOD");
        say(t.c_str());
        dirty();
        return;
    }
    const bool fellBack = copy && card_.loadFellBack();
    deleteAsked_ = -1;
    dirty();
    deleteAskedAt_ = now;
    if (!card_.deleteSlot(i)) {
        const char* why = card_.cardProblem();
        t.add("NOT DELETED").add(GLYPH_DOT).add(why ? why : "CARD WRITE FAILED");
        say(t.c_str());
        return;
    }
    cardSlots_.refresh(i);
    const int8_t wasLoaded = (int8_t)loadedSlot_;
    if (loadedSlot_ == i) loadedSlot_ = kNoSlot;   // what is in memory stays, and no longer has a place on the card
    t.add("SLOT ").num(i + 1).add(" DELETED");
    if (copy) {
        Str<40> lab;
        lab.add("DELETE OF SLOT ").num(i + 1);
        undo_.slotDelete(lab.c_str(), i, *copy, wasLoaded);
        if (fellBack || missing) {
            t.add(GLYPH_DOT "UNDO:");
            if (fellBack) t.add(" OLDER SAVE");
            if (fellBack && missing) t.add(",");
            if (missing) t.ch(' ').num(missing).add(missing == 1 ? " SAMPLE LOST" : " SAMPLES LOST");
        } else {
            t.add(GLYPH_DOT).add(si.name);
        }
        t.add(GLYPH_DOT "SHIFT + " GLYPH_RING " UNDOES");
    } else {
        if (undo_.cardSaveOf(i)) undo_.clear();   // what that undo would take back has gone
        t.add(GLYPH_DOT "NO UNDO");
    }
    say(t.c_str());
}

// ---------------------------------------------------------------------------------------------------------------------------------
// undo

void Ui::undo() {
    if (undo_.kind() == UndoStack::Kind::KitSnap && kitPending(tp_.kit)) { say("THE KIT IS STILL LANDING"); return; }   // (it would land over the undo)
    const UndoStack::Result r = undo_.undo(pj_, engine_, card_);
    const UndoStack::Entry& u = r.entry;
    if (u.kind == UndoStack::Kind::None) { say("NOTHING TO UNDO"); return; }
    // what the panel keeps beside the project goes back with it
    switch (u.kind) {
        case UndoStack::Kind::Slices:
            if (r.sliced) soundMode_.fixSel(r.sliced->count);
            break;
        case UndoStack::Kind::SoundPages: loaded_[u.lane] = u.i16b; break;
        case UndoStack::Kind::LaneSample: browser_.clearLaneFolder(u.lane); break;
        case UndoStack::Kind::StepSample: browser_.clearStepMoved(); break;
        case UndoStack::Kind::SoundEngine:
            loaded_[u.lane] = u.i16b;
            ensurePage();
            break;
        case UndoStack::Kind::ProjectSnap:
            browser_.forget();
            loadedSlot_ = u.i8a;
            tp_.nextPat = -1;
            ps.closeLock();
            ensurePage();
            fixPage();
            break;
        case UndoStack::Kind::SlotDelete:
            if (r.done) loadedSlot_ = u.i8a;
            break;
        case UndoStack::Kind::KitSnap:
            syncLoaded();
            ensurePage();
            break;
        default: break;
    }
    if (u.kind == UndoStack::Kind::CardSave || u.kind == UndoStack::Kind::SlotDelete) cardSlots_.refresh(u.idx);
    if (loadedSlot_ >= 0 && !cardSlots_.has(loadedSlot_)) loadedSlot_ = kNoSlot;   // an undo can lead to a slot that has since gone
    Text t;
    if (r.done) {
        t.add("UNDONE: ").add(u.label.c_str());
        if (r.lostLocks) t.add(GLYPH_DOT).num(r.lostLocks).add(" LOCKS DID NOT FIT");
    } else {
        const char* why = card_.cardProblem();
        t.add("NOT UNDONE").add(GLYPH_DOT).add(why ? why : "THE CARD STAYS AS IT IS");
    }
    say(t.c_str());
}

// ---------------------------------------------------------------------------------------------------------------------------------
// the bottom keys

void Ui::pressLayer(int i) {
    if (ps.mode == Mode::Play) {   // HOME (design L9): a lane key plays its sound and selects the lane; SHIFT + key selects it silently
        if (!ps.shift) playLane(i);
        selectLane(i);
        return;
    }
    if (ps.mode == Mode::Step) {
        const LaneHead& ln = lane();
        if (i == 8) { ps.stepPage = ps.stepPage > 0 ? ps.stepPage - 1 : 0; ps.cursor = ps.stepPage * 8; dirty(); return; }
        if (i == 9) {
            const int last = (ln.len + 7) / 8 - 1;
            ps.stepPage = ps.stepPage + 1 < last ? ps.stepPage + 1 : last;
            ps.cursor = ps.stepPage * 8;
            dirty();
            return;
        }
        const int idx = ps.stepPage * 8 + i;
        if (idx >= ln.len) return;
        ps.cursor = idx;
        step(ps.sel, idx).flags ^= kStepOn;
        dirty();
    } else selectLane(i);
}

// STEP on a KEY or CHORD lane (H04c, design 14.5): the lane keys are ten notes, BASE and up (KEY: scale degrees, CHORD: chord tones); a FREE
// lane keeps the step grid (SHIFT + a key selects that lane either way: layerDown). Stopped, a note is written at the cursor, which moves on; playing, it sounds,
// and with REC it is written where it fell (writeRecorded).
bool Ui::noteLane() const {
    if (sound().engine == core::unit::Sampler) return false;
    const Follow f = (Follow)lane().pitch;
    return f == Follow::Key || f == Follow::Chord;
}

void Ui::noteKey(int i) {
    const bool rec = stepRecording();
    if (recHeld_) recUsed_ = true;
    LiveHit h{(uint8_t)ps.sel, (uint8_t)(tp_.fill ? kLiveAccent : kLiveVel), keyFrame_, keyBlock_, (uint8_t)(rec ? 1 : 0)};
    h.notch = (int8_t)i;
    tp_.live.push(h);
    if (tp_.playing) return;
    const int len = lane().len;
    if (len <= 0) return;
    StepCore& st = step(ps.sel, ps.cursor % len);
    st.note = (int8_t)i;
    st.flags |= kStepOn;
    ps.cursor = (ps.cursor + 1) % len;
    ps.stepPage = ps.cursor / 8;
    dirty();
}

void Ui::playLane(int i) {
    // fixed velocity (L9), the accent while FILL is held; on the sample the press was stamped (Input::drain via layerDown's block/frame)
    const bool rec = stepRecording();
    if (recHeld_) recUsed_ = true;
    tp_.live.push(LiveHit{(uint8_t)i, (uint8_t)(tp_.fill ? kLiveAccent : kLiveVel), keyFrame_, keyBlock_, (uint8_t)(rec ? 1 : 0)});
}

void Ui::writeRecorded() {
    // what the sequencer placed: the lane's step on, at the tap's velocity and timing offset (a HOME tap says when, not what: its note stays;
    // a note key on STEP says which note too)
    RecHit h;
    bool any = false, other = false;
    while (tp_.recorded.pop(h)) {
        if (h.lane >= kLanes) continue;
        LaneHead& ln = pattern().lanes[h.lane];
        if (ln.source != SRC_STEPS || ln.len == 0) { other = true; continue; }
        StepCore& st = step(h.lane, h.place % ln.len);
        st.flags |= kStepOn;
        st.vel = h.vel;
        st.micro = (int8_t)clampi(h.micro, lim::kMicro.lo, lim::kMicro.hi);
        if (h.notch != kLiveBase) st.note = (int8_t)clampi(h.notch, lim::kNote.lo, lim::kNote.hi);   // a note key's note (H04c)
        any = true;
    }
    if (other) say("REC WRITES STEP LANES");
    if (any) dirty();
}

void Ui::layerDown(int i, uint32_t block, uint16_t frame) {
    keyBlock_ = block;
    keyFrame_ = frame;
    layerDown(i);
    keyBlock_ = 0;
    keyFrame_ = 0;
}

void Ui::layerDown(int i) {
    if (exportSess_.running()) return;
    settle();
    shiftUse();
    clearDown_ = false;
    deleteAsked_ = -1;
    if (ps.mode == Mode::Save) return;
    if (handDown_ && i < cap::kHandSlots) { handKey(i); return; }   // HAND held: the hand's cards
    if (fxDown_ && i < kLanes) { throwKey(i); return; }   // FX held: THROW
    if (infoDown_ && i < kLanes) { chordKey(i); return; }   // INFO held: chords
    if (tracker()) { stepMode_.layerDown(i); return; }
    if (ps.mode == Mode::Step && !ps.lockOn && ps.shift && i < kLanes) { selectLane(i); return; }   // SHIFT + a lane key: that lane (H04c)
    if (ps.mode == Mode::Step && !ps.lockOn && noteLane()) { noteKey(i); return; }   // a KEY or CHORD lane: the lane keys are its notes
    const bool lockedSound = ps.lockOn && PanelState::modeLocksOnPages(ps.mode) && i < 8;
    if (!lockedSound && (ps.mode != Mode::Step || i >= 8)) { pressLayer(i); return; }
    const int idx = ps.stepPage * 8 + i;
    if (idx >= lane().len) return;
    // the held step is selected at once, so knobs turned while it is held edit THAT step; a tap still toggles it
    ps.held.start(i, idx, clock_.nowMs());
    if (!ps.lockOn) { ps.cursor = idx; dirty(); }
}

void Ui::layerUp(int i) {
    for (int s = 0; s < cap::kSendSlots; ++s) {   // a held throw ends with its key (a latched one stays)
        const uint32_t bit = 1u << i;
        if (!(throwHeld_[s] & bit)) continue;
        throwHeld_[s] &= ~bit;
        if (!(throwLatch_[s] & bit)) throwSet(i, s, false);
        return;
    }
    settle();   // (a held step a pattern switch made too long for its lane is let go)
    const PanelState::Hold h = ps.held;
    ps.held.off();
    if (!h.on || h.i != i || h.latch) return;
    Text t;
    if (h.edited) { dirty(); return; }   // held and edited: the step keeps its state, no lock is left open
    if (h.lng) {                          // held without turning anything: open the step's lock
        ps.openLock(tp_.pat, ps.sel, h.idx);
        ps.cursor = h.idx;
        t.add("LOCK STEP ").num(h.idx + 1).add(": PICK A SOUND PAGE, TURN A KNOB");
        say(t.c_str());
        return;
    }
    if (ps.lockOn) {                        // a lock is open: a tap moves it, tapping the same step closes it
        if (ps.lockIdx == h.idx && ps.lockLane == ps.sel) { ps.closeLock(); say("LOCK OFF"); }
        else {
            ps.moveLock(tp_.pat, ps.sel, h.idx);
            ps.cursor = h.idx;
            t.add("LOCK STEP ").num(h.idx + 1);
            say(t.c_str());
        }
        return;
    }
    if (tracker()) { dirty(); return; }   // (there a key is a lane: it has moved the cursor, and steps are not tapped)
    ps.cursor = h.idx;
    step(ps.sel, h.idx).flags ^= kStepOn;
    dirty();
}

// ---------------------------------------------------------------------------------------------------------------------------------

void Ui::tick() {
    settleKitSwap(pj_, tp_, engine_);   // a kit that landed: its engine locks in the Grounds that were not playing (app/KitSwap.h)
    settle();
    writeRecorded();
    if (fillRepost_) postFill(fillHold_);
    const uint32_t now = clock_.nowMs();
    tp_.startRow = -1;
    switch (exportSess_.pump()) {
        case ExportSession::Pump::Idle: break;
        case ExportSession::Pump::Running: return;
        case ExportSession::Pump::Progress: dirty(); return;
        case ExportSession::Pump::Finished:
            seenSongEnds_ = tp_.songEnds;         // (its passes are not the end of a song)
            seenPatChanges_ = tp_.patChanges;
            say(exportSess_.note());
            dirty();
            return;
    }
    if (ps.held.on && !ps.held.edited && !ps.held.lng && now - ps.held.at >= kHoldMs) {
        ps.held.markLong();
        Text t;
        t.add("STEP ").num(ps.held.idx + 1).add(": TURN A KNOB TO EDIT IT, OR RELEASE TO OPEN ITS LOCK");
        say(t.c_str());
    }
    if (laneDown_ && now - laneDownAt_ >= kHomeHoldMs) {   // L held: home (the press itself went back one level)
        laneDown_ = false;
        if (ps.mode != Mode::Play) { ps.held.off(); ps.closeLock(); setMode(Mode::Play); say("HOME"); }   // (from SAVE the press itself already cancelled it)
    }
    if (deleteAsked_ >= 0 && now - deleteAskedAt_ >= kDeleteAskMs) { deleteAsked_ = -1; dirty(); }
    if (clearDown_ && now - clearDownAt_ >= kClearHoldMs) {
        clearDown_ = false;
        emptyPattern();
    }
    if (tp_.patChanges != seenPatChanges_) {   // the sequencer switched pattern: a lock on the old one closes
        seenPatChanges_ = tp_.patChanges;
        ps.closeLock();
        fixPage();
        dirty();
    }
    if (tp_.songEnds != seenSongEnds_) {
        seenSongEnds_ = tp_.songEnds;
        say("END OF SONG");
    }
    if (previewPending_ >= 0 && (int32_t)(now - previewAt_) >= 0) {
        // (the preview plays CATHODE patches only: another engine's preset, or a lane of another engine, is heard when it is loaded)
        if (presetEngine(previewPending_) == core::unit::Cathode && pj_.sounds[curSound()].engine == core::unit::Cathode)
            preview_.previewPreset(curSound(), previewPending_);
        previewPending_ = -1;
    }
    if (const char* why = browser_.pump(now)) say(why);
    // the CPU governor gave something up or took it back
    const int lvl = degradeLevel();
    if (lvl != lastDegrade_) {
        const int was = lastDegrade_;
        lastDegrade_ = lvl;
        const Ladder& l = ladder();
        const int k = (lvl > was ? lvl : was) - 1;
        Text t;
        if (lvl > was) t.add("DEGRADE ").num(lvl).add(": ");
        else t.add("RESTORED: ");
        if (k >= 0 && k < l.count) describeStep(t, l.steps[k]);
        say(t.c_str());
    }
    // things that change the screen without an input: a toast or a lane flash running out, the playhead, the MIXER's live numbers
    if (toasts_.changed(clock_.nowMs())) dirty();
    if (shiftMap() != shiftMapShown_) { shiftMapShown_ = !shiftMapShown_; dirty(); }
    const int shown = tp_.playing ? tp_.shownStep : -1;
    if (shown != lastShown_) { lastShown_ = shown; dirty(); }
    if ((ps.mode == Mode::Mixer || (ps.mode == Mode::Listen && tp_.playing)) && now - lastLive_ >= 100) { lastLive_ = now; dirty(); }   // (LISTEN: its tracks move)
    if (ps.mode == Mode::Record) {
        const char* m;
        if (recSess_.poll(now, m)) {
            if (m) say(m);
            dirty();
        }
    }
    if (now - lastIdle_ >= 50) {   // (it reads every lane of every Ground, out in SDRAM: not on every pass of the main loop)
        lastIdle_ = now;
        uint32_t busy = 0;
        for (int i = 0; i < kSounds; ++i) {   // a part played live stays in the budget for a while: going in and out with each note would change the ladder under every other part
            if (status_.activeVoices(i) > 0) busyUntil_[i] = now + kBusyHoldMs;
            if ((int32_t)(busyUntil_[i] - now) > 0) busy |= 1u << i;
        }
        refreshIdle(pj_, busy);
        refreshSlices();
        refreshLoops();
    }
}

void Ui::refreshLoops() {
    if ((int32_t)(clock_.nowMs() - loopKnobAt_) < 150) return;   // still turning
    for (int l = 0; l < kLanes; ++l) {   // (a sampler's pages are its sound's: one pass over the sounds)
            const audio::sounds::Pages* pg = audio::sounds::pagesOf(pj_.sounds[l]);
            const int smp = laneSample(l);
            const int16_t* sm = pg[lanePageIndex(PG_SMP)];
            const int16_t* lp = pg[lanePageIndex(PG_LOOP)];
            if (!isSamplerPart(l) || smp < 0 || smp >= lib_.count || sm[3] != 2 || lp[LP_AUTO] == AUTO_OFF) continue;
            const SampleItem& it = lib_.items[smp];
            if (!it.data || it.length < 2) continue;   // not in memory yet: a later tick
            const LoopFit* had = findLoopFit(pj_, smp, sm[1], sm[2], lp[LP_AUTO], lp[LP_SEARCH], loopFadeKey(lp));
            if (had && had->frames == it.length) continue;
            LoopFit* to = had ? const_cast<LoopFit*>(had) : loopFitFor(pj_);
            if (!to) continue;   // every entry is in use: this lane stays on its knobs' points
            LoopRegion r;
            loopRegion(sm, lp, it.length, it.rate, r);
            uint32_t s = (uint32_t)r.start, e = (uint32_t)r.end;
            float corr = 0.0f;
            const bool found = findLoopPoints(it.data, it.length, it.rate, s, e, lp[LP_AUTO], lp[LP_SEARCH], r.fade, s, e, corr);
            LoopFit fresh;
            memset(&fresh, 0, sizeof(fresh));
            fresh.sample = (int16_t)smp;
            fresh.wantS = sm[1];
            fresh.wantE = sm[2];
            fresh.algo = (uint8_t)lp[LP_AUTO];
            fresh.search = (uint8_t)lp[LP_SEARCH];
            fresh.fadeKey = loopFadeKey(lp);
            fresh.corr = (uint8_t)(corr * 100.0f + 0.5f);
            fresh.frames = it.length;
            fresh.start = s;
            fresh.end = e;
            {
                const AudioHold hold(engine_);
                *to = fresh;
            }
            if (l == curLaneIndex()) {
                Text t;
                if (found) t.add("LOOP FOUND").add(GLYPH_DOT).fixed((double)(e - s) / it.rate, 3).add(" S");
                else t.add("NO BETTER LOOP THERE");
                say(t.c_str());
            }
            return;
        }
}

void Ui::refreshSlices() {
    const bool due = sliceCutFor_ >= 0 && (int32_t)(clock_.nowMs() - sliceCutAt_) >= 120;
    bool waiting = false;
    for (int l = 0; l < kLanes; ++l) {
        const int smp = laneSample(l);
        if (!isSamplerPart(l) || smp < 0 || smp >= lib_.count) continue;
        const SampleItem& it = lib_.items[smp];
        const bool wants = audio::sounds::pagesOf(pj_.sounds[l])[lanePageIndex(PG_SLC)][SLC_MODE] != SLICE_OFF;
        const SliceMap* had = findSlices(pj_, smp);
        const bool asked = due && smp == sliceCutFor_ && (wants || had);
        if (!asked && !(wants && (!had || had->frames != it.length))) continue;
        if (!it.data || it.length < 2) { waiting = waiting || asked; continue; }   // not in memory yet: a later tick
        cutSlices(l, smp, asked);
        return;
    }
    if (due && !waiting) sliceCutFor_ = -1;
}

bool Ui::cutSlices(int l, int smp, bool asked) {
    const SampleItem& it = lib_.items[smp];
    const int16_t* slc = audio::sounds::pagesOf(pj_.sounds[l])[lanePageIndex(PG_SLC)];
    static SliceMap fresh;   // (not on the stack, and the audio is held only for the copy)
    fresh.sample = (int16_t)smp;
    if (sliceCutFor_ == smp) sliceCutFor_ = -1;
    SliceMap* to = sliceMapFor(pj_, smp);
    if (!to) { say("16 SAMPLES ARE CUT ALREADY"); return false; }
    const int n = detectSlices(it.data, it.length, it.rate, slc[SLC_SENS], kSliceGrid[clampi(slc[SLC_GRID], 0, kSliceGridChoices - 1)], fresh);
    if (asked && to->sample == smp) rememberSlices(*to, true);   // what the knob replaces comes back with undo. (A tick's own cut is not yours to undo.)
    {
        const AudioHold hold(engine_);
        *to = fresh;
    }
    soundMode_.resetSel();
    if (l != curLaneIndex()) return true;
    Text t;
    const int beats = kSliceBeats[clampi(slc[SLC_BEATS], 0, kSliceBeatChoices - 1)];
    t.num(n).add(n == 1 ? " SLICE" : " SLICES").add(GLYPH_DOT).num(beats).add(beats == 1 ? " BEAT" GLYPH_DOT : " BEATS" GLYPH_DOT).fixed(beats * 60.0 / lib_.seconds(smp), 1).add(" BPM");
    if (asked) t.add(GLYPH_DOT "SHIFT + " GLYPH_RING " UNDOES");
    say(t.c_str());
    return true;
}

}  // namespace app
