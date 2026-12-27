#include "core/capacity/Hand.h"
#include "app/Ui.h"
#include "core/Crc32.h"
#include "app/KeyMap.h"
#include "app/PhraseBank.h"
#include "app/ProjectFile.h"

#include "app/Harmony.h"
#include "app/StepNote.h"
#include "app/Roles.h"


#include "app/Cards.h"
#include "app/ChordSound.h"
#include "app/Fmt.h"
#include "app/FxParams.h"
#include "fx/Duck.h"
#include "app/KitSwap.h"
#include "app/KnobWords.h"
#include "app/LoopHeld.h"
#include <atomic>
#include "app/Looper.h"
#include "app/Performers.h"
#include "app/ProjectParts.h"
#include "app/Print.h"
#include "app/MidiMap.h"
#include "app/Slicer.h"
#include "app/Thin.h"
#include "app/Toasts.h"
#include "engines/Exciter.h"
#include "engines/Registry.h"
#include "audio/Sounds.h"

namespace app {


constexpr uint32_t kPictureMs = 140;  // a list knob's picture changes no faster than this
constexpr uint32_t kSpringMs = 500;    // ... and a scene swings from it this long (gfx/scenes/Shapes.h Turn)
constexpr uint32_t kTurnLitMs = 600;   // a knob's capsule stays lit this long after its last detent
constexpr uint32_t kMapPartMs = 34;    // between two parts of the panel map: a frame
constexpr uint32_t kPeekMs = 3000;     // SHIFT tapped and nothing else: its picture stays this long, or until the next touch
constexpr uint32_t kShiftMapMs = 350;  // SHIFT held this long alone draws the panel map (a quick SHIFT + gesture never flashes it)
constexpr uint32_t kDeleteAskMs = 4000, kAskMs = 6000, kBounceMs = 150, kForgetBounceMs = 400, kBusyHoldMs = 10000;

// ---------------------------------------------------------------------------------------------------------------------------------
// small helpers

const Ladder& Ui::ladder() const {
    uint32_t h = cost::kSignatureSeed;
    for (int i = 0; i < kSounds; ++i) h = cost::signature(partDesc(pj_, i), h);
    h = cost::signature(pj_.idle, cost::signature(fxDesc(pj_).fx, h));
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
    if (!saveMarked_) startedOn({(int16_t)undo_.beside.slot, false});   // (the project the device started with)
    browseMode_.fix();
    ensurePage();
    if (ps.knobKey) turnOver();   // (held onto another page, or another lane)
    fixPage();
    slotPages_.settle();
    stepMode_.fix();
    if (ps.held.on && ps.held.idx >= lane().len) ps.held.off();
    if (ps.lockOn && (ps.lockPat != tp_.pat || ps.lockIdx >= pattern().lanes[ps.lockLane].len)) ps.closeLock();
    if (ps.mode == Mode::ProjectM && projectMode_.sub() == 0) cardSlots_.ensureRead();   // the slot list draws from the card as last read
}

// ---------------------------------------------------------------------------------------------------------------------------------
// bindings: what the eight knobs do in this mode

void Ui::bindings(Bind b[8]) const {
    for (int i = 0; i < 8; ++i) b[i] = Bind();
    controller().bindings(b);
    knobPlaces(b);
    if (!ps.knobKey) return;
    for (int i = 0; i < cap::kPageKnobs; ++i) {   // the knob key's big step: on a sample knob that is a folder
        const int knob = sampleKnob(b[i]);
        if (knob >= 0) { b[i].id = B::Folder; b[i].arg = (int8_t)knob; }
    }
}

int Ui::sampleKnob(const Bind& b) const {
    switch (b.id) {
        case B::Folder: return b.arg;
        case B::Root: return isSamplerPart(ps.sel) ? PickLane : -1;
        case B::StepSample: return PickStep;
        case B::Param: return ps.page == PG_SMP && b.arg == 0 ? PickPage : -1;
        default: return -1;
    }
}

// The four rows that turn a step's extras: what they turned goes back into the Ground's locks
static bool stepExRow(BD bd) { return bd == BD::Chord || bd == BD::Inversion || bd == BD::Voicing || bd == BD::Strum; }

void Ui::describe(const Bind& bd, int i, Cell& c) const {
    c = Cell();
    if (bd.id == B::Table) { bindDescribe(bindDesc(bd.bd), bindCtx(bd), c); if (ps.lockOn && ps.mode == Mode::Mixer) { c.dis = true; c.why = Toast::SetupNotLockable; } finishCell(i, c); return; }
    if (controller().describe(bd, i, c)) { finishCell(i, c); return; }
    const LaneHead& ln = lane();
    const bool smp = isSamplerPart(ps.sel);
    const int arg = bd.arg;
    switch (bd.id) {
        case B::None: c.dis = true; c.why = Toast::NothingOnKnob; break;
        case B::Root:
            if (smp) browser_.cell(pickFor(PickLane), c);
            else if (noteLane()) { c.label.add("OCTAVE"); noteName(c.value, laneTonic(ln.root, pj_.key), pj_); }   // (the key says which note)
            else { c.label.add(arg ? "LANE SMP" : "ROOT"); noteName(c.value, ln.root, pj_); }
            break;
        case B::Folder: {
            c.label.add("FOLDER");
            if (!lib_.count) { c.value.add("?"); c.dis = true; c.why = Toast::NoSamplesOnCard; break; }
            const int cat = browser_.folder(pickFor(arg));
            int at = 0;
            const int n = lib_.catsInUse(cat, at);
            c.value.add(lib_.cats[cat]);
            c.tag.num(at + 1).ch('/').num(n);
            c.bar = n > 1 ? (float)at / (float)(n - 1) : 0.0f;
            break;
        }
        case B::Length:
            c.label.add("LENGTH");
            c.value.num(ln.len);
            c.bar = ln.len / (float)kLenMax;
            c.dis = ln.under == SRC_FOLLOW;   // (it plays none of its own steps, so nothing loops)
            if (c.dis) c.why = Toast::OwnStepsOnly;
            break;
        case B::Hits:
            c.label.add("HITS");
            c.value.num(laneHits(pattern(), ps.sel));
            c.bar = ln.len ? (float)laneHits(pattern(), ps.sel) / ln.len : 0;
            c.dis = !ownsSteps(ln);   // (a turn would take the lane off its phrase or leader)
            if (c.dis) c.why = Toast::SourceMakesHits;
            break;
        default: break;
    }
    finishCell(i, c);
}

// what every cell gets, whoever filled it
void Ui::finishCell(int i, Cell& c) const {
    if (stepKnobs() && !stepPlays(pattern(), ps.sel, ps.cursor, false)) c.idle = true;   // an empty step's knobs are dim: the first turn puts the last note on it
    if (const TheatreKnobs* const t = theatre()) c.col = t->gold(i) ? MixPages::kEverything : kPartHex[ps.sel];
    else if (onTable() && i < FxMode::kBand) c.col = MixPages::kEverything;   // (HOME's row)
    else if (ps.mode == Mode::Play) c.col = i < PlayMode::kBand ? MixPages::kEverything : kPartHex[ps.sel];   // (the band's, the lane's)
    c.cuts = c.bar >= 0.0f && coarse() && !c.dis && farther(i);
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

bool Ui::worldView(worlds::SlotView& out, int& slot, uint8_t& channel) const {
    const LaneHead& l = lane();
    slot = ps.mode == Mode::World ? worldMode_.slot() : l.world;   // (another page's: the lane's own)
    channel = heardFrom(l) == SRC_WORLD && l.world == slot ? l.channel : worlds::kNoChannel;
    bool ok;
    {
        const AudioHold hold(engine_);   // the slot is the audio interrupt's: 128 bytes, copied whole and nothing more
        ok = status_.worldView(slot, out);
    }
    if (ok) worlds::settle(out);
    return ok;
}

const WorldSetup& Ui::worldSetup(int slot) const { return pattern().worlds[slot < 0 ? 0 : slot < cap::kWorldSlots ? slot : cap::kWorldSlots - 1]; }

int Ui::worldLane(int slot, int channel) const {
    for (int i = 0; i < kLanes; ++i) {
        const LaneHead& l = pattern().lanes[i];
        if (heardFrom(l) == SRC_WORLD && l.world == slot && l.channel == channel && laneHeard(i)) return i;
    }
    return -1;
}

bool Ui::worldChoosing() const { return worldMode_.listing() || worldMode_.choosing(); }

// What the player's hands have set going, over what the project says: what waits for the bar, where TEMP's knobs go home to, and the Energy FILL plays at.
WaitingView Ui::waiting() const {
    WaitingView w;
    if (!tp_.playing) return w;
    for (int i = 0; i < kLanes; ++i) if (mutePending(tp_, i)) w.mutes |= (uint16_t)(1u << i);
    for (int i = 0; i < kLanes; ++i) if (seatWaits(pj_, tp_, i)) {
        (pattern().lanes[i].over ? w.into : w.outOf) |= (uint16_t)(1u << i);
        if (seatLate(tp_, i)) w.late |= (uint16_t)(1u << i);
    }
    for (int s = 0; s < kTableSlots; ++s) {
        if (!waits(cardWait_[s])) continue;
        if (cardWait_[s].lift) w.lifts |= (uint8_t)(1u << s);
        else w.card[s] = cardWait_[s].what;
    }
    for (int s = 0; s < cap::kWorldSlots; ++s) {   // (a slot that runs ahead of the next Ground is not waiting)
        const uint32_t runs = tp_.worldRuns[s], here = Transport::runsWorld(tp_.pat, pattern().worlds[s].type);
        if (runs != here && runs >> 16 == here >> 16) w.worlds |= (uint8_t)(1u << s);
    }
    if (waits(chordWait_)) w.chord = (int8_t)(chordWait_.what - 1);
    w.beat = tp_.shownStep % cap::kStepsPerBeat < cap::kStepsPerBeat / 2;
    const bool deals = tp_.rowNext == RowNext::Song;   // (the row itself was changed: a Round, or UNDO of one)
    w.song = deals || songs_.coming();
    if (songs_.coming()) w.name = tp_.song.other->name;
    if (deals && !songs_.coming()) w.round = (uint8_t)rowMode_.round();
    const int at = tp_.shownStep < 0 ? 0 : tp_.shownStep;
    if (tp_.shownStep >= 0) w.beats = (uint8_t)(cap::kStepsPerBar / cap::kStepsPerBeat - at % cap::kStepsPerBar / cap::kStepsPerBeat);
    const auto barsIn = [](int steps) { const int b = (steps + cap::kStepsPerBar - 1) / cap::kStepsPerBar; return (uint8_t)clampi(b > 1 ? b : 0, 0, 255); };   // (the last bar: its line)
    // Where each comes in, as the sequencer has it (Sequencer::rowTurns, patternEnd, songLand). A Ground comes at the end of the one playing; after a
    // turn of the song on the bar line that is the turn's first. A song comes on the bar line or, picked in the last slot, at the end of the one playing;
    // a Ground by hand that comes before that end sets the song aside, and then the bar line after it will do.
    w.ground = tp_.nextPat;
    int groundIn = pj_.grounds[tp_.pat].bars * cap::kStepsPerBar - at;
    if (tp_.rowNext != RowNext::None && !songs_.coming()) {
        const int to = tp_.rowNextAt, first = deals && to < pj_.rowLen ? pj_.row[to].ground : !deals && to < kGrounds ? to : tp_.pat;
        groundIn = cap::kStepsPerBar - at % cap::kStepsPerBar + pj_.grounds[first].bars * cap::kStepsPerBar;
    }
    if (w.ground >= 0) w.groundBars = barsIn(groundIn);
    if (const int left = songs_.stepsToGo(); left > 0) {
        const bool cut = w.ground >= 0 && groundIn < left;
        w.songBars = barsIn(cut ? groundIn + cap::kStepsPerBar : left);
        if (!cut) w.ground = -1;
    }
    if (songs_.coming() && !w.songBars) {   // another song on the bar line: what waits for that line, or a later one, goes with the song that leaves
        w.mutes = w.into = w.outOf = w.late = 0;
        for (uint16_t& c : w.card) c = 0;
        w.lifts = w.worlds = 0;
        w.chord = w.ground = -1;
    }
    return w;
}

void Ui::gestures(UiFrameState& f) const {
    f.wait = waiting();
    for (int s = 0; s < kTableSlots; ++s) {
        f.cards[s] = tp_.cards.idAt((CardSlot)s);
        f.cardLeft[s] = tp_.cards.lifeAt(pj_, (CardSlot)s);
    }
    for (int s = 0; s < cap::kSendSlots; ++s) f.thrown[s] = (uint16_t)thrown(s);
    Bind b[8];   // count-ok: the eight knobs
    bindings(b);
    const uint8_t rest = pattern().rest, energy = tp_.playing ? tp_.energy : tp_.fill ? (uint8_t)EN_PEAK : rest;   // (stopped, FILL held shows its steps)
    float under[8];   // count-ok: the same
    cardHomes(b, under);
    f.energy = energy;   // HOME's embers, the same level as the knob
    f.group = heldTogether();
    int more = -1;
    for (int l = 0; l < kLanes; ++l) more += f.group >> l & 1;
    for (int i = 0; f.group && i < cap::kPageKnobs; ++i) if (laneKnob(i)) f.cells[i].label.add(" +").num(more);   // LEVEL 1 +2: lane 1 and two others
    const bool held = fillHold_ != FH_NONE || energy != rest;   // from the press: it climbs (or drains) from rest to the bar line
    for (int i = 0; i < 8; ++i) {   // count-ok: the eight knobs
        f.home[i] = homeBar(b[i]);
        if (tp_.playing) f.live[i] = controller().live(b[i]);
        if (f.home[i] < 0.0f && f.cells[i].bar >= 0.0f) f.home[i] = under[i];
        if (b[i].id != B::Table || b[i].bd != BD::Energy || i == f.active || !held) continue;   // (the ENERGY knob itself moves the rest level: turned, it shows that)
        f.cells[i].value.clear();
        f.cells[i].value.add(energyName(energy));
        f.cells[i].pend = true;
    }
    songHomes(b, f.home);
}

void Ui::easedColour(int16_t* v) const {
    ease_.to(v, engines::colour::kParams, 1u << 29 | (uint32_t)ps.sel, clock_.nowMs(), handOn(), [](int) { return false; });
}
void Ui::easedLamps(int16_t* v, int n) const { ease_.to(v, n, 5u << 29 | (uint32_t)ps.sel, clock_.nowMs(), false, [](int) { return false; }); }
bool Ui::handOn() const { constexpr uint32_t kMs = 100; return turnEnc_ >= 0 && clock_.nowMs() - turnAt_ < kMs; }
void Ui::heardNow(int16_t* v, int n) const {
    const Sound& so = pj_.sounds[ps.sel];
    int nd = 0;
    const core::ParamDef* defs = engines::paramsOf(so.engine, &nd);
    bool moved = false;
    for (int i = 0; tp_.playing && i < n && i < nd; ++i) v[i] = (int16_t)lroundf(soundMode_.heard(defs[i], i, (float)v[i], moved));
    ease_.to(v, n, 1u << 31 | (uint32_t)so.engine << 8 | (uint32_t)ps.sel, clock_.nowMs(), handOn(), [&](int i) { return i >= nd || isChoice(defs[i]); });
}
void Ui::easedPage(int16_t* v, int page) const {
    for (int i = 0; tp_.playing && i < kParamsPerPage; ++i) if (isSamplerCutoff(page, i) && isSamplerPart(ps.sel)) v[i] = (int16_t)soundMode_.samplerCutoffNow(v[i]);
    ease_.to(v, kParamsPerPage, 3u << 30 | (uint32_t)page << 8 | (uint32_t)ps.sel, clock_.nowMs(), handOn(), [&](int i) { return pageDef(page).p[i].list || pageDef(page).p[i].unit == Unit::Sample; });
}
// As much as the time says, a strip of the width in each picture (kSlidePictureMs), and never more than a sixth: who draws fewer pictures sees as many
// steps as fit. The first shows some of it.
float Ui::uncovered() const {
    constexpr uint32_t kPictures = 6;
    if (!uncoverWay_) return 1.0f;
    const uint32_t now = clock_.nowMs();
    if (now == uncoverSeen_ && uncovered_ > 0.0f) return uncovered_;
    uncoverSeen_ = now;
    uncovered_ = fminf(uncovered_ + 1.0f / (float)kPictures, (float)(now - uncoverAt_ + kSlidePictureMs) / (float)kUncoverMs);
    return uncovered_;
}
void Ui::easedWorld(worlds::SlotView& v) const {
    int16_t k[cap::kWorldKnobs];
    for (int i = 0; i < cap::kWorldKnobs; ++i) k[i] = v.knobs[i];
    const worlds::WorldDesc& d = *v.desc;
    ease_.to(k, cap::kWorldKnobs, 1u << 27 | (uint32_t)d.id << 8, clock_.nowMs(), handOn() && !worldMode_.choosing(), [&](int i) { return !(d.glides >> i & 1) && worlds::stopOf(d, v.knobs, i).word != nullptr; }, d.glides);
    for (int i = 0; i < cap::kWorldKnobs; ++i) v.knobs[i] = (uint8_t)k[i];
}
void Ui::easedFx(int16_t* v, int n, int view) const {
    ease_.to(v, n, 1u << 30 | (uint32_t)view << 8 | (uint32_t)ps.sel, clock_.nowMs(), handOn(), [&](int i) { return (i >= kFxParams && view != FX_PUNCH) || fxDef(view, i).list != nullptr; });
}

void Ui::easedSlot(int16_t* v) const {
    const fx::lane::EffectDesc* const d = slotPages_.onShow();
    if (!d) return;   // (a song or a kit has landed since the picture began)
    ease_.to(v, d->nParams, 1u << 28 | (uint32_t)d->id << 8 | (uint32_t)slotPages_.place() << 4 | (uint32_t)ps.sel, clock_.nowMs(), handOn() && !slotPages_.choosing(), [&](int i) { return d->params[i].list != nullptr; });
}

void Ui::chase(UiFrameState& f) const {
    constexpr float kFastest = 1.1f, kSlowest = 0.12f, kPull = 7.0f, kGather = 0.09f;   // bars a second, and the seconds it takes to get to its pace
    const float to = ps.mode == Mode::Sound ? f.cells[0].bar : -1.0f;
    const int32_t page = to < 0.0f ? -1 : (int32_t)ps.page << 8 | ps.sel;
    const uint32_t now = clock_.nowMs();
    Chase& c = chase_;
    if (page != c.page) c = {to < 0.0f ? 0.0f : to, 0.0f, now, page, false};
    const float d = to - c.at, far = fabsf(d);
    if (page >= 0 && far > 0.002f) {
        const uint32_t gone = c.on ? now - c.ms : 0;
        const float dt = (float)(gone < 100 ? gone : 100) * 0.001f, pull = far * kPull, pace = pull < kSlowest ? kSlowest : pull > kFastest ? kFastest : pull, want = d < 0.0f ? -pace : pace;
        c.speed += (want - c.speed) * (dt < kGather ? dt / kGather : 1.0f);
        const float step = c.speed * dt;
        c.at = fabsf(step) >= far && step * d > 0.0f ? to : c.at + step;
        c.on = c.at != to;
    } else { c.at = to < 0.0f ? 0.0f : to; c.on = false; c.speed = 0.0f; }
    c.ms = now;
    f.chase = c.at;
    f.chaseWay = !c.on ? 0 : d < 0.0f ? -1 : 1;
}

void Ui::frame(UiFrameState& f) const {
    if (!onSong()) roll_.close();
    f.tp.playing = tp_.playing;
    const SongDraft* d = draft();
    f.tp.songPlaying = songOn() && tp_.rowNext == RowNext::None;   // (the song on show is not the one playing until the bar)
    f.tp.pat = tp_.pat;
    f.tp.nextPat = tp_.nextPat;
    f.tp.bpm = (uint16_t)tempoHeard(pj_, tp_, pj_.grounds[tp_.pat].bpm);
    f.tp.waitsFor = waitsForClock() ? tp_.clockExt == 1 ? "MIDI" : "SYNC" : nullptr;
    f.tp.fill = tp_.fill;
    f.tp.songIdx = tp_.songIdx;
    f.tp.playRow = d ? (uint8_t)(d->n - 1) : tp_.playRow;
    f.tp.repLeft = d ? 1 : tp_.repLeft;
    f.tp.shownStep = tp_.shownStep;
    f.tp.shownPass = tp_.shownPass;
    f.tp.rideAway = tp_.rideAway;
    f.tp.groundSteps = (uint16_t)(pj_.grounds[tp_.pat].bars * cap::kStepsPerBar);
    f.tp.gstep = tp_.gstep;
    f.tp.chordBar = tp_.chordBar;
    f.tp.chordDegree = tp_.chordDegree;
    f.tp.chordFlags = tp_.chordFlags;
    if (tp_.playing && f.tp.bpm && f.tp.shownStep == lastShown_) {   // (a step that came since tick() is at its start)
        const uint32_t stepMs = 60000u / f.tp.bpm / cap::kStepsPerBeat, gone = clock_.nowMs() - shownAt_;
        if (gone < 2 * stepMs) f.tp.stepPart = (uint8_t)(gone < stepMs ? gone * 256 / stepMs : 255);   // (a clock from outside that stands still: on its step)
    }
    cells(f.cells);
    for (int i = 0; i < kSounds; ++i) f.voices[i] = activeVoices(i);
    const bool colour = ps.mode == Mode::Sound && page() == kFaceColour;
    if ((ps.mode == Mode::Mixer || colour) && tp_.playing) {   // fx/Duck.h's way down, its HOLD and its fall since its source last struck
        const uint32_t at = tp_.hitAtMs[clampi(pj_.fx.comp[kFxDuckSource], 0, kLanes - 1)];
        const auto real = [&](int i) { return (float)fxReal(fxDef(FX_COMP, i), pj_.fx.comp[i]); };
        const float gone = (float)(clock_.nowMs() - at), down = real(kFxDuckAttack) - fx::Duck::kAttackMs, held = down + real(kFxDuckHold) - fx::Duck::kHoldMs;   // (at their feet both are shorter than a picture)
        if (at) f.duck = real(kFxDuckDepth) * 0.01f * (gone < down ? gone / down : gone <= held ? 1.0f : expf((held - gone) / real(kFxDuckRelease)));
        if (constexpr uint32_t kDownMs = 120; colour && clock_.nowMs() - at < kDownMs) f.duck *= (float)(clock_.nowMs() - at) / (float)kDownMs;   // a whole surface goes under, and is not just there
    }
    if (ps.mode == Mode::Mixer)
        for (int i = 0; i < kSounds; ++i) f.level[i] = status_.laneLevel(i);
    if (ps.mode == Mode::Movers)
        for (int i = 0; i < cap::kMovers; ++i) f.mover[i] = moversMode_.shape(i);
    f.degradeLevel = degradeLevel();
    if (turnEnc_ >= 0) { f.turnMs = clock_.nowMs() - turnAt_; f.turnWay = turnWay_; }
    f.active = turnEnc_ >= 0 && clock_.nowMs() - turnAt_ < kTurnLitMs ? turnEnc_ : -1;
    gestures(f);
    f.shiftMap = mapParts_;
    const uint8_t* const order = knobOrder();   // (a scene goes by the page's own knobs)
    const auto own = [&](int at) { return at >= 0 && order ? order[at] : at; };
    f.late = own(pictureIsLate() ? late_ : -1);
    f.lateValue = lateValue_;
    f.swap = own(late_ < 0 && onLatePage() ? swap_ : -1);
    f.swapMs = clock_.nowMs() - pictureAt_;
    f.uncoverWay = uncoverWay_;
    f.uncovered = uncovered();
    f.uncoverId = uncoverId_;
    f.arrives = uncoverAt_ && clock_.nowMs() - uncoverAt_ < kUncoverMs + kArriveMs;
    f.hand = handDown_;
    f.nowMs = clock_.nowMs();
    f.hitAgeMs = f.nowMs - tp_.hitAtMs[ps.sel];
    f.hitSlice = tp_.hitSlice[ps.sel];
    f.sounding = sounding();
    f.moves = moves_.at(clock_.nowMs());
    f.moments = moments_.at(f.nowMs, tp_.playing && f.tp.shownStep >= 0 ? ((float)(f.tp.shownStep % cap::kStepsPerBeat) + (float)f.tp.stepPart / 256.0f) / (float)cap::kStepsPerBeat : 1.0f);
    if (tp_.playing && f.tp.shownStep >= 0 && (tp_.rowNext == RowNext::Song || songs_.posted()))
        f.moments.fuse = 1.0f - ((float)(f.tp.shownStep % cap::kStepsPerBar) + (float)f.tp.stepPart / 256.0f) / (float)cap::kStepsPerBar;
    chase(f);
    f.plays = tp_.playing || playsByHand();
    f.banks = status_.waveBanks();
    const bool song = onSong() && songOn();   // the song page: the sheet being played shows it too
    const bool house = stepMode_.house();   // a window for every step of every lane
    const bool wired = onWires();   // CABLES, LANES: a window lights as HOME's swatch does
    if (ps.mode != Mode::Play && !song && !house && !wired) return;
    const bool home = ps.mode == Mode::Play || song || house;   // STEPS and NOTES draw the selected lane, and the one it follows with every hit it has
    const HitRing* ring = status_.hitRing();
    if (ps.mode == Mode::Play || wired)
        for (int li = 0; li < kLanes; ++li) {
            const int step = glowStep(li);
            if (!step) continue;
            f.glow[li] = (uint8_t)((85 + lastVel(li) * 170 / 127) * step / kGlowSteps);   // a soft hit still shows
        }
    for (int li = 0; ring && !wired && li < kLanes; ++li) {
        const LaneHead& l = pattern().lanes[li];
        if (home ? !playsByItself(l) : li != ps.sel && li != lane().follow) continue;
        const AudioHold hold(engine_);   // the ring is the audio interrupt's; a lane at a time, so no hold is long
        trackOf(*ring, pj_, pattern(), li, !home, f.track[li]);
    }
}

int Ui::lastVel(int lane, core::Tick* tick) const {
    constexpr int kPress = 100;   // a lane key pressed before anything played: the ring has no hit to ask
    const HitRing* const ring = status_.hitRing();
    if (!ring) return kPress;
    const AudioHold hold(engine_);
    const int n = ring->count(lane);
    if (n && tick) *tick = ringTick(ring->at(lane, n - 1));
    return n ? ringVel(ring->at(lane, n - 1)) : kPress;
}

int Ui::glowStep(int lane) const {
    const uint32_t at = tp_.hitAtMs[lane], age = clock_.nowMs() - at;
    return at && age < (uint32_t)(kGlowSteps * kGlowMs) ? kGlowSteps - (int)age / kGlowMs : 0;
}

int Ui::handsOn() const {
    return keysAre() == KeysAre::Doors ? worldMode_.slot() : -1;
}

bool Ui::handLights(uint16_t& keys) const {
    worlds::SlotView w;
    int slot;
    uint8_t channel;
    if (dotsHeld() || handsOn() < 0 || !worldView(w, slot, channel) || !w.desc || !w.desc->lights) return false;   // (nine dots held: they pick a lane. And another World may play on until its bar is over)
    keys = w.desc->lights(w.state, {w.ran(), w.knobs, 0, 0, nullptr, 0, &w.hand});
    return true;
}

void Ui::handKeys() {
    const int8_t s = (int8_t)handsOn();
    if (s == handSlot_) return;
    for (int up = 1; up >= 0; --up) {   // (let go of the old one's, then held on the new one's)
        for (int i = 0; handSlot_ >= 0 && i < worlds::Hand::kKeys; ++i) if (pageKeys_ >> i & 1) handPush(i, up);
        handSlot_ = s;
    }
}

uint8_t Ui::worldLoud(int slot) const {
    constexpr uint32_t kLoudMs = 250;
    uint32_t since = kLoudMs;
    for (int li = 0; li < kLanes; ++li)
        if (const uint32_t at = tp_.hitAtMs[li]; at && rideOf(pattern().lanes[li]) == slot + 1 && clock_.nowMs() - at < since) since = clock_.nowMs() - at;
    return (uint8_t)((kLoudMs - since) * 255 / kLoudMs);
}

uint32_t Ui::glowSteps() const {
    uint32_t all = 0;
    for (int li = 0; li < kLanes; ++li) all |= (uint32_t)glowStep(li) << (2 * li);
    return all;
}

const Ui::HomeBar* Ui::homeOf(const Bind& b) const {
    for (int i = 0; i < homeCount_; ++i) {
        const HomeBar& h = homes_[i];
        if (h.knob.id == b.id && h.knob.arg == b.arg && h.knob.bd == b.bd && h.mode == ps.mode && h.face == face() && h.sel == ps.sel) return &h;
    }
    return nullptr;
}

uint16_t Ui::heldTogether() const {
    const bool fx = ps.mode == Mode::Fx;
    if ((!fx && ps.mode != Mode::Mixer) || ps.lockOn || !lanesHeld_) return 0;
    uint16_t all = (uint16_t)(lanesHeld_ | 1u << ps.sel);
    if (fx) all &= slotPages_.holders();
    return all & (all - 1) ? all : 0;
}
bool Ui::laneKnob(int i) const {
    if (ps.mode == Mode::Fx) return !slotPages_.choosing() || i >= SlotPages::kChoosers;   // (the lower row stays while choosing)
    return mixerMode_.laneKnob(i);
}
bool Ui::layers() { return mixerMode_.theatre() && mixerMode_.theatre()->settle(clock_.nowMs(), ps.knobKey || wholeMix()); }

float Ui::homeBar(const Bind& b) const {
    const HomeBar* h = tempAway(tp_.temp) ? homeOf(b) : nullptr;
    return h ? h->bar : -1.0f;
}

bool Ui::shiftMap() const { return (peek_ == Key::Shift || (ps.shift && !shiftUsed_ && clock_.nowMs() - shiftAt_ >= kShiftMapMs)); }

// A tap on SHIFT alone: someone asks what the key does. What it shows while held stays up a moment, and the next touch acts as it always does.
void Ui::endPeek() {
    if (peek_ != Key::Count) dirty();
    peek_ = Key::Count;
}

// Whether SHIFT, let go now, was such a tap.
bool Ui::peeks(Key k, uint32_t downAt, bool used) {
    if (used || clock_.nowMs() - downAt >= kShiftMapMs) return false;
    peek_ = k;
    peekAt_ = clock_.nowMs();
    return true;
}

float Ui::knobPlace(int enc, float* stop) {
    if (stop) *stop = 0.0f;
    if (enc < 0 || enc >= 8) return -1.0f;
    Bind b[8];
    bindings(b);
    return placeOf(b[enc], stop);
}

void Ui::apply(const Bind& bd, int d) {
    LaneHead& ln = lane();
    const int sg = signOf(d);
    const int arg = bd.arg;
    if (bd.id == B::Table) {
        const BindDesc& e = bindDesc(bd.bd);
        const BindCtx x = bindCtx(bd);
        const int8_t note = ex_.note;
        if (sg > 0 && (bd.bd == BD::SendsTo || bd.bd == BD::AsNote)) {   // from where it stands, not from the far end: the channel shown, the drum it is
            uint8_t& to = bd.bd == BD::SendsTo ? pj_.sounds[x.midiLane].out.ch : pj_.sounds[x.midiLane].out.note;
            if (!to) to = (uint8_t)(bd.bd == BD::SendsTo ? channelOut(pj_, x.midiLane) : drumOf(pj_.sounds[x.midiLane]) - 1);   // (the click itself goes the last one)
        }
        bindApply(e, x, d);
        if (ex_.note != note) setStepNotch(pj_, x.g, ps.sel, ps.cursor, ex_.note);   // NOTE, PITCH: the position they turned (app/Spelling.h), spelt into the step
        if (stepExRow(bd.bd)) {
            bool fits;
            {
                const AudioHold hold(engine());   // these are locks, and the pool shifts: a song that lands in it has another pool
                fits = putStepEx(ps.sel, ps.cursor, ex_);
            }
            if (!fits) say(lockRefusal(pattern(), stepPos(ps.sel, ps.cursor)));
        }
        if (e.flags & BF_RELISTEN) recSess_.listen(true);
        if (e.flags & BF_RATIO) mixPages().whyNot(bd);   // (a lane's EQ corner between two equal levels)
        if (bd.bd == BD::LanePump && x.arg == pj_.fx.comp[kFxDuckSource]) say(Toast::LaneIsPump, x.arg + 1);   // (HOME's PUMP n, dim: the lane that pumps never pumps itself)
        return;
    }
    const Wires wires = tp_.wires;
    const bool done = controller().apply(bd, d);
    if (!(tp_.wires == wires)) wireTurns(wires);   // (CABLES)
    if (done) return;
    switch (bd.id) {
        case B::Root:
            if (isSamplerPart(ps.sel)) pickTurn(pickFor(PickLane), sg);
            else if (noteLane()) {   // the key picks the note and ROOT its octave (app/Theory.h laneTonic), so a click is an octave: eleven of twelve would change nothing
                const int to = ln.root + sg * kOctave;
                if (to >= lim::kRoot.lo && to <= lim::kRoot.hi) ln.root = (uint8_t)to;
            } else ln.root = (uint8_t)clampi(ln.root + d, lim::kRoot.lo, lim::kRoot.hi);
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
        case B::Hits: {
            const AudioHold hold(engine_);   // (written steps and the rhythm that takes their place change together)
            const bool written = ln.under == SRC_STEPS;
            spreadHits(pattern(), ps.sel, laneHits(pattern(), ps.sel) + sg);
            if (const int n = written ? hitsSometimes(pattern(), ps.sel) : 0) say(Toast::HitsSometimes, n);
        }
            break;
        default: break;
    }
}

void Ui::kitHome() {
    if (!tp_.songKit.on) return;
    {
        const AudioHold hold(engine_);
        hand_.knobs().kitLanded();
        songKitHome(pj_, tp_);
    }
    undo_.ready();
}

void Ui::handTurn(int enc, int clicks) {
    songs_.whole();   // (turnStrays asks what stands here now)
    layers();   // one feel on every page (app/KeyFeel.h)
    const bool known = clicks && enc >= 0 && enc < 8;
    if (known && turnStrays(enc)) return;
    if (clicks && !coarse() && !(modDown_ && ps.knobKey && !layered())) clicks = quick_.values(enc, clicks, clock_.nowMs(), quickStep(enc), feel::kSlow, feel::kFast);
    turn(enc, clicks);
    if (known) turns_[enc].on = knobHere(enc);   // (after it: a knob may change what stands in its own place)
}

// MOD or I is down and a knob that can't be reached was turned: the player used the hold and was told why, so letting go opens nothing
void Ui::heldForKnob(const char* name) {
    if (modDown_ && aimed_.at == ~0u) aimed_.at = ~1u;   // (no knob)
    if (infoDown_) { infoUsed_ = infoKnob_ = true; learnKnob_ = KnobRef{}; learnName_.clear(); learnName_.add(name); refused_ = {true, 0, 0, clock_.nowMs()}; }
}

void Ui::turn(int enc, int detents) {
    if (enc < 0 || enc >= 8 || detents == 0 || exportSess_.running()) return;
    if (showTook(kShowKnobs + enc, true)) return;
#if DBOY_BOARD_SESSION
    gLastControl = 100 + enc;
#endif
    okNow();
    songs_.whole();
    ownSounds();
    touched();
    guestGoes(true);
    shiftUse();
    endPeek();
    turnEnc_ = (int8_t)enc;   // its capsule lights while it turns (design 5)
    turnWay_ = {detents < 0 ? -1 : 1, gfx::tiltOf(clock_.nowMs() - turnAt_, turnWay_)};
    turnAt_ = clock_.nowMs();
    if (enc && ps.mode == Mode::Sound) browseMode_.rest();   // (another knob than TYPE: the engine it is at comes first, and this one is that engine's)
    settle();
    layers();
    if (TheatreKnobs* const t = theatre()) t->turned(enc, clock_.nowMs());
    deleteAsked_ = -1;
    letAskGo();
    toasts_.pressed();
    stepMode_.before(enc);   // (PATTERN's choice is open from the first click, and lands before another knob's bindings are read)
    Bind b[8];
    bindings(b);
    tp_.patchWaits = onCables() || (onLanes() && (b[enc].bd == BD::Patch || b[enc].bd == BD::SendsTo));   // (until the knob rests, cablesTick; another knob, and it goes)
    Cell c;
    describe(b[enc], enc, c);
    const uint32_t visit = controller().visit(b[enc]);
    if (holds_.front >= 0 && !c.dis && !c.idle && !visit) holds_.seen = true;   // (one that waits for another moves nothing there)
    if (c.dis) {
        // the disabling controller's describe() put the reason on the cell; whoever set c.dis owns the message
        if (c.why != Toast::None) say(c.why, (c.why == Toast::LaneFollows ? lane().follow : ps.sel) + 1);
        heldForKnob(c.label.c_str());
        return;
    }
    if (c.ro) {
        heldForKnob(c.label.c_str());
        if (c.value == "IN PROJECT") say(Toast::ReadOnlyMidi);   // the part's old MIDI CH
        else say(Toast::ReadOnly, c.label.c_str());
        return;
    }
    if (ps.mode == Mode::Save) saveMode_.touch();
    if (holds_.verb == Key::Clear) { knobHome(enc, b[enc], c.label.c_str()); return; }   // the small ring held: that knob back to its start
    if (holds_.verb == Key::Copy || holds_.verb == Key::Paste || (holds_.verb == Key::Add && clock_.nowMs() - holds_.verbAt >= feel::kTapMs)) {   // (the dot tapped in the middle of a turn: the turn goes on)
        holds_.verbUsed = true;
        say(Toast::KnobsWait, keymap::capOf(holds_.verb));
        return;
    }
    if (modDown_ && !temp_.byHand()) { aimTurn(enc, b[enc], detents * (!ps.knobKey || layered() ? 1 : (int)feel::kMover / (int)feel::kTurnSteps), c.label.c_str()); return; }
    if (infoDown_ && !temp_.byHand()) { learnTurn(b[enc], c.label.c_str()); return; }
    if (!visit) controller().rest();
    if (visit) undo_.begin(clock_.nowMs(), Undo::kRunPick | (visit & 0xffff) << 8 | (uint32_t)ps.mode << 24, Undo::kNoEnd);   // (every page counts its own)
    else undo_.begin(clock_.nowMs(), Undo::kRunKnob | whichKnob(enc) | (uint32_t)(ps.lockOn ? 1 + ps.lockIdx : 0) << 18);   // (a knob still turning is one gesture)
    // Everything's, and UNDO says so. FxParam and MixComp are knobs of HOME, MIX and DECK's HAND: another page's own knobs start at the same number
    // (Binding.h), and a lane's mover, a World's knob, PATTERN, a chord or a slot's Ground is nobody's ALL.
    const bool band = ps.mode == Mode::Play || ps.mode == Mode::Mixer || onTable();
    const bool every = (band && (b[enc].id == FxMode::FxParam || b[enc].id == MixerMode::MixComp)) || (ps.mode == Mode::Movers && wholeMix());
    Str<40> lab;
    if (every && strncmp(c.label.c_str(), "ALL ", 4)) lab.add("ALL ");   // count-ok: the word's length
    lab.add(c.label.c_str());
    if (laneKnob(enc) || (ps.mode == Mode::Play && enc >= PlayMode::kBand)) {   // (these say the lane's number, and so does UNDO)
        const char* const name = c.label.c_str();
        if (const char* const end = strrchr(name, ' '); end && end[1] >= '0' && end[1] <= '9') {
            lab.clear();
            for (const char* k = name; k != end; ++k) lab.ch(*k);
        }
    }
    undo_.name(lab.c_str());
    const int coarse = !this->coarse() ? 1 : (int)(bigStep(enc) + 0.56f);   // (a half goes up, and so do twenty-nine values: one a click would take more than a turn)
    byStops_ = stepped(enc);   // (a knob that takes only a turn's sign goes as far as the others)
    // hold + turn: edits the held step, never toggles it; an open lock moves to it first, so the turn goes into the held step's lock
    if (ps.held.on && (stepMode_.house() || (PanelState::modeLocksOnPages(ps.mode) && ps.lockOn))) {
        if (!ps.held.edited) {
            ps.cursor = ps.held.idx;
            if (ps.lockOn) ps.moveLock(tp_.pat, ps.sel, ps.held.idx);
        }
        ps.held.markEdited();
        stepMode_.usedDown();
    }
    SoundMode::DescKnob list;
    const bool lists = ps.mode == Mode::Sound && isDescFace(ps.page) && soundMode_.descKnob(ps.page, b[enc].arg, list) && list.def->show == core::Display::List;
    const int was = lists ? soundMode_.descShown(list) : 0;
    // held TEMP keeps what the turn moved, to put it back on release (a setup move, tempo or a MODEL, is not TEMP's: it stays)
    const Temp::Edit took = tempTurn(&b[enc], detents * coarse, nullptr, laneKnob(enc) ? heldTogether() : 0);
    if (temp_.byHand()) {   // the hold is one gesture: what UNDO finds of it once TEMP is let go is the knob that stayed (TEMPO, a step's), so it keeps that name
        if (took == Temp::Setup) tempStays_ = lab;
        else if (took == Temp::Taken && !tempStays_.empty()) undo_.name(tempStays_.c_str());
    }
    if (took == Temp::Taken && c.bar >= 0.0f && homeCount_ < cap::kTempEdits && !homeOf(b[enc]))
        homes_[homeCount_++] = {b[enc], ps.mode, (int8_t)face(), (int8_t)ps.sel, c.bar < 1.0f ? c.bar : 1.0f};
    if (lists) pictureLater(enc, was);
    if (visit && temp_.byHand()) say(Toast::ChoicesStay);
    dirty();
}

void Ui::pictureLater(int enc, int was) {
    if (pictureIsLate() && late_ == enc) return;   // (it waits already, on the value it shows)
    const uint32_t now = clock_.nowMs();
    const bool waits = now - pictureAt_ < kPictureMs;
    if (!waits) pictureAt_ = now;
    late_ = waits ? (int8_t)enc : -1;
    swap_ = (int8_t)enc;
    lateValue_ = (int16_t)was;
    latePage_ = ps.page;
    lateLane_ = (int8_t)ps.sel;
}

// ---------------------------------------------------------------------------------------------------------------------------------
// navigation

template <class F>
void StepMode::eachOther(F&& f) {
    const int at = p_.ps.cursor;
    for (const Down& k : down_)
        if (k.on && k.idx != at && k.idx < p_.lane().len) { p_.ps.cursor = k.idx; f(); }
    p_.ps.cursor = at;
}

Temp::Edit Ui::tempTurn(const Bind* bd, int d, const TempEdit* to, uint16_t group) {
    const auto change = [&] {   // (one lambda: Temp::edit is built once, 1.8 KB of flash)
        if (!bd) {
            if (to) tempPut(pj_, *to, d);
            else morph_.sweep(pj_, groundNow(), tp_.temp, engine_, d);
            return;
        }
        if (stepKnobs()) stepMode_.touch(*bd);
        int one = d;
        for (; byStops_ && (one > 1 || one < -1); one -= signOf(d)) apply(*bd, signOf(d));
        apply(*bd, one);
        if (stepMode_.house()) stepMode_.eachOther([&] { stepMode_.touch(*bd); for (int n = byStops_ ? (d < 0 ? -d : d) : 1; n > 0; --n) apply(*bd, byStops_ ? signOf(d) : d); });
        Bind other = *bd;
        for (int l = 0; l < kLanes; ++l)
            if (l != ps.sel && group >> l & 1) { other.arg = (decltype(other.arg))l; apply(other, d); }
    };
    const bool song = songOn(), pedal = !bd && !to;
    if (song) hand_.before(undo_.opened(), pedal);
    if (bd && temp_.byHand() && ps.mode == Mode::Movers) moversMode_.wake(*bd);
    const Temp::Edit took = temp_.edit(pj_, groundNow(), change, pedal);
    if (song) {
        if (taking() && recHeld_) recUsed_ = true;   // (held for this: letting go does not latch it)
        hand_.turned(took == Temp::Taken, taking());
        const AudioHold hold(engine_);
        KnobHand::What w = hand_.after();
        if (w == KnobHand::Fine && taking() && bd && bd->id == B::Table && (bd->bd == BD::Tempo || bd->bd == BD::Swing)) w = KnobHand::NotKept;   // (the project's, which TEMP does not take either)
        if (w != KnobHand::Fine) say(w == KnobHand::Full ? Toast::SongKnobsFull : Toast::KnobNotKept);
    }
    if (temp_.byPedal() && (bd || to)) temp_.eachMoved(pj_, groundNow(), [this](const TempEdit& m) { morph_.drop(pj_, groundNow(), m.off); });   // (the hand's now)
    if (took == Temp::Full) say(Toast::TempFull);
    return took;
}

int Ui::pageNow() const {
    switch (ps.mode) {
        case Mode::Mixer: return mixPages().page();
        case Mode::Movers: return moversMode_.spot();
        case Mode::Info: return harmonyMode_.spot();
        case Mode::Song: return deckFace_;
        default: return face();
    }
}
// Before the page goes: its key opens on it again. (The page a held knob key turned over to is not one: turnBack comes first. FX keeps its own.)
void Ui::keepPage() {
    const Place p = keyPlace();
    if (p >= Place::Count || (ps.mode == Mode::Sound && keptPage(p, false, 0) >= faces())) return;   // (a lane with fewer pages: the one kept waits for a lane that has it)
    leftOn_[(int)p][behind()] = (uint8_t)(pageNow() + 1);
}

void Ui::setMode(Mode m, int page) {
    turnBack();
    keepPage();
    if (ps.mode == Mode::Record && m != Mode::Record) recordMode_.leave();
    if (ps.mode != m) toasts_.turned();
    ps.enterMode(m, page);
    lanesHeld_ = 0;
    dirty();
}

void Ui::goBack() {
    if (ps.mode == Mode::Play) { say(Toast::AlreadyHome); return; }
    int bp = 0;
    const Mode bm = ps.backTarget(bp);
    if (ps.mode == Mode::Record && bm != Mode::Record) recordMode_.leave();
    turnBack();
    toasts_.turned();
    ps.goBack(bm, bp);
    if (ps.mode == Mode::Record) {   // back on the REC screen: its input was closed on the way out
        recSess_.open();
    }
    dirty();
}

void Ui::selectLane(int i) {
    if (ps.sel != i) { lightsOut(); turnBack(); }
    if (ps.lockOn && ps.lockLane != i) ps.closeLock();
    const Place on = ps.mode == Mode::Sound && ps.sel != i ? place() : Place::Count;
    if (on != Place::Count) keepPage();
    if (ps.sel != i && !stepMode_.house()) ps.cursor = ps.stepPage = 0;   // (STEPS opens another lane at its first step; from lane to lane on it the place stays)
    ps.sel = i;
    if (on != Place::Count) ps.page = faceOf(on, sound().engine, keptPage(on, false, 0)).page;   // the same page of this lane's, or its last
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
    holds_.front = -1;   // (the knob key held: what was in front went with the other engine)
}

Place Ui::place() const {   // its row's in FOLLY_MODES; a sound page's is its page's (Count on SAVE: no key opens it)
    if (ps.mode == Mode::Sound) {
        const Place p = placeOfSoundPage(ps.page, sound().engine);
        return p == Place::Count ? Place::Excite : p;
    }
    switch (ps.mode) {
#define X(mode, name, place, controller, draw, accent) case Mode::mode: return Place::place;
        FOLLY_MODES(X)
#undef X
        case Mode::Count: break;
    }
    return Place::Count;
}

int Ui::face() const {
    const Place p = place();
    if (p == Place::Fx) return slotPages_.place();     // the lane's three places
    if (p == Place::Mix) return mixerMode_.face();     // the lane's stage, its SCOPE and its EQ, or everything's pages behind one key
    if (p == Place::Info) return harmonyMode_.face();  // HARMONY, EVENING, FINDS, CREDITS, or CABLES, LANES
    if (p == Place::Movers) return moversMode_.face(); // all four, the one turned last
    if (p == Place::Deck) return deckFace_;            // TABLE, SONG, CHANGES
    if (p == Place::Excite || p == Place::Body || p == Place::Colour) {
        const UnitId e = sound().engine;
        for (int i = 0, n = facesOf(p, e); i < n; ++i)
            if (faceOf(p, e, i).page == ps.page) return i;
    }
    return 0;
}

int Ui::faces() const {
    const Place p = place();
    if (p == Place::Mix) return mixPages().run().n;
    if (onWires()) return wholeFacesOf(p);
    if (p == Place::World) return 1;   // (the arrows show the Ground's Worlds: the scene says which, not the place)
    return p == Place::Count ? 1 : facesOf(p, sound().engine);
}

// Where the arrows walk things instead (a key has pages or a line, never both), and stop at its ends.
Ui::Line Ui::line() const {
    if (onChords()) return {harmonyMode_.cursor() + 1, progLength(pattern().prog)};   // (past the last: the NEXT berth)
    if (stepMode_.house() && !stepMode_.sub()) return {ps.stepPage + 1, (lane().len + 7) / 8};
    if (stepMode_.house()) {
        Line l;
        for (int i = 0; i < lane().len; ++i)
            if (stepPlays(pattern(), ps.sel, i, false)) { ++l.n; if (stepMode_.picked() && i == ps.cursor) l.at = l.n; }
        return l;
    }
    switch (ps.mode) {
        case Mode::Play: return {(tp_.playing && tp_.nextPat >= 0 ? tp_.nextPat : tp_.pat) + 1, kGrounds};
        case Mode::Browse: return {browseMode_.count() ? browseMode_.idx() + 1 : 0, browseMode_.count()};
        case Mode::ProjectM: return {slot_ >= 0 && slot_ < kCardSlots ? slot_ + 1 : -1, kCardSlots};   // (NEW, the demo, EXPORT: none of the card's)
        case Mode::World: {
            Line l;
            for (int s = 0; s < cap::kWorldSlots; ++s)
                if (worlds::find(pattern().worlds[s].type)) { ++l.n; if (s == worldMode_.slot()) l.at = l.n; }
            return l;
        }
        default: return {};
    }
}

const char* Ui::laneName(int lane) const {
    if (isSamplerPart(lane)) return lib_.count ? lib_.items[clampi(laneSample(lane), 0, lib_.count - 1)].name : "?";
    const Sound& s = pj_.sounds[lane];
    return soundName(s.engine, s.preset, s.role);
}

// The arrows go round the pages of the key on show, and never leave it (design 11.2). False: it has one.
bool Ui::stepFace(int dir) {
    const int n = faces();
    if (n < 2) return false;
    const int f = (face() + dir + n) % n;
    const Place p = place();
    soundMode_.endEdit();
    toasts_.turned();
    turnBack();
    if (p == Place::Fx) { slotPages_.setPlace(f); return true; }   // (its title says which)
    else if (p == Place::Mix) { mixerMode_.step(dir); return true; }   // (its title says which)
    else if (p == Place::Info) {
        harmonyMode_.setFace(f);
        if (onFinds()) findsMode_.entered(clock_.nowMs());
        if (onCredits()) creditsMode_.entered(clock_.nowMs());
    }
    else if (p == Place::Movers) { moversMode_.setFace(f); return true; }   // (the slide says it)
    else if (p == Place::Deck) setDeckFace(f);
    else { setMode(Mode::Sound, faceOf(p, sound().engine, f).page); leftOn_[(int)p][0] = (uint8_t)(f + 1); }
    dirty();   // (the footer names the face)
    return true;
}

// Nine dots and a page's key: everything's half of that place, in gold. A key alone is the lane's, always.
int Ui::spotOf(Place p, bool whole) const { return (int)p | (whole ? 1 << 8 : 0); }   // count-ok: past every Place
int Ui::spotShown() const { return spotOf(keyPlace(), behind()); }

// A key of the panel map: its page, or the page before when it is the one on screen (back to the page that holds an open step lock).
void Ui::openPlace(const ViewRow& v, bool whole) {
    if (!v.built) {
        say(Toast::NotBuilt, v.name);
        return;
    }
    soundMode_.endEdit();
    turnBack();
    keepPage();
    const int all = whole && wholeFacesOf(v.place) ? keptPage(v.place, true, v.place == Place::Movers ? (int)MoversMode::FACES : v.place == Place::Info ? (int)HarmonyMode::CABLES : MixPages::wholeOf(v.place)) : -1;
    if (whole && all < 0 && lanesOwn(v.place)) { say(Toast::NoWholeMix, v.name); return; }
    if (spotShown() == spotOf(v.place, all >= 0)) { goTo(holds_.back); holds_.back = Spot{}; return; }   // (again: back where the player was)
    if (keyPlace() != v.place || ps.mode == Mode::Play) holds_.back = spot();   // (from the lane's half to everything's and round: the way back stays)
    if (v.mode == Mode::Step) holds_.back.lock = false;   // (these pages close a step's lock: the way back is to the lane's own sound)
    if (all >= 0 && v.place != Place::Movers && v.place != Place::Info) {
        mixerMode_.open(all);
        setMode(Mode::Mixer);
        layers();
        return;
    }
    switch (v.place) {
        case Place::Excite: case Place::Body: case Place::Colour:
            setMode(Mode::Sound, faceOf(v.place, sound().engine, keptPage(v.place, false, 0)).page);
            break;
        case Place::Fx: slotPages_.entered(); setMode(Mode::Fx); break;
        case Place::Mix: mixerMode_.open(keptPage(v.place, false, MixPages::Theatre)); setMode(Mode::Mixer); layers(); break;
        case Place::File: browseMode_.open(); setMode(Mode::Browse); break;
        case Place::Memory:   // on the song in memory; a new one with work in it: on the new songs, where a save goes to an empty slot; none: on the first saved one
            slot_ = undo_.beside.slot != kNoSlot ? undo_.beside.slot : edited() ? kNewRow : cardSlots_.first();
            setMode(Mode::ProjectM);
            break;
        case Place::World: worldMode_.entered(); setMode(Mode::World); break;
        case Place::Info: harmonyMode_.open(all >= 0 ? all : (int)HarmonyMode::HARMONY); setMode(Mode::Info); break;   // always HARMONY: the evening and FINDS are visits
        case Place::Movers: moversMode_.open(all >= 0 ? all : keptPage(v.place, false, MoversMode::ALL)); setMode(Mode::Movers); break;
        case Place::Deck: setDeckFace(temp_.byHand() ? (int)kDeckTable : keptPage(v.place, false, kDeckTable)); setMode(v.mode); break;
        default: setMode(v.mode); break;
    }
}

bool Ui::groundSounds(int at) const {
    const Ground& g = pj_.grounds[at];
    for (int l = 0; l < kLanes; ++l) if (lanePlaysOn(pj_, g, l) || (loopRuns(pj_, g.lanes[l], l) && laneHeard(l))) return true;
    return false;
}

// Ground `at` is empty and the song is not: which Ground has something, the nearest, and the one before rather than the one after. False: nothing said.
bool Ui::sayEmpty(int at) {
    if (!groundEmpty(pj_, pj_.grounds[at])) return false;
    for (int by = 1; by < kGrounds; ++by)
        for (const int g : {at - by, at + by})
            if (g >= 0 && g < kGrounds && !groundEmpty(pj_, pj_.grounds[g])) {
                say(Toast::MusicElsewhere, at + 1, g + 1);
                return true;
            }
    return false;
}

// A press that queued something. NEXT has it, unless a song comes in before it: that takes it along, so the press is answered in words.
void Ui::asked() {
    queued();
    if (songFirst()) say(Toast::SongFirst);
}

void Ui::selectPattern(int p) {
    p = clampi(p, 0, kGrounds - 1);
    ps.closeLock();
    if (tp_.playing) {
        tp_.nextPat = (int8_t)(p == tp_.pat ? -1 : p);
        tp_.sinceNext = 0;
        undo_.posts();
        if (tp_.nextPat < 0) say(Toast::StayingOn, tp_.pat + 1);
        else asked();
        if (tp_.nextPat >= 0 && waiting().ground < 0) say(Toast::SongFirst);   // (a song that waits for the end of this one may come before it too)
    } else {
        if (p == tp_.pat) say(Toast::StayingOn, p + 1);   // (the first, and the last)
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
    writeTake();   // (what the last run left, if nothing has kept it yet)
    undo_.finish();   // (what the key changed: the song's own cards land from here on, and are no step of UNDO)
    if (tp_.clockExt == 2) say(Toast::WaitingSync);   // (a MIDI clock that PLAY joins is there already)
    tp_.patchWaits = 0;   // (a PATCH just turned goes before the first note)
    tp_.pstep = 0;
    // PLAY on the ROW face plays the song from the slot under the cursor; anywhere else it loops the Ground on show (design 13.1)
    const bool song = onSong() && pj_.rowLen > 0;
    tp_.startRow = (int8_t)(song ? rowMode_.playFrom() : -1);
    tp_.startAt = -1;
    tp_.songPlaying = tp_.ranSong = song ? 1 : 0;
    if (song) songKits();
    if (song) songKitStage(pj_, tp_, rowMode_.cursor());
    if (song && !tp_.clockExt) say(Toast::SongFromSlot, rowMode_.cursor() + 1);
    if (onSong() && !pj_.rowLen && recOn() && !tp_.clockExt) {   // no song yet and REC on: what is played is the song, a slot for each Ground (SongDraft)
        takeFrom_ = undo_.opened();
        tp_.draft.slots[0] = RowSlot{tp_.pat, 1, 0, 0};
        tp_.draft.n = 1;
        tp_.draft.at = tp_.draft.full = 0;
        Take::lay(tp_.draft, tp_.cards);
        tp_.draft.on = 1;
    }
    stepMode_.starts();
    tp_.gstep = -1;
    tp_.shownStep = -1;
    tp_.playGen = tp_.playGen + 1;
    tp_.playing = 1;   // last: the sequencer starts on this
    dirty();
}

// Stopped, and a clock outside may start it at any moment: from the slot it would (the song page's, or where the clock says), its kit staged.
void Ui::waitsOutside() {
    const bool song = onSong() && pj_.rowLen > 0;
    tp_.startRow = (int8_t)(song ? rowMode_.playSlot() : -1);
    if (!song && !(tp_.ranSong && tp_.startAt >= 0)) return;
    RowCursor c;
    uint32_t place;
    if (tp_.startAt < 0 || !rowLocate(pj_, (uint32_t)tp_.startAt, c, place)) rowSeek(c, tp_.startRow < 0 ? 0 : tp_.startRow);
    songKitStage(pj_, tp_, c.slot);
}

void Ui::stop() {
    const bool ran = tp_.playing != 0;
    if (ran) stepMode_.stops();
    if (ran) recLatched_ = false;   // (a take ends with the run)
    recSaid_ = false;
    if (ran) undo_.finish();   // (as at PLAY: what the song takes home is no step of UNDO)
    tp_.playing = 0;
    tp_.gstep = -1;
    tp_.pstep = 0;
    tp_.nextPat = -1;
    tp_.songPlaying = 0;
    tp_.jumpTo = -1;
    tp_.rowNext = RowNext::None;
    throwsOver();
    if (ran) writeTake();
    dirty();
}

// ---------------------------------------------------------------------------------------------------------------------------------
// keys

void Ui::keyDown(Key k) {
#if DBOY_BOARD_SESSION
    gLastControl = (int)k;
#endif
    if (ps.shift && k != Key::Shift && k != Key::Osc2 && k != Key::SongK && (keys_.sharp || (keysOn() && keys_.down))) {   // KEYS: nine dots is the sharp being played, and the other keys are themselves (not REDO: it would undo)
        keys_.plain |= 1u << (int)k;
        ps.shift = false;
        keyDown(k);
        ps.shift = true;
        return;
    }
    if (showTook((int)k, true)) return;
    const bool both = holds_.okWaits && !ps.shift && (k == Key::Copy || k == Key::Paste || k == Key::Clear);   // three bars came first by a finger's width: one gesture
    if (both) holds_.okWaits = false;
    okNow();
    if (exportSess_.running()) {              // the whole instrument is busy: STOP, or wait
        if (k == Key::Stop) exportSess_.cancel();
        return;
    }
    songs_.whole();
    ownSounds();
    touched();
    guestGoes(true);
    settle();
    controller().rest();
    const Key peeked = peek_;
    endPeek();
    if (learnKey(k)) return;
    const bool takes = k == Key::Ok && holds_.verb == Key::Clear;   // (the small ring held + three bars: the same two again answer what they asked)
    if (k != Key::Clear && !takes) deleteAsked_ = -1;
    if (k != Key::Shift) toasts_.pressed();   // (SHIFT may be half of what the error asks for)
    if (k != Key::Shift && !(takes && (ask_ == Ask::Forget || ask_ == Ask::Sockets)) && (k != (ask_ == Ask::Song ? Key::SongK : ask_ == Ask::Forget || ask_ == Ask::Sockets || ask_ == Ask::Ground || ask_ == Ask::Lane ? Key::Clear : Key::Ok) || (ask_ == Ask::Ground && !ps.shift) || (ask_ == Ask::Lane && ps.shift))) letAskGo();   // (the small ring alone is the lane's)
    if (k != Key::Ok) holds_.verbUp = 0;   // (three bars after another key is that key's, not rolled off C, P or a dot)
    if (k == Key::Up || k == Key::Down) {
        holds_.pickAt = clock_.nowMs();
        holds_.picking |= k == Key::Up ? 1 : 2;
        if (holds_.verb == Key::Add) holds_.verbUsed = true;   // (the dot, still down, was the slip: nothing is kept)
    }
    if (k != Key::Shift) stepMode_.usedDown();   // (what is held is held for this key: let go, it is not tapped)
    if (k != Key::Shift && k != Key::SongK) press();
    if (k != Key::Shift) shiftUse();
    if ((k == Key::SongK && !(tp_.playing && songOn())) || (onSong() && (k == Key::Ok || k == Key::Clear))) {   // what the take has goes in first: UNDO takes it (while recording, only its last change: undoNow), and a slot takes its own along
        const bool gesture = takeHas() || tp_.draft.n;
        writeTake();
        if (gesture && k != Key::SongK) press();   // (what the key does next is another)
    }
    switch (k) {
        case Key::Shift: ps.shift = true; turnSpent_ = false; shiftAt_ = clock_.nowMs(); shiftUsed_ = peeked == k; layers(); dirty(); return;   // (tapped again: its map goes)
        case Key::Fill:   // momentary: Energy lifts to the bar line while held; SHIFT + FILL drains it (app/Energy.h)
            tp_.fill = ps.shift ? 0 : 1;
            postFill(ps.shift ? FH_DRAIN : FH_FILL);
            say(ps.shift ? Toast::Drain : Toast::Fill);
            return;
        case Key::StepK:
            undo_.name("TEMP");
            tempStays_.clear();
            if (temp_.byPedal()) {   // the pedal's hold goes on under the hand
                temp_.handTakes(pj_, groundNow(), [this](uint32_t off) { morph_.drop(pj_, groundNow(), off); });
                say(Toast::Temp);
                dirty();
                return;
            }
            if (!tempPending(tp_.temp)) homeCount_ = 0;
            temp_.lateWrites(pj_, groundNow());
            temp_.press(); say(Toast::Temp); dirty(); return;   // TEMP (design L12): held, the knobs' turns go home when it is let go
        case Key::Rec:
            if (ps.mode == Mode::Record) { recordMode_.key(k); return; }
            // design L9: REC records the beat. Held, for as long as it is held; tapped (or with PLAY), until it is tapped again or the song stops;
            // tapped while stopped, it waits for PLAY. The audio recorder is SHIFT + REC.
            if (ps.shift) { recLatched_ = false; openRecorder(); return; }
            if (recLatched_) { recLatched_ = false; say(Toast::RecOff); dirty(); return; }
            recHeld_ = true;
            recUsed_ = false;
            dirty();
            return;
        case Key::Lane: homeKeyDown(); return;
        case Key::Spare:
            knobKeyDown(); return;
        case Key::Glob:   // DECK: opens on its release, unless a lane key laid a card while it was held
            deckDown_ = true;
            deckUsed_ = false;
            handDown_ = true;   // held, the lane keys are the hand's cards (handKey)
            holds_.deckAt = clock_.nowMs();
            dirty();
            return;
        case Key::Info:   // INFO: opens on its release, unless a lane key played a chord while held
            if (ps.shift) { turnKeys(KeysAre::Chords); return; }
            infoDown_ = true;
            infoUsed_ = infoKnob_ = false;
            holds_.infoAt = clock_.nowMs();
            dirty();
            return;
        case Key::Mute:   // M: mutes the lane on its release, unless lane keys muted theirs while held
            if (ps.mode == Mode::Record || ps.mode == Mode::Save) { pressKey(k); return; }
            muteDown_ = true;
            muteUsed_ = false;
            holds_.muteAt = clock_.nowMs();
            muteNow_ = ps.shift;
            muteStep_ = tp_.gstep;
            dirty();
            return;
        case Key::Amp:   // MOD: opens on its release, unless a knob was aimed at while held
            modDown_ = true;
            modWhole_ = ps.shift;
            aimed_ = Aimed{};
            holds_.modAt = clock_.nowMs();
            dirty();
            return;
        case Key::ModK:   // FX: opens on its release, unless it threw a lane while held
            if (lockHeldStep(k)) return;
            fxDown_ = true;
            fxThrew_ = false;
            fxWhole_ = ps.shift;
            holds_.fxAt = clock_.nowMs();
            dirty();
            return;
        case Key::Count: return;
        case Key::Copy: case Key::Paste: case Key::Clear: case Key::Add:
            if (k == Key::Add && (holds_.picking || (holds_.pickAt && clock_.nowMs() - holds_.pickAt < feel::kSlipMs))) return;   // (the finger meant + or -)
            if (k == Key::Add && ps.shift && !temp_.byHand() && ps.mode != Mode::Save && ps.mode != Mode::Record) {   // every lane; on SONG it deals the Round
                if (onSong()) pressKey(k);
                else if (!holds_.keptAt || clock_.nowMs() - holds_.keptAt >= feel::kSlipMs) {   // (else a bounce: two Grounds alike)
                    holds_.keptAt = clock_.nowMs();
                    rowMode_.keepThat();
                }
            } else if (k == Key::Add && !temp_.byHand() && (keys_.lit.n || keysLent())) latchKey();   // KEYS: the dot is lit notes', and wherever one still plays it puts them out
            else if (k == Key::Clear && ps.shift && ps.mode != Mode::Save && ps.mode != Mode::Record) emptyGroundKey();
            else if (verbHere(k)) {
                verbKeyDown(k);
                if (both) { holds_.verbUsed = true; verbMarked(); }
            }
            else pressKey(k);
            return;
        default:
            if (ps.shift && (k == Key::Sub || k == Key::Osc2 || k == Key::Osc1)) { turnKeys(k == Key::Sub ? KeysAre::Steps : k == Key::Osc2 ? KeysAre::Notes : KeysAre::Doors); return; }
            if (ps.shift && k == Key::File) { openPlace(viewOf(Place::Info), true); return; }   // (the sockets, behind PROJECTS)
            if (lockHeldStep(k)) return;
            if (k == Key::Ok && !ps.shift && holds_.verb == Key::Count) { holds_.okWaits = true; holds_.okAt = clock_.nowMs(); return; }
            if (!borrowKeyDown(k)) pressKey(k);
            return;
    }
}

// A step held on STEPS and a page's key (NOTES is one): that page, with the step's own sound under the knobs
bool Ui::lockHeldStep(Key k) {
    const ViewRow* v = viewOfKey(k);
    if (!v || !stepMode_.house() || !stepMode_.anyDown() || !(v->mode == Mode::Mixer || v->mode == Mode::Fx || v->mode == Mode::Sound || (v->place == Place::Notes && !ps.shift && !stepMode_.sub()))) return false;
    if (ps.shift && wholeFacesOf(v->place)) { stepMode_.usedDown(); say(Toast::StepNoWholeMix); return true; }
    if (!stepMode_.mine()) return true;
    const int idx = ps.held.idx;
    stepMode_.usedDown();
    pressKey(k);
    if (stepMode_.house()) { stepMode_.letGo(); stepMode_.pick(idx); return true; }
    ps.cursor = idx;
    ps.openLock(tp_.pat, ps.sel, idx);
    say(Toast::LockStep, idx + 1);
    return true;
}

void Ui::openRecorder() {
    if (!recorder_.recAvailable()) { say(Toast::RecDeviceOnly); return; }
    setMode(Mode::Record);
    recSess_.open();
    say(Toast::Recorder);
}

void Ui::keyUp(Key k) {
    const auto quick = [this](uint32_t at) { return clock_.nowMs() - at < feel::kThoughtMs; };   // (held longer with nothing used: thought better of)
    if (const uint32_t bit = 1u << (int)k; keys_.plain & bit) {   // (up as it went down)
        keys_.plain &= ~bit;
        const bool shift = ps.shift;
        ps.shift = false;
        keyUp(k);
        ps.shift = shift;
        return;
    }
    if (k == Key::Up || k == Key::Down) holds_.picking &= k == Key::Up ? 2 : 1;
    okNow();   // (it may start the show, which this key then belongs to)
    if (showTook((int)k, false)) return;
    letGo();
    undo_.more();
    if (k == Key::Rec && recHeld_) {
        recHeld_ = false;
        dirty();
        if (!recUsed_) {
            recLatched_ = true;
            say(keysAre() == KeysAre::Steps ? Toast::RecOnNotes : tp_.playing ? Toast::RecOn : keysAre() == KeysAre::Chords ? Toast::RecByChord : ps.mode == Mode::Notes && keysAre() == KeysAre::Notes ? Toast::RecByStep : Toast::RecWaits);
        }
    }
    if (k == Key::Shift) {
        peeks(k, shiftAt_, shiftUsed_);
        ps.shift = keys_.sharp = turnSpent_ = false;
        layers();
        dirty();
    }
    if (k == Key::Fill && fillHold_ != FH_NONE) { tp_.fill = 0; postFill(FH_NONE); dirty(); }
    if (k == Key::StepK && temp_.byHand()) { morph_.take(pj_, groundNow(), tp_.temp); tempUp(); }
    if (k == Key::Spare) knobKeyUp();
    if (k == Key::Lane) homeKeyUp();
    verbKeyUp(k);
    borrowKeyUp(k);
    if (k == Key::Glob) {
        if (handDown_ && clock_.nowMs() - holds_.deckAt >= feel::kTapMs) deckUsed_ = true;   // (held to look at the cards: the page stays)
        handDown_ = false;
    }
    if (k == Key::Glob && deckDown_) {
        deckDown_ = false;
        dirty();
        if (!deckUsed_) pressKey(Key::Glob);
    }
    if (k == Key::Info && infoDown_) {
        infoDown_ = false;
        dirty();
        if (!infoUsed_ && quick(holds_.infoAt)) pressKey(Key::Info);
    }
    if (k == Key::Mute && muteDown_) {
        muteDown_ = false;
        onlyKey_ = -1;
        dirty();
        // (a tap across the bar line lands on the next step: the player pressed in time)
        const bool crossed = tp_.playing && muteStep_ >= 0 && tp_.gstep / cap::kStepsPerBar != muteStep_ / cap::kStepsPerBar;
        if (!muteUsed_ && quick(holds_.muteAt)) muteLane(ps.sel, muteNow_ || crossed);
    }
    if (k == Key::Amp && modDown_) {
        modDown_ = false;
        dirty();
        if (aimed_.at == ~0u && quick(holds_.modAt)) pressKey(Key::Amp);
    }
    if (k == Key::ModK && fxDown_) {
        fxDown_ = false;
        dirty();
        for (uint32_t& t : throws_.tapped) t = 0;
        if (!fxThrew_ && quick(holds_.fxAt)) pressKey(Key::ModK);
    }
}

// THROW (design 12.2, T24; it can latch). The lane's send on the slot goes full while held (fx::FxSection::setThrow).
void Ui::throwKey(int lane) {
    const int s = ps.shift ? 1 : 0;
    const uint32_t bit = 1u << lane;
    fxThrew_ = true;
    if (throws_.latch[s] & bit) {   // latched: this press lets it go
        throws_.latch[s] &= ~bit;
        throws_.held[s] &= ~bit;
        throwSet(lane, s, false);
        say(Toast::ThrowOff, lane + 1);
    } else if (throws_.tapped[s] & bit) {   // again in the same hold: it stays thrown
        throws_.latch[s] |= bit;
        throwSet(lane, s, true);
        say(Toast::ThrowLatched, lane + 1);
    } else {
        throws_.held[s] |= bit;
        throws_.tapped[s] |= bit;
        throwSet(lane, s, true);
        say(Toast::Thrown, sendName(pj_, s), lane + 1);
    }

}

// DECK's key + a lane key (design L15): the card in that slot of the hand lands on the table, covering the card of its type (When, What, Where), or
// lifts if it is the one there, bringing back what it covered. Playing, it goes through the landing queue: on the bar line, SHIFT on the next
// step (Sequencer::cardLand, which latches its roles against the last bar's hits). Stopped, it lands here and now, roles against no hits.
// The bank's phrase after lane `ln`'s, of its KIND, is put in the project for a card about to land on it: the card lands in the interrupt, which
// has no bank to read.
void Ui::keepNextPhrase(int ln) {
    const LaneHead& h = pattern().lanes[ln];
    const Phrase* own = heardFrom(h) == SRC_PHRASE ? phraseAt(pj_, h.phrase) : nullptr;
    if (!own) return;
    const PhraseBank& bank = phrases();
    int at = bank.next(bank.find(own->id), 1, own->kind);
    if (at < 0) at = bank.next(-1, 1, own->kind);
    if (at < 0 || bank.at(at).id == own->id) return;
    undo_.wide();   // (the project's phrase table)
    const AudioHold hold(engine_);
    uint16_t under[kTableSlots * cap::kCardMoves];
    keepPhrase(pj_, bank.at(at), under, tp_.cards.phrasesUnder(under, (int)(sizeof(under) / sizeof(under[0]))));
}

// The same for NewDrums: of the bank's phrases for each drum lane, the one this roll scores highest, so it is the one the card finds there.
void Ui::keepNewDrums(uint8_t sel) {
    uint16_t spare[kTableSlots * cap::kCardMoves + kLanes];
    int n = tp_.cards.phrasesUnder(spare, kTableSlots * cap::kCardMoves);
    const PhraseBank& bank = phrases();
    undo_.wide();   // (the project's phrase table)
    for (int l = 0; l < kLanes; ++l) {
        if (!CardTable::drumLane(pj_, pattern(), sel, l)) continue;
        const LaneHead& h = pattern().lanes[l];
        int best = -1;
        for (int i = 0; i < bank.count(); ++i) {
            const Phrase& p = bank.at(i);
            if (!CardTable::drumsMayPlay(pj_, l, p) || (heardFrom(h) == SRC_PHRASE && h.phrase == p.id)) continue;
            if (best < 0 || CardTable::drumsScore(sel, l, p.id) > CardTable::drumsScore(sel, l, bank.at(best).id)) best = i;
        }
        if (best < 0) continue;
        const AudioHold hold(engine_);
        if (keepPhrase(pj_, bank.at(best), spare, n) >= 0) spare[n++] = bank.at(best).id;
    }
}

void Ui::handKey(int slot) {
    const uint16_t id = pj_.hand[slot];
    CardDef own;
    const CardDef* d = cardOf(pj_, id, own);
    if (!d) { say(Toast::NoCardOnKey, slot + 1); return; }
    if (d->slot == CardSlot::None) { say(Toast::StartersMakeGrounds); return; }   // (a Starter is not a table card: the DECK page plays it)
    const bool lift = tp_.cards.idAt(d->slot) == id;
    undo_.name(d->name);
    undo_.lands(d->name);
    uint8_t sel = (uint8_t)ps.sel;   // (with NewDrums' roll over it)
    for (int i = 0; !lift && i < d->nFx; ++i) {
        if (d->fx(i).what == CardDo::NextPhrase) keepNextPhrase(ps.sel);
        if (d->fx(i).what != CardDo::NewDrums) continue;
        drumRoll_ = (uint8_t)((drumRoll_ + 1 + clock_.nowMs() % (kRolls - 1)) % kRolls);   // (never the last one again, and not the same one after each power-on)
        sel = (uint8_t)(sel | drumRoll_ << kRollShift);
        keepNewDrums(sel);
    }
    if (!tp_.playing) {
        const uint16_t none[kLanes] = {};
        bool done;
        {
            const AudioHold hold(engine_);   // (the interrupt sees the card down, or not yet)
            TempOverlay over(pj_, tp_.temp, tp_.pat);
            const CardCtx ctx{(uint8_t)(tp_.pat < kGrounds ? tp_.pat : 0), sel, none, &over};
            done = lift ? tp_.cards.lift(pj_, d->slot, CardCtx{ctx.ground, tp_.cards.slot(d->slot).coveredSel, none, &over})
                        : tp_.cards.land(pj_, id, ctx);
        }
        say(!done ? Toast::NameDoesNothing : lift ? Toast::NameLifted : Toast::NameDown, d->name);
        dirty();
        return;
    }
    const core::LandGrid grid = ps.shift ? core::LandGrid::Step : core::LandGrid::Bar;
    const core::Landing l = lift ? core::Landing{core::LandKind::CardLift, grid, (uint8_t)d->slot, 0, id}
                                 : core::Landing{core::LandKind::CardLand, grid, sel, 0, id};
    if (!post(l)) { say(Toast::TooManyWaiting); return; }
    cardWait_[(int)d->slot] = barWait(grid == core::LandGrid::Bar ? id : 0, lift);
    dirty();
    if (grid == core::LandGrid::Step) say(lift ? Toast::NameLiftsNow : Toast::NameNow, d->name);
    else if (lift) asked();
    else if (songFirst()) asked();
    else say(Toast::NameAtBar, d->name);   // (which card: NEXT has only its slot's colour)
}

void Ui::setDeckFace(int f) {
    deckFace_ = (uint8_t)f;
    rowMode_.showChanges(f == kDeckChanges);
    dirty();
}

// L held, stopped (design 13.1): a lane key types its Ground into the song at the ROW cursor, and the cursor moves on, the same typing
// move as chords and notes. Playing a Ground, it goes to that Ground after the one playing, from any page. Playing the song, it does nothing: the
// song is not rewritten under the sequencer by a slip.
void Ui::rowKey(int key) {
    deckUsed_ = true;
    if (tp_.playing && !tp_.songPlaying) { selectPattern(key); return; }
    if (tp_.playing) { say(Toast::StopToType); return; }
    if (ps.mode != Mode::Song) setMode(Mode::Song);
    if (!onSong()) setDeckFace(kDeckSong);
    if (const int at = rowMode_.writeGround(key); at >= 0) say(Toast::SlotIsGround, at + 1, key + 1);
}

// I held, or the keys turned to chords on HARMONY (H04b, design 14.5): lane keys 1-7 are the scale's chords I-VII, 8 the last one again.
// Playing, a chord lands on the next bar line (SHIFT: now) in place of the progression's, and with REC it is written into the slot it
// replaced. Stopped it is heard; with REC, on HARMONY where it can be seen, it is written at the slot cursor, which moves on.
void Ui::chordKey(int key) {
    constexpr int kDegrees = lim::kChordDegree.hi + 1, kAgain = kDegrees;
    infoUsed_ = true;
    if (key > kAgain) { say(Toast::NoChordThere); return; }
    const int degree = key < kDegrees ? key : lastChord_;
    lastChord_ = (uint8_t)degree;
    playChord(degree, false, false, true, key);
}

static const char* chordName(int degree) {
    static const char* const kNumerals[lim::kChordDegree.hi + 1] = {"I", "II", "III", "IV", "V", "VI", "VII"};
    return kNumerals[clampi(degree, 0, lim::kChordDegree.hi)];
}
// A chord of the key, from a lane key or a MIDI keyboard (app/ChordKeys.h). Playing, it lands: with REC, in the slot it replaces too.
void Ui::playChord(int degree, bool borrow, bool again, bool stays, int key) {
    Str<40> lab, name;
    name.add(chordName(degree));
    if (borrow) name.add(" BORROWED");
    lab.add("CHORD ").add(name.c_str());
    if (!tp_.playing && !(recOn() && onChords())) {
        if (!hearChord(degree, borrow, key, harmonyMode_.slot())) say(Toast::NameWrittenUnheard, name.c_str());
        else if (!recSaid_ && onChords()) { recSaid_ = true; say(Toast::RecWritesThese); }
        return;
    }
    if (!again) undo_.name(lab.c_str());
    undo_.lands(lab.c_str());
    if (!tp_.playing) {
        if (recHeld_) recUsed_ = true;
        const int slot = harmonyMode_.writeSlot(degree, borrow);
        if (slot < 0) say(Toast::NoBerthLeft);
        else say(hearChord(degree, borrow, key, slot) ? Toast::NameWritten : Toast::NameWrittenUnheard, name.c_str());
        return;
    }
    const bool rec = recOn(), slot = rec && !taking();   // (over the song the chord is the song's, placed where it lands: the progression stays)
    if (recHeld_) recUsed_ = true;
    const core::LandGrid grid = ps.shift && !again ? core::LandGrid::Step : core::LandGrid::Bar;
    const uint8_t a = (uint8_t)(degree | (borrow ? core::kChordTapBorrow : 0));
    if (!post(core::Landing{core::LandKind::Chord, grid, a, 0, (uint16_t)((slot ? core::kChordWrite : 0) | (stays ? core::kChordStays : 0))})) { say(Toast::TooManyWaiting); return; }
    if (again) return;
    const bool now = grid == core::LandGrid::Step;
    chordWait_ = barWait(now ? 0 : (uint16_t)(degree + 1));
    dirty();
    if (now) say(rec ? Toast::NameWrittenNow : Toast::NameNow, name.c_str());
    else asked();
}

// HARMONY, stopped: a chord that is written is heard. Every lane that plays chords and is not muted sounds its BASE in it, and the first whose
// sound can hold three notes the triad (app/ChordSound.h): five lanes at most, as many note starts in one block as two hands' taps.
int Ui::hearChord(int degree, bool borrow, int key, int slot) {
    constexpr int kHeardLanes = 5, kTriad = 3;   // count-ok: the ring holds sixteen taps
    LiveHit c{LiveHit::kChord, (uint8_t)kLiveVel, keyFrame_, keyBlock_, 0};   // (a velocity as the player's own taps have: no hit, but the hand's)
    c.notch = (int8_t)(degree | (borrow ? core::kChordTapBorrow : 0));
    c.key = (uint8_t)slot;   // (the slot it is in: its own stack, voicing and bass are heard)
    tp_.live.push(c);
    int lanes = 0;
    bool stacked = false;
    for (int li = 0; li < kLanes && lanes < kHeardLanes; ++li) {
        if (!laneHeard(li) || Harmony::followOf(pattern().lanes[li], pj_.sounds[li].role) != Follow::Chord) continue;
        ++lanes;
        const bool stack = !stacked && rootOnly(pj_.sounds[li], samples(), (const Lock*)nullptr, 0) == RootOnly::No;
        stacked |= stack;
        for (int k = 0; k < (stack ? kTriad : 1); ++k) {
            LiveHit h{(uint8_t)li, (uint8_t)kLiveVel, keyFrame_, keyBlock_, 0};
            h.notch = (int8_t)k;
            if (key >= 0) h.key = (uint8_t)key;
            tp_.live.push(h);
        }
    }
    if (lanes && key >= 0) keysPlay_ |= (uint16_t)(1u << key);
    return lanes;
}

// The page's own answer to a key. HARMONY, stopped: the slot the key moved to or changed is heard (TURNAROUND is the Ground's, not a slot's).
bool Ui::pageKey(Key k) {
    if (!controller().key(k)) return false;
    if (onChords() && !tp_.playing && !(k == Key::Ok && ps.shift)) hearSlot();
    return true;
}

void Ui::hearSlot() {
    const int at = harmonyMode_.slot();
    const ChordSlot& s = pattern().prog.slots[at];
    hearChord(s.degree, (s.flags & kSlotBorrow) != 0, -1, at);
}

void Ui::throwsOver() {
    lightsOut();
    for (int s = 0; s < cap::kSendSlots; ++s)
        for (uint32_t m = thrown(s); m; m &= m - 1) throwSet(__builtin_ctz(m), s, false);
    throws_ = Throws();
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

// Three bars acts on what is highlighted, nine dots + three bars does the page's bigger action (save, deal, now, TURNAROUND, off here). A page with neither says so.
bool Ui::biggerAction() const {
    if (ps.mode == Mode::Save || ps.mode == Mode::Record) return true;   // (no page of the key map: they answer three bars either way)
    return keymap::shiftRow(Key::Ok, keymap::whereAt(place(), mapFace())) != nullptr;
}

void Ui::okNow() {
    if (!holds_.okWaits) return;
    holds_.okWaits = false;
    pressKey(Key::Ok);
}

void Ui::pressKey(Key k) {
    if (k == Key::Ok && !ps.shift && holds_.verb != Key::Count) { verbMarked(); return; }
    if (k == Key::Ok && !ps.shift && holds_.verbUp && clock_.nowMs() - holds_.verbUp < feel::kHandOpensMs) return;   // (rolled off C, P or a dot, or bounced as the hand opens: it would load a song that was to be deleted)
    if (k == Key::Ok && ps.shift && !biggerAction()) { say(Toast::NothingToSave); return; }
    if (k == Key::Ok && !ps.shift && levelAbove() && !levelOpen() && !onChords()) { say(Toast::NothingToPick); return; }   // (the knob key goes up)
    // The mode's own keys; the rest do the same in every mode. C and P alone are the lane in hand, on every page, and so is the small ring on HARMONY:
    // what a page marks is theirs with three bars (verbMarked). A step under a finger is not alone: they are that step's
    const bool lanes = !ps.shift && ps.mode != Mode::Save && ps.mode != Mode::Record && (((k == Key::Copy || k == Key::Paste) && !(stepMode_.house() && stepMode_.anyDown())) || (k == Key::Clear && onChords()));
    if (!lanes && pageKey(k)) return;
    switch (k) {
        case Key::Play: {
            if (recHeld_) {   // REC + PLAY: recording stays on until REC again (both hands free for the lane keys)
                recUsed_ = true;
                recLatched_ = true;
                say(Toast::RecOn);
                if (!tp_.playing) start();
                break;
            }
            if (tp_.playing) { stop(); break; }
            start();
            const int g = tp_.songPlaying ? pj_.row[tp_.startRow].ground : tp_.pat;   // (the one that starts, not the one on show)
            if (!groundSounds(g) && !sayEmpty(g)) say(Toast::NothingToPlay);
            break;
        }
        case Key::Stop:
            if (!tp_.playing) tp_.hush = (uint8_t)(tp_.hush + 1);
            if (!tp_.playing && recLatched_) { recLatched_ = false; say(Toast::RecOff); }   // (it waited for PLAY: STOP calls it off)
            stop();
            tp_.shownStep = -1;
            dirty();
            break;
        case Key::Lane: setMode(Mode::Play); break;   // HOME (design 11.3)
        case Key::SongK: undo(ps.shift); break;        // UNDO; SHIFT: REDO
        case Key::Left: case Key::Right:   // the pages of the key on show
            if (!ps.shift && (onKnock() || onFinds() || onCredits())) { say(Toast::PagesWithDots); break; }   // (as on HARMONY, whose arrows are its chords')
            if (!stepFace(k == Key::Right ? 1 : -1)) say(Toast::OnePage);
            break;
        case Key::Up: case Key::Down:   // the lane, on every page; its name, where the page does not say it
            selectLane((ps.sel + (k == Key::Up ? kLanes - 1 : 1)) % kLanes);
            if (ps.mode == Mode::Play || ps.mode == Mode::World || ps.mode == Mode::Song || ps.mode == Mode::ProjectM || (ps.mode == Mode::Info && !onLanes()) || wholeMix()) say(Toast::LaneNamed, laneName(ps.sel), ps.sel + 1);
            break;
        case Key::Ok: say(Toast::NothingToPick); break;
        case Key::Add: addKey(); break;
        case Key::Copy: copyKey(); break;
        case Key::Paste: pasteKey(); break;
        case Key::Clear: clearKey(); break;
        default:
            if (const ViewRow* v = viewOfKey(k)) openPlace(*v, k == Key::ModK ? fxWhole_ : k == Key::Amp ? modWhole_ : ps.shift);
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
    settle();
    browseMode_.show(id);
    if (browseMode_.item(browseMode_.idx()) != id) return false;
    browseMode_.key(Key::Ok);
    goBack();   // (OK stays on the shelf: a script goes on from the page it was on)
    previewPending_ = -1;   // selecting a row in BROWSE puts it on trial: not wanted when a script loads presets
    return true;
}

// The FILL key reaches the sequencer through the landing queue, at the next step line, so a tap shorter than a step still counts. A full queue
// keeps the hold to post again each tick: a lost release would hold a fill on for ever.
void Ui::postFill(uint8_t hold) {
    if (hold != FH_NONE && !fillRepost_) fillTaken_ = taking();
    fillHold_ = hold;
    fillRepost_ = !post(core::Landing{core::LandKind::Fill, core::LandGrid::Step, hold, 0, 0}, fillTaken_ && songOn());
}

// MUTE lands on the bar line, SHIFT + MUTE at the next step (design: "everything lands on the bar line; SHIFT means now"). The audio
// interrupt flips it on its step line (core/Landing.h); stopped, it flips here and now.
void Ui::muteLane(int l, bool now) {
    Sound& so = pj_.sounds[l];
    Str<40> lab;
    lab.add("MUTE OF LANE ").num(l + 1);
    undo_.name(lab.c_str());
    undo_.lands(lab.c_str(), false, "MUTES");
    if (!tp_.playing) {
        handFlipsMute(pj_, tp_, l);
        say(so.mute ? Toast::LaneMuted : Toast::LaneOn, l + 1);
        return;
    }
    const uint8_t n = (uint8_t)(tp_.muteFlips[l] + 1);
    const core::LandGrid grid = now ? core::LandGrid::Step : core::LandGrid::Bar;
    tp_.muteFlips[l] = n;   // (counted first, so the flip is never landed and not yet counted)
    if (!post(core::Landing{core::LandKind::MuteFlip, grid, (uint8_t)l, 0, n})) {
        tp_.muteFlips[l] = (uint8_t)(n - 1);
        say(Toast::TooManyWaiting);
        return;
    }
    bool muted, pending;
    {
        const AudioHold hold(engine_);   // the mute and the count of landed flips, from the same moment
        muted = laneMuted(pj_, tp_, l);
        pending = mutePending(tp_, l);
    }
    const bool will = muted != pending;   // what the lane is once what waits has landed
    if (!pending) say(muted ? Toast::LaneStaysMuted : Toast::LaneStaysOn, l + 1);
    else if (grid == core::LandGrid::Step) say(will ? Toast::LaneMuted : Toast::LaneOn, l + 1);
    else asked();

}

// M held and a lane key held: that lane alone, on the bar line as its mute was going to be. The press has flipped the lane's own mute already, so
// that goes back. The same again while it plays alone: the lanes this muted come back.
void Ui::onlyLane(int l, bool now) {
    uint16_t will = 0;   // the lanes that are muted once what waits has landed
    {
        const AudioHold hold(engine_);
        for (int i = 0; i < kLanes; ++i) will |= (uint16_t)((laneMuted(pj_, tp_, i) != mutePending(tp_, i)) << i);
    }
    const uint16_t others = (uint16_t)(((1u << kLanes) - 1) & ~(1u << l));
    const bool back = onlyMuted_ && (will & others) == others && !(onlyMuted_ >> l & 1);
    const uint16_t want = back ? (uint16_t)(others & ~onlyMuted_) : others;
    onlyMuted_ = back ? 0 : (uint16_t)(others & ~will);
    Str<40> lab;
    lab.add("LANE ").num(l + 1).add(back ? " NOT ALONE" : " ALONE");
    undo_.name(lab.c_str());
    undo_.lands(lab.c_str());
    for (int i = 0; i < kLanes; ++i) {
        if (!((will ^ want) >> i & 1)) continue;
        if (!tp_.playing) { handFlipsMute(pj_, tp_, i); continue; }
        const uint8_t n = (uint8_t)(tp_.muteFlips[i] + 1);
        tp_.muteFlips[i] = n;
        if (post(core::Landing{core::LandKind::MuteFlip, now ? core::LandGrid::Step : core::LandGrid::Bar, (uint8_t)i, 0, n})) continue;
        tp_.muteFlips[i] = (uint8_t)(n - 1);
        say(Toast::TooManyWaiting);
        return;
    }
    const bool bar = tp_.playing && !now;
    if (bar) asked();
    else if (back) say(Toast::OthersBack);
    else say(Toast::Alone, l + 1);
    dirty();
}

// ● is PRINT ("keep", design L14): the selected lane's last pass, as the hit ring kept it, becomes its steps. One undo.
void Ui::addKey() {
    if (temp_.byHand()) {   // TEMP + PRINT keeps the tweak only (design section 6): what TEMP moved stays when it is let go
        homeCount_ = 0;
        const bool kept = temp_.keep();
        if (kept && !tempStays_.empty()) {   // a knob that stayed and a tweak kept: UNDO takes both, so it names the hold
            tempStays_ = "TEMP";
            undo_.name("TEMP");
        }
        say(kept ? Toast::TweakKept : Toast::NothingToKeep);
        return;
    }
    const HitRing* ring = status_.hitRing();
    const int gi = tp_.pat < kGrounds ? tp_.pat : 0, li = ps.sel;
    if (sourceMode_.waitsForBar(li) || seatWaits(pj_, tp_, li)) { say(Toast::PrintAfterTheBar); return; }   // (its new phrase or World has not played a note: PRINT would keep what nobody heard)
    Ground& g = pj_.grounds[gi];
    PrintPlan plan;
    const bool again = tp_.cards.replays >> li & 1;   // (a phrase lane a card repeats prints the repeat)
    const Phrase* ph = !again && heardFrom(g.lanes[li]) == SRC_PHRASE ? phraseAt(pj_, g.lanes[li].phrase) : nullptr;
    bool part = false;
    if (ph) planPhrasePrint(*ph, g.lanes[li], plan, thinCut(g, li, ph));   // a phrase lane keeps its phrase, every hit of it but what THIN rests (design 15)
    else {
        const AudioHold hold(engine_);   // the ring is the audio interrupt's: read it whole
        const int32_t now = ring ? ring->lastStep() : -1;
        const int32_t last = holds_.heardTo >= 0 && holds_.heardTo < now ? holds_.heardTo : now;   // (a tap: as it was when the dot went down)
        const bool toCome = !again && (heardFrom(g.lanes[li]) == SRC_WORLD || heardFrom(g.lanes[li]) == SRC_FOLLOW);   // (a World's hits of the step just read are not decided yet: up to the one before)
        if (last >= 0) planPrint(*ring, gi, li, g.bars * cap::kStepsPerBar, g.lanes[li].gate, plan, last - toCome);
        else plan.hits = 0;
        part = last >= 0 && ring->heard(gi) - (now - last) - toCome < g.bars * cap::kStepsPerBar;
    }
    if (part) { say(Toast::PrintWantsAPass, gi + 1); return; }   // (the steps not heard yet would go)
    if (!plan.hits) {
        say(laneMuted(pj_, tp_, li) ? Toast::LaneIsMuted : Toast::LanePlayedNothing, li + 1);
        return;
    }
    const bool worlds = heardFrom(g.lanes[li]) == SRC_WORLD;   // (the print turns it to steps)
    Str<40> lab;
    lab.add("PRINT LANE ").num(li + 1);
    undo_.name(lab.c_str());
    int nOld = 0;   // the lane's locks as they are
    for (int i = 0; i < g.nLocks; ++i)
        if (g.locks[i].pos >= stepPos(li, 0) && g.locks[i].pos < stepPos(li + 1, 0)) printed_[nOld++] = g.locks[i];
    const auto laneSum = [&] {
        uint32_t c = crc32(&g.steps[stepPos(li, 0)], sizeof(StepCore) * cap::kMaxSteps, crc32(&g.lanes[li], sizeof(LaneHead)));
        for (int i = 0; i < g.nLocks; ++i) if (g.locks[i].pos / cap::kMaxSteps == li) c = crc32(&g.locks[i], sizeof(StepLock), c);
        return c;
    };
    const uint32_t had = laneSum();
    int lost;
    {
        const AudioHold hold(engine_);   // the sequencer reads the lane's steps and locks: it sees all of it, or none
        const bool chords = ph && ph->kind == (uint8_t)Role::Chord;   // (read before the print: it turns the lane to steps)
        lost = applyPrint(pj_, g, li, plan, printed_, nOld);
        for (int j = 0; chords && j < plan.len; ++j)   // a chord phrase's hits are chords (F02 plays them so): printed as a chord lock each
            if (stepOn(plan.steps[j]) && !setLock(g, stepPos(li, j), (uint8_t)(kLockStep + LS_CHORD), 1)) ++lost;
        tp_.reseat = (uint16_t)(tp_.reseat | 1u << li);
        tp_.reread = (uint16_t)(tp_.reread | 1u << li);   // (the step before read its next step as it was, #456)
    }
    if (worlds) finds_.printed(pj_, gi, li);
    if (!ph && plan.window > plan.len) {   // (a lane holds no more: they come round again)
        say(Toast::PrintedBars, plan.len / cap::kStepsPerBar);
        if (lost) toasts_.then({Toast::PrintedLocksLost, lost});
    }
    else if (lost) say(Toast::PrintedLocksLost, lost);
    else if (had == laneSum()) say(Toast::AlreadySteps);
    else say(ph ? Toast::PhrasePrinted : Toast::LanePrinted, li + 1);
    dirty();
}

void Ui::copyKey() {
    if (ps.shift) {   // SHIFT + C: the whole pattern
        clip_.putPattern(clean(), tp_.pat);   // (a card on the table or a held TEMP stays here)
        say(Toast::PatternCopied, tp_.pat + 1);
    } else {
        clip_.putLane(clean(), tp_.pat, ps.sel);
        holds_.copied = (int8_t)ps.sel;   // (said when C is let go: held, the footer says what the lane keys do)
        if (holds_.verb != Key::Copy || holds_.onLane) sayCopied();
    }
}

void Ui::pasteKey() {
    Str<40> lab;
    if (ps.shift) {   // SHIFT + P: the whole pattern (also into another project)
        if (!clip_.hasPattern()) { say(Toast::NoPatternCopied); return; }
        // Playing, the next Ground waits for its line: a paste that would change nothing here (C, the next Ground, P) is meant for the one that waits
        const int i = tp_.playing && tp_.nextPat >= 0 && clip_.patternIs(clean(), tp_.pat) ? tp_.nextPat : tp_.pat;
        lab.add("PASTE ON GROUND ").num(i + 1);
        undo_.name(lab.c_str(), true);   // (the song's phrases, and sounds for lanes that had none)
        Pasted got;
        uint16_t under[kTableSlots * cap::kCardMoves];
        {
            const AudioHold hold(engine_);   // the sequencer reads the steps and their locks: it sees all of the Ground, or none
            tp_.cards.unbase(pj_);
            got = pasteGround(pj_, i, clip_.pattern(), under, tp_.cards.phrasesUnder(under, (int)(sizeof(under) / sizeof(under[0]))));
            for (int l = 0; l < kLanes; ++l) if (got.took >> l & 1) laneSoundGoes(tp_, l);
            tp_.cards.rebase(pj_);
        }
        groundCame(i);
        if (!got.phrases) say(Toast::PhraseTableFull);
        else if (!got.effects) say(Toast::PastedEffectsFull);
        else if (got.other) say(Toast::PastedSoundsDiffer);
        else say(Toast::PastedToPattern, i + 1);
        return;
    }
    if (clip_.hasStep()) { say(Toast::StepIsCopied); return; }
    if (!clip_.hasLane()) { say(Toast::NothingCopied); return; }
    const bool next = tp_.playing && tp_.nextPat >= 0 && clip_.laneIs(clean(), tp_.pat, ps.sel);   // (as the Ground's: the lane it came from is not the one meant)
    Ground& g = next ? pj_.grounds[tp_.nextPat] : pattern();
    lab.add("PASTE ON LANE ").num(ps.sel + 1);
    if (next) lab.add(" OF GROUND ").num(tp_.nextPat + 1);
    undo_.name(lab.c_str(), true);
    bool all, found = true;
    uint16_t under[kTableSlots * cap::kCardMoves];
    {
        const AudioHold hold(engine_);   // (as above: the lane whole; its sound stays the lane's)
        all = pasteLane(g, ps.sel, clip_.lane(), sound());
        if (const Phrase& ph = clip_.lane().phrase; ph.id) {
            const uint16_t id = bringPhrase(pj_, ph, under, tp_.cards.phrasesUnder(under, (int)(sizeof(under) / sizeof(under[0]))));
            if (id) g.lanes[ps.sel].phrase = id;
            else found = false;
        }
    }
    if (!found) say(Toast::PhraseTableFull);
    else if (!all) say(Toast::PastedLocksLost);
    else if (next) say(Toast::PastedToLaneOf, tp_.nextPat + 1, ps.sel + 1);
    else say(Toast::PastedToLane, ps.sel + 1);
}

void Ui::clearKey() {
    if (ps.shift) { say(Toast::UndoIsS); return; }   // (this key only erases)
    LaneHead& ln = lane();
    if (!laneHasContent(ps.sel)) {   // nothing to take, so the undo stays: after a hold it is the whole pattern
        say(Toast::LaneEmpty, ps.sel + 1);
        return;
    }
    Str<40> label;
    label.add("LANE ").num(ps.sel + 1).add(" EMPTIED");
    for (int i = 0; i < kMaxSteps; ++i) setStepOn(step(ps.sel, i), false);
    std::atomic_signal_fence(std::memory_order_seq_cst);   // (the steps first: none of those that waited under a rhythm is heard on the way)
    lanePlays(ln, SRC_STEPS);
    ln.over = 0;
    ln.rests = 0;
    tp_.reseat = (uint16_t)(tp_.reseat | 1u << ps.sel);
    undo_.name(label.c_str());
    say(Toast::LaneEmptied, ps.sel + 1);
}

// The open lock's step loses its locks
void Ui::clearStepLocks() {
    const int pos = lockPos();
    if (pos < 0) { ps.closeLock(); return; }   // the sequencer switched pattern since settle(): the lock went with it (#57)
    int first = 0;
    const int n = findLocks(pattern(), pos, &first);
    {
        const AudioHold hold(engine_);   // (the pool shifts under the sequencer)
        clearLocks(pattern(), pos);
    }
    if (n) say(n > 1 ? Toast::LocksCleared : Toast::LockCleared, n);
    else say(Toast::NoLocksOnStep);
}

// Nine dots and the small ring, twice: every lane loses its rhythm, its tapped steps and whatever the steps held. The lanes keep their sounds, levels and mutes.
void Ui::emptyPattern() {
    Ground& p = pattern();
    bool any = false;
    for (int l = 0; l < kLanes; ++l) any = any || p.lanes[l].euK || laneHasContent(l);
    if (!any) {   // the undo stays: a second hold must not lose what the first one took
        say(Toast::PatternEmpty, tp_.pat + 1);
        return;
    }
    Str<40> lab;
    lab.add("GROUND ").num(tp_.pat + 1).add(" EMPTIED");
    undo_.name(lab.c_str());   // (one undo brings it back)
    {
        const AudioHold hold(engine_);   // (its locks go: the pool shifts under the sequencer)
        for (int l = 0; l < kLanes; ++l) emptyLane(l);
    }
    say(Toast::PatternEmptied, tp_.pat + 1);

}

// ---------------------------------------------------------------------------------------------------------------------------------
// the card

void Ui::letAskGo() {
    if (ask_ == Ask::None) return;
    ask_ = Ask::None;
    toasts_.drop();
    dirty();
}

// True on the second press; the first says `question` and waits.
bool Ui::confirmed(Ask what, int on, Toast question, const char* name) {
    const uint32_t now = clock_.nowMs();
    const bool open = ask_ == what && askOn_ == on && now - askAt_ < kAskMs && toasts_.holds(askAt_ + kAskMs);   // (another message took its place, a controller's say: it is asked again)
    if (open && now - askAt_ < (what == Ask::Forget ? kForgetBounceMs : kBounceMs)) return false;   // a bounce of the press that asked (longer where UNDO does not reach: two quick taps are no answer)
    if (open) { ask_ = Ask::None; return true; }
    ask_ = what;
    askOn_ = on;
    askAt_ = now;
    say(question, name);
    toasts_.hold(now + kAskMs);
    return false;
}

// The project is another song: what the panel held of the last one goes.
void Ui::otherSong() {
    keysRec_ = 0;
    turned_ = KeysAre::Lanes;
    memset(keys_.octave, 0, sizeof(keys_.octave));
    sourceMode_.otherSong();
    worldMode_.otherSong();
    slotPages_.otherSong();
    browser_.forget();
    throwsOver();
    exportSess_.setSong(pj_.rowLen ? kRowSong : 0);   // (EXPORT makes the song when there is one, design 13.1)
    ps.closeLock();
    ensurePage();
    fixPage();
}
void Ui::songLanded(bool asLeft) {
    morph_.clear();
    takeKept_ = takeLost_ = takeSlots_ = 0;
    syncLoaded();
    undo_.beside.ground = 0;
    otherSong();
    markSaved();
    if (asLeft) markEdited();
    undo_.beside.notes = undo_.beside.slot < 0 || undo_.beside.apart ? notesMark(pj_) : 0;
    songCame();
}
void Ui::songTurnedBack() {
    morph_.clear();
    otherSong();
    songCame();
}

// A Ground (EXPORT's PATTERN knob; songs left the model at the flip) to files: the work goes on in tick(), a slice at a time
void Ui::exportSong() {
    if (tp_.playing && exportSess_.kind() != EXPORT_MIDI) stop();   // (a MIDI file is worked out to the side, and what plays plays on)
    lightsOut();
    exportSess_.setSong(projectMode_.exportSong());   // (the song, with no row left: Ground 1)
    if (!exportSess_.start()) {
        say(exportSess_.note());
        return;
    }
    dirty();
}

// What a project that has just arrived needs
// The song in memory goes for another (UNDO brings it back as it is, with its Ground): the cards and TEMP leave it first, so none of it reaches the next.
void Ui::songLeaves() {
    morph_.clear();
    settleKitSwap(pj_, tp_, engine_);
    tempEnds(pj_, tp_, engine_);
    takeHits();
    if (takeHas() || tp_.draft.n) keepTake();   // (it stays with the song it was played into)
    takeKept_ = takeLost_ = takeSlots_ = 0;
    {
        const AudioHold hold(engine_);   // (what UNDO brings back is the project's own knobs, with the cards as they sit on those)
        TempOverlay at(pj_, tp_.temp, tp_.pat);
        hand_.knobs().leave(at);
        songKitHome(pj_, tp_);   // (and its own sounds, not a slot's kit)
    }
    undo_.leaves(tp_.pat);
    performersHome(pj_, tp_, engine_);
}

void Ui::songLoaded(bool asLeft) {
    engine_.stopAllSound();
    tp_.song.match = 0;   // (a song loaded while stopped plays as it was saved)
    tp_.song.loud = tp_.song.set = 0;
    tp_.song.fresh = (uint8_t)(tp_.song.fresh + 1);
    tp_.pat = 0;   // (a song begins on its first Ground, wherever the last one was left)
    rowMode_.songLoaded();
    tp_.nextPat = -1;
    songLanded(asLeft);
    if (ps.mode == Mode::ProjectM) setMode(Mode::Play);   // the song is what comes next: HOME, where PLAY is the next press
}

// What is wrong with the card, said when it is found out and not again at every stop
void Ui::cardNews(Toast why) {
    cardSaid_ = why;
    keepFailed_ = false;
    if (why != Toast::None) { say(why); return; }
    songs_.onTape();   // (it may be another card, with another song in the slot this one came from: #1967)
    undo_.settled();
    keepDue_ = true;   // the card is back: it gets what it missed, and nothing if it has the song
    keepAt_ = clock_.nowMs();
    if (!listsRead_) readLate();
}

void Ui::startedOn(const WorkPlace& at) {
    static_assert(kCardSlots <= INT8_MAX, "Beside::slot holds every one");
    const bool row = at.slot >= kDemoRow && at.slot < kCardSlots;   // (the file may be damaged)
    if (row && at.slot >= 0) cardSlots_.look(at.slot);
    undo_.beside.slot = !row || (at.slot >= 0 && !cardSlots_.has(at.slot)) ? kNoSlot : at.slot;
    undo_.beside.tape = cardSlots_.tape(undo_.beside.slot);
    if (at.slot < 0 && at.slot >= kDemoRow)   // one of the firmware's own: an update may have moved its row, and its name stays
        for (int row = kDemoRow; row < 0; ++row) if (!strcmp(factoryProjectName(row - kDemoRow), pj_.name)) undo_.beside.slot = row;
    undo_.beside.notes = at.apart && (!at.edited || at.nudged) ? notesMark(pj_) : 0;   // (0 there: it has notes the saved one has not)
    markSaved();
    keptMark_ = playMark_ = undo_.beside.mark;
    undo_.beside.apart = at.apart;
    kept_ = {undo_.beside.slot, at.edited, at.apart, at.nudged};
    if (at.edited) markEdited();
    songs_.begins();
    undo_.start();
    songCame();
}

void Ui::keepPlaying(uint32_t now) {
    if (!card_.keepsPlaying() || now - touchedAt_ < kKeepMs || now - playKeepAt_ < kKeepPlayingMs) return;
    playKeepAt_ = now;
    songs_.knowsTape();
    const Project& song = clean();
    const uint32_t mark = projectMark(song);
    if (mark == playMark_) return;
    if (card_.keepPlaying(song, place(song, mark))) {
        playMark_ = mark;
        keptMark_ = ~mark;   // the files are changing under what the last stop kept: the next stop writes, whatever became of this
    }
}

void Ui::lookUnsaved(uint32_t now) {
    if (!unsavedDue_ || now - touchedAt_ < kKeepMs) return;
    unsavedDue_ = false;
    if (edited() == unsaved_) return;
    unsaved_ = !unsaved_;
    dirty();
}

void Ui::keepWork(uint32_t now) {
    const bool open = temp_.byHand() || tempPending(tp_.temp) || kitPending(tp_.kit) || recSess_.status().state == REC_TAKING;   // (a recorder that waits for a sound, or has a take that waits for the hand, may do so all evening: #1993)
    if (tp_.playing || open) {
        if (!open) keepPlaying(now);
        keepDue_ = true;
        keepAt_ = now;
        return;
    }
    if (!keepDue_ || now - keepAt_ < kKeepMs) return;
    keepDue_ = false;
    songs_.knowsTape();
    const Project& song = clean();
    const uint32_t mark = projectMark(song);
    const WorkPlace at = place(song, mark);
    if (mark == keptMark_ && at.slot == kept_.slot && at.bits() == kept_.bits()) return;
    if (card_.keepWork(song, at)) {
        keptMark_ = playMark_ = mark;
        kept_ = at;
        keepFailed_ = false;
    } else if (const Toast why = card_.cardProblem(); why != Toast::None && why != cardSaid_ && !keepFailed_) {
        keepFailed_ = true;
        say(why == Toast::CardFull ? why : Toast::WorkNotKept);
    }
}

// The song's name, if no slot has it; else with the first number from 2 that none has (PORCH LIGHT, PORCH LIGHT 2, PORCH LIGHT 3).
void Ui::copyName(const char* of, Str<16>& out) const {
    const auto taken = [&](const char* name) {
        SlotInfo si;
        for (int i = 0; i < kCardSlots; ++i) if (cardSlots_.info(i, si) && !strcmp(si.name, name)) return true;
        return false;
    };
    out.add(of);
    if (!taken(out.c_str())) return;
    int stem = out.size();   // the name without the number it may have already
    while (stem > 0 && out.s[stem - 1] >= '0' && out.s[stem - 1] <= '9') --stem;
    if (stem == out.size() || stem < 2 || out.s[stem - 1] != ' ') stem = out.size(); else --stem;
    for (int n = 2; n <= kCardSlots + 1; ++n) {
        Str<8> tail;
        tail.ch(' ').num(n);
        out.clear();
        for (int k = 0; k < stem && k < (int)sizeof(pj_.name) - 1 - tail.size(); ++k) out.ch(of[k]);
        out.add(tail.c_str());
        if (!taken(out.c_str())) return;
    }
}

void Ui::saveSlot() {
    const bool pick = slot_ < 0;
    if (pick) {   // on one of the firmware's own: a song goes to the first empty slot
        int to = 0;
        while (to < kCardSlots && cardSlots_.has(to)) ++to;
        if (to == kCardSlots) { say(Toast::NoEmptySlot); return; }
        slot_ = to;
    }
    int i = slot_;
    SlotInfo there;
    songs_.leftEnds(true);   // (it may be on its way to this slot)
    cardSlots_.look(i);   // (it may not have answered when the card came back)
    const bool other = (i != undo_.beside.slot || !onItsTape()) && cardSlots_.info(i, there);   // another song is in that slot
    if (other && !confirmed(Ask::Save, i, Toast::AgainReplaces, there.name)) return;
    writeTake();   // (what is being recorded is in the song that is saved)
    SlotInfo prev;
    const bool had = cardSlots_.info(i, prev);
    char was[sizeof(pj_.name)];
    memcpy(was, pj_.name, sizeof(was));
    Str<16> name;
    // a song keeps its name wherever it goes; a copy beside one of that name gets a number
    if (pj_.name[0] && strcmp(pj_.name, "PROJECT")) { if (had) name.add(pj_.name); else copyName(pj_.name, name); }
    else if (had) name.add(prev.name);
    else name.add("PROJECT ").num(i + 1);
    memset(pj_.name, 0, sizeof(pj_.name));
    memcpy(pj_.name, name.c_str(), name.size() < (int)sizeof(pj_.name) - 1 ? (size_t)name.size() : sizeof(pj_.name) - 1);
    if (tp_.song.loud) pj_.loud = tp_.song.loud;   // (it has played long enough, with all its lanes, to know)
    while (!card_.saveSlot(i, clean())) {
        const Toast why = cardFailure();
        do ++i; while (i < kCardSlots && cardSlots_.has(i));
        if (!pick || why != Toast::SlotNotOurs || i >= kCardSlots) {
            memcpy(pj_.name, was, sizeof(was));   // (no slot has it under the new one)
            say(why);
            return;
        }
        slot_ = i;   // (nobody chose the slot that had something else in it)
    }
    cardSlots_.refresh(i);
    undo_.beside.slot = i;
    undo_.beside.tape = cardSlots_.tape(i);
    undo_.beside.apart = false;
    markSaved();
    undo_.saved(i);
    say(had ? Toast::OverwroteSlot : Toast::SavedToSlot, i + 1);
}

void Ui::copySlot() {
    SlotInfo si;
    if (projectMode_.sub() != 0 || slot_ < 0) { say(Toast::PickASlotFirst); return; }
    if (!cardSlots_.info(slot_, si)) { say(Toast::SlotEmpty, slot_ + 1); return; }
    tape_ = slot_;
    say(Toast::SongCopied, si.name);
}

void Ui::pasteSlot() {
    SlotInfo si;
    if (projectMode_.sub() != 0) { say(Toast::PickASlotFirst); return; }
    if (tape_ < 0 || !cardSlots_.info(tape_, si)) { say(Toast::NoSongCopied); return; }
    int to = slot_ >= 0 ? slot_ : 0;
    if (cardSlots_.has(to)) for (to = 0; to < kCardSlots && cardSlots_.has(to); ) ++to;
    if (to == kCardSlots) { say(Toast::NoEmptySlot); return; }
    card_.busy(Toast::Loading);
    int missing = 0;
    Project& copy = card_.draft();   // (before the read, which is in the same place)
    const Project* read = card_.peekSlot(tape_, missing);
    if (!read) { songs_.saysUnread(tape_); return; }
    if (read != &copy) copy = *read;
    Str<16> name;
    copyName(si.name, name);
    memset(copy.name, 0, sizeof(copy.name));
    memcpy(copy.name, name.c_str(), name.size() < (int)sizeof(copy.name) - 1 ? (size_t)name.size() : sizeof(copy.name) - 1);
    if (!card_.saveSlot(to, copy)) { say(cardFailure()); return; }
    slot_ = to;
    cardSlots_.refresh(to);
    if (missing) say(Toast::SamplesMissing, missing);
    else say(Toast::SavedToSlot, to + 1);
    dirty();
}

// CLEAR on a slot asks, and again deletes. What was there stays in memory for one undo: the card keeps no copy, because a rename is the two directory writes the
// saves stay away from. The copy takes the undo's place only once the slot has gone, so a refused delete leaves the undo that was waiting.
void Ui::deleteSlot() {
    if (projectMode_.sub() != 0) { say(Toast::PickASlotFirst); return; }
    const int i = slot_;
    if (i < 0) { say(Toast::PickASlotFirst); return; }
    SlotInfo si;
    const uint32_t now = clock_.nowMs();
    if (!cardSlots_.info(i, si)) {
        if (now - deleteAskedAt_ < 400) return;   // a bounce of the press that deleted: what that said stays
        say(Toast::SlotEmpty, i + 1);
        return;
    }
    if (deleteAsked_ != i || now - deleteAskedAt_ >= kDeleteAskMs) {
        deleteAsked_ = i;
        deleteAskedAt_ = now;
        deleteUnread_ = false;
        say(Toast::TakeAgain, si.name);
        toasts_.hold(now + kDeleteAskMs);
        dirty();
        return;
    }
    if (now - deleteAskedAt_ < 400) return;   // a bounce of the press that asked
    card_.busy(Toast::Deleting);
    int missing = 0;
    const Project* copy = deleteUnread_ ? nullptr : card_.peekSlot(i, missing);
    const bool fellBack = copy && card_.loadFellBack();
    if (!copy && !deleteUnread_) {            // no copy, no undo: one more press, knowing that
        deleteUnread_ = true;
        deleteAskedAt_ = now;
        say(Toast::DeleteUnreadable);
        dirty();
        return;
    }
    deleteAsked_ = -1;
    dirty();
    deleteAskedAt_ = now;
    if (!card_.deleteSlot(i)) {
        say(Toast::SlotNotDeleted, i + 1);
        return;
    }
    cardSlots_.refresh(i);
    if (undo_.beside.slot == i) undo_.beside.slot = kNoSlot;   // what is in memory stays, and no longer has a place on the card
    if (copy) {
        Str<40> lab;
        lab.add("DELETE OF SLOT ").num(i + 1);
        undo_.deleted(lab.c_str(), i, copy);
    } else undo_.deleted("", i, nullptr);
    if (missing) say(Toast::UndoLosesSamples, missing);   // what the undo cannot bring back is the news, not the delete
    else if (fellBack) say(Toast::UndoBringsOlderSave);
    else say(Toast::SlotDeleted, i + 1);
}

// ---------------------------------------------------------------------------------------------------------------------------------
// undo

void Ui::undo(bool again) {
    if (temp_.byHand()) { say(Toast::LetGoOfTemp); return; }
    if (!again && callOff()) return;
    if (kitPending(tp_.kit)) { say(Toast::KitLanding); return; }   // (it would land over the redo)
    if (undo_.away()) { undoDue_ = again ? DueRedo : DueUndo; return; }
    undoNow(again);
}

bool Ui::callOff() {
    if (!tp_.playing) return false;
    core::Landing l{};
    int8_t ground = -1;
    bool found;
    {
        const AudioHold hold(engine_);   // (nothing lands while it is looked for)
        found = app::callOff(tp_, l);
        if (!found && tp_.nextPat >= 0) {
            ground = tp_.nextPat;
            tp_.nextPat = -1;
        }
        if (found) {   // the marks on the screen: what still waits for the bar
            for (BarWait& w : cardWait_) w = BarWait();
            chordWait_ = BarWait();
            tp_.due.each([&](const core::Landing& d) {
                if (d.grid != core::LandGrid::Bar) return;
                CardDef own;
                const CardDef* c = d.kind == core::LandKind::CardLand ? cardOf(pj_, d.v, own) : nullptr;
                if (c && c->slot != CardSlot::None) cardWait_[(int)c->slot] = barWait(d.v);
                if (d.kind == core::LandKind::CardLift && d.a < kTableSlots) cardWait_[d.a] = barWait(d.v ? d.v : tp_.cards.idAt((CardSlot)d.a), true);
                if (d.kind == core::LandKind::Chord) chordWait_ = barWait((uint16_t)((d.a & ~core::kChordTapBorrow) + 1));
            });
        }
    }
    if (ground < 0 && !found) return false;
    if (found) undo_.noneWait();   // (what still waits lands under the plain words)
    if (!undo_.away()) {   // what the same press did besides goes with it
        undo_.ready();
        const AudioHold hold(engine_);
        if (undo_.besidePost() && undo_.still()) undo_.undo();
    }
    if (ground >= 0) { say(Toast::StayingOn, tp_.pat + 1); fixPage(); dirty(); return true; }
    if (l.flags & core::kLandRec && takeWaits_) --takeWaits_;
    if (l.kind == core::LandKind::KitSwap) browseMode_.kitCalledOff();
    Str<40> name;
    landName(name, l);
    say(Toast::CalledOff, name.c_str());
    dirty();
    return true;
}

void Ui::landName(Str<40>& name, const core::Landing& l) const {
    CardDef own;
    switch (l.kind) {
        case core::LandKind::MuteFlip: case core::LandKind::MuteSet: name.add("MUTE OF LANE ").num(l.a + 1); break;
        case core::LandKind::Chord: name.add("CHORD ").add(chordName(l.a & ~core::kChordTapBorrow)).add(l.a & core::kChordTapBorrow ? " BORROWED" : ""); break;
        case core::LandKind::KitSwap: name.add("KIT"); break;
        case core::LandKind::Fill: name.add("FILL"); break;
        default: {
            const uint16_t id = l.kind == core::LandKind::CardLand ? l.v : l.a < kTableSlots ? tp_.cards.idAt((CardSlot)l.a) : kNoCard;
            if (const CardDef* c = cardOf(pj_, id, own)) name.add(c->name);
            break;
        }
    }
}

void Ui::songSays(const TakeHit& h, bool again) {
    if (h.e.what.kind != core::LandKind::MuteSet || !h.wasSel) return;
    const uint16_t bit = (uint16_t)(1u << h.e.what.a);
    const AudioHold hold(engine_);
    if (again) tp_.songMutes = (uint16_t)(tp_.songMutes & ~bit);
    else if (!(tp_.songMutes & bit)) {   // (else the song has said more since)
        tp_.songMutes = (uint16_t)(tp_.songMutes | bit);
        tp_.songMuted = (uint16_t)(h.was ? tp_.songMuted | bit : tp_.songMuted & ~bit);
    }
}

// A chord, a FILL and a mute that only took the song's place changed no byte of the project, so the journal has no gesture of theirs. The later of
// such a change and the journal's last gesture is what goes back; of two that come again, the earlier.
bool Ui::takeAlone(const Undo::Tag* top, bool again) {
    const TakeHit* h = again ? take_.next() : take_.last();
    const MoveTake& turns = hand_.moves;
    if (again ? turns.gone() && (!h || turns.nextWhen() <= take_.nextWhen()) && (!top || turns.nextWhen() <= top->opened)
              : turns.some() && (!h || turns.lastWhen() > take_.lastWhen()) && (!top || turns.lastWhen() >= top->opened)) {
        SongKnob k;
        {
            const AudioHold hold(engine_);
            TempOverlay at(pj_, tp_.temp, tp_.pat);
            k = hand_.turnBack(again, at);
        }
        say(again ? Toast::Redone : Toast::Undone, knobWords(pj_, k).knob.c_str());
        dirty();
        return true;
    }
    if (!h) return false;
    if (top && h->landed > top->from && h->landed <= top->landed) return false;   // (it goes with its gesture: takeTurn)
    if (top && (again ? top->opened < take_.nextWhen() : top->opened > take_.lastWhen())) return false;
    const TakeHit one = *h;
    if (again && one.landed && !(one.e.what.kind == core::LandKind::MuteSet && one.wasSel)) return false;   // (its gesture cannot come again)
    if (again) take_.again();
    else take_.back();
    songSays(one, again);
    Str<40> name;
    landName(name, one.e.what);
    say(again ? Toast::Redone : Toast::Undone, name.c_str());
    dirty();
    return true;
}

void Ui::takeTurn(const Undo::Tag& t, bool again) {
    while (take_.has(t.from, t.landed, again)) {
        const TakeHit one = again ? *take_.next() : *take_.last();
        if (again) take_.again();
        else take_.back();
        songSays(one, again);
    }
}

// The Grounds the sequencer does not read before its next change of Ground but one: not the playing one, the queued one, or the row's next.
uint32_t Ui::idleGrounds() const {
    uint32_t busy = 1u << (tp_.pat < kGrounds ? tp_.pat : 0);
    if (const int next = tp_.nextPat; next >= 0 && next < kGrounds) busy |= 1u << next;
    if (tp_.songPlaying && pj_.rowLen) busy |= 1u << pj_.row[tp_.playRow + 1 < pj_.rowLen ? tp_.playRow + 1 : 0].ground;
    return ((1u << kGrounds) - 1) & ~busy;
}

void Ui::undoNow(bool again) {
    keysRec_ = 0;
    kitSettles();   // (the locks a kit took go back with it)
    if (undoDevice(again)) return;
    undo_.ready();
    const Undo::Tag* top = again ? undo_.next() : undo_.top();
    if (tp_.playing && songOn()) {   // recording: the take is not in the song yet, and goes on
        takeHits();
        if (takeAlone(top, again)) return;
        if (top && (tp_.draft.on ? top->opened <= takeFrom_ : takeHas() && (top->kind == Undo::Kind::Song || top->song))) { say(Toast::StopToType); return; }
    }
    if (!top) { say(again ? Toast::NothingToRedo : Toast::NothingToUndo); return; }
    const Undo::Tag t = *top;
    const bool song = t.kind == Undo::Kind::Song;
    if (!again && song && (onCables() || onTaught())) {   // the device's pages: what is not theirs is asked about, before a whole song goes
        if (!confirmed(Ask::Song, undo_.undos() * 2, (onCables() ? wiresBack_ : goneBack_) ? Toast::UndoOlder : Toast::UndoNotThat, t.name.c_str())) return;
    }
    if (song && songs_.turnsBack(t, again)) return;   // the other song is still beside this one: they change places on the bar line, playing
    if (song && tp_.playing) {   // (as a load does, but nobody asked for a load: the music stops on the second press)
        if (!confirmed(Ask::Song, undo_.undos() * 2 + again, again ? Toast::RedoAgainStops : Toast::UndoAgainStops, t.name.c_str())) return;
        stop();
    }
    if (!song && !again && tp_.playing) {   // one press too many, and something set minutes ago jumps in front of everybody
        const uint32_t now = clock_.nowMs();
        oldGoesOn_ = oldGoesOn_ && now - oldAt_ < kOldGoesOnMs;
        if (!oldGoesOn_ && now - t.at >= kOldMs) {
            if (!confirmed(Ask::Song, undo_.undos() * 2, Toast::UndoOlder, t.name.c_str())) return;
            oldGoesOn_ = true;
        }
        oldAt_ = now;
    }
    if (song) songs_.goes();
    if (song) kitHome();
    if (song) {
        engine_.quiet();
        morph_.clear();   // (as a load does)
        if (temp_.byPedal()) tempEnds(pj_, tp_, engine_);
    }
    temp_.theirs(pj_, groundNow(), [this](uint32_t off) { morph_.drop(pj_, groundNow(), off); });
    uint32_t later = idleGrounds();
    if (temp_.byPedal())   // (a Ground it still holds a value on goes back with the first part)
        for (int i = 0; i < tp_.temp.n; ++i)
            if (const uint32_t g = (uint32_t)parts::groundOf(tp_.temp.e[i].off); g < (uint32_t)kGrounds) later &= ~(1u << g);
    if (t.kind == Undo::Kind::Delete && !card_.saveSlot(t.slot, undo_.gone())) {   // the only copy there is: it can be tried again
        say(card_.cardProblem() != Toast::None ? card_.cardProblem() : Toast::NotUndone);
        return;
    }
    int16_t sample[kSounds];
    uint8_t phrase[kLanes];
    uint32_t before[kLanes];
    laneMarks(before);
    uint8_t seat[kLanes];
    for (int i = 0; i < kLanes; ++i) seat[i] = seatOf(pattern().lanes[i]);
    for (int i = 0; i < kSounds; ++i) sample[i] = (int16_t)laneSample(i);
    for (int i = 0; i < kLanes; ++i) phrase[i] = pattern().lanes[i].phrase;
    {
        const AudioHold hold(engine_);   // (the audio interrupt sees all of it as it was, or as it is)
        if (!undo_.still()) { undoDue_ = again ? DueRedo : DueUndo; return; }   // (something landed since it was compared: once more, next pass)
        {
            const PedalHome home(pj_, tp_.temp, groundNow());
            hand_.knobs().aside();   // (what goes back is the project's own, not what the song has set it to)
            if (again) { undo_.redo(later); undo_.redone(clock_.nowMs()); }
            else undo_.undo(later);
            if (song) { landingsGone(tp_); tp_.knobs.n = 0; }
            else hand_.knobs().back();
            if (t.song && tp_.playing) songTurns(t, again);
        }
        tp_.reread = (1u << kLanes) - 1;   // (the step before read each lane's next step as it was, #456)
        for (int i = 0; i < kLanes; ++i) if (seatOf(pattern().lanes[i]) != seat[i]) tp_.reseat = (uint16_t)(tp_.reseat | 1u << i);   // (all of it is back at once, and in or out of a World goes with it)
    }
    undo_.rest([this](auto&& back) { const AudioHold hold(engine_); back(); });
    if (tp_.playing) takeTurn(t, again);
    // what follows from the project, outside it
    for (int i = 0; i < kSounds; ++i) if (laneSample(i) != sample[i]) browser_.clearLaneFolder(i);   // (back in the sample's own folder)
    browser_.clearStepMoved();
    if (song) {
        browser_.forget();
        engine_.stopAllSound();
        throwsOver();
        tp_.pat = (int)undo_.beside.ground;
        tp_.nextPat = -1;
        ps.closeLock();
        songCame();
    } else if (tp_.playing) {
        for (int i = 0; i < kLanes; ++i)   // (a phrase is taken on the bar line: this lane would be silent until then)
            if (pattern().lanes[i].phrase != phrase[i]) tp_.landings.push(core::Landing{core::LandKind::PhraseNow, core::LandGrid::Step, (uint8_t)i, 0, 0});
    }
    engine_.wavesChanged();
    if (const SliceMap* m = shownSlices()) soundMode_.fixSel(m->count);
    ensurePage();
    fixPage();
    if (t.kind == Undo::Kind::Delete) cardSlots_.refresh(t.slot);
    songs_.onTape();   // an undo can lead to a slot that has since gone
    undo_.settled();
    finds_.undone(pj_, again);
    toldLane(t, again, before);
    if (temp_.byPedal()) morphTo(morphAt_);   // (from the homes as they are now)
    dirty();
}

// The whole song went back or came again under a run, and the music goes on: what played before the change does from the next bar line, or the song
// that came again. Nothing did (it was made stopped): the song that is back plays from its start, if a song plays. Audio held.
void Ui::songTurns(const Undo::Tag& t, bool again) {
    const bool on = tp_.songPlaying || tp_.rowNext == RowNext::Song;
    if (!on && (!again || t.was == RowNext::None)) return;   // (a Ground loops, and does not read the song)
    const RowNext to = again || t.was == RowNext::None ? RowNext::Song : t.was;
    if (to == RowNext::Loop && !tp_.songPlaying) { tp_.rowNext = RowNext::None; return; }   // (it had not begun)
    tp_.rowNextAt = to == RowNext::Loop ? t.wasAt : again || t.was == RowNext::None ? 0 : t.wasAt;
    tp_.jumpTo = -1;
    if (!pj_.rowLen && to != RowNext::Loop) tp_.rowNextAt = tp_.pat;   // (a Ground that looped is the one to go back to, not the Round's)
    tp_.rowNext = pj_.rowLen ? to : RowNext::Loop;
}

// What each lane is, in a number: its sound, and its head on the Ground on show.
void Ui::laneMarks(uint32_t* out) const {
    static_assert(kSounds == kLanes, "a lane owns its sound");
    for (int i = 0; i < kLanes; ++i) {
        const uint32_t h = markBytes(0x811c9dc5u, (const uint8_t*)&pj_.sounds[i], sizeof(Sound));
        out[i] = markBytes(h, (const uint8_t*)&pattern().lanes[i], sizeof(LaneHead));
    }
}

void Ui::toldLane(const Undo::Tag& t, bool again, const uint32_t* before) {
    uint32_t now[kLanes];
    laneMarks(now);
    int lane = -1, changed = 0;
    for (int i = 0; i < kLanes; ++i) if (now[i] != before[i]) { lane = i; ++changed; }
    Str<40> what;
    if (changed == 1 && !t.song) {
        toasts_.flash(lane, clock_.nowMs());
        if (!strstr(t.name.c_str(), "LANE")) what.add("LANE ").num(lane + 1).ch(' ');   // (a name may say it already: MUTE OF LANE 3)
    }
    what.add(t.name.c_str());
    if (t.name.empty()) say(again ? Toast::RedoneOne : Toast::UndoneOne);
    else say(again ? Toast::Redone : Toast::Undone, what.c_str());
}

// ---------------------------------------------------------------------------------------------------------------------------------
// the bottom keys

void Ui::pressLayer(int i) {
    if (onKnock()) { if (!ps.shift) knockKey(i); selectLane(i); return; }
    const bool joins = ps.mode == Mode::Fx && !slotPages_.choosing() && !ps.lockOn && lanesHeld_ >> ps.sel & 1;   // (another key on top: the effect on show is the one they turn together)
    if (ps.mode == Mode::Mixer || ps.mode == Mode::Fx) lanesHeld_ |= (uint16_t)(1u << i);
    if (!ps.shift && !keysOnlyPick()) playLane(i);
    if (!joins) selectLane(i);
    else if (!(slotPages_.holders() >> i & 1)) say(Toast::LaneHasNone, slotPages_.desc()->name, i + 1);
}

bool Ui::noteLane() const {   // (a sampler lane too: KEY or CHORD plays its sample over the lane's tonic, C11b)
    return Harmony::followOf(lane(), sound().role) != Follow::Free;   // (AUTO: by the sound's role)
}

// What makes a lane's hits, where its own steps don't.
static bool writesOwn(const LaneHead& h) { return h.under == SRC_STEPS; }
static const char* hitsFrom(uint8_t src) { return src == SRC_PHRASE ? "A PHRASE" : src == SRC_FOLLOW ? "A LANE" : "A RHYTHM"; }

void Ui::stepWritten(const StepCore& st) {
    finds_.tapped(tp_.pat < kGrounds ? tp_.pat : 0, (int)(&st - pattern().steps), stepOn(st));
    if (stepOn(st) && playsOwnSteps(lane()) && thinCut(pattern(), ps.sel).rests(st, (int)(&st - pattern().steps) % kMaxSteps)) say(Toast::ThinRestsIt);
    if (!stepOn(st) || (ownsSteps(lane()) && playsOwnSteps(lane()))) return;
    if (ownsSteps(lane())) say(Toast::StepsUnder, ps.sel + 1);
    else say(Toast::NotOnSteps, hitsFrom(lane().under), ps.sel + 1);
}

void Ui::ownSteps(Ground& g, int l) {
    {
        const AudioHold hold(engine_);
        laneToSteps(g, l);   // (a hit no hand wrote becomes a step on the resting position: the lens reads it so)
    }
    say(Toast::LaneOnSteps, l + 1);
}

// As layerDown sends a lane key, with nothing held: to playLane, noteKey, keysPress or chordKey, which write under REC, or to what does not.
bool Ui::recWritesHere() const {
    if (keysHere()) return !keys_.latch;   // (a key that lights a note writes nothing)
    switch (keysAre()) {
        case KeysAre::Chords: return true;
        case KeysAre::Steps: case KeysAre::Doors: return false;
        case KeysAre::Notes: return ownsSteps(lane());   // (its slices)
        case KeysAre::Lanes: break;
    }
    return !keysOnlyPick() && !(ps.lockOn && PanelState::modeLocksOnPages(ps.mode));
}

// NOTES on a sliced lane: a key is one of its first ten slices
void Ui::noteKey(int i) {
    const bool rec = stepRecording();
    if (taking() && !takeSaid_) { takeSaid_ = true; say(Toast::TapsNotKept); }
    if (recHeld_) recUsed_ = true;
    LiveHit h{(uint8_t)ps.sel, (uint8_t)(tp_.fill ? kLiveAccent : kLiveVel), keyFrame_, keyBlock_, (uint8_t)(rec ? 1 : 0)};
    h.notch = (int8_t)i;
    keyPlays(i, h);
    keyWrites(i, [&](int at) { setStepNotch(pj_, pattern(), ps.sel, at, i); });
}

// A key on NOTES gives the hit that is picked its note, and stopped with REC on it writes one step after another. Else it only plays
template <class F>
void Ui::keyWrites(int i, F&& spell) {
    const bool picked = stepMode_.picked(), steps = !picked && recOn() && !tp_.playing;
    if (!picked && !steps) {
        if (tp_.playing && !stepRecording() && !taking() && !recSaid_) { recSaid_ = true; say(Toast::RecWritesThese); }
        return;
    }
    const int len = lane().len;
    if (len <= 0 || !stepMode_.mine()) return;
    if (!picked && ps.held.on && ps.held.note) noteDone();   // (the next key before this one is up)
    int at = ps.cursor % len;
    if (!picked && ps.wrote.is(ps.sel, tp_.pat, at) && stepOn(step(ps.sel, at))) at = (at + ps.wrote.steps) % len;
    undo_.begin(clock_.nowMs());
    undo_.name("NOTE");
    if (lane().under == SRC_EUCLID) ownSteps(pattern(), ps.sel);   // (what it dealt is steps now)
    StepCore& st = step(ps.sel, at);
    if (!stepOn(st)) { flipStep(pj_, pattern(), ps.sel, at); st.gate = lane().gate; }   // (not the length of a note taken off there before)
    spell(at);
    stepWritten(st);
    if (!picked) {
        ps.held.start(i, at, clock_.nowMs());   // (held, the knobs and the arrows are this note's)
        ps.held.note = true;
    }
    ps.cursor = at;
    ps.stepPage = at / 8;
    dirty();
}

void Ui::noteDone() {
    const PanelState::Hold h = ps.held;
    ps.held.off();
    if (ps.cursor == h.idx) ps.wrote = {ps.sel, tp_.pat, h.idx, h.steps};   // (not one the cursor was moved off meanwhile)
}

void Ui::playLane(int i) {
    // fixed velocity (L9), the accent while FILL is held; on the sample the press was stamped (Input::drain via layerDown's block/frame)
    const bool rec = stepRecording();
    if (taking() && !takeSaid_) { takeSaid_ = true; say(Toast::TapsNotKept); }
    else if (!rec && !onWires() && pj_.sounds[i].out.plays == PLAYS_OUT) say(tp_.wires.sends() & wires::kNotes ? Toast::LaneOnlyOut : Toast::LaneOutNoNotes, i + 1);   // (silent here, and why)
    else if (onWires() && !(tp_.wires.sends() & wires::kNotes)) say(Toast::LaneOutNoNotes);   // (it is asked whether the cable is in)
    if (recHeld_) recUsed_ = true;
    keyPlays(i, LiveHit{(uint8_t)i, (uint8_t)(tp_.fill ? kLiveAccent : kLiveVel), keyFrame_, keyBlock_, (uint8_t)(rec ? 1 : 0)});
}

// The notes whose keys are up end; one there is no room to say so for, at the next look
void Ui::keysEnds() {
    for (int i = 0; keysUp_ >> i; ++i) {
        LiveHit h{(uint8_t)ps.sel, 0, 0, 0, 0};
        h.key = (uint8_t)i;
        h.up = true;
        if (keysUp_ >> i & 1 && tp_.live.push(h)) keysUp_ &= (uint16_t)~(1u << i);
    }
}

void Ui::keyPlays(int key, LiveHit h) {
    keysEnds();
    if (h.notch != kLiveBase || Harmony::followOf(pattern().lanes[h.lane], pj_.sounds[h.lane].role) != Follow::Free) {   // (a drum's hit is a step long, however the key is held)
        h.key = (uint8_t)key;
        keysPlay_ |= (uint16_t)(1u << key);
    }
    tp_.live.push(h);
}

// ---- KEYS (app/PlayKeys.h): the lane keys play the lane picked
int Ui::keyOver(int i) const { return PlayKeys::step(pj_.scale, i) + 12 * keysOctave() + (dotsHeld() ? 1 : 0); }
int Ui::keyNote(int i) const { return PlayKeys::step(pj_.scale, i) < 0 ? -1 : PlayKeys::tonic(lane(), sound().role, pj_.key, pj_.scale) + keyOver(i); }
int Ui::keyHeard(int i) const {
    const int note = keyNote(i);
    return note < 0 || lensOf(pj_, lane(), ps.sel) != Follow::InKey ? note : pj_.key + lens::pulled(note - pj_.key, pj_.scale);
}

bool Ui::keysFit(KeysAre k) const {
    switch (k) {
        case KeysAre::Lanes: return true;
        case KeysAre::Steps: return ps.mode == Mode::Step;
        case KeysAre::Notes: return ps.mode == Mode::Notes || (PanelState::modeHasKeys(ps.mode) && !wholeMix());
        case KeysAre::Chords: return onChords();
        case KeysAre::Doors: {
            const worlds::WorldDesc* const d = ps.mode == Mode::World ? worlds::find(pattern().worlds[worldMode_.slot()].type) : nullptr;
            return d && d->lights;
        }
    }
    return false;
}

// Nine dots + STEPS, the fork, I or the wave: the lane keys stay that key's things, and both hands are free. The same again: lanes.
void Ui::turnKeys(KeysAre to) {
    static constexpr Toast kSays[] = {Toast::KeysLanes, Toast::KeysSteps, Toast::KeysOn, Toast::KeysChords, Toast::KeysDoors};
    turnSpent_ = shiftUsed_ = true;
    if (turned_ == to && keysFit(to)) { keysBack(true); return; }
    ps.closeLock();
    if (to == KeysAre::Chords && ps.mode == Mode::Info && !onWires()) harmonyMode_.open(HarmonyMode::HARMONY);   // (from FINDS: I alone goes back from there)
    else if (to == KeysAre::Doors ? ps.mode != Mode::World : !keysFit(to))
        openPlace(viewOf(to == KeysAre::Steps ? Place::Step : to == KeysAre::Notes ? Place::Notes : to == KeysAre::Chords ? Place::Info : Place::World));
    turned_ = keysFit(to) ? to : KeysAre::Lanes;
    say(turned_ == to ? kSays[(int)to] : Toast::NoDoors, ps.sel + 1);
    dirty();
}

// In the order the keys themselves ask (layerDown)
bool Ui::keyName(int i, KeyName& out) const {
    if (muteDown_ || worldHeld() || holds_.verb != Key::Count) return false;
    const KeysAre are = dotsHeld() ? KeysAre::Lanes : keysAre();
    out = KeyName{};
    const auto number = [&](int n, int of) { if (i < of) out.name.num(n + i + 1); };
    if (handHeld()) {
        const uint16_t id = i < cap::kHandSlots ? pj_.hand[i] : 0;
        number(0, cap::kHandSlots);
        out.there = id;
        for (int s = 0; id && s < kTableSlots; ++s) out.on |= tp_.cards.idAt((CardSlot)s) == id;
    } else if (fxDown_) return false;
    else if (infoDown_ || (are == KeysAre::Chords && !groundsHeld())) {
        if (i <= lim::kChordDegree.hi + 1) out.name.add(chordName(i <= lim::kChordDegree.hi ? i : lastChord_));   // (the eighth: the last one again)
        out.there = i <= lim::kChordDegree.hi;
        out.on = out.there && i == (tp_.playing ? tp_.chordDegree : -1);
    } else if (groundsHeld()) {
        number(0, kLanes);
        out.there = !groundEmpty(pj_, pj_.grounds[i]);
        out.on = i == tp_.pat;
    } else if (are == KeysAre::Steps || (are == KeysAre::Notes && ps.mode == Mode::Notes)) {
        const bool steps = are == KeysAre::Steps;
        constexpr int kOnShow = 8;   // count-ok: the steps on show
        const int first = steps ? ps.stepPage * kOnShow : 0;
        if (!steps || first + i < lane().len) number(first, steps ? kOnShow : kLanes);
        out.there = steps ? !out.name.empty() : true;
        out.on = steps && out.there && stepPlays(pattern(), ps.sel, first + i, false);
    } else if (are == KeysAre::Doors) {
        uint16_t lit = 0;
        number(0, kLanes);
        out.there = true;
        out.on = handLights(lit) && lit >> i & 1;
    } else return false;
    return true;
}

void Ui::keysBack(bool lightsToo) {
    if (turned_ == KeysAre::Lanes) return;
    if (turned_ == KeysAre::Notes && lightsToo) lightsOut();
    turned_ = KeysAre::Lanes;
    say(Toast::KeysLanes);
    dirty();
}

void Ui::keysFollow() {
    if (keysFit(turned_) || holds_.borrow != Key::Count || holds_.grounds) return;   // (a page borrowed, or HOME under L held: they come back to theirs)
    if (turned_ == KeysAre::Doors && ps.mode == Mode::World) say(Toast::NoDoors);   // (another World took its place)
    turned_ = KeysAre::Lanes;
    dirty();
}

// The dot on KEYS: from now on a key lights its note and it plays by itself; again, and all are out
void Ui::latchKey() {
    const bool was = keys_.latch || keys_.lit.n;
    lightsOut();
    keys_.latch = !was;
    say(was ? Toast::LitOff : Toast::LitOn);
    dirty();
}

void Ui::lightsOut() {
    keys_.latch = false;
    if (!keys_.lit.n) return;
    LiveHit h{keys_.lit.lane, 0, 0, 0, 0};
    h.lit = LiveHit::kAllOut;
    if (tp_.live.push(h)) keys_.lit.n = 0;
    dirty();
}

// A key while the lights are on: its note lights, or goes out. Never written, REC on or not.
void Ui::lightKey(int note) {
    const int at = keys_.lit.find(note);
    if (at < 0 && keys_.lit.n == Lit::kMost) { say(Toast::LitFull); return; }
    LiveHit h{(uint8_t)ps.sel, (uint8_t)(tp_.fill ? kLiveAccent : kLiveVel), keyFrame_, keyBlock_, 0};
    h.notch = (int8_t)note;
    h.exact = true;
    h.lit = at < 0 ? LiveHit::kLights : LiveHit::kGoesOut;
    if (!tp_.live.push(h)) return;
    keys_.lit.lane = (uint8_t)ps.sel;
    if (at < 0 && !keys_.lit.n && recOn()) say(Toast::LitNotKept);
    if (at < 0) keys_.lit.add(note);
    else keys_.lit.drop(at);
}

uint16_t Ui::keysLit(bool other) const {
    uint16_t bits = 0;
    for (int i = 0; i < PlayKeys::kNotes; ++i) {
        const int at = PlayKeys::step(pj_.scale, i), by = !other ? 0 : dotsHeld() ? -1 : 1;
        if (at < 0 || (by > 0 && i + 1 < PlayKeys::kNotes && PlayKeys::step(pj_.scale, i + 1) == at + 1)) continue;   // (that semitone is the next key)
        if (keys_.lit.find(keyOver(i) + by) >= 0) bits |= (uint16_t)(1u << i);
    }
    return bits;
}

void Ui::keysPress(int i) {
    dirty();
    if (i >= PlayKeys::kNotes) {
        int8_t& o = keys_.octave[ps.sel];
        const int at = keyNote(0);
        if (i == PlayKeys::kUp) { if (o < PlayKeys::kOctaves && at + 24 <= 127) ++o; else say(Toast::NoHigher); }
        else if (o > -PlayKeys::kOctaves && at >= 12) --o;
        else say(Toast::NoLower);
        return;
    }
    if (dotsHeld()) keys_.sharp = true;
    if (PlayKeys::step(pj_.scale, i) < 0) return;
    if (recHeld_) recUsed_ = true;
    if (keys_.latch) { lightKey(keyOver(i)); keysRest(); return; }
    const bool rec = stepRecording();
    if (taking() && !takeSaid_) { takeSaid_ = true; say(Toast::TapsNotKept); }
    LiveHit h{(uint8_t)ps.sel, (uint8_t)(tp_.fill ? kLiveAccent : kLiveVel), keyFrame_, keyBlock_, (uint8_t)(rec ? 1 : 0)};
    h.notch = (int8_t)keyOver(i);
    h.exact = true;
    keyPlays(i, h);
    if (notesKeys()) keyWrites(i, [&](int at) { spellStep(pj_, pattern(), ps.sel, at, !isSamplerPart(ps.sel) ? keyNote(i) : noteLane() ? keyNote(i) - laneTonic(lane().root, pj_.key) : keyOver(i), nullptr); });
    keys_.down |= (uint16_t)(1u << i);
    keys_.lane[i] = (int8_t)ps.sel;
    keysRest();
}

// A lane's own notes wait while it is played, and come back a bar after the last key is up (at once when KEYS ends). With REC on they sound: the
// take joins them.
void Ui::keysRest() {
    keysEnds();
    if (keys_.lit.n && !keys_.latch) lightsOut();   // (there was no room to say so)
    if (!(keys_.down | tp_.rests | keys_.lit.n)) return;
    const uint32_t now = clock_.nowMs(), bar = (uint32_t)(60000 * cap::kStepsPerBar / cap::kStepsPerBeat / clampi(bpmOf(pj_, pattern().bpm), lim::kBpm.lo, lim::kBpm.hi));
    uint16_t rests = 0;
    for (int k = 0; k < PlayKeys::kNotes; ++k) if (keys_.down >> k & 1) { rests |= (uint16_t)(1u << keys_.lane[k]); keys_.playedAt[keys_.lane[k]] = now; }
    if (keys_.lit.n) { rests |= (uint16_t)(1u << keys_.lit.lane); keys_.playedAt[keys_.lit.lane] = now; }
    for (int l = 0; keysHere() && tp_.playing && l < kLanes; ++l) if (tp_.rests >> l & 1 && now - keys_.playedAt[l] < bar) rests |= (uint16_t)(1u << l);
    tp_.rests = stepRecording() ? 0 : rests;
}

bool Ui::post(core::Landing l, bool rec) {
    if (rec) l.flags = core::kLandRec;
    if (!postLanding(tp_, l)) return false;
    if (rec) {
        ++takeWaits_;
        if (recHeld_) recUsed_ = true;   // (held for this: letting go does not latch it)
    }
    return true;
}

void Ui::takeHits() {
    TakeHit h;
    while (tp_.taken.pop(h)) {
        if (takeWaits_) --takeWaits_;
        if (h.e.slot == TakeHit::kNotInSong) continue;
        if (take_.count() && take_.round() != h.round) keepTake();
        if (!take_.add(h, undo_.opened())) ++takeLost_;
        dirty();
    }
    if (const uint32_t d = tp_.taken.dropped() - takeDropped_) {   // (more in one pass of the main loop than the ring holds: never by hand)
        takeDropped_ += d;
        takeLost_ = (uint16_t)(takeLost_ + d);
        takeWaits_ = (uint8_t)(takeWaits_ > d ? takeWaits_ - d : 0);
    }
}

void Ui::takeTick() {
    const bool over = !tp_.playing || !songOn();
    hand_.tempWatch();
    takeHits();
    if (over) takeWaits_ = 0;
    if (tp_.kit.landed != takeKit_) {
        takeKit_ = tp_.kit.landed;
        if (taking()) say(Toast::KitNotKept);   // (a kit has no id a song could keep: app/Row.h rowStores)
    }
    if (undo_.away()) return;   // (a TEMP hold is one gesture: the take waits for its values to be home)
    // Before the song comes round, so that what lands on its first steps is there when they play: in the last half bar of its last pass
    const bool turns = pj_.rowLoop && !over && tp_.playRow + 1 == pj_.rowLen && tp_.repLeft <= 1 && tp_.pstep + cap::kStepsPerBar / 2 >= pattern().bars * cap::kStepsPerBar;
    const bool done = over || (!recOn() && !takeWaits_);
    if (tp_.draft.n ? done : takeHas() && (done || turns || (take_.count() ? take_.round() : hand_.round()) != tp_.songRound)) writeTake();
    if (!done) return;
    if (takeLost_) say(Toast::SongFullLost, takeLost_);
    else if (takeSlots_) say(tp_.draft.full ? Toast::RowFull : Toast::SongMade, takeSlots_);
    else if (takeKept_) say(Toast::ChangesKept, takeKept_);
    takeKept_ = takeLost_ = 0;
    takeSlots_ = tp_.draft.full = 0;
    takeSaid_ = false;
}

void Ui::writeTake() {
    takeHits();
    keepTake();
}

void Ui::keepTake() {
    if (!takeHas() && !tp_.draft.n) { take_.forget(); hand_.moves.forget(); return; }
    undo_.begin(clock_.nowMs());
    undo_.name("SONG TAKE", true);
    const int n = take_.count();
    const int lost = putTake();
    undo_.finish();   // (its own gesture, before a change that lands next)
    takeKept_ = (uint16_t)(takeKept_ + (n > lost ? n - lost : 0));
    takeLost_ = (uint16_t)(takeLost_ + lost);
    touched();
    dirty();
}

int Ui::putTake() {
    int lost;
    {
        const AudioHold hold(engine_);   // (the sequencer reads the row at its step lines)
        lost = putRow();
    }
    if (!hand_.moves.count()) return lost;
    movesNext_ = pj_.moves;
    const int none = hand_.moves.write(pj_, movesNext_, engines::paramsOf);
    takeKept_ = (uint16_t)(takeKept_ + hand_.moves.runs());
    {
        const AudioHold hold(engine_);
        pj_.moves = movesNext_;
    }
    return lost + none;
}

int Ui::putRow() {
    uint32_t places = 0;
    const bool made = tp_.draft.n;
    if (made) {
        if (!pj_.rowLen) {
            take_.slots(pj_, tp_.draft, hand_.moves.lastIn(tp_.draft.n - 1));
            Take::table(pj_, tp_.draft, places);   // (into an empty song: there is room)
        }
        takeSlots_ = pj_.rowLen;
        exportSess_.setSong(kRowSong);   // (as for a first slot put in by hand)
        tp_.draft.on = tp_.draft.n = 0;
        if (tp_.playing) recLatched_ = false;   // (the Ground plays on; the song is made)
        recUsed_ = true;
    }
    const int lost = take_.write(pj_, &places);
    if (!made) {
        Take::lay(tp_.draft, tp_.cards);   // (nothing is in the draft now)
        const int was = pj_.nRowEvents;
        takeLost_ = (uint16_t)(takeLost_ + Take::table(pj_, tp_.draft, places));
        takeKept_ = (uint16_t)(takeKept_ + pj_.nRowEvents - was);
    }
    // The cards the take played are in the song now, so they go home with it: left on the table they would be down from its first step the next time.
    tp_.cards.songTakes(places);
    if (!tp_.playing) {
        const uint16_t none[kLanes] = {};
        TempOverlay over(pj_, tp_.temp, tp_.pat);
        tp_.cards.songGoes(pj_, CardCtx{(uint8_t)(tp_.pat < kGrounds ? tp_.pat : 0), 0, none, &over}, [](int, uint16_t) {});
    }
    return lost;
}

void Ui::writeRecorded() {
    // what the sequencer placed: the lane's step on, at the tap's velocity and timing offset (a HOME tap says when, not what: its note stays;
    // a note key on STEP says which note too)
    RecHit h;
    bool any = false;
    int other = -1;   // a lane whose hits something else makes
    const auto take = [&] {   // before the first write (one take, however many taps, is one gesture)
        if (any) return;
        undo_.begin(clock_.nowMs(), Undo::kRunTake, Undo::kNoEnd);
        undo_.name("REC TAKE");
        any = true;
    };
    while (tp_.recorded.pop(h)) {
        if (h.lane >= kLanes) continue;
        const uint32_t key = h.key < kLanes * 2 ? 1u << h.key : 0u;
        if (songOn() && !h.gate) { if (!takeSaid_) { takeSaid_ = true; say(Toast::TapsNotKept); } continue; }   // (a MIDI key's, over the song: playLane says it for a lane key)
        if (!h.marks && h.note == kLiveLost) { say(Toast::NoteNotKept); continue; }
        Ground& g = pj_.grounds[h.ground];   // (the one it was played over: the next may be on show by now, and its lanes count from another home)
        if (h.gate) {   // the key is up: the note it wrote is as long as it was held
            if (!(keysRec_ & key)) continue;
            keysRec_ &= ~key;
            const int len = g.lanes[h.lane].len;
            if (!len || !writesOwn(g.lanes[h.lane])) continue;
            StepCore& st = stepAt(g, h.lane, h.place % len);
            if (!stepOn(st) || (h.marks && !stillHolds(st, {h.note, h.marks}))) continue;
            take();
            st.gate = gateLen(h.gate) > len * kGatePerStep ? gateOf(len * kGatePerStep) : h.gate;
            continue;
        }
        keysRec_ &= ~key;
        LaneHead& ln = g.lanes[h.lane];
        if (ln.len == 0) { other = h.lane; continue; }
        if (!writesOwn(ln)) {
            if (!h.marks) { other = h.lane; continue; }   // (a tap on HOME picks lanes too: it doesn't take one off its world)
            take();
            ownSteps(g, h.lane);
        }
        take();
        keysRec_ |= key;
        StepCore& st = stepAt(g, h.lane, h.place % ln.len);
        if (!stepOn(st) || h.marks) st.gate = ln.gate;   // (a new note: not the length of the one there before)
        if (h.marks) {   // the note as it was heard, alone
            const int at = h.place % ln.len;
            keepNote(g, h.lane, at, {h.note, h.marks}, h.home);
            for (int k = 0; k < kLockSteps; ++k) removeLock(g, h.lane * cap::kMaxSteps + at, lockKeyOfStep((LockStep)k));
        } else placeStep(pj_, g, h.lane, h.place % ln.len);   // (a tap says when: a step never written rests on the lane's own note)
        st.prob = lim::kProb.hi;   // and it plays every time, once: the step's own chance, Energy and roll were another note's
        st.energy = packEnergy(0, EN_PEAK, 1);
        st.cond = COND_ALWAYS;
        st.vel = h.vel;
        st.micro = (int8_t)clampi(h.micro, lim::kMicro.lo, lim::kMicro.hi);
    }
    if (other >= 0) say(Toast::NotOnSteps, hitsFrom(pattern().lanes[other].under), other + 1);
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
    if (holds_.borrow == Key::Sub ? keysAre() == KeysAre::Steps : holds_.borrow == Key::Osc2 && keysAre() == KeysAre::Notes) holds_.borrowUsed = true;
    if (ps.shift && turnSpent_) {   // (nine dots turned the keys and is still down: the first of them counts at once)
        ps.shift = turnSpent_ = false;
        layerDown(i);
        ps.shift = turnSpent_ = true;
        return;
    }
    if (ps.shift && keys_.sharp && !keysOn()) {   // (M, FX or another key held meanwhile has the lane keys: nine dots is still the sharp's)
        ps.shift = false;
        layerDown(i);
        ps.shift = true;
        return;
    }
    if (showTook(kShowLanes + i, true)) return;
    okNow();
    if (exportSess_.running()) return;
    refused_ = Refused{};
    songs_.whole();
    ownSounds();
    touched();
    settle();
    const bool plays = keysOn();   // (a note uses nothing that is held, and ends no turn)
    if (!plays) {
        controller().rest();
        shiftUse();
    } else if (ps.shift && !shiftUsed_) { shiftUsed_ = true; dirty(); }
    deleteAsked_ = -1;
    letAskGo();
    if (stepRecording()) undo_.begin(clock_.nowMs(), Undo::kRunTake, Undo::kNoEnd);
    else if (!plays && worldHeld()) undo_.begin(clock_.nowMs(), Undo::kRunHold | holds_.worldHolds << 8, Undo::kNoEnd);
    else if (!plays) press();
    toasts_.pressed();
    if (ps.mode == Mode::Save) return;
    if (muteDown_ && i < kLanes) {   // M held: that lane's mute; the selected lane stays. The lane key held too: that lane alone
        muteUsed_ = true;
        onlyKey_ = i;
        onlyAt_ = clock_.nowMs();
        muteLane(i, muteNow_ || ps.shift);
        return;
    }
    if (worldHeld() && i < kLanes) { worldTap(i); return; }
    if (holds_.verb != Key::Count && i < kLanes) { verbPress(i); return; }   // C, P, the small ring or the dot held: that lane
    if (peek_ == Key::Shift) endPeek();
    if (plays) { keysPress(i); return; }
    if (handHeld() && i < cap::kHandSlots) { deckUsed_ = true; if (onTable()) tableMode_.pick(i); handKey(i); return; }   // DECK held: the hand's cards
    if (fxDown_ && i < kLanes) { throwKey(i); return; }   // FX held: THROW
    if (infoDown_ && i < kLanes) { chordKey(i); return; }   // INFO held: chords
    if (groundsHeld() && i < kLanes) { groundKey(i); return; }
    if (holds_.grounds && i < kLanes) { rolledDown(i); return; }   // (L down a moment ago: which of the two comes up first says what was meant)
    if (knocking() && !onKnock()) { if (!ps.shift) knockKey(i); selectLane(i); return; }   // FINDS' last shore: a lane, and it is answered
    if (!ps.shift) switch (keysAre()) {   // (nine dots held: the lanes, on every page)
        case KeysAre::Chords: chordKey(i); return;
        case KeysAre::Steps: stepMode_.press(i); return;
        case KeysAre::Notes: if (ps.mode == Mode::Notes) { noteKey(i); return; } break;   // (a sliced lane's; the rest went to keysPress)
        case KeysAre::Doors:
            handKeys();
            pageKeys_ |= (uint16_t)(1u << i);
            handPush(i, false);
            return;
        case KeysAre::Lanes: break;
    }
    const bool lockedSound = !ps.shift && ps.lockOn && PanelState::modeLocksOnPages(ps.mode) && i < 8;
    if (!lockedSound) { pressLayer(i); return; }
    const int idx = ps.stepPage * 8 + i;
    if (idx >= lane().len) return;
    // the held step is selected at once, so knobs turned while it is held edit THAT step; a tap still toggles it
    ps.held.start(i, idx, clock_.nowMs());
    if (!ps.lockOn) { ps.cursor = idx; dirty(); }
}

void Ui::layerUp(int i) {
    if (onlyKey_ == i) onlyKey_ = -1;
    if (holds_.rolled == i) { holds_.rolled = -1; if (holds_.verb != Key::Count) verbLane(i); else groundKey(i); return; }
    if (keysPlay_ >> i & 1) {   // (first: whatever else the key's release does, its note ends)
        keysPlay_ &= (uint16_t)~(1u << i);
        keysUp_ |= (uint16_t)(1u << i);
        keysEnds();
        keys_.down &= (uint16_t)~(1u << i);
        if (keysHere()) dirty();
    }
    if (pageKeys_ >> i & 1) {
        pageKeys_ &= (uint16_t)~(1u << i);
        if (handSlot_ >= 0) handPush(i, true);
    }
    if (showTook(kShowLanes + i, false)) return;
    letGo();
    if (lanesHeld_ >> i & 1) {
        lanesHeld_ &= (uint16_t)~(1u << i);
        press();   // (what turns next is another gesture)
        if (ps.mode == Mode::Fx && i == ps.sel && lanesHeld_) selectLane(__builtin_ctz(lanesHeld_));   // (the lane on show is one that is held)
        dirty();
    }
    for (int s = 0; s < cap::kSendSlots; ++s) {   // a held throw ends with its key (a latched one stays)
        const uint32_t bit = 1u << i;
        if (!(throws_.held[s] & bit)) continue;
        throws_.held[s] &= ~bit;
        if (!(throws_.latch[s] & bit)) throwSet(i, s, false);
        return;
    }
    settle();   // (a held step a pattern switch made too long for its lane is let go)
    if (ps.held.on && ps.held.note) { if (ps.held.i == i) noteDone(); return; }
    if (stepMode_.holds(i)) {
        if (stepMode_.taps(i)) press();
        const int idx = stepMode_.lift(i);
        if (idx >= 0) tapStep(idx);
        dirty();
        return;
    }
    const PanelState::Hold h = ps.held;
    if (h.on && !h.edited && !stepRecording()) press();
    ps.held.off();
    if (!h.on || h.i != i || h.latch) return;
    if (h.edited) { dirty(); return; }   // held and edited: the step keeps its state, no lock is left open
    if (h.lng) {                          // held without turning anything: open the step's lock
        ps.openLock(tp_.pat, ps.sel, h.idx);
        ps.cursor = h.idx;
        say(Toast::LockStep, h.idx + 1);
        return;
    }
    if (ps.lockOn) {                        // a lock is open: a tap moves it, tapping the same step closes it
        if (ps.lockIdx == h.idx && ps.lockLane == ps.sel) { ps.closeLock(); say(Toast::LockOff); }
        else {
            ps.moveLock(tp_.pat, ps.sel, h.idx);
            ps.cursor = h.idx;
            say(Toast::LockStep, h.idx + 1);
        }
        return;
    }
    tapStep(h.idx);
}

void Ui::tapStep(int idx) {
    ps.cursor = idx;
    Str<40> lab;
    lab.add("STEP ").num(idx + 1).add(" ON LANE ").num(ps.sel + 1);
    undo_.name(lab.c_str());
    const bool dealt = lane().under == SRC_EUCLID;
    flip(idx);
    stepWritten(step(ps.sel, idx));
    if (dealt) say(Toast::LaneOnSteps, ps.sel + 1);   // (of the two it can say, the one that changed the pattern)
    dirty();
}

constexpr uint32_t kRestMs = 2000;   // how long a World takes to come to rest after STOP
static_assert(kRestMs * lim::kBpm.lo * core::kTicksPerBeat / 60000 >= (uint32_t)worlds::kRestTicks, "the slowest song still comes to rest");
uint16_t Ui::rest() const {
    if (tp_.playing) return 0;
    const uint32_t ago = played_ ? clock_.nowMs() - playedAt_ : kRestMs;   // (never played: at rest)
    return (uint16_t)((ago < kRestMs ? ago : kRestMs) * (uint32_t)tempoHeard(pj_, tp_, pattern().bpm) * core::kTicksPerBeat / 60000);
}

// ---------------------------------------------------------------------------------------------------------------------------------

// The pages whose picture moves between steps while it plays, so they are drawn at the display's own pace and not once a 16th (8 frames a second at
// 120 BPM). A page joins when its frame while playing fits that pace (docs/LEDGER.md, Screens).
// WORLD, MIX, FX and COLOUR do all the time, the song pages while the song plays; EXCITE's, BODY's and the engine's own COLOUR pages while the lane's last hit plays out in them, however long it is held.
bool Ui::movesBetweenSteps() const {
    constexpr uint32_t kPlaysOutMs = 4000;   // about the longest DECAY
    const Mode m = mode();
    const Place p = place();
    if (m == Mode::Play || m == Mode::World || m == Mode::Movers || m == Mode::Mixer || m == Mode::Fx || (m == Mode::Sound && page() == kFaceColour)) return true;
    if (PanelState::modeIsHouse(m)) return true;   // the light crossing the room
    if (onSong() || m == Mode::Save || onChords()) return true;   // the light crossing the sheet, the record, the chord's bar
    if (m == Mode::ProjectM) return projectMode_.sub() == 0 && rowLoaded(slot());   // its reels
    if (m == Mode::Browse) return true;   // its record, and the ring round the sound on trial
    if (m != Mode::Sound || (p != Place::Excite && p != Place::Body && p != Place::Colour)) return false;
    return clock_.nowMs() - tp_.hitAtMs[sel()] < kPlaysOutMs || activeVoices(sel()) > 0 || ran_;
}

// Whose hits the page moves by: the lane on show; on MIX's PUMP the lane that pushes, on its FILTER, EQ and COMP and under the gold balloons all of them.
void Ui::movesTick(uint32_t now) {
    const MixPages::Page beside = ps.mode == Mode::Mixer ? mixerMode_.pages().page() : MixPages::Theatre;
    const bool pump = beside == MixPages::Pump;
    if (!pump && !(ps.mode == Mode::Movers && wholeMix()) && beside != MixPages::Filter && beside != MixPages::Eq && beside != MixPages::Comp) {
        const uint32_t at = tp_.hitAtMs[ps.sel];
        if (moves_.knows(ps.sel, at)) return moves_.tick(now, ps.sel, at, sounding());
        core::Tick tick = 0;
        const int vel = lastVel(ps.sel, &tick);   // (the ring is asked once a hit)
        if (at == tp_.handAtMs[ps.sel]) tick = at;   // (played by hand: not in the ring)
        return moves_.tick(now, ps.sel, at, sounding(), (uint8_t)vel, engines::exciter::landing((uint8_t)ps.sel, tick));
    }
    const uint32_t apart = pump ? 1 : 160;   // of all the lanes' hits, those the eye can tell apart
    bool any = false;
    for (int l = 0; l < kLanes; ++l) {
        if (pump && l != pj_.fx.comp[kFxDuckSource]) continue;
        const uint32_t at = tp_.hitAtMs[l];
        if (at >= mixHitAt_ + apart && at <= now) mixHitAt_ = at;   // (PUSHED BY another: the hits of the last one are still on their way)
        any = any || activeVoices(l) > 0;
    }
    moves_.tick(now, kLanes + (pump ? 1 : 0), mixHitAt_, any);
}

// MOD: what its streamers, lamps and balloons remember.
void Ui::moverTick(uint32_t now) {
    float v[cap::kMovers];
    uint8_t flies = 0;
    for (int i = 0; i < cap::kMovers; ++i) {
        v[i] = moversMode_.shape(i);
        const Mover m = moversMode_.mover(i);
        if (m.depth && moversMode_.reaches(m.target)) flies |= (uint8_t)(1u << i);
    }
    const uint32_t since = now - shownAt_;
    moverTrail_.tick(now, moversMode_.lane(), v, flies, tp_.playing ? tp_.shownStep : -1, now - tp_.hitAtMs[ps.sel] <= since, moversMode_.cycleMs(tempoHeard(pj_, tp_, pattern().bpm)));
    if (!moverTrail_.still(flies)) dirty();
}

bool Ui::sounding() const {
    constexpr uint32_t kStruckMs = 120;   // a hit is stamped as it is queued: until then its voice may not have started
    const uint32_t at = tp_.hitAtMs[sel()];
    return (at && clock_.nowMs() - at < kStruckMs) || activeVoices(sel()) > 0;
}

bool Ui::playsByHand() const {
    constexpr uint32_t kGestureMs = 800;   // the longest a scene moves for a hit however short its sound
    const uint32_t at = tp_.hitAtMs[sel()];
    if (mode() == Mode::Browse) return !tp_.playing && trying_ >= 0 && clock_.nowMs() - browseMode_.heardAt() < kGestureMs;
    return !tp_.playing && mode() == Mode::Sound && ((at && clock_.nowMs() - at < kGestureMs) || activeVoices(sel()) > 0);
}

// A kit that landed: its engine locks in the Grounds that were not playing (app/KitSwap.h).
// The kits a slot of the song may name: asked of the card when a song first names one (the board reads the rest of its kits then).
void Ui::songKits() {
    if (tp_.songKit.bank) return;
    if (rowNamesKit(pj_) || (tp_.song.other && tp_.song.waits() && rowNamesKit(*tp_.song.other))) tp_.songKit.bank = card_.kits();
}

void Ui::kitSettles() {
    if (tp_.kit.settled != tp_.kit.landed) undo_.follows();
    settleKitSwap(pj_, tp_, engine_);
}

// What a set's big moments are made of (gfx/Moments.h), and a picture for them on the pages that show them.
void Ui::momentsTick(uint32_t now) {
    const bool waits = tp_.playing && tp_.rowNext == RowNext::Song;
    if (dealWaits_ && !waits && tp_.playing && tp_.songPlaying) ++deals_;
    dealWaits_ = waits;
    gfx::MomentClock::Now n;
    n.playing = tp_.playing != 0;
    n.energy = tp_.playing ? tp_.energy : pattern().rest;
    const int at = tp_.shownStep >= 0 ? tp_.shownStep % cap::kStepsPerBar : 0;
    n.line = tp_.shownStep >= 0 && at == 0;
    n.fill = tp_.fillLanded == FH_FILL;
    if (const int bpm = tempoHeard(pj_, tp_, pj_.grounds[tp_.pat].bpm)) {
        const uint32_t whole = (uint32_t)(cap::kStepsPerBar - at) * (60000u / (uint32_t)bpm / cap::kStepsPerBeat), in = now - shownAt_;
        n.toLineMs = whole > in ? whole - in : 0;
    }
    n.temp = frozen_ = temp_.byHand() || (frozen_ && tempPending(tp_.temp));   // (let go, it lasts until what TEMP moved is home; a pedal's hold is none)
    n.songs = tp_.song.landed;
    n.deals = deals_;
    moments_.tick(now, n);
    const bool fuse = waits || (tp_.playing && songs_.posted());
    if (fuse || moments_.frosts() || (mode() == Mode::Play && moments_.moves(now))) dirty();
}

// The Ground on show is as long as what is in it, until BARS says otherwise (Ground::fitted): a four-bar tune is heard whole, here and in the song
// (Model.h, barsToFit). Not under a card, TEMP or a take, which hold lengths and count bars, nor while a REDO is there: it would end it.
DBOY_COLD void Ui::fitGround() {
    if (tp_.draft.on || tp_.cards.any() || tp_.temp.held || recLatched_ || show_.on || exportSess_.running() || undo_.away() || undo_.redos()) return;
    const int bars = barsToFit(pj_, tp_.pat);
    if (bars == pattern().bars) return;
    {
        const AudioHold hold(engine_);
        fitBars(pj_, tp_.pat, bars);
    }
    undo_.follows();   // (what made it longer takes it back)
    dirty();
}

void Ui::tick() {
    keysFollow();
    if (voided_ != tp_.temp.voided) { voided_ = tp_.temp.voided; homeCount_ = 0; moversMode_.keepWoken(); if (temp_.byPedal()) morphTo(morphAt_); else say(Toast::KitTookTweak); }   // (a pedal sweeps the new one)
    temp_.lateWrites(pj_, groundNow());
    if (holds_.okWaits && clock_.nowMs() - holds_.okAt >= feel::kTogetherMs) okNow();
    songs_.tick();   // (first: the journal must not look at a song half in)
    kitSettles();
    if (rowMode_.lapsed()) dirty();
    songKits();
    if (songs_.posted() && tp_.song.row && tp_.song.waits()) songKitStage(*tp_.song.other, tp_, 0);   // (the kit of the first slot of the song that comes, ahead of its line)
    else if (tp_.mayBeLed && !tp_.playing) waitsOutside();
    else songKitStage(pj_, tp_);
    if (songKitSeen_ != tp_.songKit.moved) { songKitSeen_ = tp_.songKit.moved; engine_.wavesChanged(); ensurePage(); dirty(); }   // the song changed the kit
    settle();
    if (const bool one = stepKnobs(); one != stepKnobs_) {
        stepKnobs_ = one;
        dirty();
    }
    worldMode_.settle();
    sourceMode_.settle();
    handKeys();
    slotPages_.tick();
    stepMode_.follow();
    tp_.recKeys = recOn() && tp_.playing;
    writeRecorded();
    fitGround();
    if (!exportSess_.running() && tp_.songEnds != seenSongEnds_) {
        seenSongEnds_ = tp_.songEnds;
        recLatched_ = false;   // (a take ends with the song)
        throwsOver();
        say(Toast::EndOfSong);
    }
    takeTick();   // (after it: how many changes the take kept is what a player needs to know then)
    if (tp_.knobs.moved != seenKnobs_) { seenKnobs_ = tp_.knobs.moved; dirty(); }
    if (tp_.knobs.full != seenFull_) { seenFull_ = tp_.knobs.full; say(Toast::SongKnobsFull); }
    if (!undo_.away()) moversMode_.sleep();   // (before the journal looks: a TEMP that went home changed nothing)
    if (show_.on) showTick();
    else undo_.tick(clock_.nowMs());
    if (undoDue_ != DueNone && !undo_.away()) {
        const bool again = undoDue_ == DueRedo;
        undoDue_ = DueNone;
        undoNow(again);
    }
    if (fillRepost_) postFill(fillHold_);
    const uint32_t now = clock_.nowMs();
    movesTick(now);
    if (ps.mode == Mode::Movers) moverTick(now);
    findsTick();
    knockTick(now);
    momentsTick(now);
    cablesTick();
    if (!exportSess_.running()) keysRest();
    if (!exportSess_.running() && !show_.on) { lookUnsaved(now); keepWork(now); }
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
    if (ps.held.on && !ps.held.note && !ps.held.edited && !ps.held.lng && now - ps.held.at >= kHoldMs) {
        ps.held.markLong();   // (its knobs are there: they say so)
        dirty();
    }
    if (onlyKey_ >= 0 && now - onlyAt_ >= kOnlyMs) {
        const int l = onlyKey_;
        onlyKey_ = -1;
        onlyLane(l, muteNow_ || ps.shift);
    }
    if (deleteAsked_ >= 0 && now - deleteAskedAt_ >= kDeleteAskMs) { deleteAsked_ = -1; dirty(); }
    if (tp_.patChanges != seenPatChanges_) {   // the sequencer switched pattern: a lock on the old one closes
        seenPatChanges_ = tp_.patChanges;
        if (tp_.playing && !tp_.songPlaying && !groundSounds(tp_.pat)) sayEmpty(tp_.pat);   // (the music stops here: say why. In a song an empty Ground is a rest)
        ps.closeLock();
        fixPage();
        dirty();
    }
    if (tp_.cardRefusals != seenCardRefusals_) {   // a card reached its line and had nothing to change there
        seenCardRefusals_ = tp_.cardRefusals;
        CardDef own;
        if (const CardDef* d = cardOf(pj_, tp_.cardRefused, own)) say(Toast::NameDoesNothing, d->name);
    }
    const bool shelf = ps.mode == Mode::Browse && !browseMode_.kits() && !browseMode_.alts();
    if (!shelf) previewPending_ = -1;
    if (trying_ >= 0 && (!shelf || trying_ != curSound() || browseMode_.heard(0) < 0)) {   // the shelf is left, or another lane is on it: the lane has its own sound (the one just loaded, or as it was)
        preview_.previewOver();
        if (const int was = browseMode_.heard(0); was >= 0 && pj_.sounds[trying_].preset != was) say(Toast::NameNotKept, presetName(was));
        trying_ = -1;
        dirty();
    }
    if (previewPending_ >= 0 && (int32_t)(now - previewAt_) >= 0) {
        preview_.previewPreset(curSound(), previewPending_);
        trying_ = curSound();
        browseMode_.hears(previewPending_, now);
        previewPending_ = -1;
        dirty();
    }
    if (const ToastMsg why = browser_.pump(now)) say(why);
    // the CPU governor gave something up or took it back
    const int lvl = degradeLevel();
    if (lvl != lastDegrade_) {
        const int was = lastDegrade_;
        lastDegrade_ = lvl;
        const Ladder& l = ladder();
        const int k = (lvl > was ? lvl : was) - 1;
        const char* what = k >= 0 && k < l.count ? kActionNames[(int)l.steps[k].action] : "";
        say(lvl > was ? Toast::CpuGaveUp : Toast::CpuRestored, what);

    }
    // things that change the screen without an input: a toast or a lane flash running out, the playhead, the MIXER's live numbers
    if (peek_ != Key::Count && now - peekAt_ >= kPeekMs) endPeek();
    keysTick();
    if (layers()) dirty();   // a knob that rested
    if (toasts_.changed(clock_.nowMs())) dirty();
    if (const int to = shiftMap() ? kShiftMapParts : 0; to != mapParts_ && now - mapAt_ >= kMapPartMs) {
        mapParts_ = (uint8_t)(mapParts_ + (to > mapParts_ ? 1 : -1));
        mapAt_ = now;
        dirty();
    }
    if (late_ >= 0 && now - pictureAt_ >= kPictureMs) { late_ = -1; pictureAt_ = now; dirty(); }
    if (turnEnc_ >= 0 && now - turnAt_ >= kTurnLitMs) { turnEnc_ = -1; dirty(); }
    if (turnEnc_ >= 0 && (ps.mode == Mode::Sound || ps.mode == Mode::Fx) && now - turnAt_ < kSpringMs) dirty();   // what a turn sets swinging in a scene
    if (uncoverWay_) {
        if (uncovered_ >= 1.0f || now - uncoverAt_ >= 2 * kUncoverMs) uncoverWay_ = 0;   // (nobody draws, or far too slowly: it is just there)
        dirty();
    }
    if (ease_.on()) dirty();   // a scene still on its way to its values
    if (chase_.on) dirty();   // a runner still on its way
    const int shown = tp_.playing ? tp_.shownStep : -1;
    if (tp_.playGen != shownRun_) for (Arrivals& a : cables_) if (&a >= cables_ + TicksOut) a.again();
    if (const uint32_t run = tp_.playGen; shown != lastShown_ || run != shownRun_) { lastShown_ = shown; shownRun_ = run; shownAt_ = now; dirty(); }   // (a leader can begin again on the step it stopped on)
    if (const bool waits = waitsForClock(); waits != waited_) { waited_ = waits; dirty(); }
    if (ps.mode == Mode::Play || onWires())
        if (const uint32_t g = glowSteps(); g != lastGlow_) { lastGlow_ = g; wiresAt_ = now; dirty(); }
    {
        const uint32_t words[] = {tp_.ticksIn, tp_.pulsesIn, tp_.ticksOut, tp_.pulsesOut}, tempo = (uint32_t)tempoHeard(pj_, tp_, pj_.grounds[tp_.pat].bpm);
        const uint32_t likely[] = {0, 0, tempo * 24, tempo * (uint32_t)tp_.wires.rateOut()};   // count-ok: MIDI's clocks a beat
        for (int i = 0; i < kCables; ++i) if (cables_[i].look(words[i], now, likely[i]) || cables_[i].on) wiresAt_ = now;
        if (tp_.playing) wiresAt_ = now;
    }
    if (onCables() && now - wiresAt_ < 800) dirty();   // what runs along its wires, and fades when it ends
    if (came_.e.type != midi::Type::None && now - came_.at >= 2000) { came_.e.type = midi::Type::None; if (onCables()) dirty(); }
    if (movedCc_.cc >= 0 && onTaught() && now - movedCc_.at < 400) dirty();   // (its row lights, and goes out)
    if (heardLately_ && now - heardAt_ >= 2000) { heardLately_ = false; if (onWires()) dirty(); }
    if (const uint8_t n = tp_.notesHeard; n != heardCount_) { heardCount_ = n; heardAt_ = now; heardFresh_ = heardLately_ = true; if (onWires()) dirty(); }
    else if (heardFresh_ && now - heardAt_ >= (uint32_t)(kGlowSteps * kGlowMs)) { heardFresh_ = false; if (onWires()) dirty(); }
    const bool byHand = playsByHand();
    if (tp_.playing) { playedAt_ = now; played_ = true; }
    else undo_.noneWait();
    const bool resting = ps.mode == Mode::World && played_ && now - playedAt_ < kRestMs;
    const bool runs = resting || moves_.at(now).running;
    if ((tp_.playing || byHand || runs || ran_) && movesBetweenSteps()) dirty();   // (main.cpp's frame limit paces it; tiles that did not change are not sent)
    ran_ = runs;   // (once more when it ends: the picture in which all of it lies still)
    if (stepMode_.house() && now - stepMode_.openedAt() < StepMode::kOpenMs + 50) dirty();   // (a frame more, for the last of it)
    if (roll_.gliding() && onSong()) dirty();
    for (int s = 0; s < kTableSlots; ++s) {
        if (const uint16_t id = tp_.cards.idAt((CardSlot)s); id != table_[s]) { table_[s] = id; laidAt_[s] = now; }
        if (onTable() && now - laidAt_[s] < kLayMs + 50) dirty();   // (a frame more, for the last of it)
    }
    if (byHand != byHand_) { byHand_ = byHand; dirty(); }
    if (ps.mode == Mode::Mixer && now - lastLive_ >= 100) { lastLive_ = now; dirty(); }   // (stopped, its meters still fall)
    if (ps.mode == Mode::Record) {
        Toast m;
        if (recordMode_.pace(m)) say(m);
        if (recSess_.poll(now, m)) {
            if (m != Toast::None) say(m);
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
        if (!undo_.away() && !taking()) sampleRests();   // (under TEMP and in a take the sample goes home)
    }
}

// A loop's points are searched for the project's own knobs. What the song, a take or a pedal moves plays from where the knobs stand: a search takes
// tens of ms and lands when it can, so a sweep would never end one, and the song would play another loop the second time round.
void Ui::refreshLoops() {
    if ((int32_t)(clock_.nowMs() - loopKnobAt_) < 150) return;   // still turning
    for (int l = 0; l < kLanes; ++l) {   // (a sampler's pages are its sound's: one pass over the sounds)
            const audio::sounds::Pages* pg = audio::sounds::pagesOf(pj_.sounds[l]);
            const int smp = laneSample(l);
            int16_t sm[kParamsPerPage], lp[kParamsPerPage];
            bool away;
            {
                const AudioHold hold(engine_);   // (the song moves them there)
                away = loopHeld(pj_, tp_, l, tp_.temp.pedal || taking());
                memcpy(sm, pg[lanePageIndex(PG_SMP)], sizeof(sm));
                memcpy(lp, pg[lanePageIndex(PG_LOOP)], sizeof(lp));
            }
            if (away || !isSamplerPart(l) || smp < 0 || smp >= lib_.count || sm[3] != 2 || lp[LP_AUTO] == AUTO_OFF) continue;
            const SampleItem& it = lib_.items[smp];
            if (!it.data || it.length < 2) continue;   // not in memory yet: a later tick
            const LoopFit* had = findLoopFit(pj_, smp, sm[1], sm[2], lp[LP_AUTO], lp[LP_SEARCH], loopFadeKey(lp), loopInKey(sm, lp));
            if (had && had->frames == it.length) continue;
            LoopFit* to = had ? const_cast<LoopFit*>(had) : loopFitFor(pj_);
            if (!to) continue;   // every entry is in use: this lane stays on its knobs' points
            LoopRegion r;
            loopRegion(sm, lp, it.length, it.rate, r);
            const double in = r.in * (r.end - r.start);   // the lap's two ends are what has to match
            uint32_t s = (uint32_t)(sm[6] == 1 ? r.start : r.start + in), e = (uint32_t)(sm[6] == 1 ? r.end - in : r.end);   // count-ok: SAMPLE's REVERSE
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
            fresh.wantIn = loopInKey(sm, lp);
            fresh.corr = (uint8_t)(corr * 100.0f + 0.5f);
            fresh.frames = it.length;
            fresh.start = s;
            fresh.end = e;
            undo_.follows();
            {
                const AudioHold hold(engine_);
                *to = fresh;
            }
            undo_.workedOut(*to);
            if (l == curLaneIndex()) {
                say(found ? Toast::LoopFound : Toast::NoBetterLoop);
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
    if (!to) { say(Toast::MostSamplesCut, kSliceMaps); return false; }
    const bool clean = !asked && !edited();   // (a cut the device makes by itself is not the player's edit)
    const bool had = to->sample == smp, taken = had && !to->count;   // (taken: REC has just put it there, and says so itself)
    const bool over = !had && to->sample >= 0;   // (every map is in use: another sample's goes)
    const int swing = had ? to->s[0].flags >> kSliceSwing : 0;
    const int n = detectSlices(it.data, it.length, it.rate, slc[SLC_SENS], kSliceGrid[clampi(slc[SLC_GRID], 0, kSliceGridChoices - 1)], fresh);
    fresh.s[0].flags = (uint8_t)(fresh.s[0].flags | swing << kSliceSwing);
    undo_.follows();   // (the knob that asked for it, or the sample that came in, takes it back with it)
    {
        const AudioHold hold(engine_);
        *to = fresh;
    }
    if (clean) markSaved();
    if (!asked) undo_.workedOut(*to, over);
    soundMode_.resetSel();
    if (taken || l != curLaneIndex()) return true;
    say(Toast::Slices, n, kSliceBeats[clampi(slc[SLC_BEATS], 0, kSliceBeatChoices - 1)]);

    return true;
}

}  // namespace app
