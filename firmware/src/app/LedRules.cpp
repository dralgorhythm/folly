#include "app/LedRules.h"

#include "app/Energy.h"
#include "app/Ui.h"

namespace app {
namespace leds {

LedView ledView(const Ui& ui, uint32_t ms) {
    const Transport& tp = ui.transport();
    LedView v;
    v.ms = ms;
    v.playing = tp.playing != 0;
    v.sel = ui.sel();
    v.hitAtMs = tp.hitAtMs;
    v.stepGrid = PanelState::modeIsHouse(ui.mode());
    v.lockOnPage = ui.lockOpen() && PanelState::modeLocksOnPages(ui.mode());
    v.ground = &ui.pattern();
    v.stepPage = ui.stepPage();
    v.len = ui.lane().len;
    v.cursor = ui.cursor();
    v.lockIdx = ui.lockOpen() && ui.lockLane() == ui.sel() ? ui.lockIdx() : -1;
    v.fill = tp.fill != 0;
    v.shownStep = tp.playing ? tp.shownStep : -1;
    if (v.shownStep >= 0 && v.len) {
        const int len = ui.project().grounds[tp.pat].bars * cap::kStepsPerBar;
        float place = (float)v.shownStep;
        place = riddenPlace(ui.lane(), place, tp.rideAway, len);
        v.laneStep = (int)stepSounding(ui.lane(), place, tp.shownPass, len);
    }
    v.energy = tp.energy;
    v.mute = ui.muteHeld();
    for (int i = 0; i < cap::kLanes; ++i) {
        if (laneMuted(ui.project(), tp, i)) v.muted |= (uint16_t)(1u << i);
        if (mutePending(tp, i)) v.flips |= (uint16_t)(1u << i);
    }
    v.pickSolo = ui.mode() == Mode::Mixer && ui.shift();
    v.solo = (uint16_t)tp.solo;
    v.fillHold = tp.fillLanded;
    v.rec = ui.recOn();
    v.landedAtMs = tp.landedAtMs;
    v.wait = ui.waiting();
    v.nextPat = v.playing ? tp.nextPat : -1;
    v.hand = ui.handHeld();
    v.tableFace = ui.onTable();
    v.chordFace = ui.onChords();
    v.findsFace = ui.onCredits() || (ui.onFinds() && !ui.knocking());   // (there they are the lanes)
    const int first = firstOf(kFindRows[ui.findsPage().picked()].place);
    if (ui.onCredits()) v.finds = ui.credits().allOut();   // the boats that have gone
    else if (v.findsFace && ui.findsPage().onShore())
        for (int k = 0; k < (int)FindPlace::Count; ++k) v.finds |= (uint16_t)((ui.finds().foundIn((FindPlace)k) > 0) << k);   // a place where something is
    else
        for (int k = 0; v.findsFace && k < kFindsAPlace; ++k) v.finds |= (uint16_t)(ui.finds().found(first + k) << k);
    v.world = ui.handLights(v.worldKeys);
    v.cards = ui.project().hand;
    for (int s = 0; s < kTableSlots; ++s) v.table[s] = tp.cards.idAt((CardSlot)s);
    v.fx = ui.fxHeld();
    for (int s = 0; s < cap::kSendSlots; ++s) v.thrown |= (uint16_t)ui.thrown(s);
    v.harmony = ui.harmonyHeld();
    v.chord = tp.chordDegree;
    v.deck = ui.deckHeld();
    v.pat = tp.pat;
    const Project& pj = ui.project();
    for (int g = 0; v.deck && g < kGrounds && g < cap::kLanes; ++g)
        for (int l = 0; l < cap::kLanes; ++l)
            if (lanePlaysOn(pj, pj.grounds[g], l)) { v.filled |= (uint16_t)(1u << g); break; }
    v.pickLane = v.stepGrid && (ui.laneByPage() || ui.verbName() || (ui.shift() && !ui.keysOn()));
    v.notes = v.stepGrid && ui.noteKeys();
    if (v.notes && v.len > 0) {
        const int at = v.laneStep >= 0 && !ui.stepMode().picked() ? v.laneStep : v.cursor % v.len;
        const StepCore& st = stepAt(*v.ground, v.sel, at);
        if (stepOn(st) && !ui.keysOn()) v.note = stepNotch(pj, *v.ground, v.sel, st);   // a slice: the lane key that writes it
        else if (stepOn(st)) for (int k = 0; v.note < 0 && k < PlayKeys::kNotes; ++k) if (ui.keyNote(k) == stepSounds(pj, *v.ground, v.sel, at, st, nullptr)) v.note = k;
    }
    v.keys = ui.keysOn() && !(v.notes && ui.stepMode().picked());   // (a hit picked on NOTES: its own key, not the scale's ends)
    v.keysDown = ui.keysDown();
    v.latch = ui.keysLatch();
    v.keysLit = ui.keysLit();
    v.keysHalf = ui.keysLit(true);
    v.movers = ui.mode() == Mode::Movers && !ui.wholeMix();
    for (int l = 0; v.movers && l < cap::kLanes; ++l)
        for (const Mover& p : pj.sounds[l].movers)
            if (p.source != MSRC_OFF && p.depth) v.moved |= (uint16_t)(1u << l);
    return v;
}

static bool slow(uint32_t ms) { return (ms / kSlowMs) & 1; }
static bool fast(uint32_t ms) { return (ms / kFastMs) & 1; }

// the selected lane's page of steps on keys 1-8: on where a step plays, the open lock blinking fast, the cursor blinking slowly if it is shown
static uint16_t stepKeys(const LedView& v, bool cursor) {
    uint16_t bits = 0;
    const int s0 = v.stepPage * kStepKeys;
    for (int i = 0; i < kStepKeys; ++i) {
        const int idx = s0 + i;
        if (idx >= v.len) break;
        bool on = stepPlays(*v.ground, v.sel, idx, v.fill);
        if (cursor && idx == v.cursor) on = on != slow(v.ms);
        if (idx == v.lockIdx) on = fast(v.ms);
        if (on) bits |= (uint16_t)(1u << i);
    }
    return bits;
}

static uint16_t gridKeys(const LedView& v) {
    return stepKeys(v, true);
}

static uint16_t lockKeys(const LedView& v) { return stepKeys(v, false); }

static uint16_t laneLights(const LedView& v) {
    uint16_t bits = 0;
    for (int i = 0; i < cap::kLanes; ++i) {
        bool on = i == v.sel;
        if (v.thrown >> i & 1) on = slow(v.ms);   // latched: it goes on until its key lets it go
        if (v.playing && v.hitAtMs && v.ms - v.hitAtMs[i] < kHitMs) on = !on;   // the lane played: a short flip
        if (on) bits |= (uint16_t)(1u << i);
    }
    return bits;
}

// DECK's key held: the slots with a card on, the ones on the table blinking slowly
static uint16_t handKeys(const LedView& v) {
    uint16_t bits = 0;
    for (int i = 0; i < cap::kHandSlots && v.cards; ++i) {
        const uint16_t id = v.cards[i];
        if (!id) continue;
        bool down = false;
        for (uint16_t t : v.table) down = down || t == id;
        bool coming = false;
        for (uint16_t w : v.wait.card) coming = coming || w == id;
        if (coming ? fast(v.ms) : !down || slow(v.ms)) bits |= (uint16_t)(1u << i);
    }
    return bits;
}

// M held: the lanes not muted, one that waits for its line blinking slowly
static uint16_t muteKeys(const LedView& v) {
    constexpr uint16_t kAll = (1u << cap::kLanes) - 1u;
    const uint16_t on = (uint16_t)(~v.muted & kAll);
    return (uint16_t)((on & ~v.flips) | (slow(v.ms) ? v.flips : 0));
}
static uint16_t soloKeys(const LedView& v) { return v.solo; }

// FX held: a press throws the lane, or lets a latched one go
static uint16_t throwKeys(const LedView& v) { return v.thrown; }

// INFO held: the chord the band is on, and the one coming
static uint16_t chordKeys(const LedView& v) {
    const uint16_t now = (uint16_t)(1u << v.chord);
    if (v.wait.chord < 0) return now;
    const uint16_t next = (uint16_t)(1u << v.wait.chord);
    return (uint16_t)((now & ~next) | (fast(v.ms) ? next : 0));
}

// L held: the Grounds with something on them, the one playing and the one coming
static uint16_t groundKeys(const LedView& v) {
    uint16_t bits = v.filled;
    const auto set = [&](int g, bool on) { bits = (uint16_t)(on ? bits | 1u << g : bits & ~(1u << g)); };
    if (v.pat < cap::kLanes) set(v.pat, slow(v.ms));
    if (v.nextPat >= 0 && v.nextPat < cap::kLanes) set(v.nextPat, fast(v.ms));
    return bits;
}

static uint16_t noteKeys(const LedView& v) { return v.note >= 0 && v.note < cap::kLanes ? (uint16_t)(1u << v.note) : 0; }

static uint16_t playKeys(const LedView& v) { return v.latch ? (uint16_t)(v.keysLit ^ (slow(v.ms) ? v.keysHalf : 0)) : (uint16_t)((1u | 1u << (PlayKeys::kNotes - 1)) ^ v.keysDown); }

static uint16_t moverKeys(const LedView& v) { return slow(v.ms) ? (uint16_t)(v.moved ^ 1u << v.sel) : v.moved; }

static bool asksMutes(const LedView& v) { return v.mute; }
static bool asksSolo(const LedView& v) { return v.pickSolo; }
static bool asksHand(const LedView& v) { return v.hand; }
static bool asksThrow(const LedView& v) { return v.fx; }
static bool asksChord(const LedView& v) { return v.harmony; }
static bool asksGrounds(const LedView& v) { return v.deck; }
static bool asksTable(const LedView& v) { return v.tableFace; }
static bool asksChordFace(const LedView& v) { return v.chordFace; }
static bool asksFinds(const LedView& v) { return v.findsFace; }
static uint16_t findKeys(const LedView& v) { return v.finds; }
static bool asksWorld(const LedView& v) { return v.world; }
static uint16_t worldKeys(const LedView& v) { return v.worldKeys; }
static bool asksPick(const LedView& v) { return v.pickLane; }
static bool asksNotes(const LedView& v) { return v.notes; }
static bool asksKeys(const LedView& v) { return v.keys; }
static bool asksMovers(const LedView& v) { return v.movers; }
static bool asksSteps(const LedView& v) { return v.stepGrid; }
static bool asksLock(const LedView& v) { return v.lockOnPage; }
static bool asksLanes(const LedView&) { return true; }

// The questions the lane keys answer, the first that asks wins (LedRules.h). A held key with its own question is a row above the last.
struct LedRow {
    const char* question;
    bool (*asks)(const LedView&);
    uint16_t (*answer)(const LedView&);
};
static const LedRow kLedRows[] = {
    {"WHICH LANES SOUND", asksMutes, muteKeys},   // (the order the lane keys themselves ask in: Ui::layerDown)
    {"WHERE IS THE KEY", asksKeys, playKeys},
    {"WHICH CARDS", asksHand, handKeys},
    {"WHICH LANES ARE THROWN", asksThrow, throwKeys},
    {"WHICH CHORD", asksChord, chordKeys},
    {"WHICH GROUNDS", asksGrounds, groundKeys},
    {"WHICH CARDS", asksTable, handKeys},
    {"WHICH CHORD", asksChordFace, chordKeys},
    {"WHICH ARE FOUND", asksFinds, findKeys},
    {"WHAT THE WORLD SAYS", asksWorld, worldKeys},
    {"WHICH LANE", asksPick, laneLights},
    {"WHICH NOTE", asksNotes, noteKeys},
    {"WHICH LANES ARE SOLO", asksSolo, soloKeys},
    {"WHICH STEPS", asksSteps, gridKeys},
    {"WHICH STEP IS LOCKED", asksLock, lockKeys},
    {"WHICH LANES MOVE", asksMovers, moverKeys},
    {"WHICH LANE", asksLanes, laneLights},
};

static const LedRow& rowFor(const LedView& v) {
    for (const LedRow& r : kLedRows)
        if (r.asks(v)) return r;
    return kLedRows[sizeof kLedRows / sizeof kLedRows[0] - 1];
}

uint16_t laneKeys(const LedView& v) { return rowFor(v).answer(v); }
const char* laneQuestion(const LedView& v) { return rowFor(v).question; }

uint16_t clockBar(int shownStep, uint8_t energy, uint32_t ms) {
    if (shownStep < 0) return 0;
    constexpr uint16_t kAll = (1u << kBarSegs) - 1u;
    if (shownStep < cap::kStepsPerBeat) return fast(ms) ? kAll : 0;   // the phrase line
    const int head = shownStep % cap::kStepsPerBar * kBarSegs / cap::kStepsPerBar;
    const int solid = energy >= EN_LIFT ? kSegsPerBeat : energy == EN_GROUND ? 2 : 1;   // of each beat's segments, how many the fill lights
    uint16_t bits = 0;
    for (int s = 0; s < kBarSegs; ++s) {
        const int k = s % kSegsPerBeat;
        const bool lit = s <= head ? (s == head || k < solid) : (energy >= EN_PEAK && k == 0);
        if (lit) bits |= (uint16_t)(1u << s);
    }
    return bits;
}

uint16_t rightBar(const LedView& v) {
    constexpr uint16_t kAll = (1u << kBarSegs) - 1u, kTop = 1u << (kBarSegs - 1);
    if (v.shownStep < 0) return v.rec && slow(v.ms) ? kAll : 0;
    if (v.landedAtMs && v.ms - v.landedAtMs < kLandMs) return kAll;
    const uint8_t energy = v.fillHold == FH_FILL ? (uint8_t)EN_PEAK : v.fillHold == FH_DRAIN ? (uint8_t)EN_BREAK : v.energy;
    uint16_t bits = clockBar(v.shownStep, energy, v.ms);
    if (v.rec) bits = (uint16_t)(~bits & kAll);
    if (!v.wait.any()) return bits;
    const bool thisBar = v.wait.atBar();   // (a Ground, and a song that waits for the end of this one, may be bars away)
    return (uint16_t)((bits & ~kTop) | ((thisBar ? fast(v.ms) : slow(v.ms)) ? kTop : 0));
}

uint16_t peakBar(float peak) {
    static const uint16_t kThreshold[kBarSegs] = {207, 519, 1036, 2067, 4125, 8231, 11626, 16422, 20675, 23197, 26028, 29193};   // 16-bit peak
    const int v = (int)(peak * 32767.0f);
    int n = 0;
    while (n < kBarSegs && v >= kThreshold[n]) ++n;
    return (uint16_t)((1u << n) - 1u);
}

}  // namespace leds
}  // namespace app
