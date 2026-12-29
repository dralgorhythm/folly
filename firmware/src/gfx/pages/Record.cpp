#include "engines/Live.h"
#include "gfx/pages/Page.h"
#include "gfx/scenes/Bakery.h"
#include "views/WorldView.h"

namespace gfx::page {

// REC, in LIVE's bakery (gfx/scenes/Bakery.h): the oven glows as high as the input is loud, what comes in lies on the
// bench, and the bars played last, or the take, are on the shelf.

using namespace scenes::bakery;

namespace {
struct State {
    uint32_t was = 0, loudAt = 0, heardAt = 0;
    bool loud = false;
    float three = 0.0f;   // how far the three cloths are laid
} gState;

void barsOf(Text& t, int n) {
    if (n > 1) t.num(n).add(" BARS");
    else t.add("BAR");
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
    else if (loud) t.add(s.source != REC_LINE ? "TOO LOUD" : "TOO LOUD: GAIN DOWN");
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
    } else if (s.source == REC_LANE && ui.recHearsNone())
        t.add("LANE ").num(ui.project().hears).add(" IS LIVE: TURN HEARS");
    else if (s.source == REC_LANE && !ui.laneHeard(ui.project().hears - 1))
        t.add("LANE ").num(ui.project().hears).add(" IS MUTED");
    else if (s.source != REC_FOLLY && !f.heard.shelf->count() && !f.heard.bench->heard()) nothingFrom(t, ui.project());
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
    else if (h.nowMs - st.loudAt > 1200) st.loud = false;

    constexpr uint32_t kFollys = 0xb0a0f0;
    const Baking bakes = oven(cv,
                              {db, h.stepMs * 16.0f,
                               s.source == REC_LANE ? kPartHex[ui.project().hears - 1]
                                   : s.source       ? kFollys
                                                    : 0,
                               s.source             ? 0
                                   : ui.project().lineSide == 1 ? -1
                                   : ui.project().lineSide == 2 ? 1
                                                    : 0},
                              dt);
    if (!s.need && (s.autoCapture || s.stop)) threshold(cv, toLevel((float)s.thresholdDb));
    const Shelf& on = *h.shelf;
    int from = 0, n = on.count();
    if (r.state == REC_DONE && ui.recOfLast()) from = r.took ? r.from : 0, n = r.took ? r.bars : n;
    else if (r.state == REC_TAKING && r.bars) n = r.bars;
    else if (r.state == REC_IDLE || r.state == REC_ARMED) {
        const int asked = kRecBars[s.bars];
        if (asked) from = on.inBars() && n > asked ? n - asked : 0, n = asked;
    }
    shelf(cv, on, from, n, lane, h.place);
    hatch(cv, s.monitor && !s.source);

    constexpr int kGain = 1;
    if (peak > 0.03f) st.heardAt = h.nowMs;   // the look stays between two hits
    const uint32_t run = f.moves.runMs % 3300;
    const Pose pose = h.active == kGain                           ? Turns
        : bakes.burns                                             ? Starts
        : f.moves.running && run < 130                            ? Blinks
        : r.state != REC_DONE && h.nowMs - st.heardAt < 1500      ? Watches
        : r.state == REC_DONE && run % 1650 > 900 && h.place >= 0 ? Looks
                                                                  : Rests;
    timer(cv, s.need ? 0 : s.stop);
    burst(cv);
    gasTap(cv, (float)ui.project().lineGain * (1.0f / 15.0f));
    if (cast) baker(cv, *cast, pose);
    int8_t to[3];
    bool taken;
    const bool three = s.three && (s.need || r.bars) && ui.recLands(to, taken);
    st.three = three ? fminf(st.three + dt * (1.0f / 500.0f), 1.0f) : 0.0f;
    uint32_t each[3] = {};
    for (int b = 0; three && b < 3; ++b) each[b] = kPartHex[to[b]];
    cloth(cv, lane, each, st.three);
    if (cast) {
        bread(cv, *cast, *h.bench, h.stepMs, -1, 0.0f);
        hands(cv, *cast, pose);
        fern(cv, *cast, bakes.rise);
    }
    if (h.bench->goes()) runner(cv, h.bench->step());

    Text head, foot;
    says(head, ui, f, st.loud);
    if (*head.c_str()) {   // where the page's sign hangs: nothing of the fire is behind it
        constexpr int kY = 62, kTall = 27, kPad = 14;
        const int w = Canvas::measure(F::kDisplay600_16, head.c_str(), kLs06) + 2 * kPad, x = (kWidth - w) / 2;
        cv.fill(x, kY, w, kTall, 0x0c0e18, 255, kTall / 2);
        cv.text(F::kDisplay600_16, x + kPad, kY + 5, head.c_str(), st.loud ? kWarn : kCapInk, Align::Left, kLs06);
    }
    keysOf(foot, ui, f);
    if (*foot.c_str()) footer(cv, foot.c_str());
}

}   // namespace gfx::page
