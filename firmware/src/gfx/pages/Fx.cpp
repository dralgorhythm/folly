#include "gfx/pages/Page.h"

namespace gfx::page {

// FX (design 12.2): DESK draws the two send slots' graphs, every lane's two sends (a thrown lane full) and PUNCH; SLOTS is the row list beside
// the graph of the row picked. One small graph per effect of what its knobs do (the delay's taps, the reverb's decay, the compressor's curve, the
// amp's tone, PUNCH's swing off the centre).

// One effect's graph in the box. `title` (the desk, the setup row): a heading over one line of numbers; otherwise two lines of numbers.
static void drawFxGraph(Canvas& cv, const Project& pj, int bpm, int view, int part, int gx, int gy, int gw, int gh, uint32_t acc, const char* title) {
    const int16_t* v = fxValues(pj.fx, view, part);
    auto real = [&](int i) { return fxReal(fxDef(view, i), v[i]); };
    cv.fill(gx, gy, gw, gh, 0x18140f, 255, 6);
    cv.stroke(gx, gy, gw, gh, 1, kLine, false, 255, 6);
    Text a, b;
    int16_t ys[kWidth + 1];
    switch (view) {
        case FX_DELAY: {
            const double ms = delayMs(v[0], v[1], bpm), fb = real(2) / 100.0;
            const int base = gy + gh - 28, hmax = gh - 90, sp = (gw - 104) / 8;   // count-ok: eight echoes after the dry tap
            cv.fill(gx + 20, base, gw - 40, 1, kLine);
            for (int k = 0; k <= 8; ++k) {   // count-ok: the same eight
                const double lvl = k == 0 ? 1.0 : powf(fb, k) * 0.9;
                const int hh = jr(hmax * lvl), x = gx + 52 + k * sp;
                if (hh < 2) break;
                const bool right = (k & 1) != 0 && real(4) > 20;   // the spread moves every other tap to the other side
                cv.fill(x - 8, base - hh, 16, hh, k == 0 ? kInk : acc, k == 0 ? 255 : (right ? 150 : 230), 3);
            }
            a.add("TIME ").fixed(ms, 0).add(" ms");
            if (v[0] > 0) a.add("  (").add(fxDef(FX_DELAY, 0).list[clampi(v[0], 0, kDelayModes - 1)]).add(" at ").num(bpm).add(" BPM)");
            b.add("FEEDBACK ").num(jr(real(2))).add("%  TONE ");
            formatFx(b, fxDef(FX_DELAY, 3), v[3]);
            break;
        }
        case FX_REVERB: {
            const double dec = real(1), pd = real(3);
            const double win = dec * 1.25 + pd / 1000.0;
            const int top = gy + 76, bot = gy + gh - 28;
            cv.fill(gx + 20, bot, gw - 40, 1, kLine);
            const int px = gx + 40, pw = gw - 80;
            for (int i = 0; i < pw; ++i) {
                const double t = win * i / pw - pd / 1000.0;
                double db = t <= 0 ? 0.0 : -60.0 * t / dec;   // linear in dB: a reverb's decay
                if (db < -60) db = -60;
                ys[i] = (int16_t)jr(top + (bot - top) * (-db / 60.0));
            }
            cv.curve(px, ys, pw, 4, acc, bot, acc, 0x30);
            const int n = 5 + jr(real(0) / 25);   // the size: the early reflections
            for (int k = 0; k < n; ++k) {
                const int x = px + jr(pw * (pd / 1000.0 + 0.012 + 0.018 * k * (0.4 + real(0) / 100.0)) / win), hh = jr((bot - top) * 0.6 * powf(0.78, k));
                cv.fill(x, bot - hh, 3, hh, kInk, 150);
            }
            a.add("DECAY ").fixed(dec, dec < 10 ? 1 : 0).add(" s  PRE-DELAY ").num(jr(pd)).add(" ms");
            b.add("SIZE ").num(jr(real(0))).add("%  DAMP ");
            formatFx(b, fxDef(FX_REVERB, 2), v[2]);
            break;
        }
        case FX_CHORUS: {
            const double rate = real(0), depth = real(1) / 100.0;
            const int mid = gy + gh / 2 + 18, amp = jr((gh / 2 - 62) * depth);
            cv.fill(gx + 20, mid, gw - 40, 1, kLine);
            const int pw = gw - 40;
            for (int i = 0; i < pw; ++i) ys[i] = (int16_t)jr(mid - amp * sinf(6.283185307 * rate * 4.0 * i / pw));
            cv.curve(gx + 20, ys, pw, 4, acc);
            a.add("RATE ");
            formatFx(a, fxDef(FX_CHORUS, 0), v[0]);
            a.add("  DEPTH ").num(jr(real(1))).add("%  DELAY ").fixed(real(2), 0).add(" ms");
            b.add("FEEDBACK ").num(jr(real(3))).add("%  WIDTH ").num(jr(real(4))).add("%");
            break;
        }
        case FX_COMP: {
            const int sz = gh - 20 < 270 ? gh - 20 : 270, sx = gx + (gw - sz) / 2, sy = gy + 12;
            const double thr = real(1), ratio = compRatio(v[2]), mk = real(5);
            for (int g = 0; g <= 5; ++g) {   // count-ok: a grid every 12 dB
                cv.fill(sx + g * sz / 5, sy, 1, sz, kLine);
                cv.fill(sx, sy + g * sz / 5, sz, 1, kLine);
            }
            // input -60..0 dB across, output -60..+12 dB up (the diagonal is no compression)
            auto yOf = [&](double db) { return jr(sy + sz - (db + 60.0) / 72.0 * sz); };
            for (int i = 0; i < sz; ++i) {
                const double in = -60.0 + 60.0 * i / (sz - 1);
                const double out = (in < thr ? in : thr + (in - thr) / ratio) + mk;
                const int y = yOf(out);
                ys[i] = (int16_t)(y < sy - 4 ? sy - 4 : y > sy + sz + 4 ? sy + sz + 4 : y);
            }
            for (int i = 0; i < sz; i += 6) cv.fill(sx + i, yOf(-60.0 + 60.0 * i / (sz - 1)), 3, 2, kDim, 120);
            cv.curve(sx, ys, sz, 4, v[0] ? acc : kDim);
            cv.fill(sx + jr((thr + 60.0) / 60.0 * sz), sy, 1, sz, kWarn, 160);
            a.add("THRESH ");
            formatFx(a, fxDef(FX_COMP, 1), v[1]);
            a.add("  RATIO ").add(fxDef(FX_COMP, 2).list[clampi(v[2], 0, 8)]);
            b.add(v[0] ? "ON" : "OFF").add("  MAKEUP ");
            formatFx(b, fxDef(FX_COMP, 5), v[5]);
            break;
        }
        case FX_AMP: {
            const int mid = gy + gh / 2 + 10, pw = gw - 40, model = v[0], cab = v[6];
            const double perDb = (gh / 2 - 26) / 17.0;   // the graph box: +-17 dB around its middle line
            cv.fill(gx + 20, mid, pw, 1, kLine);
            const double gB = real(2), gM = real(3), gT = real(4), pres = real(5) / 100.0 * 6.0;
            const double cabLp = cab == 0 ? 0.0 : cab == 1 ? 6500.0 : cab == 2 ? 5500.0 : 4500.0;
            for (int i = 0; i < pw; ++i) {
                const double f = 40.0 * powf(16000.0 / 40.0, (double)i / (pw - 1));
                const double lo = 1.0 / (1.0 + powf(f / 140.0, 2.0)), hi = 1.0 - 1.0 / (1.0 + powf(f / 2800.0, 2.0));
                const double md = expf(-powf(logf(f / 800.0) / logf(2.0), 2.0) / 2.0);
                double db = gB * lo + gM * md + (gT + pres * 0.5) * hi;
                if (cabLp > 0) db -= 10.0 * log10f(1.0 + powf(f / cabLp, 4.0)) + 10.0 * log10f(1.0 + powf(80.0 / f, 4.0));
                db = db < -17 ? -17 : db > 17 ? 17 : db;
                ys[i] = (int16_t)jr(mid - db * perDb);
            }
            cv.curve(gx + 20, ys, pw, 4, model ? kPartHex[part] : kDim);
            a.add("MODEL ").add(fxDef(FX_AMP, 0).list[clampi(model, 0, 4)]).add("  DRIVE ").num(jr(real(1))).add("%  CAB ").add(fxDef(FX_AMP, 6).list[clampi(cab, 0, 3)]);
            b.add(model ? "an insert on the lane, before the sends" : "OFF: the lane is not changed");
            break;
        }
        case FX_PUNCH: {   // the knob's swing off the centre: left and right are the two ways, the middle does nothing
            struct Sides { const char *left, *right; };
            static constexpr Sides kSides[] = {{"LOW-PASS", "HIGH-PASS"}, {"TRIPLETS", "LOOPS 1/4 .. 1/32"}, {"STOPS IN 1/2 .. 1/16", "WOBBLES"}};   // by MODEL
            const bool wide = gw >= 300;   // (the desk's box is narrow: no side words)
            const FxParamDef& models = fxDef(FX_PUNCH, kPunchModel);
            static_assert(sizeof kSides / sizeof kSides[0] == kPunchModels, "each PUNCH model says what its two sides do");
            const int model = clampi(v[kPunchModel], 0, kPunchModels - 1);
            const int mid = gx + gw / 2, y = gy + gh - (wide ? 54 : 26), half = gw / 2 - 20, amt = punchAmount(v[kPunchAmount]);
            cv.fill(gx + 20, y, gw - 40, 14, kStepOff, 255, 4);
            cv.fill(mid - 1, y - 8, 2, 30, kInk);
            const int w = jr(half * (amt < 0 ? -amt : amt) / 1000.0);
            if (w > 1) cv.fill(amt < 0 ? mid - w : mid, y, w, 14, acc, 255, 4);
            if (wide) {
                cv.text(F::kMono400_16, gx + 20, y + 22, kSides[model].left, kDim);
                cv.text(F::kMono400_16, gx + gw - 20, y + 22, kSides[model].right, kDim, Align::Right);
            }
            a.add(models.list[model]);
            if (wide) a.add(amt == 0 ? "  OFF AT THE CENTRE" : amt < 0 ? "  LEFT" : "  RIGHT");
            b.add("PUNCH ").num(jr(real(kPunchAmount))).add("%  RESO ").num(jr(real(kPunchReso))).add("%  on the whole mix, before COMP");
            break;
        }
        default: break;
    }
    if (title) {
        cv.text(F::kDisplay600_16, gx + 20, gy + 12, title, acc, Align::Left, kLs04, gw - 40);
        if (!a.empty()) cv.text(F::kMono400_16, gx + 20, gy + 38, a.c_str(), kInk, Align::Left, 0, gw - 40);
        return;
    }
    if (!a.empty()) cv.text(F::kMono400_16, gx + 20, gy + 14, a.c_str(), kInk, Align::Left, 0, gw - 40);
    if (!b.empty()) cv.text(F::kMono400_16, gx + 20, gy + 40, b.c_str(), kDim, Align::Left, 0, gw - 40);
}

// "A · DELAY · TAPE": a slot, its effect and the effect's model
static void slotTitle(Text& t, const Project& pj, int s, bool named = true) {
    const int e = clampi(pj.fx.slots[s], 0, SLOT_EFFECTS - 1);
    if (named) t.ch(s ? 'B' : 'A').add(" " GLYPH_DOT " ");
    t.add(fxViewName(e));
    if (e != SLOT_CHORUS) t.add(" " GLYPH_DOT " ").add(fxDef(e, kFxModel).list[clampi(fxValues(pj.fx, e, 0)[kFxModel], 0, fxDef(e, kFxModel).nList - 1)]);
}

static void drawFxDesk(Canvas& cv, const Ui& ui, uint32_t acc) {
    const Project& pj = ui.project();
    const int gy = 148, gh = 176, gw = 442;   // the two slots side by side, the lanes and PUNCH under them
    for (int s = 0; s < cap::kSendSlots; ++s) {
        Text t;
        slotTitle(t, pj, s);
        drawFxGraph(cv, pj, bpmOf(pj, ui.pattern()), clampi(pj.fx.slots[s], 0, SLOT_EFFECTS - 1), 0, 32 + s * (gw + 12), gy, gw, gh, s ? kInk : acc, t.c_str());
    }
    // every lane's two sends (its COLOUR), the lane on screen lit; a thrown lane's bar is full and outlined
    const int ly = gy + gh + 12, lh = 438 - ly, cw = 716 / kLanes;
    for (int p = 0; p < kLanes; ++p) {
        const int x = 32 + p * cw;
        if (p == ui.part()) cv.fill(x + 2, ly, cw - 4, lh, kPartHex[p], 28, 5);
        Str<4> no;
        no.num(p + 1);
        cv.text(F::kDisplay600_16, x + cw / 2, ly + 6, no.c_str(), kPartHex[p], Align::Center);
        for (int s = 0; s < cap::kSendSlots; ++s) {
            const bool th = (ui.thrown(s) >> p) & 1u;
            const int val = th ? 127 : app::sendOf(pj, p, s), bx = x + cw / 2 - 15 + s * 18, bh = lh - 36, by = ly + 30;
            cv.fill(bx, by, 12, bh, kStepOff, 255, 3);
            if (val) cv.fill(bx, by + bh - jr(bh * val / 127.0), 12, jr(bh * val / 127.0), s ? kInk : acc, th ? 255 : 200, 3);
            if (th) cv.stroke(bx - 2, by - 2, 16, bh + 4, 2, kWarn, false, 255, 4);
        }
    }
    drawFxGraph(cv, pj, bpmOf(pj, ui.pattern()), FX_PUNCH, 0, 760, ly, 168, lh, acc, "PUNCH");
}

// DUCK: what the source just played along the top, and under it the level of the lane on screen, pushed down by each of those hits by its own DUCK
// and the DEPTH, and coming back at RELEASE's pace at this tempo (fx/Duck.h). A source that has not played shows its written steps.
static void drawDuck(Canvas& cv, const Ui& ui, const UiFrameState& f, int gx, int gy, int gw, int gh) {
    const Project& pj = ui.project();
    const Ground& g = ui.pattern();
    const int src = clampi(pj.fx.comp[kFxDuckSource], 0, kLanes - 1), li = ui.sel(), len = g.lanes[src].len ? g.lanes[src].len : 1;
    const bool self = li == src, smp = samplerOf(pj, src);
    constexpr int kPad = 20, kHitsH = 64;
    const int x = gx + kPad, w = gw - 2 * kPad, hy = gy + 44, ly = hy + kHitsH + 44, lh = gy + gh - 16 - ly;
    cv.fill(gx, gy, gw, gh, 0x18140f, 255, 6);
    cv.stroke(gx, gy, gw, gh, 1, kLine, false, 255, 6);
    Text t;
    t.add("LANE ").num(src + 1).add(" HITS");
    cv.text(F::kDisplay600_16, x, gy + 14, t.c_str(), kPartHex[src], Align::Left, kLs04);
    LaneTrack hits = f.track[src];
    bool any = false;
    for (uint8_t v : hits.at) any = any || v;
    if (!any)
        for (int i = 0; i < len; ++i) {
            const StepView s = stepView(g, src, i, f.tp.fill, smp);
            if (s.on) { hits.at[i * LaneTrack::kPlaces / len] = LaneTrack::kBefore | 100; any = true; }   // count-ok: a plain hit's height
        }
    cv.fill(x, hy, w, kHitsH, kStepOff, 255, 3);
    for (int k = 0; k < LaneTrack::kPlaces; ++k) {
        const uint8_t v = hits.at[k];
        if (!v) continue;
        const int bar = 8 + (v & 0x7f) * (kHitsH - 16) / 127;
        cv.fill(x + 2 + k * w / LaneTrack::kPlaces, hy + kHitsH - 4 - bar, 7, bar, v & LaneTrack::kBefore ? mix(kPartHex[src], kStepOff, 90) : kPartHex[src], 255, 2);
    }
    t.clear();
    t.add("LANE ").num(li + 1).add(self ? " SETS IT OFF" : " LEVEL");
    cv.text(F::kDisplay600_16, x, hy + kHitsH + 14, t.c_str(), kPartHex[li], Align::Left, kLs04);
    // the level along the pass: once round to find where the end leaves it, then drawn
    const float ms = 60000.0f / (float)(bpmOf(pj, g) * cap::kStepsPerBeat) * (float)len;   // the pass
    const float fall = expf(-ms / (float)w / (float)fxReal(fxDef(FX_COMP, kFxDuckRelease), pj.fx.comp[kFxDuckRelease]));
    const float deep = self ? 0.0f : ui.fxLaneDuck() * 0.001f * (float)fxReal(fxDef(FX_COMP, kFxDuckDepth), pj.fx.comp[kFxDuckDepth]) * 0.01f;
    int16_t ys[kWidth + 1];
    float e = 0.0f;
    for (int pass = 0; pass < 2; ++pass)   // count-ok: settle, then draw
        for (int i = 0, k = 0; i < w; ++i) {
            e *= fall;
            for (; k < LaneTrack::kPlaces && k * w / LaneTrack::kPlaces <= i; ++k) if (hits.at[k]) e = 1.0f;
            ys[i] = (int16_t)(ly + jr((lh - 4) * deep * e));
        }
    cv.fill(x, ly + lh, w, 1, kLine);
    cv.curve(x, ys, w, 4, kPartHex[li], ly + lh, kPartHex[li], 0x50);
    if (f.tp.playing && f.tp.shownStep >= 0) cv.fill(x + f.tp.shownStep % len * w / len, ly, 2, lh, kInk, 160);
    if (!any) cv.text(F::kMono400_16, x + w / 2, hy + 24, "nothing yet: turn SOURCE", kDim, Align::Center);
}

static void drawFxSlots(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Project& pj = ui.project();
    const int row = ui.fxRow(), part = ui.part(), rh = 41, gy = 148;
    for (int r = 0; r < FxMode::ROWS; ++r) {
        const int y = gy + r * rh;
        const bool sel = r == row;
        if (sel) cv.fill(32, y, 272, rh - 4, acc, 255, 5);
        else cv.stroke(32, y, 272, rh - 4, 1, kTabLine, false, 255, 5);
        Text t;
        switch (r) {
            case FxMode::ROW_SETUP: t.add("A ").add(fxViewName(clampi(pj.fx.slots[0], 0, SLOT_EFFECTS - 1))).add("  B ").add(fxViewName(clampi(pj.fx.slots[1], 0, SLOT_EFFECTS - 1))); break;
            case FxMode::ROW_SEND_A: case FxMode::ROW_SEND_B: slotTitle(t, pj, r == FxMode::ROW_SEND_B, false); break;   // (the row says which slot)
            case FxMode::ROW_INSERT: t.add("LANE ").num(part + 1).ch(' ').add(fxDef(FX_AMP, 0).list[clampi(pj.fx.amp[part][0], 0, fxDef(FX_AMP, 0).nList - 1)]); break;
            case FxMode::ROW_DUCK: t.add("LANE ").num(pj.fx.comp[kFxDuckSource] + 1).add(" PUMPS"); break;
            case FxMode::ROW_MIX: t.add("PUNCH ").add(fxDef(FX_PUNCH, 0).list[clampi(pj.fx.punch[kPunchModel], 0, kPunchModels - 1)]).add(", WIDTH"); break;
            default: t.add(pj.fx.comp[0] ? "ON " : "OFF ").add(fxDef(FX_COMP, 2).list[clampi(pj.fx.comp[2], 0, 8)]); break;
        }
        cv.text(F::kDisplay600_16, 46, y + 10, FxMode::rowName(r), sel ? kDark : kInk, Align::Left, kLs04);
        cv.text(F::kMono400_16, 292, y + 10, t.c_str(), sel ? kDark : kDim, Align::Right, 0, 184);
    }
    const int gx = 316, gw = 612, gh = 290;
    switch (row) {
        case FxMode::ROW_SETUP:   // what each slot holds, one above the other
            for (int s = 0; s < cap::kSendSlots; ++s) {
                Text t;
                slotTitle(t, pj, s);
                drawFxGraph(cv, pj, bpmOf(pj, ui.pattern()), clampi(pj.fx.slots[s], 0, SLOT_EFFECTS - 1), 0, gx, gy + s * (gh / 2 + 2), gw, gh / 2 - 2, s ? kInk : acc, t.c_str());
            }
            break;
        case FxMode::ROW_SEND_A: case FxMode::ROW_SEND_B:
            drawFxGraph(cv, pj, bpmOf(pj, ui.pattern()), clampi(pj.fx.slots[row == FxMode::ROW_SEND_B], 0, SLOT_EFFECTS - 1), 0, gx, gy, gw, gh, acc, nullptr);
            break;
        case FxMode::ROW_INSERT: drawFxGraph(cv, pj, bpmOf(pj, ui.pattern()), FX_AMP, part, gx, gy, gw, gh, acc, nullptr); break;
        case FxMode::ROW_DUCK: drawDuck(cv, ui, f, gx, gy, gw, gh); break;
        case FxMode::ROW_MIX: drawFxGraph(cv, pj, bpmOf(pj, ui.pattern()), FX_PUNCH, 0, gx, gy, gw, gh, acc, nullptr); break;
        default: drawFxGraph(cv, pj, bpmOf(pj, ui.pattern()), FX_COMP, 0, gx, gy, gw, gh, acc, nullptr); break;
    }
}

void drawFx(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    static const char* const kFaces[] = {"DESK", "SLOTS"};
    const int face = ui.face();
    if (ui.lockOpen()) {   // a step's lock: every knob locks that may (X10b), held for the step
        drawTabs(cv, 944, 97, kFaces, 2, face, kLock);   // count-ok: the two faces
        Str<64> h;
        h.add("STEP ").num(ui.lockIdx() + 1).add(" LOCK" GLYPH_DOT "LANE ").num(ui.part() + 1);
        cv.text(F::kDisplay700_22, 32, 99, h.c_str(), kLock, Align::Left, 35);
    } else {
        drawTabs(cv, 944, 97, kFaces, 2, face, acc);   // count-ok: the two faces
        Str<24> h;
        h.add("LANE ").num(ui.part() + 1);
        cv.text(F::kDisplay700_22, 32, 99, h.c_str(), kPartHex[ui.part()], Align::Left, 35);
    }
    if (face == FxMode::DESK) drawFxDesk(cv, ui, acc);
    else drawFxSlots(cv, ui, f, acc);
}

}  // namespace gfx::page
