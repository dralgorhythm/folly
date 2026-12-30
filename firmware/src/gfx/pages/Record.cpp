#include "engines/Live.h"
#include "app/Hears.h"
#include "gfx/pages/Page.h"
#include "gfx/scenes/Bakery.h"
#include "views/WorldView.h"

namespace gfx::page {

// REC, in LIVE's bakery (gfx/scenes/Bakery.h): what comes in is piped on the cake, and the bars played last, or the
// take's, stand in the window.

using namespace scenes::bakery;

namespace {
struct State {
    uint32_t was = 0, loudAt = 0;
    bool loud = false;
    float three = 0.0f, keptMs = -1.0f;   // how far the three cloths are laid; since the take was done
} gState;

void barsOf(Text& t, int n) {
    if (n > 1) t.num(n).add(" BARS");
    else t.add("BAR");
}

// A whole bar was played, and this one so far, and none of it was louder than -18 dB
bool tooQuiet(const Bench& b) {
    constexpr int kSoft = 70;   // as Icing::of
    const int last = b.icing(1).most();
    return b.goes() && last > 8 && last < kSoft && b.icing(0).most() < kSoft;
}

void says(Text& t, const Ui& ui, const UiFrameState& f, bool loud) {
    const RecStatus& r = ui.recording();
    const RecSettings& s = ui.recSettings();
    if (r.state == REC_DONE && r.clipped) t.add("TOO LOUD: GAIN DOWN, AND GO AGAIN");
    else if (r.state == REC_DONE && ui.recOfLast()) {
        t.add("KEPT: ");
        if (r.took && r.from + r.bars < r.took) {
            t.add("BAR ").num(r.from + 1);
            if (r.bars > 1) t.add(" TO ").num(r.from + r.bars);
            t.add(" OF ").num(r.took);
        } else if (r.bars) barsOf(t.add("THE LAST "), r.bars);
        else t.add("WHAT YOU PLAYED LAST");
    } else if (r.state == REC_DONE) t.add("TAKE DONE: ").fixed((double)r.frames / r.rate, 1).add(" s");
    else if (loud) t.add(ui.recFrom() != REC_LINE ? "TOO LOUD" : "TOO LOUD: GAIN DOWN");
    else if (r.state == REC_IDLE && ui.recFrom() == REC_LINE && ui.project().lineGain < 15 && tooQuiet(*f.heard.bench))
        t.add("TOO QUIET: GAIN UP");
    else if (r.state == REC_ARMED && !r.bars) t.add("WAITING FOR SOUND");
    else if (r.state == REC_ARMED && !f.tp.playing) t.add("PLAY STARTS IT");
    else if (r.state == REC_ARMED) {
        const int gone = f.tp.gstep < 0 ? 0 : f.tp.gstep % cap::kStepsPerBar,
                  beats = (cap::kStepsPerBar - gone + cap::kStepsPerBeat - 1) / cap::kStepsPerBeat;
        t.add("STARTS IN ").num(beats).add(beats > 1 ? " BEATS" : " BEAT");
    } else if (r.state == REC_TAKING && r.bars && s.need) {
        const uint32_t in = r.frames < s.need ? r.frames : s.need - 1;
        t.add("BAR ").num(1 + (int)((uint64_t)in * r.bars / s.need)).add(" OF ").num(r.bars);
    } else if (r.state == REC_TAKING) {
        const uint32_t left = r.capacity > r.frames ? (r.capacity - r.frames) / r.rate : 99;
        if (left < 10) t.num((int)left).add(" s LEFT");
        else t.add("RECORDING ").fixed((double)r.frames / r.rate, 1).add(" s");
    } else if (ui.recHeardLane() && hearsNothing(ui.project()))
        t.add("LANE ").num(ui.recHeardLane()).add(" IS LIVE: TURN HEARS");
    else if (ui.recHeardLane() && !ui.laneHeard(ui.recHeardLane() - 1))
        t.add("LANE ").num(ui.recHeardLane()).add(" IS MUTED");
    else if (ui.recFrom() == REC_LINE && f.heard.bench->cancels()) t.add("LEFT AND RIGHT CANCEL OUT: INPUT PICKS ONE");
    else if (!s.folly && !f.heard.shelf->count() && !f.heard.bench->heard()) nothingFrom(t, ui.project());
}

void keysOf(Text& t, const Ui& ui, const UiFrameState& f) {
    const RecStatus& r = ui.recording();
    const RecSettings& s = ui.recSettings();
    if (r.state == REC_DONE && r.bars) {
        int8_t to[3];
        bool taken;
        t.add(GLYPH_OK);
        if (s.three && ui.recLands(to, taken))
            t.add(taken ? " PUTS IT IN PLACE OF LANES " : " PUTS IT ON LANES ")
                .num(to[0] + 1)
                .add(", ")
                .num(to[1] + 1)
                .add(" AND ")
                .num(to[2] + 1);
        else t.add(" PUTS IT IN PLACE OF LANE ").num(ui.curLaneIndex() + 1);
        t.add(", " GLYPH_RING " DROPS IT");
        if (r.took > r.bars) t.add(", " GLYPH_LEFT GLYPH_RIGHT " OTHER BARS");
    } else if (r.state == REC_DONE)
        t.add(GLYPH_OK " KEEPS IT ON THIS LANE, " GLYPH_RING " DROPS IT, " GLYPH_REC " GOES AGAIN");
    else if (r.state == REC_IDLE) {
        t.add(GLYPH_REC);
        if (s.need) barsOf(t.add(" TAKES THE NEXT "), kRecBars[s.bars]);
        else t.add(s.autoCapture ? " WAITS FOR THE FIRST SOUND" : " STARTS");
        if (f.heard.shelf->count()) t.add(", " GLYPH_KEEP " KEEPS WHAT YOU JUST PLAYED");
    }
}
}   // namespace

void drawRecord(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t) {
    const RecStatus& r = ui.recording();
    const RecSettings& s = ui.recSettings();
    const LiveIn& h = f.heard;
    const Backdrop* const cast = views::backdropOf(core::unit::Live + kCast);
    State& st = gState;
    const float dt = fminf((float)(h.nowMs - st.was), 1000.0f);
    st.was = h.nowMs;
    const uint32_t lane = kPartHex[ui.sel()];
    const float peak = ui.recLevel(), db = peakDb(peak);
    if (db > kTooLoudDb) st.loud = true, st.loudAt = h.nowMs;
    else if (h.nowMs - st.loudAt > 3000) st.loud = false;

    constexpr uint32_t kFollys = 0xb0a0f0;
    const Shelf& on = *h.shelf;
    Trays tray{0, on.count(), 0, on.count(), -1.0f, h.place};
    if (r.state == REC_DONE) {
        if (ui.recOfLast() && r.took) tray.from = r.from, tray.n = r.bars;
        st.keptMs = st.keptMs < 0.0f ? 0.0f : fminf(st.keptMs + dt, 1e6f);
        tray.kept = st.keptMs;
    } else {
        st.keptMs = -1.0f;
        const int asked = r.state == REC_TAKING ? r.bars : kRecBars[s.bars];
        if (asked) {   // the last ones that many, or the ones to come
            tray.first = r.state != REC_TAKING && on.inBars() && on.count() > asked ? on.count() - asked : 0;
            tray.from = tray.first, tray.n = tray.all = asked;
        }
    }
    window(cv, on, tray);
    hatch(cv, s.monitor && ui.recFrom() == REC_LINE);
    if (!s.need) timer(cv, s.stop);
    lamp(cv,
         r.state == REC_TAKING      ? Records
             : r.state == REC_ARMED ? Waits
             : r.state == REC_DONE  ? Asks
                                    : Off,
         r.bars && f.tp.playing ? f.tp.through(cap::kStepsPerBar) : 0.0f);
    int8_t to[3];
    bool taken;
    const bool three = s.three && (s.need || r.bars) && ui.recLands(to, taken);
    st.three = three ? fminf(st.three + dt * (1.0f / 500.0f), 1.0f) : 0.0f;
    uint32_t each[3] = {};
    for (int b = 0; three && b < 3; ++b) each[b] = kPartHex[to[b]];
    cloth(cv, lane, each, st.three);
    icing(cv, cast, *h.bench, h.stepMs, {});
    if (!s.need && (s.autoCapture || s.stop) && r.state != REC_DONE)
        threshold(cv, Icing::level(powf(10.0f, (float)s.thresholdDb * 0.05f)));
    if (h.bench->replays()) knife(cv, h.bench->step() * (float)Icing::kStep, {0, 0, 6, false, lane});
    Text head, foot;
    keysOf(foot, ui, f);
    if (cast) {
        const uint32_t from = ui.recHeardLane() ? kPartHex[ui.recHeardLane() - 1] : s.folly ? kFollys : 0;
        const int side = ui.recFrom() != REC_LINE ? 0
            : ui.project().lineSide == 1          ? -1
            : ui.project().lineSide == 2          ? 1
                                                  : 0;
        if (!h.bench->replays())
            bag(cv, *cast, *h.bench, h.stepMs, {from, side, (float)ui.project().lineGain * (1.0f / 15.0f)});
        people(cv, *cast, *h.bench, h.stepMs, f.moves);
        scale(cv, h.bench->tuner(), !*foot.c_str());
    }

    says(head, ui, f, st.loud);
    if (*head.c_str()) {   // where the page's sign hangs: nothing of the window is behind it
        constexpr int kY = 62, kTall = 27, kPad = 14;
        const int w = Canvas::measure(F::kDisplay600_16, head.c_str(), kLs06) + 2 * kPad, x = (kWidth - w) / 2;
        cv.fill(x, kY, w, kTall, 0x0c0e18, 255, kTall / 2);
        cv.text(F::kDisplay600_16, x + kPad, kY + 5, head.c_str(),
                (r.state == REC_DONE ? r.clipped : st.loud) ? kWarn : kCapInk, Align::Left, kLs06);
    }
    if (*foot.c_str()) footer(cv, foot.c_str());
}

}   // namespace gfx::page
