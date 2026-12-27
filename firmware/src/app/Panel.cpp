#include "core/capacity/Phrases.h"
#include "app/Panel.h"

#include "app/Spelling.h"

#include "app/FactoryKits.h"
#include "app/FactoryPhrases.h"
#include "app/KitSwap.h"
#include "app/Looper.h"
#include "app/PhraseBank.h"
#include "app/Row.h"
#include "app/MidiMap.h"
#include "app/Slicer.h"
#include "app/Toasts.h"
#include "audio/Sounds.h"
#include "engines/ColourParams.h"
#include "engines/Registry.h"

// The panel's questions about the Project as the UI points at it now, and the sample-knob picks: the implementations that were Ui's private helpers before
// the boundary was drawn (GitHub issue #33). They read the Project, the Transport, the sample library and the collaborators Panel holds; nothing here needs
// the shell (the active mode or the mode controllers), which is why it can be a mode's whole world.
namespace app {

void Panel::flip(int i) {
    const AudioHold hold(engine_);   // (up to a lane of steps at once)
    if (lane().under == SRC_EUCLID) say(Toast::LaneOnSteps, ps.sel + 1);   // (what it dealt is steps now)
    flipStep(pj_, pattern(), ps.sel, i);
}

void Panel::say(const ToastMsg& m) {
    toasts_.say(m, clock_.nowMs());
    dirty();
}

int Panel::curLaneIndex() const { return ps.sel; }   // (the sound is the selected lane's, so its sampler pages are that lane's)

bool Panel::laneHasContent(int ln) const {
    if (lanePlaysOn(pj_, pattern(), ln)) return true;
    for (int i = 0; i < pattern().lanes[ln].len; ++i) if (stepOn(step(ln, i))) return true;   // (steps under a sound this build lacks are there to take, though silent)
    return false;
}

// Where a lane starts after a change of instrument (design 16.7a): a sound to play at once, at its role's loudness in the mix.
constexpr int kSamplerStartLoud = 18;   // COLOUR LOUD: the middle of the sample packs' (content/kits/card.json). An engine's start: app/Params.h engineStart
// From the packs' level of a role (tools/sample_pack.py LEVELS, where each file's own offset puts it) to the role's level in a song
// (content/engines/presets.json "targets"), 0.1 dB.
static int samplerStartTrim(uint8_t role) {
    switch ((Role)role) {
        case Role::Kick: return 45;
        case Role::Tom: return 35;
        case Role::Snare: return 25;
        case Role::Hat: case Role::Ride: return -175;
        case Role::Perc: return -85;
        case Role::Bass: return -70;
        case Role::Chord: case Role::Lead: return -110;
        case Role::Pad: return -215;
        default: return -135;
    }
}

// The card's first sample made for `role`, or its first sample.
static int startSample(const SampleLib& lib, uint8_t role) {
    for (int i = 0; role && i < lib.count; ++i)
        if (lib.items[i].role == role && !lib.items[i].bad) return i;
    return 0;
}

// (A sampler has no registry row: it takes its lane pages and GLOBAL page.)
void Panel::startOf(Sound& s, UnitId engine) const {
    const bool sampler = engine == core::unit::Sampler;
    s.engine = engine;
    s.preset = -1;
    if (sampler) {
        const int sample = startSample(samples(), s.role);
        defaultSampler(s.params);
        s.params[kSampleKey] = (int16_t)sample;
        const uint8_t own = sample < samples().count ? samples().items[sample].role : 0;
        if (isSoundRole(own)) s.role = own;
        else if (roleDesc(s.role).autoFollow != Follow::Free) s.role = 0;   // (a card with no sample for the lane's role)
        s.trim = (int16_t)samplerStartTrim(s.role);   // (the old one matched the old sound)
        s.colour[engines::colour::LOUD] = kSamplerStartLoud;
    } else engineStart(engine, s.role, s.params, s.trim, s.colour[engines::colour::LOUD]);
    s.voices = (uint8_t)clampi(s.voices, 1, lim::voicesMax(sampler));
}

void Panel::soundTurns(int ln, UnitId engine) {
    Str<40> lab;
    lab.add("LANE ").num(ln + 1).add(" MADE ").add(engineName(engine));
    undo_.name(lab.c_str(), true);   // (its locks go in every Ground)
    clearKitLocks(pj_, engine_, (LockLoss)1 << ln);
}

void Panel::switchEngine(int ln, UnitId engine) {
    Sound to = pj_.sounds[ln];
    startOf(to, engine);
    soundTurns(ln, engine);
    const AudioHold hold(engine_);
    soundComes(ln, to);
}

void Panel::soundComes(int ln, const Sound& to) {
    laneSoundGoes(tp_, ln);
    rootFollows(ln, to, false);
    pj_.sounds[ln] = to;
    undo_.beside.loaded[ln] = -1;
}

bool Panel::rootMoves(int ln, const Sound& to) const {
    const Sound& was = pj_.sounds[ln];
    if (isSoundRole(to.role) && to.role != was.role) return true;   // (its gate, if not its ROOT)
    for (const Ground& g : pj_.grounds) if (rootWith(g.lanes[ln], was, to, engines::paramsOf) != g.lanes[ln].root) return true;
    return false;
}

void Panel::rootFollows(int ln, const Sound& to, bool empty) {
    const Sound& was = pj_.sounds[ln];
    const bool part = isSoundRole(to.role) && to.role != was.role;
    for (Ground& g : pj_.grounds) {
        LaneHead& h = g.lanes[ln];
        if (empty && lanePlaysOn(pj_, g, ln)) continue;
        if (part && !saysOwnNotes((Follow)h.pitch)) h.gate = roleDesc(to.role).gate;
        h.root = (uint8_t)rootWith(h, was, to, engines::paramsOf);
    }
}

const PhraseBank& Panel::phrases() const {
    if (const PhraseBank* b = card_.phrases()) return *b;
    static PhraseBank factory;   // (a host without a card: built on first use, on the heap, never on the board)
    if (!factory.count()) {
        factory.init(new Phrase[cap::kPhraseBank], cap::kPhraseBank);
        addFactoryPhrases(factory);
    }
    return factory;
}

bool Panel::takePhrase(int ln, const Phrase& ph) {
    undo_.wide();   // (the project's phrase table)
    const AudioHold hold(engine_);
    uint16_t under[kTableSlots * cap::kCardMoves];
    if (keepPhrase(pj_, ph, under, tp_.cards.phrasesUnder(under, (int)(sizeof(under) / sizeof(under[0])))) < 0) return false;
    LaneHead& h = pattern().lanes[ln];
    h.phrase = ph.id;
    (heardFrom(h) == SRC_PHRASE ? h.len : h.lenAway) = (uint8_t)clampi(ph.len, 1, kLenMax);   // (a lane on its own steps keeps their length)
    h.rotate = (uint8_t)(ph.len ? h.rotate % ph.len : 0);
    return true;
}

void Panel::copyGroundOn() {
    const int from = tp_.pat, to = nextEmptyGround(pj_, from, false);
    if (to < 0) { say(Toast::NoEmptyGround); return; }
    Str<40> lab;
    lab.add("COPY TO GROUND ").num(to + 1);
    undo_.name(lab.c_str(), true);   // (another Ground than the one on show)
    const Ground& own = clean().grounds[from];   // (a card on the table or a held TEMP stays here)
    {
        const AudioHold hold(engine_);
        pj_.grounds[to] = own;
    }
    groundCame(to);
    selectPattern(to);
    say(Toast::CopiedOn, to + 1);
}

void Panel::emptyLane(int ln) { emptyLane(pattern(), ln); }
void Panel::emptyLane(Ground& g, int ln) {
    LaneHead& h = g.lanes[ln];
    lanePlays(h, SRC_STEPS);
    h.over = 0;
    tp_.reseat = (uint16_t)(tp_.reseat | 1u << ln);
    h.euK = 0;
    for (int i = 0; i < kMaxSteps; ++i) {
        StepCore& s = stepAt(g, ln, i);
        memset(&s, 0, sizeof(s));
        s.vel = 100;
        s.gate = h.gate;
        s.prob = 100;
        s.energy = packEnergy(0, cap::kRanks - 1, 1);   // plays at every Energy, one hit (as makeGround's)
    }
    clearLaneLocks(g, ln);
}

// A sampler's values are its lane pages (lanePageIndex), and its GLOBAL page where CATHODE keeps it; a synth's are CATHODE's nine pages (Sounds.h)
int16_t& Panel::pageValue(int page, int param) {
    audio::sounds::Pages* pg = audio::sounds::pagesOf(sound());
    return isSamplerPart(curSound()) && page != PG_GLOB ? pg[lanePageIndex(page)][param] : pg[page][param];
}

int Panel::pageValue(int page, int param) const {
    const audio::sounds::Pages* pg = audio::sounds::pagesOf(sound());
    return isSamplerPart(curSound()) && page != PG_GLOB ? pg[lanePageIndex(page)][param] : pg[page][param];
}

int Panel::lockKeyFor(int page, int param) const {
    if (page == PG_FXSEND) return param == 0 ? kLockColour + engines::colour::DELAY : param == 1 ? kLockColour + engines::colour::REVERB : -1;
    const int rk = page * kParamsPerPage + param;
    if (app::rtFxLock((uint8_t)rk)) return kLockFx + (rk - app::kRtFxLock);   // an effect parameter (app::kFxLocks)
    if (page >= PG_COUNT) return -1;
    if (isSamplerPart(curSound())) {
        const int li = lanePageIndex(page);
        return li < 0 ? -1 : li * kParamsPerPage + param;
    }
    return page < kSynthPages ? page * kParamsPerPage + param : -1;
}

static bool sendKey(int key) { return key == kLockColour + engines::colour::DELAY || key == kLockColour + engines::colour::REVERB; }
int16_t Panel::toLock(int key, int v) { return sendKey(key) ? sendToColour(v) : (int16_t)v; }
int Panel::fromLock(int key, int16_t v) { return sendKey(key) ? sendFromColour(v) : v; }

int Panel::lockPos() const { return ps.lockedHere(tp_.pat) ? stepPos(ps.lockLane, ps.lockIdx) : -1; }

bool Panel::lockHas(int key) const {
    const int pos = lockPos();
    if (pos < 0 || key < 0) return false;
    int first = 0;
    const int n = findLocks(pattern(), pos, &first);
    for (int i = 0; i < n; ++i) if (pattern().locks[first + i].key == key) return true;
    return false;
}

StepEx Panel::stepEx(int ln, int i) const {
    const int pos = stepPos(ln, i);
    StepEx e;
    e.chord = (uint8_t)lockValue(pattern(), pos, lockKeyOfStep(LS_CHORD), 0);
    e.inv = (uint8_t)lockValue(pattern(), pos, lockKeyOfStep(LS_INV), 0);
    e.spread = (uint8_t)lockValue(pattern(), pos, lockKeyOfStep(LS_SPREAD), 0);
    e.strum = (uint8_t)lockValue(pattern(), pos, lockKeyOfStep(LS_STRUM), 0);
    return e;
}

bool Panel::putStepEx(int ln, int i, const StepEx& e) {
    Ground& g = pattern();
    const int pos = stepPos(ln, i);
    const uint8_t v[kLockSteps] = {e.chord, e.inv, e.spread, e.strum};
    bool ok = true;
    for (int k = 0; k < kLockSteps; ++k) {
        const uint8_t key = lockKeyOfStep((LockStep)k);
        if (!v[k]) removeLock(g, pos, key);   // (0 is no extra: not held in the pool)
        else if (lockValue(g, pos, key, -1) != v[k] && !setLock(g, pos, key, v[k])) ok = false;
    }
    return ok;
}

int Panel::shownValue(int page, int param) const {
    const int key = lockKeyFor(page, param);
    if (lockHas(key)) return fromLock(key, lockValue(pattern(), lockPos(), (uint8_t)key, 0));
    return pageValue(page, param);
}

int Panel::paramMax(int page, int param) const {
    const ParamDef& p = pageDef(page).p[param];
    if (p.unit == Unit::Sample) return lib_.count > 0 ? lib_.count - 1 : 0;
    return isSamplerPart(curSound()) ? samplerMax(page, param, p.max) : p.max;
}

void Panel::sampleKnobTurned(int lane, int page, int param) {
    if (page == PG_SMP || page == PG_LOOP) loopKnobAt_ = clock_.nowMs();
    if (page == PG_SLC && (param == SLC_SENS || param == SLC_GRID)) { sliceCutFor_ = laneSample(lane); sliceCutAt_ = clock_.nowMs(); }
}
int Panel::paramMin(int page, int param) const { return pageDef(page).p[param].min; }

// ---------------------------------------------------------------------------------------------------------------------------------
// the sample knobs: a folder, then a sample in it

Panel::Pick Panel::pickAt(int lane, int step) const {
    Pick p;
    p.lane = lane;
    p.step = step;
    p.laneSample = laneSampleNow(lane);
    if (step < 0) p.own = p.laneSample;
    else {
        const int own = lockValue(pattern(), stepPos(lane, step), kSampleKey, -1);
        p.own = own < lib_.count ? own : -1;
        p.place = (tp_.pat * kLanes + lane) * kMaxSteps + step;
    }
    return p;
}

Panel::Pick Panel::pickFor(int knob) const {
    if (knob == PickStep) return pickAt(ps.sel, ps.cursor);
    if (knob == PickLane) return pickAt(ps.sel, -1);
    if (lockOpen()) return pickAt(ps.lockLane, ps.lockIdx);   // the SAMPLE page, with a step's lock open
    return pickAt(curLaneIndex(), -1);
}

int Panel::laneSampleNow(int lane) const { return clampi(laneSample(lane), 0, lib_.count - 1); }

// The sample knob: the browser decides what the turn comes to, the project takes the pick.
void Panel::pickTurn(const Pick& p, int dir) {
    const SampleBrowser::Turn t = browser_.turn(p, dir);
    if (t.kind == SampleBrowser::Turn::Put) pickPut(p, t.sample);
    else if (t.kind == SampleBrowser::Turn::Say) say(t.msg);
}

void Panel::pickFolderTurn(const Pick& p, int dir) {
    if (const ToastMsg msg = browser_.folderTurn(p, dir)) say(msg);
}

bool Panel::setLaneSample(int li, int sample) {
    Str<40> lab;
    lab.add("SAMPLE ON LANE ").num(li + 1);
    undo_.name(lab.c_str());
    const auto oneShot = [this](int i) { return i >= 0 && i < lib_.count && lib_.items[i].role != 0; };   // (a break or a loop has no role: SampleLib::applyTags)
    {
        const AudioHold hold(engine_);
        if (!isSamplerPart(li)) return false;   // (a landing put another engine here: these are not its values)
        audio::sounds::Pages* pg = audio::sounds::pagesOf(pj_.sounds[li]);
        int16_t &v = pg[lanePageIndex(PG_SMP)][0], &mode = pg[lanePageIndex(PG_SLC)][SLC_MODE];
        if (mode == SLICE_SYNC && oneShot(sample) && !oneShot(v)) mode = SLICE_OFF;   // a hit or a note where a loop ran: the lane's steps play it
        v = (int16_t)sample;
    }
    browser_.lanePicked(li, sample);
    loopKnobAt_ = clock_.nowMs();
    return true;
}

void Panel::giveRole(int li, uint8_t role) {
    Sound& so = pj_.sounds[li];
    if (so.role == role) return;
    undo_.wide();   // (ROOT, in every Ground)
    const AudioHold hold(engine_);   // (the sequencer reads the role and the lane's head together)
    if (isSamplerPart(li)) {
        Sound to = so;
        to.role = role & 0x7f;
        rootFollows(li, to, false);
    }
    so.role = role & 0x7f;
}

void Panel::sampleGivesRole(int li, int was) {
    const auto roleOf = [this](int i) { return i >= 0 && i < lib_.count ? lib_.items[i].role : (uint8_t)0; };
    const AudioHold hold(engine_);
    if (!isSamplerPart(li)) return;   // (as in setLaneSample)
    const uint8_t has = pj_.sounds[li].role, own = roleOf(laneSample(li));
    if (isSoundRole(own)) giveRole(li, own);
    else if (roleDesc(has).autoFollow != Follow::Free && (was < 0 || roleOf(was))) giveRole(li, 0);   // (after another with none, the role is one a hand gave)
}

void Panel::sampleRests() {
    if (roleLane_ < 0 || (int32_t)(clock_.nowMs() - roleAt_) < (int32_t)SampleBrowser::kPreviewDelayMs) return;
    const int li = roleLane_;
    roleLane_ = -1;
    if (!isSamplerPart(li) || laneSample(li) == roleWas_) return;   // (UNDO, or TEMP let go, brought the one before back)
    undo_.follows();   // (the turn takes it back with it)
    sampleGivesRole(li, roleWas_);
}

// `sample` < 0: a step with no lock of its own
void Panel::pickPut(const Pick& p, int sample) {
    ToastMsg note;
    if (p.step < 0) {
        const int was = laneSample(p.lane);
        setLaneSample(p.lane, sample);
        if (roleLane_ != p.lane) {
            if (roleLane_ >= 0) { roleAt_ = clock_.nowMs() - SampleBrowser::kPreviewDelayMs; sampleRests(); }   // (another lane's was still to come)
            roleLane_ = (int8_t)p.lane;
            roleWas_ = (int16_t)was;
        }
        roleAt_ = clock_.nowMs();
        note = browser_.note(p, sample);
    } else {
        Ground& g = pattern();
        const int pos = stepPos(p.lane, p.step);
        if (sample < 0) removeLock(g, pos, kSampleKey);
        else if (!setLock(g, pos, kSampleKey, (int16_t)sample)) { say(lockRefusal(g, pos)); return; }
        Str<40> lab;
        lab.add("SAMPLE ON STEP ").num(p.step + 1);
        undo_.name(lab.c_str());
        ps.markLockEdited();
        note = browser_.stepPicked(p, sample);
    }
    say(note);
    if (sample < 0) return;
    if (const ToastMsg why = browser_.auditionSoon(sample)) say(why);
}

const SliceMap* Panel::shownSlices() const {
    if (!isSamplerPart(curSound())) return nullptr;
    return findSlices(pj_, laneSample(curLaneIndex()));
}

bool Panel::shownLoop(uint32_t& start, uint32_t& end, double& fade, double& lap, int xfade, int sample, double* in) const {
    if (!isSamplerPart(curSound())) return false;
    const audio::sounds::Pages* pg = audio::sounds::pagesOf(pj_.sounds[curLaneIndex()]);
    const int smp = laneSample(curLaneIndex());
    if (smp < 0 || smp >= lib_.count || smp != sample || !lib_.items[smp].length) return false;
    const SampleItem& it = lib_.items[smp];
    const int16_t* sm = pg[lanePageIndex(PG_SMP)];
    int16_t lp[kParamsPerPage];
    memcpy(lp, pg[lanePageIndex(PG_LOOP)], sizeof(lp));
    lp[LP_XFADE] = (int16_t)xfade;
    const bool rev = sm[6] == 1;
    LoopRegion r;
    loopRegion(sm, lp, it.length, it.rate, r);
    if (lp[LP_AUTO] != AUTO_OFF) {
        const LoopFit* f = findLoopFit(pj_, smp, sm[1], sm[2], lp[LP_AUTO], lp[LP_SEARCH], loopFadeKey(pg[lanePageIndex(PG_LOOP)]), loopInKey(sm, lp));
        if (f && f->frames == it.length) {   // (as audio/Sampler.cpp applyLoopFit)
            r.start = lp[LP_IN] && !rev ? fmin(r.start, f->start) : f->start;
            r.end = lp[LP_IN] && rev ? fmax(r.end, f->end) : f->end;
            r.in = 1.0 - ((double)f->end - f->start) / (r.end - r.start);
            r.fade = loopFadeFrames(lp, (double)f->end - f->start, it.rate);
        }
    }
    start = (uint32_t)r.start;
    end = (uint32_t)r.end;
    fade = r.fade;
    if (in) *in = r.in;
    const double once = r.in * (r.end - r.start), from = r.start + once, to = r.end - once;
    lap = rev ? ((double)it.length - 1.0 - r.fade < to ? (double)it.length - 1.0 - r.fade : to) - r.start : r.end - (from > r.fade ? from : r.fade);
    return true;
}

bool Panel::soundValueTo(int16_t& at, int16_t v, UnitId madeFor) {
    const AudioHold hold(engine_);
    if (sound().engine != madeFor) return false;
    at = v;
    return true;
}

void Panel::lockTo(int key, int16_t v, UnitId madeFor) {
    const int pos = lockPos();
    bool ok, same;
    {
        const AudioHold hold(engine_);   // (the pool shifts under the sequencer)
        same = sound().engine == madeFor;
        ok = same && setLock(pattern(), pos, (uint8_t)key, v);
    }
    if (!same) return;
    if (!ok) say(lockRefusal(pattern(), pos));
    ps.markLockEdited();
}

Toast Panel::lockRefusal(const Ground& g, int pos) { return findLocks(g, pos, nullptr) >= kLocksPerStep ? Toast::StepLocksFull : Toast::PatternLocksFull; }
Toast Panel::cardFailure() { return cardOr(Toast::CardWriteFailed); }

}  // namespace app
