#include "app/Ui.h"

#include "app/Looper.h"
#include "app/MidiMap.h"
#include "app/Slicer.h"
#include "app/WaveLib.h"

namespace app {

#define DOT " \xC2\xB7 "      // " · "
#define RING "\xE2\x97\x8B"  // "○", the CLEAR key as it is printed
#define DISC "\xE2\x97\x8F"  // "●", the ADD key
#define ENDASH "\xE2\x80\x93" // "–"

constexpr uint32_t kHomeHoldMs = 600, kHoldMs = 350, kDoubleClearMs = 650, kClearHoldMs = 1000, kDeleteAskMs = 4000, kPreviewDelayMs = SampleBrowser::kPreviewDelayMs, kBusyHoldMs = 10000;

// ---------------------------------------------------------------------------------------------------------------------------------
// small helpers

void Ui::say(const char* msg) {
    toasts_.say(msg, sv_.nowMs());
    dirty();
}

int Ui::curLaneIndex() const {
    const Pattern& p = pattern();
    if (p.lanes[sel_].part == part_) return sel_;
    for (int i = 0; i < kLanes; ++i) if (p.lanes[i].part == part_) return i;
    return sel_;
}

bool Ui::partHasLane(int part) const {
    for (int i = 0; i < kLanes; ++i) if (pattern().lanes[i].part == part) return true;
    return false;
}

bool Ui::pageExists(int page) const {
    if (isSamplerPart(part_)) return page == PG_GLOB || (lanePageIndex(page) >= 0 && partHasLane(part_));   // a sampler's pages are its lane's
    return page < kSynthPages;
}

int16_t& Ui::pageValue(int page, int param) {
    if (isSamplerPart(part_) && page != PG_GLOB) return pj_.patterns[tp_.pat].lanes[curLaneIndex()].smpParam(page, param);
    return pj_.parts[part_].pages[page][param];
}

int Ui::shownValue(int page, int param) {
    if (Step* lk = lockStep()) {
        const uint8_t key = lockKey(page, param);
        if (lk->hasLock(key)) return lk->lockValue(key, 0);
    }
    return pageValue(page, param);
}

int Ui::paramMax(int page, int param) const {
    const ParamDef& p = pageDef(page).p[param];
    if (page == PG_MOD && param == 2 && isSamplerPart(part_)) return 2;   // (LFO DEST: a sample has no phase distortion to move)
    return p.unit == Unit::Sample ? (lib_.count > 0 ? lib_.count - 1 : 0) : p.max;
}
int Ui::paramMin(int page, int param) const { return pageDef(page).p[param].min; }

Step* Ui::lockStep() { return lockOn_ && lockPat_ == tp_.pat ? &pattern().lanes[lockLane_].st[lockIdx_] : nullptr; }

int Ui::browseCatCount() const { return isSamplerPart(part_) ? (lib_.catCount > 0 ? lib_.catCount : 1) : kPresetCatCount; }
const char* Ui::browseCatName(int c) const {
    if (isSamplerPart(part_)) return lib_.catCount > 0 ? lib_.cats[c] : "ALL";
    return kPresetCats[c];
}

int Ui::browseCount() const {
    int n = 0;
    if (isSamplerPart(part_)) return lib_.catSize(browseCat_);
    for (int k = 0; k < presetCount(); ++k) n += browseCat_ == 0 || presetCat(presetIdAt(k)) == browseCat_;
    return n;
}

int Ui::browseItem(int row) const {
    int n = 0;
    if (isSamplerPart(part_)) {
        for (int i = 0; i < lib_.count; ++i)
            if (browseCat_ == 0 || lib_.items[i].cat == browseCat_) { if (n == row) return i; ++n; }
    } else {
        for (int k = 0; k < presetCount(); ++k) {
            const int id = presetIdAt(k);
            if (browseCat_ == 0 || presetCat(id) == browseCat_) { if (n == row) return id; ++n; }
        }
    }
    return -1;
}

double Ui::songBars(const Song& s) const {
    double b = 0;
    for (int i = 0; i < s.nRows; ++i) b += (double)s.rows[i].rep * patLen(pj_.patterns[s.rows[i].pat]) / 16.0;
    return b;
}

const Ladder& Ui::ladder() {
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

// whether any part sends to effect `e` (0 delay, 1 reverb, 2 chorus) in the project's own settings
bool Ui::sendUsedElsewhere(int e) const {
    for (int p = 0; p < kParts; ++p) if (pj_.fx.send[p][e] > 0) return true;
    return false;
}

// Everything the UI points at, made valid for the model as it is now: the part on screen may have changed type, the pattern may have
// switched under it (a queued switch, a song), a lane may have got shorter, a song may have lost its rows. Called before every input
// and every frame, so no handler and no drawing ever reads past what exists.
void Ui::settle() {
    const bool smp = isSamplerPart(part_);
    if (smp != browseSmp_) browseOpen();   // presets and samples have other categories
    browseCat_ = clampi(browseCat_, 0, browseCatCount() - 1);
    const int n = browseCount();
    browseIdx_ = clampi(browseIdx_, 0, n > 0 ? n - 1 : 0);
    ensurePage();
    fixPage();
    stepMode_.fix();
    fixSongRow();
    if (held_.on && held_.idx >= lane().n) held_.on = false;
    if (lockOn_ && (lockPat_ != tp_.pat || lockIdx_ >= pattern().lanes[lockLane_].n)) lockOn_ = false;
    if (lockOn_ && mode_ == Mode::Fx) {   // a lock on the FX screen is for its lane's part and the two views that can hold one
        part_ = pattern().lanes[lockLane_].part;
        if (fxView_ != FX_SENDS && fxView_ != FX_AMP) fxView_ = FX_SENDS;
    }
    if (tp_.songPlaying) {   // a song replaced or undone while it plays (paste, undo): its position stays inside it
        const int rows = pj_.songs[tp_.songIdx].nRows;
        if (rows == 0 || tp_.playRow >= rows || tp_.jumpTo >= rows) {
            sv_.holdAudio(true);   // the sequencer moves these at a pattern end
            if (rows == 0) tp_.songPlaying = 0;   // no rows left: the pattern plays on
            else if (tp_.playRow >= rows) tp_.playRow = (uint8_t)(rows - 1);
            if (tp_.jumpTo >= rows) tp_.jumpTo = -1;
            sv_.holdAudio(false);
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------------------
// bindings: what the eight knobs do in this mode

// The controller of the mode on screen: the one place that says which modes have been moved out of the switches below (null: this mode still has its arms here)
ModeController* Ui::controller() {
    switch (mode_) {
        case Mode::Play: return &playMode_;
        case Mode::Song: return &songMode_;
        case Mode::ProjectM: return &projectMode_;
        case Mode::Step: return &stepMode_;
        case Mode::Sound: return &soundMode_;
        case Mode::Mixer: return &mixerMode_;
        default: return nullptr;
    }
}

const ModeController* Ui::controller() const { return const_cast<Ui*>(this)->controller(); }

void Ui::bindings(Bind b[8]) const {
    baseBindings(b);
    if (!shift_) return;
    const bool smp = isSamplerPart(lane().part);
    for (int i = 0; i < 8; ++i) {   // SHIFT is the panel's coarse turn: on a sample knob that is a folder
        const int knob = b[i].id == B::Root && smp ? PickLane : b[i].id == B::StepSample ? PickStep : b[i].id == B::Param && page_ == PG_SMP && b[i].arg == 0 ? PickPage : -1;
        if (knob >= 0) { b[i].id = B::Folder; b[i].arg = (int8_t)knob; }
    }
}

void Ui::baseBindings(Bind b[8]) const {
    for (int i = 0; i < 8; ++i) b[i] = Bind();
    if (const ModeController* mc = controller()) { mc->bindings(b); return; }
    auto set = [&](int i, B id, int arg = 0) { b[i].id = id; b[i].arg = (int8_t)arg; };
    switch (mode_) {
        case Mode::Play: case Mode::Song: case Mode::ProjectM: case Mode::Step: case Mode::Sound: case Mode::Mixer: return;   // (controller(): not reached)
        case Mode::Browse:
            set(0, B::Bank); set(1, B::Category); set(2, B::BrowsePart); set(3, B::Instrument); set(4, B::Scroll); set(5, B::Scroll3); set(6, B::BrowseOk); set(7, B::BrowsePreview);
            return;
        case Mode::Record:
            set(0, B::RecSource); set(1, B::RecGain); set(2, B::RecCapture); set(3, B::RecThreshold);
            set(4, B::RecChannel); set(5, B::RecMonitor); set(6, B::RecStopB); set(7, B::RecRoom);
            return;
        case Mode::Save:
            set(0, B::SvCursor); set(1, B::SvChar); set(2, B::SvCat); set(3, B::SvMode); set(4, B::SvTarget); set(5, B::SvVoices); set(6, B::SvPart);
            return;
        case Mode::Fx:
            if (fxView_ == FX_SENDS) { set(0, B::FxPart); for (int i = 0; i < kSendsUsed; ++i) set(1 + i, B::FxParam, i); return; }
            for (int i = 0; i < kFxParams; ++i) set(i, B::FxParam, i);
            return;
    }
}

void Ui::describe(const Bind& bd, int i, Cell& c) {
    c = Cell();
    if (ModeController* mc = controller()) if (mc->describe(bd, i, c)) { finishCell(i, c); return; }
    Lane& ln = lane();
    const bool smp = isSamplerPart(ln.part);
    const int arg = bd.arg;
    switch (bd.id) {
        case B::None: c.dis = true; break;
        case B::Tempo: c.label.add("TEMPO"); c.value.num(pj_.bpm); break;
        case B::Swing: c.label.add("SWING"); c.value.num(pj_.swing).ch('%'); break;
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
        case B::RecSource: c.label.add("SOURCE"); c.value.add(recSess_.settings().source ? "OUTPUT" : "LINE IN"); break;
        case B::RecGain: c.label.add("GAIN"); c.value.add("+").fixed(recSess_.settings().gain * 1.5, 1).add(" dB"); c.bar = recSess_.settings().gain / 15.0f; c.dis = recSess_.settings().source != 0; break;
        case B::RecCapture: c.label.add("CAPTURE"); c.value.add(recSess_.settings().autoCapture ? "AUTO" : "MANUAL"); break;
        case B::RecThreshold: c.label.add("THRESHOLD"); c.value.num(recSess_.settings().thresholdDb).add(" dB"); c.bar = (recSess_.settings().thresholdDb + 60) / 54.0f; c.idle = !recSess_.settings().autoCapture && recSess_.settings().stop == 0; break;
        case B::RecChannel: { static const char* const kCh[3] = {"L+R", "LEFT", "RIGHT"}; c.label.add("INPUT"); c.value.add(kCh[recSess_.settings().channel]); break; }
        case B::RecMonitor: c.label.add("MONITOR"); c.value.num(recSess_.settings().monitor * 100 / 127).ch('%'); c.bar = recSess_.settings().monitor / 127.0f; c.dis = recSess_.settings().source != 0; break;
        case B::RecStopB: c.label.add("AUTO STOP"); if (recSess_.settings().stop == 0) c.value.add("OFF"); else c.value.fixed(kRecStops[recSess_.settings().stop], 1).add(" s"); break;
        case B::RecRoom: {
            c.label.add("ROOM");
            c.ro = true;
            if (recSess_.status().capacity && recSess_.status().state != REC_IDLE) c.value.fixed((double)(recSess_.status().capacity - recSess_.status().frames) / recSess_.status().rate, 1).add(" s");
            else c.value.add("-");
            break;
        }
        case B::Bank: c.label.add("BANK"); c.value.add(isSamplerPart(part_) ? "SAMPLES" : "FACTORY"); c.ro = true; break;
        case B::Category: c.label.add("CATEGORY"); c.value.add(browseCatName(browseCat_)); break;
        case B::BrowsePart: c.label.add("PART"); c.value.add(kPartName[part_]); c.col = kPartHex[part_]; break;
        case B::Instrument:
            c.label.add("INSTRUMENT"); c.value.add(isSamplerPart(part_) ? "SAMPLER" : "SYNTH");
            c.tag.add("SHIFT"); c.costTag = true;
            break;
        case B::Scroll: c.label.add("SCROLL"); c.value.num(browseIdx_ + 1).ch('/').num(browseCount()); break;
        case B::Scroll3: c.label.add("SCROLL x3"); c.value.num(browseIdx_ + 1).ch('/').num(browseCount()); break;
        case B::BrowseOk: c.label.add("OK"); c.value.add("LOADS IT"); c.ro = true; break;   // the keys that act here, as PROJECT's SD CARD line says its own
        case B::BrowsePreview: c.label.add("SCROLLING"); c.value.add("PLAYS IT"); c.ro = true; break;
        case B::SvCursor: c.label.add("CURSOR"); c.value.num(saveCur_ + 1).ch('/').num(kPresetNameMax); break;
        case B::SvChar:
            c.label.add("CHARACTER");
            if (saveName_[saveCur_] == ' ') c.value.add("SPACE"); else c.value.ch(saveName_[saveCur_]);
            break;
        case B::SvCat: c.label.add("CATEGORY"); c.value.add(kPresetCats[saveCat_]); break;
        case B::SvMode:
            c.label.add("SAVE AS");
            c.value.add(saveReplaces() ? "REPLACE" : "NEW");
            c.dis = !saveCanReplace();
            break;
        case B::SvTarget: {
            c.label.add("PRESET ID");
            const int id = saveTargetId();
            if (id < 0) c.value.add("NO ROOM"); else c.value.num(id);
            c.ro = true;
            break;
        }
        case B::SvVoices: c.label.add("VOICES"); c.value.num(pj_.parts[part_].voices); c.ro = true; break;
        case B::SvPart: c.label.add("PART"); c.value.add(kPartName[part_]); c.col = kPartHex[part_]; c.ro = true; break;
        case B::FxPart:
            c.label.add("PART"); c.value.add(kPartName[part_]).add(isSamplerPart(part_) ? " SAMPLER" : " SYNTH"); c.col = kPartHex[part_];
            c.dis = lockOn_;
            break;
        case B::FxParam: {
            const FxParamDef& d = fxDef(fxView_, bd.arg);
            const int fp = lockOn_ ? pattern().lanes[lockLane_].part : part_;   // a step's lock is for its lane's part
            const int16_t* vals = fxValues(pj_.fx, fxView_, fp);
            Step* lk = lockStep();
            const int lkey = fxLockKey(fxView_, bd.arg);
            const bool locked = lk && lkey >= 0 && lk->hasLock((uint8_t)lkey);
            const int v = locked ? lk->lockValue((uint8_t)lkey, 0) : vals[bd.arg];
            c.label.add(d.name);
            formatFx(c.value, d, v);
            c.bar = d.list ? (d.nList > 1 ? (float)v / (float)(d.nList - 1) : 0.0f) : v / 127.0f;
            if (fxView_ == FX_AMP) c.col = kPartHex[fp];
            c.lock = locked;
            if (lk && lkey < 0) c.dis = true;                                   // a lock holds only a part's sends and amp knobs
            if (lk && fxView_ == FX_AMP && vals[0] == 0) c.dis = true;          // an amp that is off has nothing to lock
            // the delay's TIME only counts when MODE is FREE: otherwise the tempo sets it
            if (fxView_ == FX_DELAY && bd.arg == 1 && vals[0] != 0) {   // (turning it says why nothing happens: see turn())
                c.dis = true;
                c.value.clear();
                c.value.fixed(delayMs(vals[0], vals[1], pj_.bpm), 0).add(" ms");
            }
            break;
        }
        case B::LaneSample: break;
    }
    finishCell(i, c);
}

// what every cell gets, whoever filled it
void Ui::finishCell(int i, Cell& c) const {
    const Lane& ln = lane();
    if (tracker() && i != 3 && !trig(ln, cursor_, false)) c.idle = true;   // an empty step's knobs: the first turn puts the last note on it
    // the corner tag: INFO on a read-only cell, LOCK on a locked one, a cost badge, else the knob's name
    if (c.ro) { c.tag.clear(); c.tag.add("INFO"); c.costTag = false; }
    else if (c.lock) { c.tag.clear(); c.tag.add("LOCK"); c.costTag = false; }
    else if (c.tag.empty()) { c.tag.ch(i < 4 ? 'T' : 'B').num(i % 4 + 1); c.costTag = false; }
}

void Ui::cells(Cell out[8]) {
    settle();
    Bind b[8];
    bindings(b);
    for (int i = 0; i < 8; ++i) describe(b[i], i, out[i]);
}

float Ui::knobPlace(int enc, float* stop) {
    float gap = 0.0f;
    if (stop) *stop = 0.0f;
    if (enc < 0 || enc >= 8) return -1.0f;
    Bind b[8];
    bindings(b);
    Cell c;
    describe(b[enc], enc, c);
    Lane& ln = lane();
    const int arg = b[enc].arg;
    const ModeController* mc = controller();
    if (c.bar >= 0.0f) {
        if (!(mc && mc->gap(b[enc], gap))) switch (b[enc].id) {
            case B::FxParam: { const FxParamDef& d = fxDef(fxView_, arg); gap = d.list && d.nList > 1 ? 1.0f / (float)(d.nList - 1) : 0.0f; break; }
            case B::Hits: gap = ln.n ? 1.0f / (float)ln.n : 0.0f; break;
            case B::Length: gap = 1.0f / 32.0f; break;
            // the sample knobs: their place is in the folder, so the next stop is the folder's next sample (a step's knob has LANE at its left stop)
            case B::Folder: { int at = 0; const int folders = lib_.catsInUse(browser_.folder(pickFor(arg)), at); gap = folders > 1 ? 1.0f / (float)(folders - 1) : 0.0f; break; }
            case B::Root: { const int s = lib_.catSize(browser_.folder(pickFor(PickLane))); gap = s > 1 ? 1.0f / (float)(s - 1) : 0.0f; break; }
            default: break;
        }
        if (stop) *stop = gap;
        return c.bar;
    }
    const auto at = [&](int v, int lo, int hi) { if (stop && hi > lo) *stop = 1.0f / (float)(hi - lo); return hi > lo ? (float)(v - lo) / (float)(hi - lo) : 0.0f; };
    int v = 0, lo = 0, hi = 0;
    if (mc && mc->place(b[enc], v, lo, hi)) {
        const float p = at(v, lo, hi);
        float g = 0.0f;
        if (stop && mc->gap(b[enc], g)) *stop = g;   // (what the limits do not say: an octave is twelve of the 48)
        return p;
    }
    switch (b[enc].id) {   // the limits are apply()'s
        case B::Tempo: return at(pj_.bpm, 40, 240);
        case B::Swing: return at(pj_.swing, 0, 50);
        case B::Root: return isSamplerPart(ln.part) ? -1.0f : at(ln.root, 12, 108);   // (a sample knob's place is its cell's bar: below 0 here means no samples)
        case B::Category: return at(browseCat_, 0, browseCatCount() - 1);
        case B::BrowsePart: case B::FxPart: return at(part_, 0, kParts - 1);
        case B::Scroll: case B::Scroll3: return at(browseIdx_, 0, browseCount() > 0 ? browseCount() - 1 : 0);
        case B::SvCursor: return at(saveCur_, 0, kPresetNameMax - 1);
        case B::SvCat: return at(saveCat_, 1, kPresetCatCount - 1);
        default: return -1.0f;
    }
}

void Ui::apply(const Bind& bd, int d) {
    Lane& ln = lane();
    const int sg = signOf(d);
    const int arg = bd.arg;
    if (ModeController* mc = controller()) if (mc->apply(bd, d)) return;
    switch (bd.id) {
        case B::Tempo: pj_.bpm = (uint16_t)clampi(pj_.bpm + d, 40, 240); break;
        case B::Swing: pj_.swing = (uint8_t)clampi(pj_.swing + d, 0, 50); break;
        case B::Root:
            if (isSamplerPart(ln.part)) pickTurn(pickFor(PickLane), sg);
            else ln.root = (uint8_t)clampi(ln.root + d, 12, 108);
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
        case B::RecSource: if (recSess_.status().state != REC_TAKING && recSess_.status().state != REC_ARMED) { recSess_.settings().source = sg > 0 ? 1 : 0; recSess_.listen(true); } break;
        case B::RecGain: recSess_.settings().gain = (uint8_t)clampi(recSess_.settings().gain + sg, 0, 15); recSess_.listen(true); break;
        case B::RecCapture: recSess_.settings().autoCapture = sg > 0 ? 1 : 0; break;
        case B::RecThreshold: recSess_.settings().thresholdDb = (int8_t)clampi(recSess_.settings().thresholdDb + sg, -60, -6); break;
        case B::RecChannel: recSess_.settings().channel = (uint8_t)clampi(recSess_.settings().channel + sg, 0, 2); break;
        case B::RecMonitor: recSess_.settings().monitor = (uint8_t)clampi(recSess_.settings().monitor + d, 0, 127); recSess_.listen(true); break;
        case B::RecStopB: recSess_.settings().stop = (uint8_t)clampi(recSess_.settings().stop + sg, 0, kRecStopChoices - 1); break;
        case B::RecRoom: return;
        case B::Category: browseCatMove(sg); break;
        case B::SvCursor: saveCur_ = clampi(saveCur_ + sg, 0, kPresetNameMax - 1); saveArmUntil_ = 0; break;
        case B::SvChar: saveStepChar(d); break;
        case B::SvCat: saveCat_ = clampi(saveCat_ + sg, 1, kPresetCatCount - 1); saveArmUntil_ = 0; break;
        case B::SvMode:
            if (saveCanReplace()) { saveOver_ = sg > 0; saveArmUntil_ = 0; if (!saveEdited_) saveInitName(); }
            break;
        case B::SvTarget: case B::SvVoices: case B::SvPart: break;
        case B::BrowsePart: {
            part_ = clampi(part_ + sg, 0, kParts - 1);
            for (int i = 0; i < kLanes; ++i) if (pattern().lanes[i].part == part_) { sel_ = i; break; }
            browseOpen();
            break;
        }
        case B::Instrument: {
            const int pi = part_;
            const uint8_t to = d > 0 ? PT_SAMPLER : PT_CATHODE, from = pj_.parts[pi].type;
            if (to == from) return;
            const char* toName = to == PT_SAMPLER ? "SAMPLER" : "SYNTH";
            if (!shift_) {
                Text t;
                t.add("HOLD SHIFT AND TURN T4 TO MAKE PART ").add(kPartName[pi]).add(" A ").add(toName);
                say(t.c_str());
                return;
            }
            Str<40> l;
            l.add("PART ").add(kPartName[pi]).add(" MADE A ").add(toName);
            undo_.partType(l.c_str(), pi, from, pj_.parts[pi].voices, loaded_[pi]);
            pj_.parts[pi].type = to;
            if (to == PT_CATHODE && pj_.parts[pi].voices > 5) pj_.parts[pi].voices = 5;
            if (to == PT_SAMPLER) loaded_[pi] = -1;
            browseOpen();
            ensurePage();
            Text t;
            t.add("PART ").add(kPartName[pi]).add(" IS NOW A ").add(toName).add(DOT "SHIFT + " RING " UNDOES");
            say(t.c_str());
            break;
        }
        case B::Scroll: browseIdx_ = clampi(browseIdx_ + sg, 0, browseCount() > 0 ? browseCount() - 1 : 0); previewBrowse(); break;
        case B::Scroll3: browseIdx_ = clampi(browseIdx_ + 3 * sg, 0, browseCount() > 0 ? browseCount() - 1 : 0); previewBrowse(); break;
        case B::FxPart:
            part_ = clampi(part_ + sg, 0, kParts - 1);
            for (int i = 0; i < kLanes; ++i) if (pattern().lanes[i].part == part_) { sel_ = i; break; }
            break;
        case B::FxParam: {
            const FxParamDef& fd = fxDef(fxView_, arg);
            const int hi = fxMax(fd);
            const int step = (fd.list || hi <= 24) ? sg : d;
            if (Step* lk = lockStep()) {   // the step's own: held for the step, then the part's value is back
                const int lkey = fxLockKey(fxView_, arg);
                if (lkey < 0) return;
                const int fp = pattern().lanes[lockLane_].part;
                const int16_t* base = fxValues(pj_.fx, fxView_, fp);
                const bool first = !lk->hasLock((uint8_t)lkey);
                const int val = lk->lockValue((uint8_t)lkey, base[arg]);
                if (!lk->setLock((uint8_t)lkey, (int16_t)clampi(val + step, 0, hi))) say("A STEP HOLDS 8 LOCKS");
                else if (first && fxView_ == FX_SENDS && !sendUsedElsewhere(arg)) say("NOTHING ELSE SENDS TO THIS EFFECT" DOT "ITS CPU IS NOT IN THE BUDGET");
                lockEdited_ = true;
                break;
            }
            int16_t* vals = fxValues(pj_.fx, fxView_, part_);
            vals[arg] = (int16_t)clampi(vals[arg] + step, 0, hi);
            break;
        }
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
        if (mode_ == Mode::Fx && fxView_ == FX_DELAY && b[enc].arg == 1) say("TIME FOLLOWS THE TEMPO" DOT "SET MODE TO FREE TO USE IT");
        if (b[enc].id == B::SvMode) say("NOTHING TO REPLACE" DOT "THIS SOUND WAS NOT LOADED FROM THE CARD");
        if (b[enc].id == B::TrInScale) say("SET A KEY AND SCALE ON THE PROJECT SCREEN FIRST");
        if (mode_ == Mode::Fx && lockOn_) {
            if (b[enc].id == B::FxPart) say("A STEP LOCK IS FOR THE LANE'S OWN PART");
            else if (b[enc].id == B::FxParam && fxLockKey(fxView_, b[enc].arg) < 0) say("ONLY SENDS AND AMP KNOBS CAN BE LOCKED" DOT "THE REST IS SHARED");
            else if (b[enc].id == B::FxParam) say("THE AMP IS OFF" DOT "SET ITS MODEL FIRST");
        }
        return;
    }
    if (c.ro) {
        Text t;
        if (c.value == "IN PROJECT") t.add("MIDI CHANNELS ARE PER LANE: PROJECT > MIDI");   // the part's old MIDI CH
        else t.add(c.label.c_str()).add(": INFORMATION ONLY, NOT A SETTING");
        say(t.c_str());
        return;
    }
    if (mode_ == Mode::Save) saveTouched_ = true;
    const int coarse = shift_ ? 6 : 1;
    // hold + turn: edits the held step, never toggles it; an open lock moves to it first, so the turn goes into the held step's lock
    if (held_.on && (mode_ == Mode::Step || ((mode_ == Mode::Sound || mode_ == Mode::Fx) && lockOn_))) {
        if (!held_.edited) {
            cursor_ = held_.idx;
            if (lockOn_) { lockPat_ = tp_.pat; lockLane_ = sel_; lockIdx_ = held_.idx; }
        }
        held_.edited = true;
    }
    if (tracker()) stepMode_.touch(b[enc].id);
    apply(b[enc], detents * coarse);
    dirty();
}

// ---------------------------------------------------------------------------------------------------------------------------------
// navigation

void Ui::recKey() {
    if (const char* m = recSess_.key(lib_.count)) say(m);
}

void Ui::recKeepTake(bool toLane) {
    int n;
    if (!recSess_.keep(n)) return;
    Text t;
    if (n < 0) { say("THE TAKE COULD NOT BE KEPT"); return; }
    t.add(lib_.items[n].name);
    const int li = curLaneIndex();
    if (toLane && isSamplerPart(pattern().lanes[li].part)) {
        setLaneSample(li, n, false);
        t.add(" > LANE ").num(li + 1);
    } else {
        t.add(" IS IN FILE, REC");
    }
    recSess_.saveNote(t);
    say(t.c_str());
}

void Ui::recLeave() {
    if (recSess_.leaving()) recKeepTake(false);   // a take is never lost by walking off
    recSess_.listen(false);
}

void Ui::setMode(Mode m, int page) {
    if (mode_ == Mode::Record && m != Mode::Record) recLeave();
    if (m != Mode::Sound && m != Mode::Step && m != Mode::Fx) lockOn_ = false;
    const bool same = m == mode_ && (page < 0 || page == page_);
    if (!same && !(mode_ == Mode::Sound && m == Mode::Sound)) { backMode_ = mode_; backPage_ = page_; }
    if (m == Mode::Play) { backMode_ = Mode::Play; backPage_ = page_; }
    mode_ = m;
    if (page >= 0) page_ = page;
    dirty();
}

void Ui::goBack() {
    if (mode_ == Mode::Play) { say("ALREADY ON THE MAIN SCREEN"); return; }
    Mode bm = Mode::Play;
    int bp = page_;
    if (backMode_ != mode_) { bm = backMode_; bp = backPage_; }
    if (bm != Mode::Sound && bm != Mode::Step && bm != Mode::Fx) lockOn_ = false;
    if (mode_ == Mode::Record && bm != Mode::Record) recLeave();
    mode_ = bm;
    page_ = bp;
    backMode_ = Mode::Play;
    backPage_ = page_;
    if (mode_ == Mode::Record) {   // back on the REC screen: its input was closed on the way out
        recSess_.open();
    }
    dirty();
}

void Ui::selectLane(int i) {
    if (lockOn_ && lockLane_ != i) lockOn_ = false;
    sel_ = i;
    part_ = lane().part;
    fixPage();
    dirty();
}

void Ui::fixPage() {
    const Lane& l = lane();
    const int pages = (l.n + 7) / 8 > 1 ? (l.n + 7) / 8 : 1;
    if (stepPage_ > pages - 1) stepPage_ = pages - 1;
    if (cursor_ > l.n - 1) cursor_ = l.n - 1;
}

void Ui::ensurePage() {
    if (mode_ != Mode::Sound || pageExists(page_)) return;
    if (isSamplerPart(part_) && !partHasLane(part_)) page_ = PG_GLOB;
    else if (isSamplerPart(part_)) {
        switch (page_) {
            case PG_OSC1: case PG_OSC2: case PG_SUB: page_ = PG_SMP; break;
            case PG_FLT1: case PG_FLT2: page_ = PG_SFLT; break;
            default: page_ = PG_SAMP; break;
        }
    } else {
        switch (page_) {
            case PG_SMP: page_ = PG_OSC1; break;
            case PG_SFLT: page_ = PG_FLT1; break;
            default: page_ = PG_AMP; break;
        }
    }
}

void Ui::selectPattern(int p) {
    p = clampi(p, 0, kPatterns - 1);
    if (tp_.songPlaying) { say("THE SONG CHOOSES THE PATTERN" DOT "STOP IT FIRST"); return; }
    lockOn_ = false;
    if (tp_.playing) {
        tp_.nextPat = (int8_t)(p == tp_.pat ? -1 : p);
        Text t;
        if (tp_.nextPat < 0) t.add("STAYING ON P").num(tp_.pat + 1);
        else t.ch('P').num(p + 1).add(" NEXT" DOT "AT THE END OF P").num(tp_.pat + 1);
        say(t.c_str());
    } else {
        tp_.pat = (uint8_t)p;
        tp_.nextPat = -1;
        tp_.pstep = 0;
    }
    fixPage();
    dirty();
}

bool Ui::listMove(int dir) {
    if (mode_ == Mode::Fx && lockOn_) { fxView_ = fxView_ == FX_SENDS ? FX_AMP : FX_SENDS; dirty(); return true; }   // a lock: only SENDS and AMP
    if (mode_ == Mode::Fx) { fxView_ = clampi(fxView_ + dir, 0, FX_VIEWS - 1); dirty(); return true; }
    if (mode_ == Mode::Browse) {
        const int n = browseCount();
        browseIdx_ = clampi(browseIdx_ + dir, 0, n > 0 ? n - 1 : 0);
        dirty();
        previewBrowse();
        return true;
    }
    return false;
}

// FILE opens where the sample knobs are: the folder of the lane's sample (or the one its folder knob went to), on that sample
void Ui::browseOpen() {
    browseSmp_ = isSamplerPart(part_);
    browseCat_ = 0;
    browseIdx_ = 0;
    if (!browseSmp_ || !partHasLane(part_) || !lib_.count) return;
    const Pick p = pickAt(curLaneIndex(), -1);
    browseCat_ = browser_.folder(p);
    browseIdx_ = lib_.catPlace(browser_.moved(p) ? browser_.shown(p) : p.own);
}

void Ui::browseCatMove(int dir) {
    if (!isSamplerPart(part_)) {
        browseCat_ = clampi(browseCat_ + dir, 0, browseCatCount() - 1);
        browseIdx_ = 0;
        return;
    }
    browseCat_ = lib_.catStep(browseCat_, dir, true);   // (a folder with no samples is passed over; ALL stays, here)
    browseIdx_ = 0;
    if (!partHasLane(part_) || !lib_.count) return;
    Pick p = pickAt(curLaneIndex(), -1);
    const int now = p.own;
    if (browseCat_ == 0) { browser_.clearLaneFolder(p.lane); browseIdx_ = now; return; }
    browser_.setLaneFolder(p.lane, browseCat_, now);   // the same memory as the sample knobs' folder knob
    browseIdx_ = lib_.catPlace(browser_.moved(p) ? browser_.shown(p) : now);
}

void Ui::browseCatStep(int dir) {
    browseCatMove(dir);
    Text t;
    t.add("CATEGORY: ").add(browseCatName(browseCat_));
    say(t.c_str());
}

void Ui::previewBrowse() {
    const int it = browseItem(browseIdx_);
    if (it < 0) return;
    if (isSamplerPart(part_)) {
        browser_.remember(it);
        if (const char* why = browser_.auditionSoon(it)) say(why);
        return;
    }
    // a synth preset: three notes on a copy of the pages, after the knob settles (the part is not changed until OK)
    previewPending_ = it;
    previewAt_ = sv_.nowMs() + kPreviewDelayMs;
}

// ---------------------------------------------------------------------------------------------------------------------------------
// transport

void Ui::start() {
    if (tp_.playing) return;
    if (tp_.clockExt) say(pj_.parts[0].pages[PG_GLOB][4] == 1 ? "WAITING FOR THE MIDI CLOCK" : "WAITING FOR THE SYNC INPUT");
    tp_.pstep = 0;
    if (mode_ == Mode::Song) {   // PLAY on the SONG screen plays the song from the selected row
        Song& so = song();
        if (!so.nRows) { say("THIS SONG IS EMPTY" DOT DISC " ADDS A ROW"); return; }
        const int r = clampi(songMode_.row(), 0, so.nRows - 1);
        tp_.playRow = (uint8_t)r;
        tp_.repLeft = so.rows[r].rep;
        tp_.jumpTo = -1;
        tp_.pat = so.rows[r].pat;
        tp_.nextPat = -1;
        tp_.songPlaying = 1;
        lockOn_ = false;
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
    if (k == Key::Lane) { laneDown_ = true; laneDownAt_ = sv_.nowMs(); }
    switch (k) {
        case Key::Shift: shift_ = true; dirty(); return;
        case Key::Fill: tp_.fill = 1; say("FILL"); return;   // momentary: a fill while held
        case Key::Rec:
            if (!sv_.recAvailable()) { say("RECORDING IS ON THE DRUMBOY ITSELF"); return; }
            if (mode_ != Mode::Record) { setMode(Mode::Record); recSess_.open(); say("REC STARTS, OK KEEPS, " RING " DROPS"); return; }
            recKey();
            return;
        case Key::Count: return;
        default: pressKey(k); return;
    }
}

void Ui::keyUp(Key k) {
    if (k == Key::Lane) laneDown_ = false;
    if (k == Key::Ok) stepMode_.okUp();
    if (k == Key::Clear) clearDown_ = false;
    if (k == Key::Shift) { shift_ = false; dirty(); }
    if (k == Key::Fill && tp_.fill) { tp_.fill = 0; dirty(); }
}

void Ui::pressKey(Key k) {
    Lane& ln = lane();
    if (mode_ == Mode::Record && (k == Key::Add || k == Key::Mute)) return;   // they act on the lane: nothing here should change the project by a slip of the finger
    if (mode_ == Mode::Save) {   // SAVE PRESET: the arrows edit the name, OK saves, L cancels; nothing else reaches the project from here
        if (k != Key::Ok) saveTouched_ = true;
        switch (k) {
            case Key::Left: saveCur_ = clampi(saveCur_ - 1, 0, kPresetNameMax - 1); saveArmUntil_ = 0; dirty(); return;
            case Key::Right: saveCur_ = clampi(saveCur_ + 1, 0, kPresetNameMax - 1); saveArmUntil_ = 0; dirty(); return;
            case Key::Up: saveStepChar(1); return;
            case Key::Down: saveStepChar(-1); return;
            case Key::Ok: saveCommit(); return;
            case Key::Lane: say("PRESET NOT SAVED"); break;   // (goes back below)
            case Key::Play: case Key::Stop: break;
            default: return;
        }
    }
    if (ModeController* mc = controller()) if (mc->key(k)) return;   // the mode's own keys; the rest do the same in every mode
    switch (k) {
        case Key::Play: {
            if (tp_.playing) { stop(); break; }
            start();
            bool any = false;
            for (const Lane& l : pj_.patterns[tp_.pat].lanes) any = any || laneHasContent(l);
            if (!any && !tp_.songPlaying) say("NOTHING TO PLAY YET" DOT DISC " WRITES A RHYTHM" DOT "I HAS THE FACTORY PROJECTS");
            break;
        }
        case Key::Stop: stop(); tp_.shownStep = -1; dirty(); break;
        case Key::StepK: setMode(Mode::Step); break;   // (in STEP: StepMode::key)
        case Key::Lane: if (shift_) setMode(Mode::Play); else goBack(); break;
        case Key::File:
            if (mode_ == Mode::Browse) goBack();
            else { browseOpen(); setMode(Mode::Browse); }
            break;
        case Key::Mixer: setMode(Mode::Mixer); break;   // (in MIXER: MixerMode::key)
        case Key::Info: setMode(Mode::ProjectM); break;   // (in PROJECT: ProjectMode::key)
        case Key::SongK: setMode(Mode::Song); break;      // (in SONG: SongMode::key)
        case Key::Spare:   // the bottom-left key: the effects. Again: the next of its six views
            if (lockOn_) {   // a step's lock: the views of the lane's own part, SENDS and AMP
                if (mode_ != Mode::Fx) setMode(Mode::Fx);
                else fxView_ = fxView_ == FX_SENDS ? FX_AMP : FX_SENDS;
                if (fxView_ != FX_SENDS && fxView_ != FX_AMP) fxView_ = FX_SENDS;
                part_ = pattern().lanes[lockLane_].part;
            } else if (mode_ == Mode::Fx) fxView_ = (fxView_ + 1) % FX_VIEWS;
            else setMode(Mode::Fx);
            { Text t; t.add("FX ").num(fxView_ + 1).add("/").num(FX_VIEWS).add(": ").add(fxViewName(fxView_)); say(t.c_str()); }
            dirty();
            break;
        case Key::PartK: {
            if (lockOn_ && mode_ == Mode::Fx) { say("A STEP LOCK IS FOR THE LANE'S OWN PART"); break; }
            part_ = (part_ + 1) % kParts;
            for (int i = 0; i < kLanes; ++i) if (pattern().lanes[i].part == part_) { sel_ = i; break; }
            fixPage();
            Text t;
            t.add("PART ").add(kPartName[part_]);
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
                const int target = isSamplerPart(part_) ? sk.sampler : sk.synth;
                if (target < 0) {
                    Text t;
                    t.add(sk.name).add(": NOT ON A SAMPLER PART");
                    say(t.c_str());
                    break;
                }
                if (isSamplerPart(part_) && target != PG_GLOB && !partHasLane(part_)) { say("NO LANE PLAYS THIS PART: GIVE IT ONE WITH PLAYED BY"); break; }
                if (soundMode_.pageKey(target)) break;   // the SLICE key again: the slices one by one
                if (mode_ == Mode::Sound && page_ == target) { goBack(); break; }   // pressing the page you are on goes back
                setMode(Mode::Sound, target);
                break;
            }
            break;
        }
        // on a screen with a list (SONG rows, BROWSE, PROJECT card slots) up/down move through the list; elsewhere they pick a lane
        case Key::Up: if (!listMove(-1)) selectLane((sel_ + 9) % kLanes); break;
        case Key::Down: if (!listMove(1)) selectLane((sel_ + 1) % kLanes); break;
        case Key::Left: if (mode_ == Mode::Browse) browseCatStep(-1); break;    // (in STEP: StepMode::key)
        case Key::Right: if (mode_ == Mode::Browse) browseCatStep(1); break;
        case Key::Ok: okKey(); break;
        case Key::Add: addKey(); break;
        case Key::Mute: {
            ln.mute = !ln.mute;
            Text t;
            t.add("LANE ").num(sel_ + 1).add(ln.mute ? " MUTED" : " ON");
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
    pj_.parts[part].voices = (uint8_t)clampi(n, 1, 8);
    dirty();
}

bool Ui::debugLoadPreset(int part, int id) {
    if (part < 0 || part >= kParts || isSampler(pj_, part)) return false;
    for (int l = 0; l < kLanes; ++l)
        if (pattern().lanes[l].part == part) { selectLane(l); break; }
    part_ = part;   // (a part no lane plays: selecting a lane did not get there)
    if (mode_ == Mode::Record) recLeave();
    mode_ = Mode::Browse;
    browseCat_ = 0;
    settle();
    int row = -1;
    for (int k = 0, n = browseCount(); k < n; ++k)
        if (browseItem(k) == id) { row = k; break; }
    if (row < 0) return false;
    browseIdx_ = row;
    okKey();
    previewPending_ = -1;   // selecting a row in BROWSE auditions it (three notes at once): not wanted when a script loads presets
    return true;
}

void Ui::okKey() {
    if (mode_ == Mode::Record) { recKeepTake(true); return; }
    Lane& ln = lane();
    if (mode_ == Mode::Fx) return;
    if (mode_ == Mode::Save) { saveCommit(); return; }
    if (shift_ && (mode_ == Mode::Browse || mode_ == Mode::Sound)) { openSave(); return; }
    if (mode_ == Mode::Step) { ln.st[cursor_].ov = !ln.st[cursor_].ov; dirty(); return; }
    if (mode_ != Mode::Browse) return;
    const int it = browseItem(browseIdx_);
    if (it < 0) return;
    Text t;
    if (isSamplerPart(part_)) {
        if (!partHasLane(part_)) { say("NO LANE PLAYS THIS PART: GIVE IT ONE WITH PLAYED BY"); return; }
        const int li = curLaneIndex();
        setLaneSample(li, it, false);
        t.add(lib_.items[it].name).add(" > LANE ").num(li + 1);
    } else {
        const int pi = part_;
        if (!presetLoad(it)) { say("PRESET FILE CANNOT BE READ"); return; }   // from the card: nothing has changed
        Str<40> lab;
        lab.add("PRESET ON PART ").add(kPartName[pi]);
        FxSettings nf = pj_.fx;
        applyPresetFx(nf, pi, it);         // worked out outside the hold: the audio is held only for the copy
        undo_.partPages(lab.c_str(), pi, pj_.parts[pi], loaded_[pi], pj_.fx, nf);
        sv_.holdAudio(true);               // the sends and the amp change together (the audio reads them every block)
        pj_.fx = nf;
        sv_.holdAudio(false);
        applyPresetIndex(pj_.parts[pi].pages, it);
        bool trimmed = false;
        if (presetVoices(it) > 0) {
            pj_.parts[pi].voices = (uint8_t)presetVoices(it);   // the voices the preset was made for, as many as it and its effects fit in the CPU budget
            trimmed = fitVoicesToBudget(pj_, pi) < presetVoices(it);
        }
        pj_.parts[pi].preset = (int16_t)it;
        loaded_[pi] = (int16_t)it;
        sv_.wavesChanged();   // a bank it plays is loaded now, not at the next sweep
        t.add(presetName(it)).add(" > PART ").add(kPartName[pi]);
        if (trimmed) t.add(DOT "VOICES ").num(pj_.parts[pi].voices).add(" (THE EFFECTS NEED CPU)");
        t.add(DOT "SHIFT + " RING " UNDOES");
    }
    say(t.c_str());
    goBack();   // loading returns you to where you came from
}

void Ui::addKey() {
    if (mode_ == Mode::Fx) return;
    Lane& ln = lane();
    auto rnd = [&]() { return sv_.random() / 4294967296.0; };
    ln.eu = 1;
    const int span = ln.n - 1 < 9 ? ln.n - 1 : 9;
    ln.k = (uint8_t)(1 + (int)(rnd() * (span > 1 ? span : 1)));
    ln.r = (uint8_t)(int)(rnd() * ln.n);
    Text t;
    t.add("EUCLID ").num(ln.k).add(" / ").num(ln.n).add("  r").num(ln.r);
    say(t.c_str());
}

void Ui::copyKey() {
    if (mode_ == Mode::Fx) return;
    Text t;
    if (shift_) {   // SHIFT + C: the whole pattern
        clip_.putPattern(pattern());
        t.add("PATTERN P").num(tp_.pat + 1).add(" COPIED");
    } else {
        clip_.putLane(lane());
        t.add("LANE ").num(sel_ + 1).add(" COPIED");
    }
    say(t.c_str());
}

void Ui::pasteKey() {
    if (mode_ == Mode::Fx) return;
    Text t;
    Str<40> lab;
    if (shift_) {   // SHIFT + P: the whole pattern (also into another project)
        if (!clip_.hasPattern()) { say("NO PATTERN COPIED" DOT "SHIFT + C COPIES ONE"); return; }
        const int i = tp_.pat;
        lab.add("PASTE ON P").num(i + 1);
        undo_.patternSnap(lab.c_str(), i, pj_.patterns[i]);
        pj_.patterns[i] = clip_.pattern();
        t.add("PASTED TO P").num(i + 1).add(DOT "SHIFT + " RING " UNDOES");
        say(t.c_str());
        return;
    }
    if (!clip_.hasLane()) { say("NOTHING COPIED"); return; }
    Lane& ln = lane();
    const uint8_t keep = ln.part;
    lab.add("PASTE ON LANE ").num(sel_ + 1);
    undo_.laneSnap(lab.c_str(), tp_.pat, sel_, ln);
    ln = clip_.lane();
    ln.part = keep;
    t.add("PASTED TO LANE ").num(sel_ + 1).add(DOT "SHIFT + " RING " UNDOES");
    say(t.c_str());
}

void Ui::clearKey() {
    if (mode_ == Mode::Record && !shift_) {
        if (recSess_.discard()) say("TAKE DROPPED");
        return;
    }
    if (shift_) { undo(); return; }   // SHIFT + CLEAR = undo
    Text t;
    if (mode_ == Mode::Fx && !lockOn_) {          // CLEAR puts the view's settings (the part's, for AMP and SENDS) back to their defaults (undoable)
        FxSettings def;
        defaultFx(def);
        const int n = fxView_ == FX_SENDS ? kSendsUsed : kFxParams;
        int16_t* v = fxValues(pj_.fx, fxView_, part_);
        const int16_t* d = fxValues(def, fxView_, part_);
        bool same = true;
        for (int i = 0; i < n; ++i) same = same && v[i] == d[i];
        if (same) { say("ALREADY AT THE DEFAULTS"); return; }
        Str<40> lab;
        lab.add(fxViewName(fxView_)).add(" RESET");
        undo_.fxSnap(lab.c_str(), fxView_, part_, v, n);   // only what the reset replaced comes back: edits made after it stay (n: SENDS has only kSends values per part)
        sv_.holdAudio(true);               // the effects read these in the audio interrupt: all eight change together
        for (int i = 0; i < n; ++i) v[i] = d[i];
        sv_.holdAudio(false);
        t.add(fxViewName(fxView_));
        if (fxView_ == FX_AMP || fxView_ == FX_SENDS) t.add(" PART ").add(kPartName[part_]);
        t.add(" BACK TO DEFAULTS" DOT "SHIFT + " RING " UNDOES");
        say(t.c_str());
        return;
    }
    if (lockOn_) {
        Step* s = lockStep();
        const int n = s->nLocks;
        s->clearLocks();
        if (n) t.add("STEP ").num(lockIdx_ + 1).add(": ").num(n).add(n > 1 ? " LOCKS CLEARED" : " LOCK CLEARED");
        else t.add("NO LOCKS ON THIS STEP");
        say(t.c_str());
        return;
    }
    if (tracker()) { stepMode_.clear(); return; }
    Lane& ln = lane();
    const uint32_t now = sv_.nowMs();
    clearDown_ = (mode_ == Mode::Play || mode_ == Mode::Step) && !held_.on && !laneDown_;   // the hold: where the lanes are on show, with no other key down
    clearDownAt_ = now;
    clearFrom_.kind = UndoStack::Kind::None;
    clearFrom_.pat = (uint8_t)tp_.pat;
    if (!laneHasContent(ln)) {   // nothing to take, so the undo stays: after a hold it is the whole pattern
        t.add("LANE ").num(sel_ + 1).add(" IS EMPTY");
        say(t.c_str());
        return;
    }
    const bool sameLane = undo_.laneClearOf(tp_.pat, sel_);
    const bool second = hasClearPress_ && now - lastClear_ < kDoubleClearMs;
    // one undo must bring back what was there before the FIRST press of a double press
    if (!(second && sameLane)) undo_.laneClear(tp_.pat, sel_, ln);
    Str<40> label;
    if (second) {
        label.add("LANE ").num(sel_ + 1).add(" EMPTIED");
        ln.eu = 0;
        for (Step& s : ln.st) s.ov = 0;
        t.add("LANE ").num(sel_ + 1).add(" EMPTY" DOT "SHIFT + " RING " UNDOES");
    } else {
        label.add("EDITS CLEARED");
        for (Step& s : ln.st) s.ov = 0;
        t.add("EDITS CLEARED" DOT "CLEAR AGAIN EMPTIES THE LANE");
    }
    lastClear_ = now;
    hasClearPress_ = true;
    undo_.relabel(label.c_str());
    clearFrom_ = undo_.entry();
    say(t.c_str());
}

// CLEAR held: every lane loses its rhythm, its tapped steps and whatever the steps held. The lanes keep their sounds, levels and mutes.
void Ui::emptyPattern() {
    if (clearFrom_.pat != tp_.pat) { say("THE PATTERN CHANGED" DOT "NOTHING EMPTIED"); return; }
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
    t.add(" EMPTY" DOT "SHIFT + " RING " UNDOES");
    say(t.c_str());
}

// ---------------------------------------------------------------------------------------------------------------------------------
// the card

void Ui::loadSlot() {
    const int i = slot_;
    SlotInfo si;
    Text t;
    if (i >= 0 && !cardSlots_.info(i, si)) {
        t.add("SLOT ").num(i + 1).add(" IS EMPTY" DOT "SHIFT + OK SAVES HERE");
        say(t.c_str());
        return;
    }
    if (tp_.playing) stop();
    Project* keep = undo_.projectBuffer();
    if (!keep) { say("NO MEMORY FOR UNDO" DOT "NOT LOADED"); return; }
    int missing = 0;
    if (i < 0) {                              // (the firmware's own: nothing can go wrong with it)
        *keep = pj_;
        Str<40> lab;
        lab.add("LOAD OF ").add(factoryProjectName(i + kFactoryProjects));
        undo_.projectSnap(lab.c_str(), loadedSlot_);
        sv_.loadFactory(i + kFactoryProjects, pj_);
        loadedSlot_ = i;
        loaded();
        t.add(pj_.name).add(" LOADED" DOT "SHIFT + " RING " UNDOES");
        say(t.c_str());
        return;
    }
    // read first: a slot that cannot be read costs neither the project in memory nor the undo waiting on the copy
    sv_.busy("LOADING\xE2\x80\xA6");
    if (!sv_.peekSlot(i, missing)) {
        t.add("SLOT ").num(i + 1).add(" COULD NOT BE READ");
        say(t.c_str());
        return;
    }
    *keep = pj_;
    sv_.takePeek(pj_);
    Str<40> lab;
    lab.add("LOAD OF SLOT ").num(i + 1);
    undo_.projectSnap(lab.c_str(), loadedSlot_);
    loadedSlot_ = i;
    loaded();
    t.add(pj_.name).add(" LOADED");
    if (sv_.loadFellBack()) t.add(DOT "LATEST SAVE DAMAGED" DOT "THE ONE BEFORE IT");
    if (missing) t.add(DOT).num(missing).add(missing == 1 ? " SAMPLE MISSING" : " SAMPLES MISSING");
    t.add(DOT "SHIFT + " RING " UNDOES");
    say(t.c_str());
}

// A song to files: the work goes on in tick(), a slice at a time
void Ui::exportSong() {
    Text t;
    if (pj_.songs[exportSess_.song()].nRows == 0) {
        t.add("SONG ").num(exportSess_.song() + 1).add(" HAS NO ROWS" DOT "SONG ADDS THEM");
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
    sv_.stopAllSound();
    tp_.nextPat = -1;
    lockOn_ = false;
    if (tp_.songIdx >= kSongs) tp_.songIdx = 0;
    songMode_.reset();
    ensurePage();
    fixPage();
}

void Ui::saveSlot() {
    const int i = slot_;
    if (i < 0) { say("A FACTORY PROJECT STAYS AS IT IS" DOT "PICK A CARD SLOT"); return; }
    SlotInfo prev;
    const bool had = cardSlots_.info(i, prev);
    Str<16> name;
    if (had) name.add(prev.name);
    else if (loadedSlot_ < 0 && loadedSlot_ != kNoSlot) name.add(pj_.name);   // a factory project keeps its name in its first slot
    else name.add("PROJECT ").num(i + 1);
    memset(pj_.name, 0, sizeof(pj_.name));
    memcpy(pj_.name, name.c_str(), name.size() < (int)sizeof(pj_.name) - 1 ? (size_t)name.size() : sizeof(pj_.name) - 1);
    Text t;
    if (!sv_.saveSlot(i, pj_)) {
        const char* why = sv_.cardProblem();
        t.add("NOT SAVED").add(DOT).add(why ? why : "CARD WRITE FAILED");
        say(t.c_str());
        return;
    }
    loadedSlot_ = i;
    cardSlots_.refresh(i);
    Str<40> lab;
    lab.add("SAVE TO SLOT ").num(i + 1);
    undo_.cardSave(lab.c_str(), i);
    t.add(had ? "OVERWROTE" : "SAVED TO").add(" SLOT ").num(i + 1).add(DOT).add(name.c_str());
    if (had) t.add(DOT "SHIFT + " RING " UNDOES");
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
    const uint32_t now = sv_.nowMs();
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
        t.add(RING " AGAIN DELETES ").add(si.name);
        say(t.c_str());
        dirty();
        return;
    }
    if (now - deleteAskedAt_ < 400) return;   // a bounce of the press that asked
    sv_.busy("DELETING\xE2\x80\xA6");
    int missing = 0;
    const Project* copy = deleteUnread_ ? nullptr : sv_.peekSlot(i, missing);
    if (!copy && !deleteUnread_) {            // no copy, no undo: one more press, knowing that
        deleteUnread_ = true;
        deleteAskedAt_ = now;
        t.add("SLOT ").num(i + 1).add(" CANNOT BE READ" DOT RING " AGAIN DELETES IT FOR GOOD");
        say(t.c_str());
        dirty();
        return;
    }
    const bool fellBack = copy && sv_.loadFellBack();
    deleteAsked_ = -1;
    dirty();
    deleteAskedAt_ = now;
    if (!sv_.deleteSlot(i)) {
        const char* why = sv_.cardProblem();
        t.add("NOT DELETED").add(DOT).add(why ? why : "CARD WRITE FAILED");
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
            t.add(DOT "UNDO:");
            if (fellBack) t.add(" OLDER SAVE");
            if (fellBack && missing) t.add(",");
            if (missing) t.ch(' ').num(missing).add(missing == 1 ? " SAMPLE LOST" : " SAMPLES LOST");
        } else {
            t.add(DOT).add(si.name);
        }
        t.add(DOT "SHIFT + " RING " UNDOES");
    } else {
        if (undo_.cardSaveOf(i)) undo_.clear();   // what that undo would take back has gone
        t.add(DOT "NO UNDO");
    }
    say(t.c_str());
}

// ---------------------------------------------------------------------------------------------------------------------------------
// undo

void Ui::undo() {
    const UndoStack::Result r = undo_.undo(pj_, sv_, [&](const UndoStack::Entry& u, const Song& so) {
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
            lockOn_ = false;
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
        const char* why = sv_.cardProblem();
        t.add("NOT UNDONE").add(DOT).add(why ? why : "THE CARD STAYS AS IT IS");
    }
    say(t.c_str());
}

// ---------------------------------------------------------------------------------------------------------------------------------
// the bottom keys

void Ui::pressLayer(int i) {
    if (shift_ && mode_ == Mode::Play) { selectPattern(i); return; }   // SHIFT + key 1-10: pattern 1-10
    if (mode_ == Mode::Step) {
        Lane& ln = lane();
        if (i == 8) { stepPage_ = stepPage_ > 0 ? stepPage_ - 1 : 0; cursor_ = stepPage_ * 8; dirty(); return; }
        if (i == 9) {
            const int last = (ln.n + 7) / 8 - 1;
            stepPage_ = stepPage_ + 1 < last ? stepPage_ + 1 : last;
            cursor_ = stepPage_ * 8;
            dirty();
            return;
        }
        const int idx = stepPage_ * 8 + i;
        if (idx >= ln.n) return;
        cursor_ = idx;
        ln.st[idx].ov = !ln.st[idx].ov;
        dirty();
    } else selectLane(i);
}

void Ui::layerDown(int i) {
    if (exportSess_.running()) return;
    settle();
    clearDown_ = false;
    deleteAsked_ = -1;
    if (mode_ == Mode::Save) return;
    if (tracker()) { stepMode_.layerDown(i); return; }
    const bool lockedSound = lockOn_ && (mode_ == Mode::Sound || mode_ == Mode::Fx) && i < 8;
    if (!lockedSound && (mode_ != Mode::Step || i >= 8)) { pressLayer(i); return; }
    const int idx = stepPage_ * 8 + i;
    if (idx >= lane().n) return;
    // the held step is selected at once, so knobs turned while it is held edit THAT step; a tap still toggles it
    held_ = Held();
    held_.on = true;
    held_.i = i;
    held_.idx = idx;
    held_.at = sv_.nowMs();
    if (!lockOn_) { cursor_ = idx; dirty(); }
}

void Ui::layerUp(int i) {
    settle();   // (a held step a pattern switch made too long for its lane is let go)
    const Held h = held_;
    held_.on = false;
    if (!h.on || h.i != i || h.latch) return;
    Text t;
    if (h.edited) { dirty(); return; }   // held and edited: the step keeps its state, no lock is left open
    if (h.lng) {                          // held without turning anything: open the step's lock
        lockOn_ = true;
        lockPat_ = tp_.pat;
        lockLane_ = sel_;
        lockIdx_ = h.idx;
        cursor_ = h.idx;
        lockEdited_ = false;
        t.add("LOCK STEP ").num(h.idx + 1).add(": PICK A SOUND PAGE, TURN A KNOB");
        say(t.c_str());
        return;
    }
    if (lockOn_) {                        // a lock is open: a tap moves it, tapping the same step closes it
        if (lockIdx_ == h.idx && lockLane_ == sel_) { lockOn_ = false; say("LOCK OFF"); }
        else {
            lockPat_ = tp_.pat;
            lockLane_ = sel_;
            lockIdx_ = h.idx;
            cursor_ = h.idx;
            t.add("LOCK STEP ").num(h.idx + 1);
            say(t.c_str());
        }
        return;
    }
    if (tracker()) { dirty(); return; }   // (there a key is a lane: it has moved the cursor, and steps are not tapped)
    cursor_ = h.idx;
    lane().st[h.idx].ov = !lane().st[h.idx].ov;
    dirty();
}

// ---------------------------------------------------------------------------------------------------------------------------------

void Ui::tick() {
    settle();
    const uint32_t now = sv_.nowMs();
    tp_.startRow = (int8_t)(mode_ == Mode::Song && song().nRows ? clampi(songMode_.row(), 0, song().nRows - 1) : -1);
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
    if (held_.on && !held_.edited && !held_.lng && now - held_.at >= kHoldMs) {
        held_.lng = true;
        Text t;
        t.add("STEP ").num(held_.idx + 1).add(": TURN A KNOB TO EDIT IT, OR RELEASE TO OPEN ITS LOCK");
        say(t.c_str());
    }
    if (laneDown_ && now - laneDownAt_ >= kHomeHoldMs) {   // L held: home (the press itself went back one level)
        laneDown_ = false;
        if (mode_ != Mode::Play) { held_.on = false; lockOn_ = false; setMode(Mode::Play); say("HOME"); }   // (from SAVE the press itself already cancelled it)
    }
    if (deleteAsked_ >= 0 && now - deleteAskedAt_ >= kDeleteAskMs) { deleteAsked_ = -1; dirty(); }
    if (clearDown_ && now - clearDownAt_ >= kClearHoldMs) {
        clearDown_ = false;
        emptyPattern();
    }
    if (tp_.patChanges != seenPatChanges_) {   // the sequencer switched pattern: a lock on the old one closes
        seenPatChanges_ = tp_.patChanges;
        lockOn_ = false;
        fixPage();
        dirty();
    }
    if (tp_.songEnds != seenSongEnds_) {
        seenSongEnds_ = tp_.songEnds;
        say("END OF SONG");
    }
    if (previewPending_ >= 0 && (int32_t)(now - previewAt_) >= 0) {
        if (!isSamplerPart(part_)) sv_.previewPreset(part_, previewPending_);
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
    if (toasts_.changed(sv_.nowMs())) dirty();
    const int shown = tp_.playing ? tp_.shownStep : -1;
    if (shown != lastShown_) { lastShown_ = shown; dirty(); }
    if (mode_ == Mode::Mixer && now - lastLive_ >= 100) { lastLive_ = now; dirty(); }
    if (mode_ == Mode::Record) {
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
            if (sv_.activeVoices(i) > 0) busyUntil_[i] = now + kBusyHoldMs;
            if ((int32_t)(busyUntil_[i] - now) > 0) busy |= 1u << i;
        }
        refreshIdleParts(pj_, busy);
        refreshSlices();
        refreshLoops();
    }
}

// ---------------------------------------------------------------------------------------------------------------------------------
// the sample knobs: a folder, then a sample in it

Ui::Pick Ui::pickAt(int lane, int step) const {
    Pick p;
    p.lane = lane;
    p.step = step;
    p.laneSample = laneSampleNow(lane);
    if (step < 0) p.own = p.laneSample;
    else {
        const int own = pattern().lanes[lane].st[step].lockValue(lockKey(PG_SMP, 0), -1);
        p.own = own < lib_.count ? own : -1;
        p.place = (tp_.pat * kLanes + lane) * kMaxSteps + step;
    }
    return p;
}

Ui::Pick Ui::pickFor(int knob) const {
    if (knob == PickStep) return pickAt(sel_, cursor_);
    if (knob == PickLane) return pickAt(sel_, -1);
    if (lockOpen()) return pickAt(lockLane_, lockIdx_);   // the SAMPLE page, with a step's lock open
    return pickAt(curLaneIndex(), -1);
}

int Ui::laneSampleNow(int lane) const { return clampi(pattern().lanes[lane].sample(), 0, lib_.count - 1); }

// The sample knob: the browser decides what the turn comes to, the project takes the pick.
void Ui::pickTurn(const Pick& p, int dir) {
    const SampleBrowser::Turn t = browser_.turn(p, dir);
    if (t.kind == SampleBrowser::Turn::Put) pickPut(p, t.sample);
    else if (t.kind == SampleBrowser::Turn::Say) say(t.msg);
}

void Ui::pickFolderTurn(const Pick& p, int dir) {
    if (const char* msg = browser_.folderTurn(p, dir)) say(msg);
}

void Ui::setLaneSample(int li, int sample, bool run) {
    Lane& l = pattern().lanes[li];
    if (!(run && undo_.laneSampleRun(tp_.pat, li))) {
        Str<40> lab;
        lab.add("SAMPLE ON LANE ").num(li + 1);
        undo_.laneSample(lab.c_str(), tp_.pat, li, l.smpParam(PG_SMP, 0));
    }
    l.smpParam(PG_SMP, 0) = (int16_t)sample;
    browser_.lanePicked(li, sample);
    loopKnobAt_ = sv_.nowMs();
}

// `sample` < 0: a step with no lock of its own
void Ui::pickPut(const Pick& p, int sample) {
    const char* note;
    if (p.step < 0) {
        setLaneSample(p.lane, sample, true);
        note = browser_.note(p, sample);
    } else {
        Step& st = pattern().lanes[p.lane].st[p.step];
        const uint8_t key = lockKey(PG_SMP, 0);
        const int was = st.lockValue(key, -1);
        if (sample < 0) st.removeLock(key);
        else if (!st.setLock(key, (int16_t)sample)) { say("A STEP HOLDS 8 LOCKS"); return; }
        if (!undo_.stepRun(tp_.pat, p.lane, p.step)) {   // a run of turns is one undo (a tracker's edit has the whole step already)
            Str<40> lab;
            lab.add("SAMPLE ON STEP ").num(p.step + 1);
            undo_.stepSample(lab.c_str(), tp_.pat, p.lane, p.step, was);
        }
        lockEdited_ = true;
        note = browser_.stepPicked(p, sample);
    }
    say(note);
    if (sample < 0) return;
    if (const char* why = browser_.auditionSoon(sample)) say(why);
}

const SliceMap* Ui::shownSlices() const {
    if (!isSamplerPart(part_) || !partHasLane(part_)) return nullptr;
    return findSlices(pj_, pattern().lanes[curLaneIndex()].sample());
}

bool Ui::shownLoop(uint32_t& start, uint32_t& end, double& fade, double& lap, int xfade, int sample) const {
    if (!isSamplerPart(part_) || !partHasLane(part_)) return false;
    const Lane& l = pattern().lanes[curLaneIndex()];
    const int smp = l.sample();
    if (smp < 0 || smp >= lib_.count || smp != sample || !lib_.items[smp].length) return false;
    const SampleItem& it = lib_.items[smp];
    const int16_t* sm = l.smp[lanePageIndex(PG_SMP)];
    int16_t lp[kParamsPerPage];
    memcpy(lp, l.smp[lanePageIndex(PG_LOOP)], sizeof(lp));
    lp[LP_XFADE] = (int16_t)xfade;
    LoopRegion r;
    loopRegion(sm, lp, it.length, it.rate, r);
    if (lp[LP_AUTO] != AUTO_OFF) {
        const LoopFit* f = findLoopFit(pj_, smp, sm[1], sm[2], lp[LP_AUTO], lp[LP_SEARCH], loopFadeKey(l.smp[lanePageIndex(PG_LOOP)]));
        if (f && f->frames == it.length) { r.start = f->start; r.end = f->end; r.fade = loopFadeFrames(lp, r.end - r.start, it.rate); }
    }
    start = (uint32_t)r.start;
    end = (uint32_t)r.end;
    fade = r.fade;
    const bool rev = sm[6] == 1;
    lap = rev ? ((double)it.length - 1.0 - r.fade < r.end ? (double)it.length - 1.0 - r.fade : r.end) - r.start : r.end - (r.start > r.fade ? r.start : r.fade);
    return true;
}

void Ui::refreshLoops() {
    if ((int32_t)(sv_.nowMs() - loopKnobAt_) < 150) return;   // still turning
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
            sv_.holdAudio(true);
            *to = fresh;
            sv_.holdAudio(false);
            if (&l == &pattern().lanes[curLaneIndex()]) {
                Text t;
                if (found) t.add("LOOP FOUND").add(DOT).fixed((double)(e - s) / it.rate, 3).add(" S");
                else t.add("NO BETTER LOOP THERE");
                say(t.c_str());
            }
            return;
        }
}

void Ui::rememberSlices(const SliceMap& m, bool fresh) {
    undo_.slices(m, fresh);   // (a run of edits is one undo)
}

void Ui::refreshSlices() {
    const bool due = sliceCutFor_ >= 0 && (int32_t)(sv_.nowMs() - sliceCutAt_) >= 120;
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
    sv_.holdAudio(true);
    *to = fresh;
    sv_.holdAudio(false);
    soundMode_.resetSel();
    if (&l != &pattern().lanes[curLaneIndex()]) return true;
    Text t;
    const int beats = kSliceBeats[clampi(l.smpParam(PG_SLC, SLC_BEATS), 0, kSliceBeatChoices - 1)];
    t.num(n).add(n == 1 ? " SLICE" : " SLICES").add(DOT).num(beats).add(beats == 1 ? " BEAT" DOT : " BEATS" DOT).fixed(beats * 60.0 / lib_.seconds(smp), 1).add(" BPM");
    if (asked) t.add(DOT "SHIFT + " RING " UNDOES");
    say(t.c_str());
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------------------
// SAVE PRESET

static const char kSaveChars[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-.()+#'";

void Ui::saveInitName() {
    memset(saveName_, ' ', kPresetNameMax);
    saveName_[kPresetNameMax] = 0;
    const int src = pj_.parts[part_].preset;
    const char* base = presetExists(src) ? presetName(src) : "New Sound";
    int n = 0;
    for (; base[n] && n < kPresetNameMax; ++n) saveName_[n] = base[n];
    while (n > 0 && saveName_[n - 1] == ' ') --n;   // (a loaded name's trailing spaces)
    if (!saveReplaces() && presetExists(src) && n <= kPresetNameMax - 2) { saveName_[n] = ' '; saveName_[n + 1] = '2'; }   // "Acid Roll" -> "Acid Roll 2"
}

void Ui::openSave() {
    if (isSamplerPart(part_)) { say("SAVING A PRESET IS FOR THE SYNTH PARTS"); return; }
    if (lockOn_) { say("CLOSE THE STEP LOCK FIRST" DOT "A PRESET IS THE PART'S OWN SOUND"); return; }
    previewPending_ = -1;   // a browse preview that was about to play does not
    const int src = pj_.parts[part_].preset;
    saveSrc_ = src >= kPresetIdMin && presetExists(src) ? src : -1;
    saveOver_ = false;
    saveEdited_ = false;
    saveCur_ = 0;
    saveArmUntil_ = 0;
    saveCat_ = presetExists(src) ? clampi(presetCat(src), 1, kPresetCatCount - 1) : browseCat_ > 0 ? browseCat_ : 1;
    saveInitName();
    saveOpenedAt_ = sv_.nowMs();
    saveTouched_ = false;
    setMode(Mode::Save);
    say("SAVE PRESET" DOT "OK SAVES" DOT "L CANCELS");
}

void Ui::saveStepChar(int d) {
    const int n = (int)sizeof(kSaveChars) - 1;
    int i = 0;
    while (i < n && kSaveChars[i] != saveName_[saveCur_]) ++i;
    if (i == n) i = 0;   // a character not in the list (cannot be typed, but a loaded name may have one)
    i = ((i + d) % n + n) % n;
    saveName_[saveCur_] = kSaveChars[i];
    saveEdited_ = true;
    saveArmUntil_ = 0;
    dirty();
}

// The part's sound as a preset record: the nine pages (a wavetable is the bank field, not the WAVE knob), the voices, and the part's effects.
void Ui::saveRecord(PresetRecord& rec) const {
    memset(&rec, 0, sizeof(rec));
    const Part& p = pj_.parts[part_];
    rec.cat = (uint8_t)clampi(saveCat_, 1, kPresetCatCount - 1);
    rec.voices = (uint8_t)clampi(p.voices, 1, kPresetVoicesMax);
    rec.bank[0] = rec.bank[1] = 255;
    for (int pg = 0; pg < kSynthPages; ++pg)
        for (int k = 0; k < kParamsPerPage; ++k) rec.v[pg * kParamsPerPage + k] = (int8_t)clampi(p.pages[pg][k], -128, 127);
    for (int s = 0; s < 2; ++s) {
        const int w = p.pages[s == 0 ? PG_OSC1 : PG_OSC2][0];
        if (w >= kBasicWaves) { rec.bank[s] = (uint8_t)clampi(w - kBasicWaves, 0, kWaveBanks - 1); rec.v[(s == 0 ? PG_OSC1 : PG_OSC2) * kParamsPerPage] = 0; }
    }
    const FxSettings& fx = pj_.fx;
    for (int e = 0; e < 3; ++e) rec.send[e] = (uint8_t)clampi(fx.send[part_][e], 0, 127);
    if (fx.amp[part_][0] != 0) {
        rec.mask |= PM_AMP;
        for (int k = 0; k < kFxParams; ++k) rec.amp[k] = (uint8_t)clampi(fx.amp[part_][k], 0, 127);
    }
    for (int k = 0; k < kFxParams; ++k) {   // the shared effects it sends to
        if (rec.send[0] > 0) rec.delay[k] = (uint8_t)clampi(fx.delay[k], 0, 127);
        if (rec.send[1] > 0) rec.reverb[k] = (uint8_t)clampi(fx.reverb[k], 0, 127);
        if (rec.send[2] > 0) rec.chorus[k] = (uint8_t)clampi(fx.chorus[k], 0, 127);
    }
    if (rec.send[0] > 0) rec.mask |= PM_DELAY;
    if (rec.send[1] > 0) rec.mask |= PM_REVERB;
    if (rec.send[2] > 0) rec.mask |= PM_CHORUS;
}

void Ui::saveCommit() {
    if (!saveTouched_ && (int32_t)(sv_.nowMs() - saveOpenedAt_) < 400) return;   // the same press that opened the editor, or a bounce, does not save
    int len = kPresetNameMax;
    while (len > 0 && saveName_[len - 1] == ' ') --len;
    if (len == 0 || saveName_[0] == ' ') { say("A NAME MUST START WITH A CHARACTER"); return; }
    if (saveOver_ && !saveCanReplace()) { say("THE PRESET TO REPLACE IS GONE"); saveOver_ = false; saveArmUntil_ = 0; dirty(); return; }
    const bool replace = saveReplaces();
    if (replace) {   // replacing asks twice: OK again within four seconds
        const bool armed = saveArmUntil_ != 0 && (int32_t)(sv_.nowMs() - saveArmUntil_) < 0;
        if (!armed) {
            saveArmUntil_ = sv_.nowMs() + 4000;
            if (saveArmUntil_ == 0) saveArmUntil_ = 1;
            Text t;
            t.add("REPLACE ").add(presetName(saveSrc_)).add("? PRESS OK AGAIN");
            say(t.c_str());
            dirty();
            return;
        }
    }
    PresetRecord rec;
    saveRecord(rec);
    memcpy(rec.name, saveName_, (size_t)len);
    int id = -1;
    sv_.busy("SAVING PRESET\xE2\x80\xA6");
    const PresetSave r = presetSave(rec, replace ? saveSrc_ : -1, id);
    saveArmUntil_ = 0;
    switch (r) {
        case PresetSave::Ok: {
            pj_.parts[part_].preset = (int16_t)id;
            loaded_[part_] = (int16_t)id;
            Text t;
            t.add("SAVED ").add(rec.name).add(replace ? " OVER ID " : " AS ID ").num(id);
            goBack();
            if (mode_ == Mode::Browse)   // BROWSE comes back on the preset just saved (a stray OK then loads what it just saved)
                for (int i = 0; i < browseCount(); ++i) if (browseItem(i) == id) browseIdx_ = i;
            say(t.c_str());
            dirty();
            return;
        }
        case PresetSave::NoCard: say("NO PRESET FOLDER ON THE CARD"); break;
        case PresetSave::Full: say("THE PRESET LIST IS FULL"); break;
        case PresetSave::WriteFailed: {
            const char* why = sv_.cardProblem();
            say(why ? why : "THE CARD COULD NOT BE WRITTEN");
            break;
        }
        case PresetSave::Exists: say("A FILE WITH THAT NAME IS ALREADY THERE"); break;
        case PresetSave::Missing: say("THE PRESET TO REPLACE IS GONE"); break;
        case PresetSave::BadPreset: say("THAT NAME OR SOUND CANNOT BE SAVED"); break;
    }
    dirty();
}

}  // namespace app
