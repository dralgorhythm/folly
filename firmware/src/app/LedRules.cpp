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
    v.stepGrid = ui.mode() == Mode::Step && !ui.tracker();
    v.lockOnPage = ui.lockOpen() && PanelState::modeLocksOnPages(ui.mode());
    v.ground = &ui.pattern();
    v.stepPage = ui.stepPage();
    v.len = ui.lane().len;
    v.cursor = ui.cursor();
    v.lockIdx = ui.lockOpen() && ui.lockLane() == ui.sel() ? ui.lockIdx() : -1;
    v.fill = tp.fill != 0;
    v.shownStep = tp.playing ? tp.shownStep : -1;
    v.energy = tp.energy;
    v.mute = ui.muteHeld();
    for (int i = 0; i < cap::kLanes; ++i) {
        if (laneMuted(ui.project(), tp, i)) v.muted |= (uint16_t)(1u << i);
        if (mutePending(tp, i)) v.flips |= (uint16_t)(1u << i);
    }
    v.pickSolo = ui.mode() == Mode::Mixer && ui.shift();
    v.solo = (uint16_t)tp.solo;
    v.hand = ui.handHeld();
    v.cards = ui.project().hand;
    for (int s = 0; s < kTableSlots; ++s) v.table[s] = tp.cards.idAt((CardSlot)s);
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
    uint16_t bits = stepKeys(v, true);
    if (v.stepPage > 0) bits |= 1u << kStepKeys;                              // a page before
    if ((v.stepPage + 1) * kStepKeys < v.len) bits |= 1u << (kStepKeys + 1);   // and after
    return bits;
}

static uint16_t lockKeys(const LedView& v) { return stepKeys(v, false); }

static uint16_t laneLights(const LedView& v) {
    uint16_t bits = 0;
    for (int i = 0; i < cap::kLanes; ++i) {
        bool on = i == v.sel;
        if (v.playing && v.hitAtMs && v.ms - v.hitAtMs[i] < kHitMs) on = !on;   // the lane played: a short flip
        if (on) bits |= (uint16_t)(1u << i);
    }
    return bits;
}

// HAND held: the slots with a card on, the ones on the table blinking slowly
static uint16_t handKeys(const LedView& v) {
    uint16_t bits = 0;
    for (int i = 0; i < cap::kHandSlots && v.cards; ++i) {
        const uint16_t id = v.cards[i];
        if (!id) continue;
        bool down = false;
        for (uint16_t t : v.table) down = down || t == id;
        if (!down || slow(v.ms)) bits |= (uint16_t)(1u << i);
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

static bool asksMutes(const LedView& v) { return v.mute; }
static bool asksSolo(const LedView& v) { return v.pickSolo; }
static bool asksHand(const LedView& v) { return v.hand; }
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
    {"WHICH CARDS", asksHand, handKeys},
    {"WHICH LANES ARE SOLO", asksSolo, soloKeys},
    {"WHICH STEPS", asksSteps, gridKeys},
    {"WHICH STEP IS LOCKED", asksLock, lockKeys},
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

uint16_t peakBar(float peak) {
    static const uint16_t kThreshold[kBarSegs] = {207, 519, 1036, 2067, 4125, 8231, 11626, 16422, 20675, 23197, 26028, 29193};   // 16-bit peak
    const int v = (int)(peak * 32767.0f);
    int n = 0;
    while (n < kBarSegs && v >= kThreshold[n]) ++n;
    return (uint16_t)((1u << n) - 1u);
}

}  // namespace leds
}  // namespace app
