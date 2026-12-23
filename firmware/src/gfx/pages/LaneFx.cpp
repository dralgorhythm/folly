// FX: what the lane picked is put through, on the evening lake (gfx/scenes/Lake.h). The wave is the lane's own level as the mixer has it. It carries
// what the lane was before its effects, worked back from the level and the knobs at that moment, and is drawn as the knobs are now: so a turn is seen
// along the whole of it at once, and what comes in on the left is what is heard.
#include "gfx/pages/FxPicture.h"
#include "gfx/pages/LaneFx.h"
#include "gfx/pages/Surface.h"
#include "gfx/scenes/Lake.h"

namespace gfx::page {
namespace {

namespace col = engines::colour;
using scenes::nearest;

enum { DRIVE, LOW, MID, HIGH, COMP, PUMP, SEND_A, SEND_B };   // the page's knobs, in order
enum { BEFORE, PRESSED, OTHER };                              // the water's rows: the lane before its effects, how far down PUMP's lane had it, and that lane itself

float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

// What the knobs make of a height, 0..1, and back. DRIVE lifts the quiet, a tone takes away or adds, COMP holds all of it under its ropes.
struct Chain {
    float drive, gain, comp, top;
    explicit Chain(const float* k)
        : drive(1.0f - 0.45f * k[DRIVE]), gain(1.0f + 0.45f * k[LOW] + 0.25f * k[MID] + 0.15f * k[HIGH]), comp(k[COMP]), top(1.0f - 0.5f * k[COMP]) {}
    float make(float x) const {
        x = powf(unit(x), drive) * gain * (1.0f + 0.5f * comp);
        const float y = x / top, y2 = y * y;
        return comp > 0.0f ? x / sqrtf(sqrtf(1.0f + y2 * y2)) : unit(x);   // (a hit's front is the last to give)
    }
    float before(float y) const {
        if (comp > 0.0f) {
            const float u = y / top < 0.96f ? y / top : 0.96f, u2 = u * u;
            y /= sqrtf(sqrtf(1.0f - u2 * u2));
        }
        return powf(unit(y / (gain * (1.0f + 0.5f * comp))), 1.0f / drive);
    }
};

// Stopped, a page just opened has the lane's own steps standing in the water, as they would sound
void stepsIn(const Ui& ui, const UiFrameState& f, int8_t* bars) {
    const Ground& g = ui.pattern();
    const int lane = ui.sel(), len = g.lanes[lane].len > 0 ? g.lanes[lane].len : 1;
    const float perStep = 900.0f / (float)(f.tp.bpm ? f.tp.bpm : 120);   // bars to a step: 60 a second, four steps to a beat
    const bool plays = lanePlaysOn(ui.project(), g, lane), own = g.lanes[lane].source == SRC_STEPS;
    for (int s = 0; plays && (float)s * perStep < (float)lake::kBars + 2.0f * perStep; ++s) {
        const StepCore& st = g.steps[stepPos(lane, s % len)];
        if (own ? !(st.flags & kStepOn) : s % 4 != 0) continue;   // (a lane that a world or a phrase plays: a note a beat)
        const float loud = own ? 0.35f + 0.6f * (float)st.vel / 127.0f : 0.8f;
        const int front = lake::kBars - 1 - nearest((float)s * perStep);   // (the first step is the oldest: on the right)
        for (int i = front; i >= 0; --i) {
            const int h = nearest(127.0f * loud * expf(-(float)(front - i) / 9.0f));
            if (i < lake::kBars && h > bars[i]) bars[i] = (int8_t)h;
        }
    }
}

// What comes back from a send slot, over the wave as it is now
struct Back {
    int effect;
    float sent, left = 1.0f;   // how much of it is sent, and how much is left of an echo by the next, or of a room by the next bar
    int apart = 0;             // bars from an echo to the next
    Back(const Ui& ui, const UiFrameState& f, int slot, float send) : effect(clampi(ui.project().fx.slots[slot], 0, SLOT_EFFECTS - 1)), sent(send) {
        const FxSettings& fx = ui.project().fx;
        if (effect == SLOT_DELAY) {
            apart = clampi(nearest((float)delayMs(fx.delay[0], fx.delay[1], f.tp.bpm ? f.tp.bpm : 120) * 0.06f), 3, lake::kBars);
            left = 0.3f + 0.6f * (float)fx.delay[2] / 127.0f;
        } else if (effect == SLOT_REVERB) {
            const float ms = (float)fxReal(fxDef(FX_REVERB, 1), fx.reverb[1]) * 1000.0f;
            left = expf(-0.5f * 6.9f * 16.7f / (ms > 200.0f ? ms : 200.0f));   // (the root of its level is drawn: half its fall)
        }
    }
    // the trail it leaves, over `h` (pixels a bar) into `to`
    void trail(const uint8_t* h, float* to, uint32_t runMs) const {
        const float loud = sqrtf(sent);
        float room = 0.0f;
        for (int i = lake::kBars; i-- && sent > 0.0f;) {
            float v = 0.0f;
            if (effect == SLOT_REVERB) {
                const float in = 0.95f * loud * (float)h[i];
                v = room = in > room * left ? in : room * left;
            } else if (effect == SLOT_DELAY) {
                float level = loud;
                for (int at = i + apart; at < lake::kBars && level > 0.08f; at += apart, level *= left) if (const float e = level * (float)h[at]; e > v) v = e;
            } else {   // the chorus's copies swim before it and behind it
                const float way = 3.5f + 1.5f * scenes::swaying(runMs, 1900);
                for (const int side : {-1, 1}) if (const int at = i + side * nearest(way); at >= 0 && at < lake::kBars) if (const float e = loud * 1.1f * (float)h[at] + 5.0f * loud; e > v) v = e;
            }
            if (v > to[i]) to[i] = v;
        }
    }
};

}  // namespace

void drawLaneFx(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    const Project& pj = ui.project();
    const int lane = ui.part(), source = clampi(pj.fx.comp[kFxDuckSource], 0, kLanes - 1);
    const uint32_t c = kPartHex[ui.part()];
    int16_t v[col::kParams];
    for (int i = 0; i < col::kParams; ++i) v[i] = (int16_t)ui.fxLaneColour(i);
    if (!ui.lockOpen()) ui.easedColour(v);
    const auto part = [&](int i) { return i < 0 ? 0.0f : (float)v[i] * 0.001f; };
    float k[8];   // count-ok: the eight knobs
    for (int i = 0; i < 8; ++i) k[i] = part(FxMode::kLane[i]);   // count-ok: the same
    if (lane == source) k[PUMP] = 0.0f;
    const Chain chain(k);

    // ---- the water
    const lake::Water w(0x1a4e0000u | (uint32_t)lane, f.nowMs, f.plays);
    int8_t *const before = w.row(BEFORE), *const pressed = w.row(PRESSED), *const other = w.row(OTHER);
    const float dip = 1.0f - k[PUMP] * f.duck;
    if (w.opened() && !f.plays) stepsIn(ui, f, before);
    else {
        w.bring(before, lake::kBars, chain.before(lake::seen(f.level[lane] / (dip > 0.1f ? dip : 0.1f))));
        w.bring(pressed, lake::kBars, f.duck);
        w.bring(other, lake::kBars, lake::seen(f.level[source]));
    }
    static_assert(sizeof gColumns.pick >= 4 * (size_t)lake::kBars, "room for four rows of heights");
    uint8_t h[lake::kBars], extra[lake::kBars];
    float back[lake::kBars] = {};
    for (int i = 0; i < lake::kBars; ++i) h[i] = (uint8_t)nearest((float)lake::kReach * unit(chain.make((float)before[i] / 127.0f) * (1.0f - k[PUMP] * (float)pressed[i] / 127.0f)));

    // ---- what stands round it
    const auto turned = [&](int i) { return scenes::Turn{f.active == i || f.turnMs < 500 ? (i == f.active ? f.turnMs : gfx::kMovesLongAgo) : gfx::kMovesLongAgo, f.turnWay}; };
    lake::Knot tone[3];   // count-ok: LOW, MID, HIGH
    for (int i = LOW; i <= HIGH; ++i) {
        tone[i - LOW] = {lake::kKnobX[i], k[i]};
        lake::pole(cv, lake::kKnobX[i]);
    }
    const bool lit = k[LOW] != 0.0f || k[MID] != 0.0f || k[HIGH] != 0.0f;
    lake::lights(cv, tone, 3, lit, turned(f.active >= LOW && f.active <= HIGH ? f.active : LOW));   // count-ok: the three
    for (int i = LOW; i <= HIGH; ++i) lake::lantern(cv, lake::kKnobX[i], k[i], (6 - i) * scenes::kPx, turned(i));
    lake::fire(cv, lake::kKnobX[0], lake::kShore - 2, k[DRIVE], 1, f.moves);
    for (int s = 0; s < cap::kSendSlots; ++s) {
        const Back b(ui, f, s, k[SEND_A + s]);
        b.trail(h, back, f.moves.runMs);
        const int x = lake::kKnobX[2 + s];
        if (b.effect == SLOT_DELAY) lake::lighthouse(cv, x, b.sent > 0.0f ? 0.25f * b.sent + back[x / lake::kBar] / (float)lake::kReach : 0.0f);
        else if (b.effect == SLOT_REVERB) lake::mountains(cv, x, b.sent, f.moves.runMs);
    }

    // ---- the wave: what comes back of it behind, then what presses it, then itself
    if (k[SEND_A] > 0.0f || k[SEND_B] > 0.0f) {
        for (int i = 0; i < lake::kBars; ++i) extra[i] = (uint8_t)nearest(back[i] < (float)lake::kReach ? back[i] : (float)lake::kReach);
        lake::wave(cv, extra, extra, {mix(c, lake::kWater, 110), 0.0f});
    }
    if (k[PUMP] > 0.0f) {
        for (int i = 0; i < lake::kBars; ++i) extra[i] = (uint8_t)nearest((float)lake::kReach * (float)other[i] / 127.0f * unit(3.0f * k[PUMP]));
        lake::wave(cv, extra, extra, {kPartHex[source], 0.0f});
    }
    lake::wave(cv, h, h, {c});
    if (k[COMP] > 0.0f) {
        const float in = (float)before[0] / 127.0f, held = in > 0.0f ? 1.0f - chain.make(in) / (powf(in, chain.drive) * chain.gain * (1.0f + 0.5f * chain.comp)) : 0.0f;
        lake::ropes(cv, (float)lake::kReach * chain.top + 1.0f, 1.6f * held);
    }
    if (f.active == PUMP && lane == source) says(cv, "THIS IS THE KICK");
    else if (f.active == PUMP && !lanePlaysOn(pj, ui.pattern(), source)) says(cv, "NO KICK YET");
}

}  // namespace gfx::page
