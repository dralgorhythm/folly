#include "app/Ui.h"

#include "app/Fmt.h"
#include "app/Looper.h"
#include "app/MidiMap.h"
#include "app/Slicer.h"
#include "app/WaveLib.h"

namespace app {


constexpr uint32_t kHomeHoldMs = 600, kHoldMs = 350, kDoubleClearMs = 650, kClearHoldMs = 1000, kDeleteAskMs = 4000, kBusyHoldMs = 10000;

// ---------------------------------------------------------------------------------------------------------------------------------
// small helpers

const Ladder& Ui::ladder() const {
    // the mockup rebuilds its ladder when the cost-relevant settings change (a JSON signature of the part descriptions)
    uint32_t h = 2166136261u;
    auto mix = [&](uint32_t v) { h = (h ^ v) * 16777619u; };
    for (int i = 0; i < kParts; ++i) {
        const cost::PartDesc d = partDesc(pj_, i);
        mix(d.voices); mix(d.priority); mix(d.sampler);
        for (int s = 0; s < 2; ++s) { mix((uint32_t)d.voice.slot[s].audible); mix(d.voice.slot[s].unison); mix((uint32_t)d.voice.slot[s].kind); }
        mix((uint32_t)d.voice.f1); mix((uint32_t)d.voice.f2); mix(d.voice.f2On); mix((uint32_t)d.voice.route);
        mix(d.voice.drive > 0); mix(d.voice.ring > 0); mix(d.voice.sync > 0); mix(d.voice.width > 0); mix(d.voice.companding > 0);
        mix(d.voice.pd1); mix(d.voice.pd2); mix(d.voice.sub); mix(d.voice.noise); mix(d.voice.hpf); mix(d.voice.clip);
        mix(d.amp);
    }
    mix(fxDesc(pj_).fx);   // the shared effects in use: the same signature as the Instrument's, so the MIXER shows the ladder the governor walks
    mix(pj_.partsIdle);
    if (h != ladderSig_ || ladder_.count == 0) {
        ladderSig_ = h;
        buildLadder(pj_, ladder_);
    }
    return ladder_;
}

void Ui::fixSongRow() { songMode_.fix(); }

// Everything the UI points at, made valid for the model as it is now: the part on screen may have changed type, the pattern may have
// switched under it (a queued switch, a song), a lane may have got shorter, a song may have lost its rows. Called before every input
// and every frame, so no handler and no drawing ever reads past what exists.
void Ui::settle() {
    browseMode_.fix();
    ensurePage();
    fixPage();
    stepMode_.fix();
    fixSongRow();
    if (ps.held.on && ps.held.idx >= lane().n) ps.held.off();
    if (ps.lockOn && (ps.lockPat != tp_.pat || ps.lockIdx >= pattern().lanes[ps.lockLane].n)) ps.closeLock();
    fxMode_.fix();
    if (ps.mode == Mode::ProjectM && projectMode_.sub() == 0) cardSlots_.ensureRead();   // the slot list draws from the card as last read
    if (tp_.songPlaying) {   // a song replaced or undone while it plays (paste, undo): its position stays inside it
        const int rows = pj_.songs[tp_.songIdx].nRows;
        if (rows == 0 || tp_.playRow >= rows || tp_.jumpTo >= rows) {
            {   // the sequencer moves these at a pattern end
                const AudioHold hold(engine_);
                if (rows == 0) tp_.songPlaying = 0;   // no rows left: the pattern plays on
                else if (tp_.playRow >= rows) tp_.playRow = (uint8_t)(rows - 1);
                if (tp_.jumpTo >= rows) tp_.jumpTo = -1;
            }
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------------------
// bindings: what the eight knobs do in this mode

// The controller of the mode on screen: the one place that says which controller each mode has (a new mode is one more line here)
ModeController& Ui::controller() {
    switch (ps.mode) {
        case Mode::Play: return playMode_;
        case Mode::Song: return songMode_;
        case Mode::ProjectM: return projectMode_;
        case Mode::Step: return stepMode_;
        case Mode::Sound: return soundMode_;
        case Mode::Mixer: return mixerMode_;
        case Mode::Browse: return browseMode_;
        case Mode::Save: return saveMode_;
        case Mode::Fx: return fxMode_;
        case Mode::Record: return recordMode_;
    }
    return playMode_;
}

const ModeController& Ui::controller() const { return const_cast<Ui*>(this)->controller(); }

void Ui::bindings(Bind b[8]) const {
    for (int i = 0; i < 8; ++i) b[i] = Bind();
    controller().bindings(b);
    if (!ps.shift) return;
    const bool smp = isSamplerPart(lane().part);
    for (int i = 0; i < 8; ++i) {   // SHIFT is the panel's coarse turn: on a sample knob that is a folder
        const int knob = b[i].id == B::Root && smp ? PickLane : b[i].id == B::StepSample ? PickStep : b[i].id == B::Param && ps.page == PG_SMP && b[i].arg == 0 ? PickPage : -1;
        if (knob >= 0) { b[i].id = B::Folder; b[i].arg = (int8_t)knob; }
    }
}

// What a field binding can reach (Binding.h)
// (const, because describe() reads through it while drawing. One context serves describe and apply: the Project it reaches is the Ui's by
// reference anyway, and the REC settings are cast back for the same reason. A read-only BindCtx would drop the cast.)
BindCtx Ui::bindCtx(const Bind& bd) const {
    Pattern& pat = pj_.patterns[tp_.pat];
    Lane& ln = pat.lanes[ps.sel];
    const int midiLane = projectMode_.midiLane();
    return BindCtx{pj_, ln, ln.st[ps.cursor], pj_.songs[tp_.songIdx], const_cast<RecSettings&>(recSess_.settings()), pat.lanes[midiLane], midiLane, songMode_.row(), bd.arg};
}

void Ui::describe(const Bind& bd, int i, Cell& c) const {
    c = Cell();
    if (bd.id == B::Table) { bindDescribe(bindDesc(bd.bd), bindCtx(bd), c); finishCell(i, c); return; }
    if (controller().describe(bd, i, c)) { finishCell(i, c); return; }
    const Lane& ln = lane();
    const bool smp = isSamplerPart(ln.part);
    const int arg = bd.arg;
    switch (bd.id) {
        case B::None: c.dis = true; break;
        case B::Root:
            if (smp) browser_.cell(pickFor(PickLane), c);
            else { c.label.add(arg ? "LANE SMP" : "ROOT"); noteName(c.value, ln.root); }
            break;
        case B::Folder: {
            c.label.add("FOLDER");
            if (!lib_.count) { c.value.add("?"); c.dis = true; break; }
            const int cat = browser_.folder(pickFor(arg));
            int at = 0;
            const int n = lib_.catsInUse(cat, at);
            c.value.add(lib_.cats[cat]);
            c.tag.num(at + 1).ch('/').num(n);
            c.bar = n > 1 ? (float)at / (float)(n - 1) : 0.0f;
            break;
        }
        case B::Length: c.label.add("LENGTH"); c.value.num(ln.n); c.bar = ln.n / 32.0f; break;
        case B::Hits: c.label.add("HITS"); c.value.num(ln.k); c.bar = ln.n ? (float)ln.k / ln.n : 0; break;
        default: break;
    }
    finishCell(i, c);
}

// what every cell gets, whoever filled it
void Ui::finishCell(int i, Cell& c) const {
    const Lane& ln = lane();
    if (tracker() && !c.idleExempt && !trig(ln, ps.cursor, false)) c.idle = true;   // an empty step's knobs: the first turn puts the last note on it
    // the corner tag: INFO on a read-only cell, LOCK on a locked one, a cost badge, else the knob's name
    if (c.ro) { c.tag.clear(); c.tag.add("INFO"); c.costTag = false; }
    else if (c.lock) { c.tag.clear(); c.tag.add("LOCK"); c.costTag = false; }
    else if (c.tag.empty()) { c.tag.ch(i < 4 ? 'T' : 'B').num(i % 4 + 1); c.costTag = false; }
}

void Ui::cells(Cell out[8]) const {   // (as the model is now: the caller settle()s first, as drawing does)
    Bind b[8];
    bindings(b);
    for (int i = 0; i < 8; ++i) describe(b[i], i, out[i]);
}

// The knob's bar without building the whole cell, the same value describe() would put on c.bar: B::Table from its row, this mode's bespoke knobs from
// their controller, and the knobs Ui's own switch owns (ROOT, FOLDER, LENGTH, HITS) here. < 0: no bar (knobPlace then uses the place() path).
float Ui::knobBar(const Bind& bd) {
    if (bd.id == B::Table) return bindBar(bindDesc(bd.bd), bindCtx(bd));
    const float b = controller().bar(bd);
    if (b >= 0.0f) return b;
    Lane& ln = lane();
    switch (bd.id) {
        case B::Folder: {
            if (!lib_.count) return -1.0f;
            int at = 0;
            const int n = lib_.catsInUse(browser_.folder(pickFor(bd.arg)), at);
            return n > 1 ? (float)at / (float)(n - 1) : 0.0f;
        }
        case B::Length: return ln.n / 32.0f;
        case B::Hits: return ln.n ? (float)ln.k / ln.n : 0.0f;
        case B::Root: return isSamplerPart(ln.part) ? browser_.bar(pickFor(PickLane)) : -1.0f;   // a synth root has no bar: knobPlace's own switch places it
        default: return -1.0f;
    }
}

float Ui::knobPlace(int enc, float* stop) {
    float gap = 0.0f;
    if (stop) *stop = 0.0f;
    if (enc < 0 || enc >= 8) return -1.0f;
    Bind b[8];
    bindings(b);
    Lane& ln = lane();
    const int arg = b[enc].arg;
    const ModeController& mc = controller();
    const float bar = knobBar(b[enc]);
    if (bar >= 0.0f) {
        if (b[enc].id == B::Table) bindGap(bindDesc(b[enc].bd), bindCtx(b[enc]), gap);
        else if (!mc.gap(b[enc], gap)) switch (b[enc].id) {
            case B::Hits: gap = ln.n ? 1.0f / (float)ln.n : 0.0f; break;
            case B::Length: gap = 1.0f / 32.0f; break;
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
        case B::Root: return isSamplerPart(ln.part) ? -1.0f : at(ln.root, lim::kRoot.lo, lim::kRoot.hi);   // (a sample knob's place is its cell's bar: below 0 here means no samples)
        default: return -1.0f;
    }
}

void Ui::apply(const Bind& bd, int d) {
    Lane& ln = lane();
    const int sg = signOf(d);
    const int arg = bd.arg;
    if (bd.id == B::Table) {
        const BindDesc& e = bindDesc(bd.bd);
        bindApply(e, bindCtx(bd), d);
        if (e.flags & BF_RELISTEN) recSess_.listen(true);
        return;
    }
    if (controller().apply(bd, d)) return;
    switch (bd.id) {
        case B::Root:
            if (isSamplerPart(ln.part)) pickTurn(pickFor(PickLane), sg);
            else ln.root = (uint8_t)clampi(ln.root + d, lim::kRoot.lo, lim::kRoot.hi);
            break;
        case B::Folder: pickFolderTurn(pickFor(arg), sg); break;
        case B::Length:
        {
            const int n = clampi(ln.n + sg, 1, 32);
            if (ln.k > n) ln.k = (uint8_t)n;
            ln.r = (uint8_t)(ln.r % n);
            ln.n = (uint8_t)n;
            fixPage();
        }
            break;
        case B::Hits:
            ln.k = (uint8_t)clampi(ln.k + sg, 0, ln.n);
            if (ln.k) ln.eu = 1;   // an emptied lane: hits bring the rhythm back
            break;
        default: break;
    }
}

void Ui::turn(int enc, int detents) {
    if (enc < 0 || enc >= 8 || detents == 0 || exportSess_.running()) return;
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
        ps.held.edited = true;
    }
    if (tracker()) stepMode_.touch(b[enc]);
    apply(b[enc], detents * coarse);
    dirty();
}

// ---------------------------------------------------------------------------------------------------------------------------------
// navigation

void Ui::setMode(Mode m, int page) {
    if (ps.mode == Mode::Record && m != Mode::Record) recordMode_.leave();
    if (!PanelState::modeHoldsLock(m)) ps.closeLock();
    const bool same = m == ps.mode && (page < 0 || page == ps.page);
    if (!same && !(ps.mode == Mode::Sound && m == Mode::Sound)) { ps.backMode = ps.mode; ps.backPage = ps.page; }
    if (m == Mode::Play) { ps.backMode = Mode::Play; ps.backPage = ps.page; }
    ps.mode = m;
    if (page >= 0) ps.page = page;
    dirty();
}

void Ui::goBack() {
    if (ps.mode == Mode::Play) { say("ALREADY ON THE MAIN SCREEN"); return; }
    Mode bm = Mode::Play;
    int bp = ps.page;
    if (ps.backMode != ps.mode) { bm = ps.backMode; bp = ps.backPage; }
    if (!PanelState::modeHoldsLock(bm)) ps.closeLock();
    if (ps.mode == Mode::Record && bm != Mode::Record) recordMode_.leave();
    ps.mode = bm;
    ps.page = bp;
    ps.backMode = Mode::Play;
    ps.backPage = ps.page;
    if (ps.mode == Mode::Record) {   // back on the REC screen: its input was closed on the way out
        recSess_.open();
    }
    dirty();
}

void Ui::selectLane(int i) {
    if (ps.lockOn && ps.lockLane != i) ps.closeLock();
    ps.sel = i;
    ps.part = lane().part;
    fixPage();
    dirty();
}

void Ui::fixPage() {
    const Lane& l = lane();
    const int pages = (l.n + 7) / 8 > 1 ? (l.n + 7) / 8 : 1;
    if (ps.stepPage > pages - 1) ps.stepPage = pages - 1;
    if (ps.cursor > l.n - 1) ps.cursor = l.n - 1;
}

void Ui::ensurePage() {
    if (ps.mode != Mode::Sound || pageExists(ps.page)) return;
    if (isSamplerPart(ps.part) && !partHasLane(ps.part)) ps.page = PG_GLOB;
    else if (isSamplerPart(ps.part)) {
        switch (ps.page) {
            case PG_OSC1: case PG_OSC2: case PG_SUB: ps.page = PG_SMP; break;
            case PG_FLT1: case PG_FLT2: ps.page = PG_SFLT; break;
            default: ps.page = PG_SAMP; break;
        }
    } else {
        switch (ps.page) {
            case PG_SMP: ps.page = PG_OSC1; break;
            case PG_SFLT: ps.page = PG_FLT1; break;
            default: ps.page = PG_AMP; break;
        }
    }
}

void Ui::selectPattern(int p) {
    p = clampi(p, 0, kPatterns - 1);
    if (tp_.songPlaying) { say("THE SONG CHOOSES THE PATTERN" GLYPH_DOT "STOP IT FIRST"); return; }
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
    if (tp_.clockExt) say(pj_.parts[0].pages[PG_GLOB][4] == 1 ? "WAITING FOR THE MIDI CLOCK" : "WAITING FOR THE SYNC INPUT");
    tp_.pstep = 0;
    if (ps.mode == Mode::Song) {   // PLAY on the SONG screen plays the song from the selected row
        Song& so = song();
        if (!so.nRows) { say("THIS SONG IS EMPTY" GLYPH_DOT GLYPH_DISC " ADDS A ROW"); return; }
        const int r = clampi(songMode_.row(), 0, so.nRows - 1);
        tp_.playRow = (uint8_t)r;
        tp_.repLeft = so.rows[r].rep;
        tp_.jumpTo = -1;
        tp_.pat = so.rows[r].pat;
        tp_.nextPat = -1;
        tp_.songPlaying = 1;
        ps.closeLock();
    } else {
        tp_.songPlaying = 0;
    }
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
    switch (k) {
        case Key::Shift: ps.shift = true; dirty(); return;
        case Key::Fill: tp_.fill = 1; say("FILL"); return;   // momentary: a fill while held
        case Key::Rec:
            if (!recorder_.recAvailable()) { say("RECORDING IS ON THE DRUMBOY ITSELF"); return; }
            if (ps.mode != Mode::Record) { setMode(Mode::Record); recSess_.open(); say("REC STARTS, OK KEEPS, " GLYPH_RING " DROPS"); return; }
            recordMode_.key(k);
            return;
        case Key::Count: return;
        default: pressKey(k); return;
    }
}

void Ui::keyUp(Key k) {
    if (k == Key::Lane) laneDown_ = false;
    if (k == Key::Ok) stepMode_.okUp();
    if (k == Key::Clear) clearDown_ = false;
    if (k == Key::Shift) { ps.shift = false; dirty(); }
    if (k == Key::Fill && tp_.fill) { tp_.fill = 0; dirty(); }
}

void Ui::pressKey(Key k) {
    Lane& ln = lane();
    if (controller().key(k)) return;   // the mode's own keys; the rest do the same in every mode
    switch (k) {
        case Key::Play: {
            if (tp_.playing) { stop(); break; }
            start();
            bool any = false;
            for (const Lane& l : pj_.patterns[tp_.pat].lanes) any = any || laneHasContent(l);
            if (!any && !tp_.songPlaying) say("NOTHING TO PLAY YET" GLYPH_DOT GLYPH_DISC " WRITES A RHYTHM" GLYPH_DOT "I HAS THE FACTORY PROJECTS");
            break;
        }
        case Key::Stop: stop(); tp_.shownStep = -1; dirty(); break;
        case Key::StepK: setMode(Mode::Step); break;   // (in STEP: StepMode::key)
        case Key::Lane: if (ps.shift) setMode(Mode::Play); else goBack(); break;
        case Key::File:
            browseMode_.open();   // (in BROWSE: BrowseMode::key goes back)
            setMode(Mode::Browse);
            break;
        case Key::Mixer: setMode(Mode::Mixer); break;   // (in MIXER: MixerMode::key)
        case Key::Info: setMode(Mode::ProjectM); break;   // (in PROJECT: ProjectMode::key)
        case Key::SongK: setMode(Mode::Song); break;      // (in SONG: SongMode::key)
        case Key::Spare:   // the bottom-left key: the effects (in FX: FxMode::key cycles the views)
            setMode(Mode::Fx);
            fxMode_.entered();
            break;
        case Key::PartK: {
            const int next = (ps.part + 1) % kParts;
            for (int i = 0; i < kLanes; ++i) if (pattern().lanes[i].part == next) { selectLane(i); break; }   // (the lane rule: a lock on another lane closes)
            ps.part = next;   // (a part no lane plays: the selected lane stays)
            if (ps.lockOn && pattern().lanes[ps.lockLane].part != ps.part) ps.closeLock();   // a lock is its lane's part's: never edited under another part's pages
            fixPage();
            Text t;
            t.add("PART ").add(kPartName[ps.part]);
            say(t.c_str());
            break;
        }
        case Key::Osc1: case Key::Osc2: case Key::Sub: case Key::Flt1: case Key::Flt2: case Key::Grit: case Key::Amp: case Key::ModK:
        case Key::Glob: {
            static const struct { Key k; int8_t synth, sampler; const char* name; } kSoundKeys[] = {
                {Key::Osc1, PG_OSC1, PG_SMP, "OSC 1"}, {Key::Osc2, PG_OSC2, PG_SLC, "OSC 2"}, {Key::Sub, PG_SUB, PG_LOOP, "SUB"},
                {Key::Flt1, PG_FLT1, PG_SFLT, "FLT 1"}, {Key::Flt2, PG_FLT2, -1, "FLT 2"}, {Key::Grit, PG_GRIT, PG_GRIT, "GRIT"},
                {Key::Amp, PG_AMP, PG_SAMP, "AMP"}, {Key::ModK, PG_MOD, PG_MOD, "MOD"}, {Key::Glob, PG_GLOB, PG_GLOB, "GLOBAL"}};
            for (const auto& sk : kSoundKeys) {
                if (sk.k != k) continue;
                const int target = isSamplerPart(ps.part) ? sk.sampler : sk.synth;
                if (target < 0) {
                    Text t;
                    t.add(sk.name).add(": NOT ON A SAMPLER PART");
                    say(t.c_str());
                    break;
                }
                if (isSamplerPart(ps.part) && target != PG_GLOB && !partHasLane(ps.part)) { say("NO LANE PLAYS THIS PART: GIVE IT ONE WITH PLAYED BY"); break; }
                if (soundMode_.pageKey(target)) break;   // the SLICE key again: the slices one by one
                if (ps.mode == Mode::Sound && ps.page == target) { goBack(); break; }   // pressing the page you are on goes back
                setMode(Mode::Sound, target);
                break;
            }
            break;
        }
        // on a screen with a list (SONG rows, BROWSE, FX views, PROJECT card slots) the mode takes up/down; elsewhere they pick a lane
        case Key::Up: selectLane((ps.sel + 9) % kLanes); break;
        case Key::Down: selectLane((ps.sel + 1) % kLanes); break;
        case Key::Add: addKey(); break;
        case Key::Mute: {
            ln.mute = !ln.mute;
            Text t;
            t.add("LANE ").num(ps.sel + 1).add(ln.mute ? " MUTED" : " ON");
            say(t.c_str());
            break;
        }
        case Key::Copy: copyKey(); break;
        case Key::Paste: pasteKey(); break;
        case Key::Clear: clearKey(); break;
        default: break;
    }
}

void Ui::debugSetVoices(int part, int n) {
    if (part < 0 || part >= kParts || isSampler(pj_, part)) return;
    pj_.parts[part].voices = (uint8_t)clampi(n, 1, 8);   // past the knob's lim::voicesMax(false) on purpose: a bench loads the engine beyond what a player can
    dirty();
}

bool Ui::debugLoadPreset(int part, int id) {
    if (part < 0 || part >= kParts || isSampler(pj_, part)) return false;
    for (int l = 0; l < kLanes; ++l)
        if (pattern().lanes[l].part == part) { selectLane(l); break; }
    ps.part = part;   // (a part no lane plays: selecting a lane did not get there)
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

void Ui::addKey() {
    Lane& ln = lane();
    auto rnd = [&]() { return random_.random() / 4294967296.0; };
    ln.eu = 1;
    const int span = ln.n - 1 < 9 ? ln.n - 1 : 9;
    ln.k = (uint8_t)(1 + (int)(rnd() * (span > 1 ? span : 1)));
    ln.r = (uint8_t)(int)(rnd() * ln.n);
    Text t;
    t.add("EUCLID ").num(ln.k).add(" / ").num(ln.n).add("  r").num(ln.r);
    say(t.c_str());
}

void Ui::copyKey() {
    Text t;
    if (ps.shift) {   // SHIFT + C: the whole pattern
        clip_.putPattern(pattern());
        t.add("PATTERN P").num(tp_.pat + 1).add(" COPIED");
    } else {
        clip_.putLane(lane());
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
        undo_.patternSnap(lab.c_str(), i, pj_.patterns[i]);
        {
            const AudioHold hold(engine_);   // the sequencer reads the steps and their locks: it sees all of the pattern, or none
            pj_.patterns[i] = clip_.pattern();
        }
        t.add("PASTED TO P").num(i + 1).add(GLYPH_DOT "SHIFT + " GLYPH_RING " UNDOES");
        say(t.c_str());
        return;
    }
    if (!clip_.hasLane()) { say("NOTHING COPIED"); return; }
    Lane& ln = lane();
    const uint8_t keep = ln.part;
    lab.add("PASTE ON LANE ").num(ps.sel + 1);
    undo_.laneSnap(lab.c_str(), tp_.pat, ps.sel, ln);
    {
        const AudioHold hold(engine_);   // (as above: the lane whole)
        ln = clip_.lane();
        ln.part = keep;
    }
    t.add("PASTED TO LANE ").num(ps.sel + 1).add(GLYPH_DOT "SHIFT + " GLYPH_RING " UNDOES");
    say(t.c_str());
}

void Ui::clearKey() {
    if (ps.shift) { undo(); return; }   // SHIFT + CLEAR = undo
    Text t;
    if (ps.lockOn) {
        Step* s = lockStep();
        if (!s) { ps.closeLock(); return; }   // the sequencer switched pattern since settle(): the lock went with it (#57)
        const int n = s->nLocks;
        s->clearLocks();
        if (n) t.add("STEP ").num(ps.lockIdx + 1).add(": ").num(n).add(n > 1 ? " LOCKS CLEARED" : " LOCK CLEARED");
        else t.add("NO LOCKS ON THIS STEP");
        say(t.c_str());
        return;
    }
    if (tracker()) { stepMode_.clear(); return; }
    Lane& ln = lane();
    const uint32_t now = clock_.nowMs();
    clearDown_ = (ps.mode == Mode::Play || ps.mode == Mode::Step) && !ps.held.on && !laneDown_;   // the hold: where the lanes are on show, with no other key down
    clearDownAt_ = now;
    clearFrom_.kind = UndoStack::Kind::None;
    clearFrom_.pat = (uint8_t)tp_.pat;
    if (!laneHasContent(ln)) {   // nothing to take, so the undo stays: after a hold it is the whole pattern
        t.add("LANE ").num(ps.sel + 1).add(" IS EMPTY");
        say(t.c_str());
        return;
    }
    const bool sameLane = undo_.laneClearOf(tp_.pat, ps.sel);
    const bool second = hasClearPress_ && now - lastClear_ < kDoubleClearMs;
    // one undo must bring back what was there before the FIRST press of a double press
    if (!(second && sameLane)) undo_.laneClear(tp_.pat, ps.sel, ln);
    Str<40> label;
    if (second) {
        label.add("LANE ").num(ps.sel + 1).add(" EMPTIED");
        ln.eu = 0;
        for (Step& s : ln.st) s.ov = 0;
        t.add("LANE ").num(ps.sel + 1).add(" EMPTY" GLYPH_DOT "SHIFT + " GLYPH_RING " UNDOES");
    } else {
        label.add("EDITS CLEARED");
        for (Step& s : ln.st) s.ov = 0;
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
    if (clearFrom_.pat != tp_.pat) { say("THE PATTERN CHANGED" GLYPH_DOT "NOTHING EMPTIED"); return; }
    Pattern& p = pattern();
    bool any = clearFrom_.kind == UndoStack::Kind::LaneClear;
    for (const Lane& l : p.lanes) any = any || l.k || laneHasContent(l);
    Text t;
    t.add("P").num(tp_.pat + 1);
    if (!any) {   // the undo stays: a second hold must not lose what the first one took
        t.add(" IS EMPTY");
        say(t.c_str());
        return;
    }
    Str<40> lab;
    lab.add("P").num(tp_.pat + 1).add(" EMPTIED");
    undo_.patternSnap(lab.c_str(), tp_.pat, p, &clearFrom_);   // (a press that cleared a lane: one undo must bring back what was there before it)
    for (Lane& l : p.lanes) emptyLane(l);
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

// A song to files: the work goes on in tick(), a slice at a time
void Ui::exportSong() {
    Text t;
    if (pj_.songs[exportSess_.song()].nRows == 0) {
        t.add("SONG ").num(exportSess_.song() + 1).add(" HAS NO ROWS" GLYPH_DOT "SONG ADDS THEM");
        say(t.c_str());
        return;
    }
    if (tp_.playing && exportSess_.kind() != EXPORT_MIDI) stop();   // (a MIDI file is worked out to the side, and what plays plays on)
    if (!exportSess_.start()) {
        say(exportSess_.note());
        return;
    }
    dirty();
}

// What a project that has just arrived needs
void Ui::loaded() {
    syncLoaded();
    browser_.forget();
    engine_.stopAllSound();
    tp_.nextPat = -1;
    ps.closeLock();
    if (tp_.songIdx >= kSongs) tp_.songIdx = 0;
    songMode_.reset();
    ensurePage();
    fixPage();
}

void Ui::saveSlot() {
    const int i = slot_;
    if (i < 0) { say("A FACTORY PROJECT STAYS AS IT IS" GLYPH_DOT "PICK A CARD SLOT"); return; }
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
    if (projectMode_.sub() != 0) { say("DELETING IS IN PROJECT 1/3: PRESS INFO"); return; }
    const int i = slot_;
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
    const UndoStack::Result r = undo_.undo(pj_, engine_, card_, [&](const UndoStack::Entry& u, const Song& so) {
        if (tp_.songPlaying && tp_.songIdx == u.idx) {   // the playing song keeps its place
            if (u.i8a && tp_.jumpTo == u.lane && tp_.playRow == u.lane) {
                tp_.jumpTo = -1;   // the removed row never stopped playing: it is simply back, with its repeats
            } else {
                if (u.lane <= tp_.playRow && so.nRows > 1) tp_.playRow = (uint8_t)(tp_.playRow + 1);
                if (tp_.jumpTo >= u.lane) tp_.jumpTo = (int8_t)(tp_.jumpTo + 1);
            }
        }
    });
    const UndoStack::Entry& u = r.entry;
    if (u.kind == UndoStack::Kind::None) { say("NOTHING TO UNDO"); return; }
    // what the panel keeps beside the project goes back with it
    switch (u.kind) {
        case UndoStack::Kind::Slices:
            if (r.sliced) soundMode_.fixSel(r.sliced->count);
            break;
        case UndoStack::Kind::PartPages: loaded_[u.part] = u.i16b; break;
        case UndoStack::Kind::LaneSample: browser_.clearLaneFolder(u.lane); break;
        case UndoStack::Kind::StepSample: browser_.clearStepMoved(); break;
        case UndoStack::Kind::PartType:
            loaded_[u.part] = u.i16b;
            ensurePage();
            break;
        case UndoStack::Kind::ProjectSnap:
            browser_.forget();
            loadedSlot_ = u.i8a;
            tp_.nextPat = -1;
            ps.closeLock();
            songMode_.reset();
            ensurePage();
            fixPage();
            break;
        case UndoStack::Kind::SlotDelete:
            if (r.done) loadedSlot_ = u.i8a;
            break;
        default: break;
    }
    fixSongRow();
    if (u.kind == UndoStack::Kind::CardSave || u.kind == UndoStack::Kind::SlotDelete) cardSlots_.refresh(u.idx);
    if (loadedSlot_ >= 0 && !cardSlots_.has(loadedSlot_)) loadedSlot_ = kNoSlot;   // an undo can lead to a slot that has since gone
    Text t;
    if (r.done) {
        t.add("UNDONE: ").add(u.label.c_str());
    } else {
        const char* why = card_.cardProblem();
        t.add("NOT UNDONE").add(GLYPH_DOT).add(why ? why : "THE CARD STAYS AS IT IS");
    }
    say(t.c_str());
}

// ---------------------------------------------------------------------------------------------------------------------------------
// the bottom keys

void Ui::pressLayer(int i) {
    if (ps.shift && ps.mode == Mode::Play) { selectPattern(i); return; }   // SHIFT + key 1-10: pattern 1-10
    if (ps.mode == Mode::Step) {
        Lane& ln = lane();
        if (i == 8) { ps.stepPage = ps.stepPage > 0 ? ps.stepPage - 1 : 0; ps.cursor = ps.stepPage * 8; dirty(); return; }
        if (i == 9) {
            const int last = (ln.n + 7) / 8 - 1;
            ps.stepPage = ps.stepPage + 1 < last ? ps.stepPage + 1 : last;
            ps.cursor = ps.stepPage * 8;
            dirty();
            return;
        }
        const int idx = ps.stepPage * 8 + i;
        if (idx >= ln.n) return;
        ps.cursor = idx;
        ln.st[idx].ov = !ln.st[idx].ov;
        dirty();
    } else selectLane(i);
}

void Ui::layerDown(int i) {
    if (exportSess_.running()) return;
    settle();
    clearDown_ = false;
    deleteAsked_ = -1;
    if (ps.mode == Mode::Save) return;
    if (tracker()) { stepMode_.layerDown(i); return; }
    const bool lockedSound = ps.lockOn && PanelState::modeLocksOnPages(ps.mode) && i < 8;
    if (!lockedSound && (ps.mode != Mode::Step || i >= 8)) { pressLayer(i); return; }
    const int idx = ps.stepPage * 8 + i;
    if (idx >= lane().n) return;
    // the held step is selected at once, so knobs turned while it is held edit THAT step; a tap still toggles it
    ps.held.start(i, idx, clock_.nowMs());
    if (!ps.lockOn) { ps.cursor = idx; dirty(); }
}

void Ui::layerUp(int i) {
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
    lane().st[h.idx].ov = !lane().st[h.idx].ov;
    dirty();
}

// ---------------------------------------------------------------------------------------------------------------------------------

void Ui::tick() {
    settle();
    const uint32_t now = clock_.nowMs();
    tp_.startRow = (int8_t)(ps.mode == Mode::Song && song().nRows ? clampi(songMode_.row(), 0, song().nRows - 1) : -1);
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
        ps.held.lng = true;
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
        if (!isSamplerPart(ps.part)) preview_.previewPreset(ps.part, previewPending_);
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
    const int shown = tp_.playing ? tp_.shownStep : -1;
    if (shown != lastShown_) { lastShown_ = shown; dirty(); }
    if (ps.mode == Mode::Mixer && now - lastLive_ >= 100) { lastLive_ = now; dirty(); }
    if (ps.mode == Mode::Record) {
        const char* m;
        if (recSess_.poll(now, m)) {
            if (m) say(m);
            dirty();
        }
    }
    if (now - lastIdle_ >= 50) {   // (it reads every lane of every pattern, out in SDRAM: not on every pass of the main loop)
        lastIdle_ = now;
        uint32_t busy = 0;
        for (int i = 0; i < kParts; ++i) {   // a part played live stays in the budget for a while: going in and out with each note would change the ladder under every other part
            if (status_.activeVoices(i) > 0) busyUntil_[i] = now + kBusyHoldMs;
            if ((int32_t)(busyUntil_[i] - now) > 0) busy |= 1u << i;
        }
        refreshIdleParts(pj_, busy);
        refreshSlices();
        refreshLoops();
    }
}

void Ui::refreshLoops() {
    if ((int32_t)(clock_.nowMs() - loopKnobAt_) < 150) return;   // still turning
    for (const Pattern& p : pj_.patterns)
        for (const Lane& l : p.lanes) {
            const int smp = l.sample();
            const int16_t* sm = l.smp[lanePageIndex(PG_SMP)];
            const int16_t* lp = l.smp[lanePageIndex(PG_LOOP)];
            if (!isSampler(pj_, l.part) || smp < 0 || smp >= lib_.count || sm[3] != 2 || lp[LP_AUTO] == AUTO_OFF) continue;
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
            if (&l == &pattern().lanes[curLaneIndex()]) {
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
    for (Lane& l : pattern().lanes) {
        const int smp = l.sample();
        if (!isSampler(pj_, l.part) || smp < 0 || smp >= lib_.count) continue;
        const SampleItem& it = lib_.items[smp];
        const bool wants = l.smpParam(PG_SLC, SLC_MODE) != SLICE_OFF;
        const SliceMap* had = findSlices(pj_, smp);
        const bool asked = due && smp == sliceCutFor_ && (wants || had);
        if (!asked && !(wants && (!had || had->frames != it.length))) continue;
        if (!it.data || it.length < 2) { waiting = waiting || asked; continue; }   // not in memory yet: a later tick
        cutSlices(l, smp, asked);
        return;
    }
    if (due && !waiting) sliceCutFor_ = -1;
}

bool Ui::cutSlices(Lane& l, int smp, bool asked) {
    const SampleItem& it = lib_.items[smp];
    static SliceMap fresh;   // (not on the stack, and the audio is held only for the copy)
    fresh.sample = (int16_t)smp;
    if (sliceCutFor_ == smp) sliceCutFor_ = -1;
    SliceMap* to = sliceMapFor(pj_, smp);
    if (!to) { say("16 SAMPLES ARE CUT ALREADY"); return false; }
    const int n = detectSlices(it.data, it.length, it.rate, l.smpParam(PG_SLC, SLC_SENS), kSliceGrid[clampi(l.smpParam(PG_SLC, SLC_GRID), 0, kSliceGridChoices - 1)], fresh);
    if (asked && to->sample == smp) rememberSlices(*to, true);   // what the knob replaces comes back with undo. (A tick's own cut is not yours to undo.)
    {
        const AudioHold hold(engine_);
        *to = fresh;
    }
    soundMode_.resetSel();
    if (&l != &pattern().lanes[curLaneIndex()]) return true;
    Text t;
    const int beats = kSliceBeats[clampi(l.smpParam(PG_SLC, SLC_BEATS), 0, kSliceBeatChoices - 1)];
    t.num(n).add(n == 1 ? " SLICE" : " SLICES").add(GLYPH_DOT).num(beats).add(beats == 1 ? " BEAT" GLYPH_DOT : " BEATS" GLYPH_DOT).fixed(beats * 60.0 / lib_.seconds(smp), 1).add(" BPM");
    if (asked) t.add(GLYPH_DOT "SHIFT + " GLYPH_RING " UNDOES");
    say(t.c_str());
    return true;
}

}  // namespace app
