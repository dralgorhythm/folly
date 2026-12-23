#include "gfx/WaveScratch.h"
#include "views/WorldView.h"
#include "gfx/pages/FxPicture.h"

namespace gfx::page {

// FX (design 12.2): DESK draws the two send slots, every lane's two sends (a thrown lane full) and PUNCH; SLOTS is the row list beside the picture of
// the row picked (gfx/pages/FxPicture.h; DUCK's is here).

// An effect the Ground on show has switched off (FxMode::rowOff's, SHIFT + the three bars): its picture dim, and the words that say so
static bool offHere(const Ui& ui, int fx) { return fx >= 0 && (ui.pattern().fxOff >> fx & 1); }
static void offIn(Text& t, const Ui& ui) { t.add("OFF IN G").num((int)(&ui.pattern() - ui.project().grounds) + 1); }
static void dimmed(Canvas& cv, Box b) { cv.fill(b.x, b.y, b.w, b.h, kBox, 190); }

// A picture under its heading
static void drawTitled(Canvas& cv, const Ui& ui, const UiFrameState& f, int view, Box b, uint32_t acc, const char* title) {
    constexpr int kHead = 26;
    const bool off = offHere(ui, view == FX_PUNCH ? (int)OFF_PUNCH : view);   // (a send slot's effect is its view)
    const Box pic{b.x, b.y + kHead, b.w, b.h - kHead};
    Text t;
    const bool narrow = b.w < 400;   // (PUNCH's box, and SETUP's, hold no more than that)
    if (off && narrow) offIn(t, ui);
    else t.add(title);
    if (off && !narrow) { t.add(GLYPH_DOT); offIn(t, ui); }
    cv.text(F::kDisplay600_16, b.x + 4, b.y + 2, t.c_str(), off ? kDim : acc, Align::Left, kLs04, b.w - 8);
    drawEffect(cv, ui, f, view, pic, acc);
    if (off) dimmed(cv, pic);
}

// "A · DELAY · TAPE": a slot, its effect and the effect's model
static void slotTitle(Text& t, const Project& pj, int s, bool named = true) {
    const int e = clampi(pj.fx.slots[s], 0, SLOT_EFFECTS - 1);
    if (named) t.ch(s ? 'B' : 'A').add(GLYPH_DOT);
    t.add(fxViewName(e));
    if (!fxValues(pj.fx, e, 0)[kFxParams - 1]) { t.add(GLYPH_DOT "OFF"); return; }   // (RETURN, the last knob, at 0: nothing of it is heard)
    if (e != SLOT_CHORUS) t.add(GLYPH_DOT).add(fxDef(e, kFxModel).list[clampi(fxValues(pj.fx, e, 0)[kFxModel], 0, fxDef(e, kFxModel).nList - 1)]);
}

// Whether any lane ducks: DEPTH is up, and so is some lane's DUCK
static bool ducks(const Project& pj) {
    bool any = false;
    for (int l = 0; l < kLanes; ++l) any = any || (l != pj.fx.comp[kFxDuckSource] && pj.sounds[l].colour[engines::colour::DUCK] > 0);
    return any && pj.fx.comp[kFxDuckDepth] > 0;
}

static void drawFxDesk(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Project& pj = ui.project();
    const int gy = 148, gh = 176, gw = 442;   // the two slots side by side, the lanes and PUNCH under them
    for (int s = 0; s < cap::kSendSlots; ++s) {
        Text t;
        slotTitle(t, pj, s);
        drawTitled(cv, ui, f, clampi(pj.fx.slots[s], 0, SLOT_EFFECTS - 1), {32 + s * (gw + 12), gy, gw, gh}, s ? kInk : acc, t.c_str());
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
    drawTitled(cv, ui, f, FX_PUNCH, {760, ly, 168, lh}, acc, "PUNCH");
}

// DUCK's row: which lane presses which, and how far
static void drawDuckRow(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    const Project& pj = ui.project();
    const int src = clampi(pj.fx.comp[kFxDuckSource], 0, kLanes - 1), li = ui.sel();
    int16_t v[] = {pj.fx.comp[kFxDuckDepth], pj.fx.comp[kFxDuckRelease], (int16_t)ui.fxLaneDuck()};
    ui.easedFx(v, 3, FX_SENDS);   // count-ok: the three above (a view with no list in it, that no page shows)
    const float deep = li == src || offHere(ui, OFF_DUCK) ? 0.0f : (float)v[2] * 0.001f * (float)fxReal(fxDef(FX_COMP, kFxDuckDepth), v[0]) * 0.01f;
    drawDuck(cv, f, deep, (float)fxReal(fxDef(FX_COMP, kFxDuckRelease), v[1]), kPartHex[src], kPartHex[li]);
    Text t;
    t.add("LANE ").num(src + 1);
    if (li == src) t.add(" SETS IT OFF");
    else t.add(deep > 0.0f ? " PRESSES LANE " : " LEAVES LANE ").num(li + 1).add(deep > 0.0f ? "" : " ALONE");
    cv.text(F::kDisplay600_16, 336, 146, t.c_str(), kPartHex[src], Align::Left, kLs04);
}

const Backdrop* fxBackdrop(const Ui& ui) {
    static constexpr core::UnitId kUnits[SLOT_EFFECTS] = {core::unit::FxDelay, core::unit::FxReverb, core::unit::FxChorus};
    if (ui.mode() != Mode::Fx || ui.face() != FxMode::SLOTS || ui.fxRow() == FxMode::ROW_SETUP) return nullptr;
    if (ui.fxRow() != FxMode::ROW_SEND_A && ui.fxRow() != FxMode::ROW_SEND_B) return byNight(views::backdropOf(ui.project().sounds[ui.part()].engine));
    return views::backdropOf(kUnits[clampi(ui.project().fx.slots[ui.fxRow() == FxMode::ROW_SEND_B], 0, SLOT_EFFECTS - 1)]);
}

static void drawFxSlots(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Project& pj = ui.project();
    const int row = ui.fxRow(), part = ui.part(), rh = 41, gy = 148;
    const bool scene = fxBackdrop(ui) != nullptr;   // the slot's place, edge to edge under the list
    if (scene && (row == FxMode::ROW_SEND_A || row == FxMode::ROW_SEND_B)) drawEffect(cv, ui, f, clampi(pj.fx.slots[row == FxMode::ROW_SEND_B], 0, SLOT_EFFECTS - 1), {0, 0, kWidth, kHeight}, acc);
    for (int r = 0; r < FxMode::ROWS; ++r) {
        const int y = gy + r * rh;
        const bool sel = r == row;
        if (sel) cv.fill(32, y, 272, rh - 4, acc, 255, 5);
        else if (scene) cv.fill(32, y, 272, rh - 4, 0x0c0e18, 190, 5);
        else cv.stroke(32, y, 272, rh - 4, 1, kTabLine, false, 255, 5);
        Text t;
        switch (r) {
            case FxMode::ROW_SETUP: t.add("A ").add(fxViewName(clampi(pj.fx.slots[0], 0, SLOT_EFFECTS - 1))).add("  B ").add(fxViewName(clampi(pj.fx.slots[1], 0, SLOT_EFFECTS - 1))); break;
            case FxMode::ROW_SEND_A: case FxMode::ROW_SEND_B: slotTitle(t, pj, r == FxMode::ROW_SEND_B, false); break;   // (the row says which slot)
            case FxMode::ROW_INSERT: t.add("LANE ").num(part + 1).ch(' ').add(fxDef(FX_AMP, 0).list[clampi(pj.fx.amp[part][0], 0, fxDef(FX_AMP, 0).nList - 1)]); break;
            case FxMode::ROW_DUCK: if (!ducks(pj)) { t.add("OFF"); break; } t.add("LANE ").num(pj.fx.comp[kFxDuckSource] + 1).add(" PUMPS"); break;
            case FxMode::ROW_MIX: if (!punchAmount(pj.fx.punch[kPunchAmount]) && mixWidth(pj.fx.punch[kPunchWidth]) == 1.0f) { t.add("OFF"); break; } t.add("PUNCH ").add(fxDef(FX_PUNCH, 0).list[clampi(pj.fx.punch[kPunchModel], 0, kPunchModels - 1)]).add(", WIDTH"); break;
            default: t.add(pj.fx.comp[0] ? "ON " : "OFF ").add(fxDef(FX_COMP, 2).list[clampi(pj.fx.comp[2], 0, 8)]); break;
        }
        if (offHere(ui, FxMode::rowOff(pj, r))) { t.clear(); if (r == FxMode::ROW_MIX) t.add("PUNCH "); offIn(t, ui); }
        cv.text(F::kDisplay600_16, 46, y + 10, FxMode::rowName(r), sel ? kDark : kInk, Align::Left, kLs04);
        cv.text(F::kMono400_16, 292, y + 10, t.c_str(), sel ? kDark : kDim, Align::Right, 0, 184);
    }
    const int gx = 316, gw = 612, gh = 290;
    const Box box{gx, gy, gw, gh};
    switch (row) {
        case FxMode::ROW_SETUP:   // what each slot holds, side by side
            for (int s = 0; s < cap::kSendSlots; ++s) {
                Text t;
                slotTitle(t, pj, s);
                drawTitled(cv, ui, f, clampi(pj.fx.slots[s], 0, SLOT_EFFECTS - 1), {gx + s * (gw / 2 + 6), gy, gw / 2 - 6, gh}, s ? kInk : acc, t.c_str());
            }
            break;
        case FxMode::ROW_SEND_A: case FxMode::ROW_SEND_B:
            if (!scene) drawEffect(cv, ui, f, clampi(pj.fx.slots[row == FxMode::ROW_SEND_B], 0, SLOT_EFFECTS - 1), box, acc);
            break;
        case FxMode::ROW_INSERT: drawRow(cv, ui, f, FX_AMP, acc); break;
        case FxMode::ROW_DUCK: drawDuckRow(cv, ui, f); break;
        case FxMode::ROW_MIX: drawRow(cv, ui, f, FX_PUNCH, acc); break;
        default: drawRow(cv, ui, f, FX_COMP, acc); break;
    }
    if (offHere(ui, FxMode::rowOff(pj, row))) dimmed(cv, box);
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
        if (fxBackdrop(ui)) cv.fill(784, 93, 164, 38, 0x0c0e18, 150, 6);
        drawTabs(cv, 944, 97, kFaces, 2, face, acc);   // count-ok: the two faces
        Str<24> h;
        h.add("LANE ").num(ui.part() + 1);
        if (fxBackdrop(ui)) cv.fill(20, 95, 24 + Canvas::measure(F::kDisplay700_22, h.c_str(), 35), 32, 0x0c0e18, 150, 6);   // the place behind may be pale
        cv.text(F::kDisplay700_22, 32, 99, h.c_str(), kPartHex[ui.part()], Align::Left, 35);
    }
    if (face == FxMode::DESK) drawFxDesk(cv, ui, f, acc);
    else drawFxSlots(cv, ui, f, acc);
}

}  // namespace gfx::page
